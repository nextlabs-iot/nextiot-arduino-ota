#pragma once

// NextIoT OTA: signed updates over the air, and CA changes from the console.
// Needs NextIoT Core; "check for update now" and CA changes arrive as
// commands, so they also need NextIoT Control.
//
//   #include <NextIoTCore.h>
//   #include <NextIoTControl.h>
//   #include <NextIoTOta.h>
//
//   NEXTIOT_FIRMWARE_VERSION("1.0.0");
//
//   NextIoTCore iot("https://iot.example.org/api/v1", "pump-001", "DEVICE_SECRET");
//   NextIoTControl control(iot);
//   NextIoTOta ota(iot, nextiotFirmwareVersion(), "your-project-key");
//   NextIoTCaChanges ca(iot);       // optional: the console may change the CA
//
// Every update is checked against NextIoT's Ed25519 signing key before a
// byte is written, and its SHA-256 before it is installed. On ESP32 a new
// build that cannot reach NextIoT is rolled back by the bootloader (when the
// core's bootloader supports rollback).

#include "NextIoTCore.h"
#include "NextIoTOtaClient.h"


class NextIoTOta : public NextIoTModule {
 public:
  explicit NextIoTOta(NextIoTCore& iot);
  // `firmwareVersion` is this build's version (raise it for every release);
  // `projectKey` is the firmware project, optional when the device's profile
  // sets it.
  NextIoTOta(NextIoTCore& iot, const char* firmwareVersion, const char* projectKey = "");

  void use(const char* firmwareVersion, const char* projectKey = "");
  // Pin NextIoT's signing key from the start (Settings > Signing keys).
  // Without it the key is pinned on the first update, over verified HTTPS.
  void setKey(const char* keyId, const char* publicKeyBase64);
  // Check now; an update installs and restarts the device.
  bool checkNow();
  const String& lastError() const { return error_; }
  NextIoTOtaClient* client() { return client_.get(); }

  bool begin() override;
  void always() override;
  void online() override;
  bool command(NextIoTCommand& command, bool& ok) override;
  void describe(NextIoTJsonWriter& commands) override;
  void caChanged(const char* pem) override;
  void sleeping(bool online) override;

 private:
  NextIoTCore& iot_;
  String version_, project_, keyId_, publicKey_;
  std::unique_ptr<NextIoTOtaClient> client_;
  bool enabled_ = false;
  bool looped_ = false;
  String error_;
};


// The set_ca command: the console's Certificates page changes the CA this
// device verifies NextIoT (or its MQTT broker) with. The new CA comes signed
// with the same key as updates, is tried before it is kept, and the old one
// stays when the server cannot be verified with it.
class NextIoTCaChanges : public NextIoTModule {
 public:
  explicit NextIoTCaChanges(NextIoTCore& iot);
  // The same as NextIoTOta::setKey (one key signs both).
  void setKey(const char* keyId, const char* publicKeyBase64);

  bool begin() override;
  bool command(NextIoTCommand& command, bool& ok) override;
  void describe(NextIoTJsonWriter& commands) override;

 private:
  bool change(NextIoTCommand& command);
  NextIoTCore& iot_;
  String keyId_, publicKey_;
};
