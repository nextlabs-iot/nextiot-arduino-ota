# Changelog

The library is pre-1.0: the API can still change between minor versions.

## 0.8.1

- **Fixed: an update could fail, or restart the device, when memory was
  short.** During an update the library had up to three HTTPS connections open
  at once: the check, the download, and one for each report to the server. A
  TLS connection takes about 45 KB on an ESP32. A board without room for the
  second one could not download ("connection refused"), or could not confirm
  the new build, so the console showed "Restarting" and accepted no other
  version until the update timed out. Now every connection is closed before
  the next one opens.
- `download_started` is therefore reported just before the download is
  requested, not after its first answer. A download the server refuses is
  still reported as `download_failed` right after it.

## 0.8.0

- **Online without Wi-Fi: Ethernet.** `setNetworkCheck(online)`, called
  before `begin()`, tells the library how to see that the device is online
  when it is not on Wi-Fi, first of all an ESP32 on Ethernet (`ETH.h`, such
  as a LAN8720). Until now "online" meant Wi-Fi joined, so a board on a cable
  sent nothing and never checked for updates. With a check, sending, the
  outbox, logs, commands, MQTT, deep sleep and updates (the check, the
  download and the first boot of a new build, with its rollback) all ask it.
  New: `networkConnected()`, and `hasNetworkCheck()`; `wifiConnected()`
  stays, as the same call.
- With a network check the library never starts or configures Wi-Fi:
  `setWifi()` is ignored with a warning, the phone setup page does not open,
  `set_wifi` and `nextiot wifi` are refused, and `switchWifi()` returns
  `false`. An ESP32 that makes the Ethernet clock itself cannot run Wi-Fi
  beside it (erratum CLK-3.22). `wifiRssi()` is 0, and errors say "Network
  is not connected".
- New example **EthernetGateway**: an ESP32 with a LAN8720 sending data and
  taking signed updates over Ethernet. The README ("Online without Wi-Fi")
  explains why such a sketch calls `bootloader_random_enable()`: with the
  radio off, TLS needs another source of random numbers.
- Sketches without `setNetworkCheck()` behave exactly as before.

## 0.7.2

- **Fixed: an update over a slow link could restart an ESP32 that uses the
  task watchdog.** When the sketch had put its loop on the watchdog
  (`enableLoopWDT()` or `esp_task_wdt_add()`), nothing reset it while an
  update downloaded, so a download longer than the watchdog's time ended in
  a restart, and the next check began again. The device now resets the
  watchdog after every piece it receives and after each longer step. It does
  not while nothing arrives, so a download that hangs is still caught: the
  device gives up after 20 s without data. Sketches without the watchdog
  behave as before, and the library never changes the watchdog's settings.
- The README says which watchdog time fits an update, and what a device needs
  before it goes back to an older version: the server must ask for a rollback
  over verified HTTPS. The protection itself has not changed.

## 0.7.1

- **Updates say what they do.** An update used to download, install and
  restart without a word. Now each step is a line on the Logs tab and
  Serial: the version found and its size, every 25 % of the download, how
  long it took and that the device restarts into it, and after the restart
  "Running <version> after the update". A routine check that finds nothing
  says nothing.
- **Fixed: some failed updates gave no reason.** A download that answered
  an HTTP error, lost its connection or could not be read left `lastError()`
  empty. Every failure now sets it and logs "Update <version> not
  installed: <why>" as a warning.
- **Fixed: `set_wifi` lost the readings waiting on the device.** The device
  restarted to join the new network and again to go back when it could not,
  and readings kept in RAM went with each restart. It now switches in place.
  On a NextIoT server that has this release the console also hides the
  password and forgets it once the device has answered.
- `NextIoTOtaConfig::onProgress` (NextIoT OTA's own client) receives these
  lines, for sketches that use the client without NextIoT.
- Clearer reasons while readings wait offline, for example "Wi-Fi is not
  connected: readings wait on the device until it is back".

## 0.7.0

- **A smaller outbox: an hour offline fits.** Readings waiting to be sent no
  longer sit in RAM as JSON (about 430 bytes for ten values, every metric
  name and unit repeated). Names and units are kept once and a reading holds
  only its time and values: about 140 bytes, so an hour of readings every
  10 s takes about 50 KB instead of 160 KB. The JSON is written when a batch
  goes out, and is the same as before.
- **The outbox never takes the last of the memory.** Whatever
  `setQueueSize()` allows, the oldest unsent reading goes when free memory
  falls below 48 KB (ESP32, Pico), 16 KB (ESP8266) or 4 KB (UNO R4), so a
  long outage cannot starve TLS or the sketch. `droppedSamples()` counts it
  and `queueError()` says why.
- **Readings taken before the clock is set keep their time.** A device that
  starts without a connection used to send those readings without a time
  (NextIoT then stamped them on arrival). They now keep their `millis()` and
  get the real time once the clock is set.
- **Fixed: a device stopped for 3 to 4 s out of every 5 when another device
  used its ID.** The broker closes a session when another client connects
  with the same client ID (the device ID). The two devices reconnected every
  5 s, and each time MQTT was down the device also asked for commands over
  HTTPS, a 3 s TLS handshake inside `loop()`. Now:
  - after three connections in a row that the broker closes within 30 s,
    the device says so (`lastError()` and a warning on the Logs tab: "is
    another device using the ID ...?"), and each further one doubles the
    wait before reconnecting, up to 60 s; failed connection attempts back
    off the same way. A connection that lasts resets it;
  - with `setHttpFallback(true)`, HTTPS carries data and commands only once
    MQTT has been out of reach for 30 s, so a quick reconnect costs no HTTPS
    request.
- **TLS handshakes give up after 15 s** (ESP32). The core waited up to 120 s,
  inside `loop()`, on a link that had gone quiet.
- **Wi-Fi set on the device wins over the sketch's.** A network set on the
  phone page or over Serial was replaced by the sketch's `setWifi()` network
  at the next restart. Now it stays, until firmware with a different network
  in `setWifi()` arrives: the newest change counts. Only a fingerprint of the
  sketch's network is kept to tell.
- **`set_wifi` from the console** (opt in with `allowRemoteWifi()`):
  `{"ssid": "...", "password": "..."}` moves the device to another network.
  It restarts on it, and if it cannot join it within 90 s it goes back to
  the network it had and logs a warning, so a mistyped password never leaves
  a device out of reach. `switchWifi(ssid, password)` does the same from the
  sketch.
- `wifiRssi()` (dBm, 0 while not connected) and `outboxBytes()`; `nextiot
  show` prints the outbox's RAM, free memory and the signal.
- Fixed two `-Wextra` warnings (an enum compared with a number, a sign
  mismatch).
- NextIoTMqtt and NextIoTOta list NextIoTControl among their dependencies:
  their examples use it, and the Library Manager now installs it with them.
- The NextIoTOta readme listed the Pico W and the UNO R4 among its boards;
  updates over the air are ESP32 and ESP8266 only.

## 0.6.1

- **MIT license, public repositories, Library Manager.** The library is MIT
  licensed and has a public repository under https://github.com/nextlabs-iot,
  like each module. The Arduino IDE's Library Manager lists them by the name
  of their main header, without spaces: NextIoT, NextIoTCore, NextIoTControl,
  NextIoTMqtt, NextIoTOta, NextIoTRadio and NextIoTSetup (library.properties
  `name`, and the modules' `depends`). The examples menu now says NextIoT.
- **Raspberry Pi Pico W and Arduino UNO R4 WiFi.** Besides ESP32 and
  ESP8266, the library builds for the Pico W and Pico 2 W (Earle F.
  Philhower's arduino-pico 6.5 or newer) and the UNO R4 WiFi (Arduino's
  Renesas core 1.6 or newer): data, the outbox, logs, commands, settings,
  MQTT, Serial set-up and CA changes, and on the Pico also the phone set-up
  page. Updates over the air and deep sleep remain ESP32 and ESP8266 only. On
  the UNO R4 the library brings its own small HTTP client and SHA-256, keeps
  settings with Preferences, and HTTPS without a CA is checked against the
  Wi-Fi chip's public CAs (the console shows it as such).
- The examples use no ESP-only calls any more (`nextiotFreeHeap()` instead of
  `ESP.getFreeHeap()`, no `Serial.printf`).
- **PlatformIO.** Every zip (this library and each module) is also a
  PlatformIO library: `lib_deps = file://.../nextiot-arduino-0.6.1.zip`.
- Fixed: a batch holding only the heartbeat (no readings) never counted as
  delivered, because NextIoT stores no readings from it. The device sent it
  again and again, the outbox filled, and readings were dropped. A batch now
  counts as delivered when NextIoT accepts it, readings or not. A batch
  NextIoT refuses (quarantined, see Telemetry > Problems) is no longer kept
  forever either: it is dropped, counted in `droppedSamples()` and named in
  `lastError()`.
- Fixed: the setup network opened for a moment at start-up, and after a
  Wi-Fi drop, while the saved Wi-Fi was still joining; after a drop it also
  slowed the next Wi-Fi attempts to one a minute. A time stamp taken in an
  even millisecond was a millisecond in the future, so "Wi-Fi down for over
  a minute" was true at once. Timed retries (command polls, time sync,
  resending a batch) had the same slip.
- Fixed: the phone setup page claimed to be open when the board could not
  start its network (for example a password shorter than 8 characters). It
  now says so in `lastError()` and tries again a minute later.
- Fixed: with `setQueuePersistence(true)` the flash outbox stopped being
  saved at about 20 readings (ESP32-C3, default 20 KB NVS), and the error was
  soon replaced by "Waiting for ... acknowledgement", so nothing showed it;
  after a reset only those 20 came back. Two copies were kept plus pieces of
  older, longer ones. Now one copy is kept between saves, a save that finds
  no room for a second copy replaces the first, and the error stays in
  `lastError()`. A full outbox of 50 readings now survives a reset.
- Fixed: an empty `log("")` line, or one over 4000 bytes, made NextIoT refuse
  the whole batch, and every later log line was held back behind it. Empty
  lines are not sent, long ones are cut at 1000 bytes (on a UTF-8 character),
  and a batch refused for good is dropped.

## 0.6.0

- **No library from anyone else.** ArduinoJson, Crypto (Ed25519) and
  PubSubClient are no longer needed: the library has its own JSON reader and
  writer, its own Ed25519 check (with SHA-512) and its own MQTT 3.1.1 client.
  Only the board package's libraries are used. Remove nothing: the old
  libraries may stay installed, they are simply not used.
- **Modules.** The same code also comes as separate libraries, for boards
  where space is short: **NextIoT Core** (Wi-Fi, HTTPS, time, values, outbox,
  logs, deep sleep), **NextIoT Control** (switches, commands, settings),
  **NextIoT MQTT**, **NextIoT OTA** (updates and CA changes), **NextIoT
  Setup** (Serial and phone set-up) and **NextIoT Radio**. A sketch includes
  only the ones it uses: `NextIoTCore iot(...); NextIoTControl control(iot);`.
  This library (`NextIoT.h`) keeps the same API as before; install either it
  or the modules, not both.
- Smaller. On an ESP32-C3 (default 1.3 MB app partition) the SendData
  example takes 1,219,007 bytes with 0.5.4, 1,186,863 with this library and
  1,140,791 with NextIoT Core alone; DashboardControls 1,228,855, 1,198,345
  and 1,182,333 (Core + Control). About 1.1 MB of that is Wi-Fi and TLS.
- **API change:** `NextIoTCommand::value()` returns a `NextIoTJson` instead of
  ArduinoJson's `JsonVariantConst` (`isNumber()`, `number()`, `str()`,
  `boolean()`, `["key"]`, `at(i)`, `size()`). `asBool()`, `asFloat()`,
  `asInt()` and `asString()` are unchanged. `onReportState()` and `onConfig()`
  are unchanged.
- Fixed: the phone setup page did not open when Wi-Fi worked but the saved
  server URL was missing or invalid; it now opens while the device is not
  set up. Serial and the phone page refuse a server URL that is not
  `http(s)://...`.
- Fixed: `nextiot reset` left the record that the server and MQTT CAs came
  from the console, so a reset device ignored the CA in its sketch and
  connected unverified. Reset now forgets those too.
- Fixed: a command answer the server refused for good (4xx) was retried
  forever and held back every later answer. It is now dropped.
- Fixed: commands registered after `begin()` were not added to the command
  list the console shows.
- Fixed: the command inbox from MQTT had no limit; it holds 16 commands.
- Fixed: `log()` with a level out of range read past a table.
- Fixed: `sleep()` started the NTP fallback at once instead of after a minute
  online.
- Fixed (ESP32): a sketch that did not call `enableOta()` never confirmed a
  new image, so one installed over the air some other way (ArduinoOTA, a web
  updater) rolled back at the next restart. `begin()` now confirms it when
  updates are off. With the modules this cannot happen: the update code is
  only built when the sketch includes NextIoT OTA.
- The Ed25519 check refuses signatures whose S is not reduced (malleable
  signatures).
- Fixed: a batch holding only the heartbeat (no readings) never counted as
  delivered, because NextIoT stores no readings from it. The device gateways: one
  AES-128-GCM key pair per sensor (HKDF from a site key), replay protection
  by boot counter and frame counter, temperature/humidity records with their
  age, send slots, the gateway's USB serial lines, and a self-test against the
  protocol's frozen test vectors. Many sensors share one gateway, which
  forwards their data to NextIoT, so sensors need no Wi-Fi network.
- Small and separate: the radio code uses no ArduinoJson, `String` or heap,
  and is linked only when a sketch includes `NextIoTRadio.h`. A radio sketch
  built with this library is 2.9 KB larger on an ESP32-C3 than with the radio
  code alone (898,206 vs 895,308 bytes; the rest is the Wi-Fi stack).
  The same code is also available as the standalone **NextIoT Radio** library
  (no dependencies) for small sensors.
- New example **RadioLink**. Encryption needs an ESP32 (hardware AES through
  the core's mbedtls); on ESP8266 only the codec is available.
- Nothing changes for sketches that do not include `NextIoTRadio.h`.

## 0.5.3

- About 60 KB smaller when updates and the phone setup are not used. The
  update client (download, Update, signature check) and the setup portal
  (web and DNS server) are now linked only when the sketch calls
  `enableOta()` or `enableSetupPortal()`. A sensor sketch with MQTT, logs
  and Serial setup now fits the ESP32-C3's default 1.2 MB app partition
  (96%; 0.5.2 needed 101%). Nothing changes in the API.

## 0.5.2

- Open Wi-Fi networks (no password) work everywhere. `setWifi("Cafe")` or
  `setWifi("Cafe", "")` joins an open network; before, an empty password
  meant "use the saved one", so a device that had ever saved a password sent
  it to the open network and never joined.
- A Wi-Fi password now goes with its network: a network named in the sketch
  uses exactly the password given. Only `setWifi("", "")` uses the saved
  network and password.
- Phone setup: a new network with an empty password is saved as open, and
  **Open network (no password)** clears the password of the saved network.
  Serial: `nextiot wifi "<name>"` without a password is an open network.

## 0.5.1

- Security: OTA selects the application hash, size and release metadata from
  decoded, verified manifest bytes, never the unsigned sibling object. Both
  Arduino and ESP-IDF clients reject non-application artifacts and foreign
  download origins. Strict base64 decoding rejects malformed payloads.
- First-use signing key pinning requires verified HTTPS or a preconfigured
  key. Pinning failures are reported instead of silently continuing.
- Rollback health runs offline; rollback capability reflects the core's
  actual bootloader support. Call `begin()` once after all configuration.
- Wi-Fi owns its retry lifecycle: 30 s timeout, disconnect, then a new attempt;
  no repeated `WiFi.begin()` against a connecting station.
- MQTT is strict by default. `setHttpFallback(true)` explicitly enables both
  telemetry fallback and HTTP command polling. MQTT diagnostics are separate.
- Ingest receipts confirm backend storage before an MQTT batch leaves the
  outbox. HTTP status alone no longer counts as successful ingestion. Stable
  batch IDs make retries idempotent. Requires the matching ingestor and ACLs.
- MQTT batches fit the 4096-byte packet, including topic/header overhead.
  Oversized single readings and queue overflow are counted and reported.
- Optional persistent outbox, `setQueuePersistence(true)`, survives resets.
  Sleep refuses to discard unconfirmed RAM data. `discardQueued()` explicitly
  recovers from permanently rejected batches. Non-finite floats are refused.
- Duplicate commands resend their cached outcome; failed acknowledgements
  are retried. Serial diagnostics show selected and last confirmed transport.
- Console-rotated CAs survive a firmware's original hardcoded CA; OTA's CA
  pointer stays valid after a runtime CA change or failed rotation.
- NextIoT device registry and Overview expose the last server-observed
  telemetry source/time. Generated OTA examples include the signing public key.
- Native protocol regression checks run in CI alongside ESP example builds.

## 0.5.0

- **Units, optional.** `setUnit("temperature", "°C")` once, or
  `add(key, value, "K")` / `send(key, value, "K")` per value. NextIoT stores
  every reading of a metric in the metric's own unit: a convertible unit is
  converted (the value as sent is kept), one that is not is stored as sent
  and flagged. Without a unit nothing changes.

## 0.4.8

- `lastError()` clears once NextIoT accepts a request again, so it no longer
  shows a problem that has gone away (a log upload or the command list used
  to leave the old message in place).
- While the phone setup portal is open the saved Wi-Fi is retried once a
  minute instead of every 10 s: each retry moved the radio off the portal's
  channel and dropped the phone mid-form.
- The portal form keeps a Wi-Fi name or server with an apostrophe intact.

## 0.4.7

- A device on plain `http://` reports that it has nothing to verify (the
  console shows "Plain http://") and refuses a server CA instead of saving
  one it could never use.
- CAs can be given to a device profile on the Certificates page; devices of
  the profile, including ones that join later, receive it as `set_ca`.

## 0.4.6

- **CA changes from the console.** The built-in `set_ca` command changes the
  CA the server or the MQTT broker is verified with (or removes it). The
  device fetches the CA from `/device-ca` signed with its pinned update key,
  tries it, and keeps it only if the server (broker) answers through it;
  otherwise it keeps the old one and says why. Sent from the new
  Certificates page.
- The device reports which CA it verifies with (a SHA-256 of the PEM) with
  its command list, so the console shows it per device.
- The broker CA given to `useMqtt()` is remembered like the server CA
  (`mqtt_ca`), so a CA sent from the console survives restarts and updates.
- Fixed comment: ESP32 keeps a pointer to the CA text, so the library sets it
  again after every change.

## 0.4.5

- **Time from NextIoT itself.** The clock is set from the server's own
  answers (their `Date` header; `/device-time` before anything else is sent),
  so no outside time service is needed and the device agrees with the server,
  which refuses readings dated in its future. NTP is only a fallback after
  20 s without server time; `setNtpServer("")` turns it off. The clock is
  corrected when it drifts by 2 s or more.
- **The device lists its commands.** On start it sends NextIoT the commands
  it understands: `onCommand()` handlers with a new optional description,
  `set_<key>` for each output, and the built-ins it supports. The device
  page's Commands tab shows and suggests them.
- `onCommand()` with a name used before replaces that handler instead of
  adding a second one that never ran.
- Docs: the README is a complete reference in numbered sections (how it
  works, what the device remembers, CA lifetime and rotation, command
  lifecycle and time to live, what `loop()` does, the full API and the wire
  protocol); its contents links work in NextIoT and NextWiki.
- Examples: command descriptions (DashboardControls); deep sleep shorter
  than a command's time to live (DeepSleep).

## 0.4.0

Needs `PubSubClient` (2.8) besides ArduinoJson and Crypto.

- **Wi-Fi:** `setWifi(ssid, password)`: the library joins and rejoins Wi-Fi.
- **CA optional:** `https://` without a CA is encrypted but does not verify
  the server; with `setCACert()` it does. `http://` for local networks.
  Updates are signed either way. `serverVerified()` tells which.
- **Time:** values carry the time they were measured, with the zone:
  `setTimezone("UTC+4")` (also `"-03:30"` or a POSIX rule), `setNtpServer()`,
  `timeIsSet()`, `timestamp()`.
- **Offline queue:** what cannot be sent waits on the device and is retried;
  `add(key, value, at)` for readings with their own time, `setQueueSize()`,
  `queued()`.
- **MQTT:** `useMqtt(host, port, ca)` sends data and receives commands over
  MQTT; falls back to HTTP(S) while the broker is down. `mqttConnected()`.
- **Dashboard controls:** `bindOutput(key, pin)` makes a dashboard switch
  drive a pin and report its state back, with nothing else to write;
  `onCommand(name, handler)` for sliders, buttons and your own commands;
  `onReportState()`. Commands are answered with ok or the reason they failed.
- **Built-in commands:** `report_state`, `check_update` (the console's
  *Check for update now*), `set_config`, `restart` (after
  `allowRemoteRestart()`).
- **Settings from the console:** `config(key, fallback)`, `onConfig()`.
- **Logs:** `log(level, message)` lines appear on the device's Logs tab;
  `setLogToSerial()`.
- **Set-up without code:** `enableSerialSetup()` (`nextiot help` in the Serial
  Monitor) and `enableSetupPortal()` (a Wi-Fi network and page for a phone).
- **Deep sleep:** `sleep(seconds)` sends, checks for updates at the project's
  interval across sleeps, and sleeps.
- Examples: SendData, DashboardControls, OfflineBuffer, Mqtt, Logs,
  RemoteConfig, OtaUpdate, OneFirmwareManyDevices, DeepSleep, VerifiedServer.

## 0.3.1

- Heartbeat: `iot.heartbeat()` tells NextIoT the device is alive without
  sending data, and `iot.setHeartbeatInterval(seconds)` makes `loop()` send
  one on its own. The console shows the device online.
- When the server refuses an update check, `iot.checkForUpdate()` returns
  `false` and `iot.lastError()` gives the server's reason (for example: the
  device's profile sets another firmware project than the sketch names).
- Docs: a device with a device profile takes its firmware project from the
  profile; the sketch's project key must match it or updates are refused.

## 0.3.0

- One `NextIoT` object: `NextIoT iot(url, deviceId, secret)`, `setCACert()`,
  `enableOta()`, `begin()`, `loop()`, `add()` / `send()`.
- No OTA signing key in the sketch: the device pins the server's key on its
  first update; `setOtaKey()` pins it up front.
- The project key is optional; every value given is remembered on the
  device, so one firmware serves a fleet (`""` = use the saved value).
- `http://` works on a local network; `https://` needs the CA.
- Fixed: a stalled download waited forever; failures reach the console.
- Examples: Send data, Send data and update over the air, One firmware for
  many devices.

## 0.2.0

- Works with any NextIoT; the CA can be saved on the device; platform,
  architecture and board are detected; follows the console's check interval;
  confirms new builds and rolls back on ESP32.

## 0.1.0

- First reference client: signed full-image OTA for ESP32 and ESP8266.
