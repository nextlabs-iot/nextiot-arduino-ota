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
3. Boards: *esp32* by Espressif 3.x, *esp8266* 3.1, *Raspberry Pi
   Pico/RP2040/RP2350* by Earle F. Philhower 6.5 or newer (Pico W, Pico 2 W), or
   *Arduino UNO R4 Boards* 1.6 or newer (UNO R4 WiFi).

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

Without a CA and without `setKey()`, the device trusts the key it sees on its
first update and refuses anything not signed with it afterwards.

## Examples

| Example | Shows |
|---|---|
| OtaUpdate | Signed updates with rollback |

The full guide (every option, the wire protocol, troubleshooting) is the README of **NextIoT for Arduino**, the all-in-one library; the calls are the same there.
