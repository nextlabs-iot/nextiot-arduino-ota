#pragma once

#include <Arduino.h>
#include <functional>
#include <vector>

#include "NextIoTSettings.h"


// Declares this build's version once. It is embedded in the .bin as
// "NXFW-VER:<version>", so the console reads it from the uploaded file, and
// nextiotFirmwareVersion() returns it for NextIoTOtaConfig::currentVersion.
#define NEXTIOT_FIRMWARE_VERSION(version)            \
  const char* nextiotFirmwareVersion() {             \
    static const char tag[] = "NXFW-VER:" version;   \
    return tag + 9;                                  \
  }


// The build number the console derives from a version: 1.2.3 -> 10203. The
// device compares build numbers, so both sides must agree on this.
uint32_t nextiotBuildFromVersion(const String& version);


// Ed25519 check of a base64 payload and signature against a base64 public key.
bool nextiotVerifyEd25519(const String& publicKeyBase64, const String& payloadBase64, const String& signatureBase64);

// A payload signed with the key updates are signed with: `pinnedId`/`pinnedKey`
// when the sketch gave one, else the key pinned on the first update or CA
// change, else (first use, only over verified HTTPS) the key the server
// offers, which is then pinned. `error` says why not.
bool nextiotVerifySigned(const String& pinnedId, const String& pinnedKey, const String& serverUrl,
                         const char* caPem, const String& payload, const String& signature,
                         const String& keyId, const String& offeredKey, String* error = nullptr);


struct NextIoTOtaConfig {
  String apiBaseUrl;
  // Firmware project key from the NextIoT console. The device is linked to it
  // on its first check, so a rollout to all project devices reaches it.
  String projectKey;
  String deviceId;
  String deviceSecret;
  // Left empty, these three are detected from the board being compiled for.
  String platform;
  String architecture;
  String board;
  String hardwareRevision;
  // Only needed when uploaded artifacts declare a partition scheme.
  String partitionScheme;
  String currentVersion;
  // 0 = derived from currentVersion (see nextiotBuildFromVersion).
  uint32_t currentBuildNumber = 0;
  // The CA that signed the server's certificate (nullptr: not verified).
  // NextIoT OTA passes the core's, which knows what the device saved.
  const char* rootCaPem = nullptr;
  // How often to check. The firmware project in the console can it
  // (X-NextIoT-Check-Interval); clearing it there returns to this value.
  uint32_t pollIntervalMs = 15UL * 60UL * 1000UL;
  bool rollbackSupported = false;
  // ESP32: a freshly installed build must reach the server within this time,
  // or it is marked invalid and the bootloader returns to the previous build.
  uint32_t healthTimeoutMs = 5UL * 60UL * 1000UL;
  // The key update manifests are signed with. Left empty (the usual case),
  // the device pins the key the server presents with its first update and
  // accepts only that key afterwards. Set both to pin it from the start.
  String otaKeyId;
  String otaPublicKey;
  // Told each step of an update it found (downloading, how far, installing,
  // running it after the restart) and why one failed (warn = true). Routine
  // checks that find nothing say nothing. NextIoT OTA writes these to the log.
  // `downloading`: said while the download's connection is open.
  std::function<void(bool warn, const String& message, bool downloading)> onProgress;
  // Whether the device is online. Empty: WiFi.status() says. NextIoT OTA
  // passes the core's networkConnected(), so Ethernet works the same.
  std::function<bool()> networkConnected;
};


class NextIoTOtaClient {
 public:
  using SignatureVerifier = std::function<bool(
      const String& manifestPayloadBase64,
      const String& signatureBase64,
      const String& signingKeyId)>;

  // Without a verifier the client checks signatures itself against the
  // pinned key (see NextIoTOtaConfig::otaPublicKey).
  explicit NextIoTOtaClient(NextIoTOtaConfig config, SignatureVerifier verifier = nullptr);

  void begin();
  void loop();
  // Must run even offline; rollback health is independent of networking.
  void checkHealth();
  bool checkNow();
  bool reportEvent(
      const String& eventId,
      uint32_t releaseId,
      const String& eventType,
      const String& detailsJson = "{}");
  bool confirmBoot(uint32_t releaseId);
  // Drop the pinned signing key, so the next update pins the server's key
  // again. Needed only after the server's signing key was replaced.
  void forgetPinnedKey();
  // The CA to verify the server with from now on (nullptr: do not verify).
  // The text must outlive the client, as the one in the config does.
  void setRootCa(const char* pem) { config_.rootCaPem = pem; }
  // Why the last check did not go through ("" when it did): offline, a
  // transport problem, or the server's own reason (for example a firmware
  // project that does not match the device's profile).
  const String& lastError() const { return lastError_; }

 private:
  NextIoTOtaConfig config_;
  SignatureVerifier verifier_;
  uint32_t nextCheckAt_ = 0;
  bool wasConnected_ = false;
  uint32_t bootAt_ = 0;
  uint32_t builtInIntervalMs_ = 0;
  bool healthPending_ = true;
  String lastError_;

  String absoluteUrl(const String& value) const;
  bool transportConfigured() const;
  bool verifyManifest(const String& payload, const String& signature, const String& keyId, const String& offeredKey);
  void scheduleNextCheck();
  bool installOffer(const String& responseBody);
  void say(bool warn, const String& message, bool downloading = false) const;
  // Sets lastError_, tells onProgress that `version` was not installed and
  // returns false.
  bool notInstalled(const String& version, const String& error);
  void settlePendingBoot();
  void applyCheckInterval(const String& seconds, bool remember);
};

