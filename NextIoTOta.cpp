#include "NextIoTOta.h"
#include "NextIoTProtocol.h"

namespace {

// A key given in the sketch is saved, so CA changes and later builds that
// do not give it still check against it.
bool persistKey(NextIoTCore& iot, const String& keyId, const String& publicKey) {
  if (!keyId.length() || !publicKey.length()) return true;
  if (NextIoTSettings::put(NextIoTKeys::kOtaKeyId, keyId) && NextIoTSettings::put(NextIoTKeys::kOtaPublicKey, publicKey)) {
    return true;
  }
  iot.setError("Could not persist the configured OTA trust key");
  return false;
}

}  // namespace


// ---------------------------------------------------------------------------
// Updates
// ---------------------------------------------------------------------------

NextIoTOta::NextIoTOta(NextIoTCore& iot) : iot_(iot) {
  iot_.attach(*this);
}


NextIoTOta::NextIoTOta(NextIoTCore& iot, const char* firmwareVersion, const char* projectKey) : iot_(iot) {
  iot_.attach(*this);
  use(firmwareVersion, projectKey);
}


void NextIoTOta::use(const char* firmwareVersion, const char* projectKey) {
  enabled_ = true;
  version_ = firmwareVersion ? firmwareVersion : "";
  project_ = projectKey ? projectKey : "";
}


void NextIoTOta::setKey(const char* keyId, const char* publicKeyBase64) {
  keyId_ = keyId ? keyId : "";
  publicKey_ = publicKeyBase64 ? publicKeyBase64 : "";
}


bool NextIoTOta::begin() {
  if (!persistKey(iot_, keyId_, publicKey_)) return false;
  if (!enabled_ || !iot_.ready() || client_) return true;
#if !NEXTIOT_HAS_OTA
  // Signed CA changes (below) work here; installing an image does not yet.
  iot_.setError("Updates over the air are not available on this board yet");
  return true;
#else
  if (version_.length() == 0) {
    iot_.setError("NextIoT OTA needs this build's version");
    return false;
  }
  NextIoTOtaConfig config;
  config.apiBaseUrl = iot_.serverUrl();
  config.deviceId = iot_.deviceId();
  config.deviceSecret = iot_.deviceSecret();
  config.rootCaPem = iot_.caPem().length() ? iot_.caPem().c_str() : nullptr;
  config.currentVersion = version_;
  config.projectKey = project_;
  config.otaKeyId = keyId_;
  config.otaPublicKey = publicKey_;
#if defined(ESP32) && defined(CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE) && CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
  config.rollbackSupported = true;
#endif
  NextIoTCore& iot = iot_;
  // Online the way the core is: Wi-Fi, or the sketch's network check.
  config.networkConnected = [&iot]() { return iot.networkConnected(); };
  config.onProgress = [&iot](bool warn, const String& message, bool downloading) {
    iot.log(warn ? NextIoTCore::Warn : NextIoTCore::Info, message);
    // An update holds loop() and ends in a restart: send the line now, but
    // not while the download's own connection is open.
    if (!downloading) iot.flushLogs(true);
  };
  client_.reset(new NextIoTOtaClient(config));
  client_->begin();
  return true;
#endif
}


void NextIoTOta::always() {
  // Rollback health runs offline too: a build that never gets online is the
  // one to roll back.
  if (client_) client_->checkHealth();
}


void NextIoTOta::online() {
  // After a deep-sleep wake, sleeping() checks at the project's interval
  // instead of on every wake.
  if (client_ && !iot_.wokeFromSleep()) {
    client_->loop();  // checks on its first call online
    looped_ = true;
  }
}


bool NextIoTOta::checkNow() {
  if (!client_) {
    error_ = "Updates are off: give NextIoT OTA this build's version before begin()";
    iot_.setError(error_);
    return false;
  }
  const bool checked = client_->checkNow();
  error_ = client_->lastError();
  if (!checked) iot_.setError(error_);
  if (checked && iot_.timeIsSet()) {
    NextIoTSettings::put(NextIoTKeys::kOtaLastCheck, String(static_cast<uint32_t>(nextiotNow())));
  }
  return checked;
}


bool NextIoTOta::command(NextIoTCommand& command, bool& ok) {
  if (command.name() != "check_update") return false;
  if (!client_) {
    command.fail("Updates are off on this device");
    ok = false;
    return true;
  }
  // Answered before checking: an update restarts the device.
  command.answerNow(true);
  checkNow();
  ok = true;
  return true;
}


void NextIoTOta::describe(NextIoTJsonWriter& commands) {
  if (!client_) return;
  commands.beginObject().field("name", "check_update").field("kind", "builtin")
      .field("description", "Checks for a firmware update now").endObject();
}


void NextIoTOta::caChanged(const char* pem) {
  if (client_) client_->setRootCa(pem);
}


void NextIoTOta::sleeping(bool online) {
  if (!client_ || !online) return;
  const uint32_t now = static_cast<uint32_t>(nextiotNow());
  if (looped_) {
    // A normal boot: loop() checked on connecting.
    if (iot_.timeIsSet()) NextIoTSettings::put(NextIoTKeys::kOtaLastCheck, String(now));
    return;
  }
  // Updates are checked at the project's interval, counted across sleeps.
  const uint32_t interval = NextIoTSettings::get(NextIoTKeys::kOtaInterval, "900").toInt();
  const uint32_t last = NextIoTSettings::get(NextIoTKeys::kOtaLastCheck, "0").toInt();
  if (!iot_.timeIsSet() || last == 0 || now - last >= interval) checkNow();
}


// ---------------------------------------------------------------------------
// CA changes
// ---------------------------------------------------------------------------

NextIoTCaChanges::NextIoTCaChanges(NextIoTCore& iot) : iot_(iot) {
  iot_.attach(*this);
}


void NextIoTCaChanges::setKey(const char* keyId, const char* publicKeyBase64) {
  keyId_ = keyId ? keyId : "";
  publicKey_ = publicKeyBase64 ? publicKeyBase64 : "";
}


bool NextIoTCaChanges::begin() {
  return persistKey(iot_, keyId_, publicKey_);
}


bool NextIoTCaChanges::command(NextIoTCommand& command, bool& ok) {
  if (command.name() != "set_ca") return false;
  ok = change(command);
  return true;
}


void NextIoTCaChanges::describe(NextIoTJsonWriter& commands) {
  commands.beginObject().field("name", "set_ca").field("kind", "builtin")
      .field("description", "Changes the CA the server (or broker) is verified with; sent from Certificates").endObject();
}


bool NextIoTCaChanges::change(NextIoTCommand& command) {
  const String target = command.value()["target"].str();
  if (target != "server" && target != "mqtt") {
    command.fail("set_ca needs a target: server or mqtt");
    return false;
  }
  NextIoTUplink* uplink = iot_.uplink();
  if (target == "server" && iot_.serverUrl().startsWith("http://")) {
    command.fail("This device talks plain http://: there is no certificate to verify");
    return false;
  }
  if (target == "mqtt" && (!uplink || !uplink->encrypted())) {
    command.fail(uplink ? "MQTT on port 1883 is not encrypted: there is no CA to set" : "This device does not use MQTT");
    return false;
  }

  // The certificate itself comes signed from the server, whatever the
  // command said: only NextIoT can change what this device trusts.
  String response;
  if (iot_.post(String("/device-ca?command=") + command.id(), "", &response) != 200) {
    command.fail("Could not fetch the CA: " + iot_.lastError());
    return false;
  }
  const NextIoTJson signedCa = NextIoTJson::parse(response);
  if (!signedCa.isObject()) {
    command.fail("The CA answer could not be read");
    return false;
  }
  const String payload = signedCa["payload"].str();
  if (!nextiotVerifySigned(keyId_, publicKey_, iot_.serverUrl(), iot_.caPem().c_str(), payload,
                           signedCa["signature"].str(), signedCa["key_id"].str(), signedCa["public_key"].str())) {
    command.fail("The CA is not signed with this device's update key");
    return false;
  }
  std::vector<uint8_t> raw;
  if (!nextiotBase64Decode(payload, raw)) {
    command.fail("The CA was meant for another device or command");
    return false;
  }
  const NextIoTJson ca = NextIoTJson::parse(reinterpret_cast<const char*>(raw.data()), raw.size());
  if (!ca.isObject() || !ca["type"].equals("nextiot.ca") || !ca["device_id"].equals(iot_.deviceId().c_str()) ||
      !ca["command"].equals(command.id().c_str()) || !ca["target"].equals(target.c_str())) {
    command.fail("The CA was meant for another device or command");
    return false;
  }
  const String pem = nextiotNormalizePem(ca["pem"].str());

  if (target == "server") {
    // Try it before keeping it: a wrong CA would cut the device off for good.
    const String previous = iot_.caPem();
    iot_.useCa(pem);
    if (iot_.post("/device-time", "") <= 0) {
      iot_.useCa(previous);
      command.fail("The server could not be verified with the new CA; the old one is kept");
      return false;
    }
    if (pem.length()) {
      NextIoTSettings::put(NextIoTKeys::kCa, pem);
    } else {
      NextIoTSettings::remove(NextIoTKeys::kCa);
    }
    NextIoTSettings::put(NextIoTKeys::kCaRemote, "1");
  } else if (!uplink->tryCa(pem)) {
    command.fail("The broker could not be verified with the new CA; the old one is kept");
    return false;
  }
  iot_.log(NextIoTCore::Info, String("CA for the ") + target + (pem.length() ? " changed" : " removed: no longer verified"));
  return true;
}
