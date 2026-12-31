# NextIoT OTA

[![CI](https://github.com/nextlabs-iot/nextiot-arduino-ota/actions/workflows/ci.yml/badge.svg)](https://github.com/nextlabs-iot/nextiot-arduino-ota/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/nextlabs-iot/nextiot-arduino-ota?sort=semver)](https://github.com/nextlabs-iot/nextiot-arduino-ota/releases)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

Signed updates over the air. Every update is checked against NextIoT's Ed25519
signing key before a byte is written, and its SHA-256 before it is installed;
on ESP32 a build that cannot reach NextIoT within five minutes rolls back by
itself. The Ed25519 check is part of this library. Needs **NextIoT Core**;
"Check for update now" and CA changes from the console also need **NextIoT
Control**.

```cpp
#include <NextIoTCore.h>
#include <NextIoTControl.h>
#include <NextIoTOta.h>

NEXTIOT_FIRMWARE_VERSION("1.0.0");

NextIoTCore iot("https://iot.example.org/api/v1", "pump-001", "DEVICE-SECRET");
NextIoTControl control(iot);
NextIoTOta ota(iot, nextiotFirmwareVersion(), "your-project-key");

void setup() {
  iot.setWifi("my-wifi", "my-password");
  iot.begin();
}

void loop() {
  iot.loop();
}
```

## Install

1. Arduino IDE: **Tools > Manage Libraries...**, search for **NextIoT** and
   install NextIoTCore, NextIoTOta (and NextIoTControl). The Library Manager offers NextIoTCore along with any
   module that needs it.
2. Or download the zips, from **NextIoT > Libraries** or from each library's
   [releases](https://github.com/nextlabs-iot/nextiot-arduino-ota/releases), and add each with
   **Sketch > Include Library > Add .ZIP Library...**
3. Boards: *esp32* by Espressif 3.x or *esp8266* 3.1. Updates over the air
   need the flash layout of those two; on the Pico W and the UNO R4 WiFi the
   other NextIoT modules work, this one does not.

No library from anyone else is needed: JSON, MQTT and the Ed25519 check are
part of the NextIoT libraries; the rest comes with the board package.

Install either the modules or the all-in-one **NextIoT** library (NextIoT for Arduino), not both:
they share file names, and Arduino would pick one of the two copies.

## What it does

| Call | |
|---|---|
| `NEXTIOT_FIRMWARE_VERSION("x.y.z")` | This build's version, readable from the `.bin` |
| `NextIoTOta(iot, version, projectKey = "")` | Check for updates at the project's interval |
| `setKey(keyId, publicKeyBase64)` | Pin the signing key up front |
| `checkNow()` | Check at once (an update restarts the device) |
| `lastError()`, `client()` | Why the last check failed; the update client |
| `NextIoTCaChanges ca(iot)` | Let the Certificates page change the device's CA (`set_ca`) |

On a device online through the core's `setNetworkCheck()` (an ESP32 on
Ethernet) updates work the same: they check when that says online, and the
first boot of a new build counts as healthy once it gets online that way.

The device needs a way to trust the signing key: either the server's CA
(`https://`, verified), and it keeps the key it sees on its first update, or
`setKey()`. Without both it refuses updates. Afterwards it refuses anything
not signed with that key.

**Task watchdog (ESP32).** If the sketch has put its loop on the task
watchdog, the update resets it after every piece it receives and after each
longer step, but not while nothing arrives. Give the watchdog 60 s: a
download gives up after 20 s without data, and one request on a weak link can
take up to about 35 s. The library never changes the watchdog's settings.

**An older version** is installed only when the server asks for a rollback and
the device verified the server (`https://` with a CA); otherwise the device
keeps its version and `lastError()` says so. **Install version** in the
console asks for one only on a NextIoT server updated after this release
(December 2026); **Roll back** on a rollout always does.

## Examples

| Example | Shows |
|---|---|
| OtaUpdate | Signed updates with rollback |

The full guide (every option, the wire protocol, troubleshooting) is the README of **NextIoT for Arduino**, the all-in-one library; the calls are the same there.
