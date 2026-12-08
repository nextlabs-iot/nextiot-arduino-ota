// NextIoT: update over the air.
//
// Each release: raise the version below, build (Sketch > Export Compiled
// Binary) and upload the .bin in NextIoT > Firmware > your project > New
// version, then roll it out. The device checks at the project's interval (or
// at once with "Check for update now" in the console), installs the update,
// restarts and confirms it. On ESP32 a build that cannot reach the server
// within five minutes goes back to the previous one by itself.
//
// Updates are signed: the device trusts the signing key it sees on its first
// update and refuses anything not signed with it afterwards, CA or not.
// Wi-Fi, the device's secret and everything it remembers survive updates.
// The project key comes from NextIoT > Firmware > your project; leave it ""
// when the device's profile names the project.
//
// Needs NextIoT Core and NextIoT Control.

#include <NextIoTCore.h>
#include <NextIoTControl.h>
#include <NextIoTOta.h>

// Lets the console read the version from the .bin when you upload it.
NEXTIOT_FIRMWARE_VERSION("1.0.0");

NextIoTCore iot("https://iot.example.org/api/v1", "your-device-id", "your-device-secret");
NextIoTControl control(iot);   // "Check for update now" and CA changes are commands
NextIoTOta ota(iot, nextiotFirmwareVersion(), "your-project-key");
NextIoTCaChanges ca(iot);      // optional: Certificates may change the CA

unsigned long lastSent = 0;


void setup() {
  Serial.begin(115200);
  iot.setWifi("your-wifi", "your-wifi-password");
  // Pin the public signing key (NextIoT > Firmware > Signing keys). Needed
  // unless a CA verifies HTTPS before the first key is pinned
  // (iot.setCACert(serverCa)); never paste a private key.
  // ota.setKey("your-key-id", "base64-public-key");
  // ca.setKey("your-key-id", "base64-public-key");
  iot.setLogToSerial(true);
  if (!iot.begin()) Serial.println(iot.lastError());
  iot.log(String("Started version ") + nextiotFirmwareVersion());
}


void loop() {
  iot.loop();   // checks for updates too

  if (millis() - lastSent >= 30000) {
    lastSent = millis();
    iot.send("uptime_s", millis() / 1000);
  }
}
