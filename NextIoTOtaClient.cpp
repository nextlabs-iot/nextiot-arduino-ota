#include "NextIoTOtaClient.h"
#include "NextIoTEd25519.h"
#include "NextIoTJson.h"
#include "NextIoTTransport.h"
#include "NextIoTProtocol.h"

#include "NextIoTSha256.h"

#include <cstring>
#include <utility>

// The signature checks below serve CA changes on every board; the updates
// themselves only build where the core can write a new image.
#if NEXTIOT_ESP32
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>
#include <Update.h>
#elif NEXTIOT_ESP8266
#include <Updater.h>
#endif


uint32_t nextiotBuildFromVersion(const String& version) {
  uint32_t parts[3] = {0, 0, 0};
  int part = 0;
  for (size_t index = 0; index < version.length() && part < 3; ++index) {
    const char c = version[index];
    if (c >= '0' && c <= '9') {
      parts[part] = parts[part] * 10 + static_cast<uint32_t>(c - '0');
    } else if (c == '.') {
      ++part;
    } else {
      break;  // pre-release / build suffix
    }
  }
  return parts[0] * 10000UL + parts[1] * 100UL + parts[2];
}


#if NEXTIOT_ESP32
// arduino-esp32 marks every new image valid as soon as it boots unless the
// sketch defines this, which would make rollback impossible. The client
// confirms the image itself once it has reached the server (confirmBoot), or
// gives up after healthTimeoutMs and lets the bootloader roll back.
extern "C" bool verifyRollbackLater() { return true; }
#endif


bool nextiotVerifyEd25519(const String& publicKeyBase64, const String& payloadBase64, const String& signatureBase64) {
  std::vector<uint8_t> key;
  std::vector<uint8_t> signature;
  std::vector<uint8_t> payload;
  if (!nextiotBase64Decode(publicKeyBase64, key) || key.size() != 32) return false;
  if (!nextiotBase64Decode(signatureBase64, signature) || signature.size() != 64) return false;
  if (!nextiotBase64Decode(payloadBase64, payload) || payload.empty()) return false;
  return nextiotEd25519Verify(signature.data(), key.data(), payload.data(), payload.size());
}


bool nextiotVerifySigned(const String& pinnedId, const String& pinnedKey, const String& serverUrl,
                         const char* caPem, const String& payload, const String& signature,
                         const String& keyId, const String& offeredKey, String* error) {
  const String id = pinnedId.length() ? pinnedId : NextIoTSettings::get(NextIoTKeys::kOtaKeyId);
  const String key = pinnedKey.length() ? pinnedKey : NextIoTSettings::get(NextIoTKeys::kOtaPublicKey);
  if (key.length() == 0) {
    // A signature cannot authenticate the key that arrived beside it.
    if (!nextiotMayPinOfferedKey(serverUrl.c_str(), caPem)) {
      if (error) *error = "First signing key needs verified HTTPS (a CA) or a pinned key";
      return false;
    }
    if (offeredKey.length() == 0 || keyId.length() == 0) return false;
    if (!nextiotVerifyEd25519(offeredKey, payload, signature)) return false;
    if (!NextIoTSettings::put(NextIoTKeys::kOtaKeyId, keyId) ||
        !NextIoTSettings::put(NextIoTKeys::kOtaPublicKey, offeredKey)) {
      if (error) *error = "Could not persist the signing key";
      return false;
    }
    return true;
  }
  return keyId == id && nextiotVerifyEd25519(key, payload, signature);
}


#if NEXTIOT_HAS_OTA

namespace {

// Remembers "releaseId:buildNumber" across the post-install restart so the
// new image can confirm itself, or report that the bootloader rolled it back.
const char* kPendingKey = NextIoTKeys::kOtaPending;
const char* kIntervalKey = NextIoTKeys::kOtaInterval;
const char* kIntervalHeader = "X-NextIoT-Check-Interval";
// A download that stalls this long is given up instead of waiting forever.
const uint32_t kDownloadStallMs = 20000;

String eventId(const char* kind) {
  return String(kind) + "-" + String(static_cast<uint32_t>(random(0x7FFFFFFF)), HEX);
}

String toHex(const uint8_t* bytes, size_t length) {
  // Named kHexDigits, not HEX: Arduino's Print.h #defines HEX to 16 for
  // Serial.print(x, HEX)-style calls, and that macro would have rewritten
  // a local `HEX` into `16` at the preprocessor stage.
  static const char* kHexDigits = "0123456789abcdef";
  String result;
  result.reserve(length * 2);
  for (size_t index = 0; index < length; ++index) {
    result += kHexDigits[(bytes[index] >> 4) & 0x0F];
    result += kHexDigits[bytes[index] & 0x0F];
  }
  return result;
}

// ESP32's UpdateClass exposes abort() to explicitly discard an in-progress
// write. ESP8266's UpdaterClass has no such method - an incomplete write is
// simply left unfinished (never followed by end()) and gets reset the next
// time begin() is called, which every abort call site here is immediately
// followed by returning false from, so there is nothing left to clean up.
void abortUpdate() {
#if defined(ESP32)
  Update.abort();
#endif
}

// An install holds the caller's task for as long as the download takes. If
// the sketch put that task on the ESP32's task watchdog (enableLoopWDT(), or
// esp_task_wdt_add()), only that task can reset it, so the install does: after
// each piece of work that finished, never while it waits for data. A task that
// is not on the watchdog is left alone, and its settings are never changed.
class TaskWatchdog {
 public:
#if NEXTIOT_ESP32
  TaskWatchdog() : watched_(esp_task_wdt_status(nullptr) == ESP_OK) {}
  void feed() const {
    if (watched_) esp_task_wdt_reset();
  }

 private:
  const bool watched_;
#else
  void feed() const {}
#endif
};

class Sha256 {
 public:
  void update(const uint8_t* data, size_t length) { sha_.update(data, length); }
  String finish() {
    uint8_t output[32];
    sha_.finish(output);
    return toHex(output, sizeof(output));
  }

 private:
  NextIoTSha256 sha_;
};

}  // namespace


NextIoTOtaClient::NextIoTOtaClient(
    NextIoTOtaConfig config,
    SignatureVerifier verifier)
    : config_(std::move(config)), verifier_(std::move(verifier)) {
  if (config_.currentBuildNumber == 0) {
    config_.currentBuildNumber = nextiotBuildFromVersion(config_.currentVersion);
  }
  // Detected rather than written into every sketch: the same sketch then
  // reports correctly on an ESP32, an ESP32-C3 or an ESP8266.
  if (config_.platform.length() == 0) {
#if defined(ESP32)
    config_.platform = "esp32";
#elif defined(ESP8266)
    config_.platform = "esp8266";
#endif
  }
  if (config_.architecture.length() == 0) {
#if defined(CONFIG_IDF_TARGET_ARCH_RISCV) && CONFIG_IDF_TARGET_ARCH_RISCV
    config_.architecture = "riscv";
#else
    config_.architecture = "xtensa";
#endif
  }
#if defined(ARDUINO_BOARD)
  if (config_.board.length() == 0) config_.board = ARDUINO_BOARD;
#endif
}


void NextIoTOtaClient::begin() {
  nextCheckAt_ = 0;
  wasConnected_ = false;
  bootAt_ = millis();
  if (builtInIntervalMs_ == 0) builtInIntervalMs_ = config_.pollIntervalMs;
  applyCheckInterval(NextIoTSettings::get(kIntervalKey), false);
}


void NextIoTOtaClient::applyCheckInterval(const String& seconds, bool remember) {
  const long value = seconds.toInt();
  if (value < 60) return;  // absent or nonsense: keep the current interval
  const uint32_t intervalMs = static_cast<uint32_t>(value) * 1000UL;
  if (intervalMs == config_.pollIntervalMs) return;
  config_.pollIntervalMs = intervalMs;
  if (remember) NextIoTSettings::put(kIntervalKey, String(value));
}


void NextIoTOtaClient::checkHealth() {
#if defined(ESP32)
  if (healthPending_ && millis() - bootAt_ > config_.healthTimeoutMs) {
    healthPending_ = false;
    esp_ota_img_states_t state;
    const esp_partition_t* running = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
      // Never reached the server: this build is broken (network, TLS, a crash
      // loop that still returns here). Go back to the build that worked.
      esp_ota_mark_app_invalid_rollback_and_reboot();
    }
  }
#endif
}

void NextIoTOtaClient::loop() {
  checkHealth();
  const bool connected = config_.networkConnected ? config_.networkConnected() : WiFi.status() == WL_CONNECTED;
  if (connected && (
          !wasConnected_ ||
          static_cast<int32_t>(millis() - nextCheckAt_) >= 0)) {
    checkNow();
    scheduleNextCheck();
  }
  wasConnected_ = connected;
}


void NextIoTOtaClient::scheduleNextCheck() {
  const uint32_t jitter = config_.pollIntervalMs / 5;
  const int32_t offset = jitter
                             ? static_cast<int32_t>(random(jitter * 2 + 1)) -
                                   static_cast<int32_t>(jitter)
                             : 0;
  nextCheckAt_ = millis() + config_.pollIntervalMs + offset;
}


String NextIoTOtaClient::absoluteUrl(const String& value) const {
  if (value.startsWith("http://") || value.startsWith("https://")) {
    return value;
  }
  const int schemeEnd = config_.apiBaseUrl.indexOf("://");
  const int pathStart = config_.apiBaseUrl.indexOf('/', schemeEnd + 3);
  const String origin = pathStart < 0
                            ? config_.apiBaseUrl
                            : config_.apiBaseUrl.substring(0, pathStart);
  return origin + value;
}


bool NextIoTOtaClient::transportConfigured() const {
  // https without a CA is encrypted but not verified; the update itself is
  // still signed and checked, so it cannot be swapped on the way.
  return config_.apiBaseUrl.startsWith("http://") || config_.apiBaseUrl.startsWith("https://");
}


void NextIoTOtaClient::forgetPinnedKey() {
  NextIoTSettings::remove(NextIoTKeys::kOtaKeyId);
  NextIoTSettings::remove(NextIoTKeys::kOtaPublicKey);
}


bool NextIoTOtaClient::verifyManifest(
    const String& payload,
    const String& signature,
    const String& keyId,
    const String& offeredKey) {
  if (verifier_) return verifier_(payload, signature, keyId);
  return nextiotVerifySigned(config_.otaKeyId, config_.otaPublicKey, config_.apiBaseUrl, config_.rootCaPem,
                             payload, signature, keyId, offeredKey, &lastError_);
}


bool NextIoTOtaClient::checkNow() {
  lastError_ = "";
  if (!transportConfigured()) {
    lastError_ = "The server URL must start with https:// or http://";
    return false;
  }
  NextIoTTransport transport(config_.rootCaPem);
  HTTPClient http;
  // Closed for good by end(): a kept connection would take the memory (about
  // 45 KB with TLS on an ESP32) that the events and the download below need.
  http.setReuse(false);
  if (!transport.begin(http, config_.apiBaseUrl + "/ota/check", &lastError_)) {
    return false;
  }
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-NextIoT-Device-Id", config_.deviceId);
  http.addHeader("X-NextIoT-Device-Secret", config_.deviceSecret);

  String requestBody;
  NextIoTJsonWriter request(requestBody);
  request.beginObject();
  if (config_.projectKey.length()) request.field("project_key", config_.projectKey);
  request.field("current_version", config_.currentVersion)
      .field("current_build_number", config_.currentBuildNumber)
      .field("platform", config_.platform)
      .field("architecture", config_.architecture)
      .field("board", config_.board)
      .field("hardware_revision", config_.hardwareRevision);
  request.key("capabilities").beginObject().field("rollback_supported", config_.rollbackSupported);
  if (config_.partitionScheme.length()) request.field("partition_scheme", config_.partitionScheme);
#if defined(ESP32)
  request.field("flash_bytes", static_cast<uint32_t>(ESP.getFlashChipSize()));
#elif defined(ESP8266)
  request.field("flash_bytes", static_cast<uint32_t>(ESP.getFlashChipRealSize()));
#endif
  request.endObject().endObject();
  const char* wantedHeaders[] = {kIntervalHeader};
  http.collectHeaders(wantedHeaders, 1);
  const int status = http.POST(requestBody);
  if (status == 200 || status == 204) {
    const String interval = http.header(kIntervalHeader);
    if (interval.length()) {
      applyCheckInterval(interval, true);
    } else if (builtInIntervalMs_ && config_.pollIntervalMs != builtInIntervalMs_) {
      // The project no longer sets one: back to what the firmware says.
      config_.pollIntervalMs = builtInIntervalMs_;
      NextIoTSettings::remove(kIntervalKey);
    }
  }
  const String responseBody = status == 200 ? http.getString() : String();
  if (status == 200 || status == 204) {
    http.end();  // before the event that settlePendingBoot() sends
    // The server answered an authenticated request over TLS, so the network
    // stack and credentials of this image work: that is the health check.
    settlePendingBoot();
  }
  if (status == 204) return true;
  if (status != 200) {
    if (status < 0) {
      lastError_ = String("Could not reach the server (") + HTTPClient::errorToString(status) + ")";
    } else {
      // The server says why in {"detail": "..."}; keep it for lastError().
      const String body = http.getString();
      const NextIoTJson detail = NextIoTJson::parse(body)["detail"];
      lastError_ = detail.isString() ? detail.str() : String("Update check answered ") + status;
    }
    http.end();
    return false;
  }
  return installOffer(responseBody);
}


void NextIoTOtaClient::say(bool warn, const String& message, bool downloading) const {
  if (config_.onProgress) config_.onProgress(warn, message, downloading);
}


bool NextIoTOtaClient::notInstalled(const String& version, const String& error) {
  lastError_ = error;
  say(true, String("Update ") + version + " not installed: " + error);
  return false;
}


bool NextIoTOtaClient::installOffer(const String& responseBody) {
  const TaskWatchdog watchdog;
  watchdog.feed();
  const NextIoTJson offer = NextIoTJson::parse(responseBody);
  if (!offer.isObject()) {
    lastError_ = "Invalid OTA response JSON";
    return false;
  }
  const String manifestPayload = offer["manifest_payload"].str();
  const String signature = offer["manifest_signature"].str();
  const String signingKeyId = offer["signing_key_id"].str();
  const String offeredKey = offer["signing_public_key"].str();
  const uint32_t releaseId = offer["release_id"].uint();
  const uint32_t buildNumber = offer["build_number"].uint();
  // For messages only: what is installed is decided by the signed manifest.
  const String version = offer["version"].str().length() ? offer["version"].str() : String(buildNumber);
  // Every event is a request of its own, up to a TLS handshake long.
  const auto report = [&](const char* kind, const char* type, const String& details = "{}") {
    reportEvent(eventId(kind), releaseId, type, details);
    watchdog.feed();
  };
  if (!verifyManifest(manifestPayload, signature, signingKeyId, offeredKey)) {
    report("signature", "signature_failure");
    return notInstalled(version, lastError_.length() ? lastError_ : String("OTA signature verification failed"));
  }

  std::vector<uint8_t> manifest;
  NextIoTJson selected;
  const uint32_t artifactId = offer["artifact_id"].uint();
  if (!nextiotReadSignedArtifact(manifestPayload.c_str(), releaseId, buildNumber, artifactId,
                                 config_.projectKey.c_str(), manifest, selected)) {
    return notInstalled(version, "OTA offer does not match its signed manifest");
  }
  // buildNumber is the signed manifest's (checked equal above).
  if (buildNumber <= config_.currentBuildNumber &&
      (!offer["action"].equals("rollback") ||
       !nextiotMayPinOfferedKey(config_.apiBaseUrl.c_str(), config_.rootCaPem))) {
    return notInstalled(version, "OTA downgrade needs an explicit rollback over verified HTTPS");
  }

  const String token = offer["download_token"].str();
  const String downloadUrl = absoluteUrl(offer["download_url"].str());
  // Only authenticated bytes may determine what is written to flash.
  const String expectedSha = selected["sha256"].str();
  const size_t expectedSize = selected["size_bytes"].uint();
  if (!expectedSize || expectedSha.length() != 64) {
    report("manifest", "download_failed", R"({"error_code":"artifact_not_in_manifest"})");
    return notInstalled(version, "OTA artifact missing from signed manifest");
  }

  const int scheme = config_.apiBaseUrl.indexOf("://");
  const int path = config_.apiBaseUrl.indexOf('/', scheme + 3);
  const String origin = path < 0 ? config_.apiBaseUrl : config_.apiBaseUrl.substring(0, path);
  if (!downloadUrl.startsWith(origin + "/")) {
    return notInstalled(version, "OTA download must stay on the configured server");
  }

  say(false, String("Update ") + version + " found (" + String((expectedSize + 1023) / 1024) +
                 " KB): downloading; the device restarts into it when done");
  watchdog.feed();
  // One connection at a time: the events go out before the download opens its
  // own and after it is closed. Many boards have no memory for a second one.
  report("download", "download_started");
  NextIoTTransport transport(config_.rootCaPem);
  HTTPClient http;
  http.setReuse(false);
  if (!transport.begin(http, downloadUrl)) {
    report("download", "download_failed", R"({"error_code":"bad_download_url"})");
    return notInstalled(version, "the download address is not valid");
  }
  http.addHeader("Authorization", String("Bearer ") + token);
  http.addHeader("X-NextIoT-Device-Id", config_.deviceId);
  http.addHeader("X-NextIoT-Device-Secret", config_.deviceSecret);
  const int status = http.GET();
  watchdog.feed();
  if (status != 200) {
    http.end();
    report("download", "download_failed", String(R"({"error_code":"http_)") + status + "\"}");
    return notInstalled(version, status < 0 ? String("download failed (") + HTTPClient::errorToString(status) + ")"
                                            : String("download answered HTTP ") + status);
  }
  if (!Update.begin(expectedSize)) {
    http.end();
    report("install", "install_failed", R"({"error_code":"no_space_for_update"})");
    return notInstalled(version, "OTA application does not fit the available update partition");
  }

  Sha256 sha256;
  WiFiClient* stream = http.getStreamPtr();
  uint8_t buffer[1024];
  size_t remaining = expectedSize;
  uint32_t lastData = millis();
  const uint32_t startedAt = millis();
  uint8_t quartersSaid = 0;
  while (remaining > 0) {
    const size_t available = stream->available();
    if (!available) {
      // Not fed while nothing arrives: that is what a watchdog is for.
      if (!http.connected() || millis() - lastData > kDownloadStallMs) {
        // The connection dropped or stalled: give up instead of hanging.
        abortUpdate();
        http.end();
        watchdog.feed();
        report("download", "download_failed", R"({"error_code":"connection_lost"})");
        return notInstalled(version, String("the download stopped at ") +
                                         String((expectedSize - remaining) * 100 / expectedSize) +
                                         " % (connection lost); the next check tries again");
      }
      delay(1);
      continue;
    }
    const size_t count = stream->readBytes(
        buffer,
        min(sizeof(buffer), min(available, remaining)));
    if (!count) {
      abortUpdate();
      http.end();
      report("download", "download_failed", R"({"error_code":"read_failed"})");
      return notInstalled(version, "reading the download failed; the next check tries again");
    }
    lastData = millis();
    sha256.update(buffer, count);
    if (Update.write(buffer, count) != count) {
      abortUpdate();
      http.end();
      report("install", "install_failed", R"({"error_code":"flash_write_failed"})");
      return notInstalled(version, "writing to flash failed");
    }
    remaining -= count;
    watchdog.feed();
    const uint8_t quarters = static_cast<uint8_t>((expectedSize - remaining) * 4 / expectedSize);
    if (quarters > quartersSaid && quarters < 4) {
      quartersSaid = quarters;
      say(false, String("Update ") + version + ": " + String(quarters * 25) + " % downloaded", true);
    }
  }
  http.end();
  report("downloaded", "download_completed");

  if (!sha256.finish().equalsIgnoreCase(expectedSha)) {
    abortUpdate();
    report("integrity", "integrity_failure");
    return notInstalled(version, "OTA SHA-256 mismatch: the download was damaged");
  }
  report("install", "install_started");
  const bool accepted = Update.end(true);  // reads the whole image back
  watchdog.feed();
  if (!accepted) {
    report("install", "install_failed", R"({"error_code":"image_rejected"})");
    return notInstalled(version, "OTA application image rejected");
  }
  report("installed", "installed");
  NextIoTSettings::put(kPendingKey, String(releaseId) + ":" + String(buildNumber));
  say(false, String("Update ") + version + " downloaded in " + String((millis() - startedAt + 500) / 1000) +
                 " s and checked: restarting into it");
  delay(250);
  ESP.restart();
  return true;
}


bool NextIoTOtaClient::reportEvent(
    const String& eventId,
    uint32_t releaseId,
    const String& eventType,
    const String& detailsJson) {
  if (!transportConfigured()) {
    return false;
  }
  NextIoTTransport transport(config_.rootCaPem);
  HTTPClient http;
  if (!transport.begin(http, config_.apiBaseUrl + "/ota/events")) {
    return false;
  }
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-NextIoT-Device-Id", config_.deviceId);
  http.addHeader("X-NextIoT-Device-Secret", config_.deviceSecret);
  String body;
  NextIoTJsonWriter payload(body);
  payload.beginObject().field("event_id", eventId).field("release_id", releaseId).field("event_type", eventType);
  const NextIoTJson details = NextIoTJson::parse(detailsJson);
  if (details.isObject()) payload.key("details").raw(details);
  payload.endObject();
  const int status = http.POST(body);
  http.end();
  return status >= 200 && status < 300;
}


void NextIoTOtaClient::settlePendingBoot() {
  const String pending = NextIoTSettings::get(kPendingKey);
  const int separator = pending.indexOf(':');
  if (separator <= 0) return;
  const uint32_t releaseId = pending.substring(0, separator).toInt();
  const uint32_t buildNumber = pending.substring(separator + 1).toInt();
  bool settled;
  if (buildNumber == config_.currentBuildNumber) {
    settled = confirmBoot(releaseId);
    if (settled) say(false, String("Running ") + config_.currentVersion + " after the update: confirmed to the server");
  } else {
    // Still running the old build: the new image never came up and the
    // bootloader went back to this one.
    settled = reportEvent(eventId("boot-failed"), releaseId, "boot_failed");
    if (settled) {
      say(true, String("The update (build ") + buildNumber + ") did not start: back on " + config_.currentVersion);
    }
  }
  if (settled) NextIoTSettings::remove(kPendingKey);
}


bool NextIoTOtaClient::confirmBoot(uint32_t releaseId) {
#if defined(ESP32)
  if (esp_ota_mark_app_valid_cancel_rollback() != ESP_OK) {
    return false;
  }
#endif
  healthPending_ = false;
  return reportEvent(eventId("boot"), releaseId, "boot_confirmed");
}

#else  // !NEXTIOT_HAS_OTA

// No image can be installed on this board. NextIoTOta makes no client here;
// these keep a sketch that names the client's calls building.
NextIoTOtaClient::NextIoTOtaClient(NextIoTOtaConfig config, SignatureVerifier verifier)
    : config_(std::move(config)), verifier_(std::move(verifier)) {
  lastError_ = "Updates over the air are not available on this board yet";
}

void NextIoTOtaClient::begin() {}
void NextIoTOtaClient::loop() {}
void NextIoTOtaClient::checkHealth() {}
bool NextIoTOtaClient::checkNow() { return false; }
bool NextIoTOtaClient::reportEvent(const String&, uint32_t, const String&, const String&) { return false; }
bool NextIoTOtaClient::confirmBoot(uint32_t) { return false; }

void NextIoTOtaClient::forgetPinnedKey() {
  NextIoTSettings::remove(NextIoTKeys::kOtaKeyId);
  NextIoTSettings::remove(NextIoTKeys::kOtaPublicKey);
}

#endif  // NEXTIOT_HAS_OTA
