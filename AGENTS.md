# Reflashing the AOYAN AY-303Z

Use this guide for the AOYAN AY-303Z revision 1 with the Telink TLSR8250, 512 KiB flash and 48 KiB RAM. A went from factory build `0118082026` to wired 0146, then to 0147 and 0148 over Zigbee. B, C and D went directly from stock to wired 0148 on December 9, 2026. Zigbee2MQTT verified `3001-0148` on all four probes. Post-flash probe/reference counts included 509/3069 on B, 489/3137 on C and 463/3109 on D. C's first write stopped at a sector readback mismatch. Retrying with C's verified backup completed the write and boot-page check. Check the target's current build before deciding where to start. Work on one probe at a time and give the owner one physical step at a time.

## Choose the image before touching the probe

**0148 is the current calibrated release.** Use the `.bin` in `firmware/custom/` for a wired install or the `.zigbee` there for an OTA update. The latter wraps the same application for wireless delivery. The stock application is in `firmware/stock/`. The 0146 and 0147 pilot binaries remain available in Git history.

Give every new OTA release a higher build number. After 0148, use 0149. Set `AY303Z_OTA_BUILD` when building the application and verify that the packaged OTA header carries the corresponding higher numeric file version. Keep each released package immutable and reuse that exact file for retries.

## Files in this directory

| Filename | Purpose |
| --- | --- |
| [AGENTS.md](AGENTS.md) | Bench procedure and verification steps for agents. |
| [README.md](README.md) | Factory cutoff analysis, hardware findings, test results, and limits of the moisture calibration. |
| [firmware/custom/ay303z-rev1-0148-wired.bin](firmware/custom/ay303z-rev1-0148-wired.bin) | Current wired image. Build `3001-0148` includes the pot-relative scale and OTA client. |
| [firmware/custom/1141-f350-01483001-AY303Z_48.zigbee](firmware/custom/1141-f350-01483001-AY303Z_48.zigbee) | Current wireless update for custom builds 0146 and 0147. |
| [firmware/custom/LICENSE](firmware/custom/LICENSE) | License supplied with the custom firmware. |
| [firmware/stock/ay303z-rev1-0118082026-stock-app.bin](firmware/stock/ay303z-rev1-0118082026-stock-app.bin) | Original 137,012-byte application from A. Use for comparison and recovery on matching hardware. |
| [tools/UnoNativeSwire/UnoNativeSwire.ino](tools/UnoNativeSwire/UnoNativeSwire.ino) | Sketch for the 16 MHz Uno R3 used as the SWire interface. |
| [tools/read_sensor_flash.py](tools/read_sensor_flash.py) | Reader for the boot header and two full private backups. Use `--native` with the supplied sketch. |
| [zigbee2mqtt/fortify-soil.mjs](zigbee2mqtt/fortify-soil.mjs) | External converter for raw readings and pot-relative calibration. |
| [assets/soil_sensor_stock.png](assets/soil_sensor_stock.png), [assets/uno_r3_kit.png](assets/uno_r3_kit.png), [assets/hacker_time.png](assets/hacker_time.png) | Images displayed in the README. |
| [.gitignore](.gitignore) | Excludes local tooling and the reader's private dump files. |

## 1. Identify the probe and choose the update route

Match the physical label to its friendly name and IEEE address in Zigbee2MQTT. Keep the address in the private bench record. The stock probes identified as `AOYAN / AY-303Z` and did not advertise OTA client cluster `0x0019`. Start a stock probe at step 2. For a battery-powered `Fortify / Soil-Moisture` already on `3001-0146` or `3001-0147`, go straight to step 4. For a unit already on `3001-0148`, verify its reports at step 5.

The Uno sketch and reader ship in `tools/`. The writer, `install_sensor_a.py`, and its tests live in the author's separate Home Assistant bench checkout at `../zigbee2mqtt/firmware/fortify-soil/`. A standalone clone can use the bundled reader to make backups. For a wired install it also needs the bench writer or a compatible SWire programmer with verified readback.

## 2. Connect the existing Uno and back up the selected unit

Unplug the Uno's USB and remove the probe's batteries before attaching the leads. On the tested breadboard, leave the breadboard ends in place. With the battery compartment facing you and the blade pointing up, use these three connections.

| Lead on the tested rig | Sensor contact |
| --- | --- |
| Ground, white, breadboard column 7 hole 4 | Upper-left battery spring |
| Uno 3.3 V, red, column 4 hole 3 | Upper-right flat battery contact |
| Uno A0, column 1 hole 4 | SWire, third round pad from the top on the pad side, blade still up |

A0 uses the 10 kΩ pull-up to 3.3 V. The old continuity tester's 220 Ω leg stays lifted. Use the Uno's 3.3 V supply and the open-drain native sketch. A 5 V output can damage the sensor. Inspect the contact layout on each board; a different layout needs its own pin identification. Once the three contacts are secured, plug USB back in.

On the bench PC the Uno used `COM4`. The native sketch answers `UNO-SWIRE-1` for the reader and `AY303Z-APP-WRITER-1` for the writer. If the Uno needs the sketch loaded, disconnect the sensor before uploading it for an Arduino Uno R3. Close serial monitors before opening the port. From this guide's directory in PowerShell, run the read-only backup with Python and pyserial 3.5, or with `uv` as below. Set the physical label and actual port first.

```powershell
$probeLabel = 'B'
$probePort = 'COM4'
$backupRoot = Join-Path ([Environment]::GetFolderPath('MyDocuments')) "Arduino Backups/AY303Z/$probeLabel"
uv run --no-project --with pyserial==3.5 python ./tools/read_sensor_flash.py --native --port $probePort --backup-dir $backupRoot
```

Wait for the CPU halt, boot header, and two identical 524,288-byte reads. Record the session path and the SHA-256 printed by the reader under the physical probe's label. The reader names every session `sensor-A-*` even when another probe is attached. Keep both full reads outside Home Assistant and Git.

## 3. Install the wired image

**Use the attached probe's own verified backup session.** Confirm the board and application match this guide. The writer checks that both full reads match and verifies them against the selected SHA-256 before opening the port. Before erasing, it compares the live identity pages at `0x76000` and `0x77000` against that backup and rejects blank pages.

Set `$verifiedSession` to the session path from step 2 and reuse its `$probePort`. For B, C or D, set `$backupSha256` to the digest recorded for that unit. Run from the root of this sensor repository in the author's Home Assistant checkout. For the original A, omit `--backup-sha256 $backupSha256` to use A's pinned factory digest.

```powershell
$benchTools = (Resolve-Path '../zigbee2mqtt/firmware/fortify-soil').Path
uv run --no-project --with pyserial==3.5 python "$benchTools/install_sensor_a.py" --port $probePort --backups $verifiedSession --backup-sha256 $backupSha256 --seed ./firmware/custom/ay303z-rev1-0148-wired.bin
```

The writer preserves bytes outside the application sectors, verifies every written sector, programs the boot marker last, and verifies the final boot page. A's install verified 33 sectors. If a readback fails, keep the backups and fix the connection before retrying on the same unit. After a successful release, unplug the Uno, detach all three leads, then install the batteries and reassemble the sensor.

## 4. Join and update over Zigbee

Copy [zigbee2mqtt/fortify-soil.mjs](zigbee2mqtt/fortify-soil.mjs) into the server's Zigbee2MQTT data directory as `external_converters/fortify-soil.mjs` and confirm it loaded. Keep the existing device entry, open a short permit-join window if needed, and watch for the target's interview. A joined on batteries without a button press. Check for `Fortify / Soil-Moisture`, endpoints 1 and 2, and the installed build. A successful wired install of 0148 already supplies the current application. Skip straight to step 5 in that case.

**Schedule OTA for a battery-powered probe.** On the bench, A missed immediate update requests even beside the coordinator. Its custom firmware checks for an image about every five minutes while connected.

1. Keep the probe on batteries near the coordinator. Confirm its IEEE address, installed build, and a fresh radio `last_seen`. Check `update.state` for an existing schedule or transfer. If the intended update is already queued or running, go to item 4.
2. Copy [the 0148 package](firmware/custom/1141-f350-01483001-AY303Z_48.zigbee) into the Zigbee2MQTT data directory at the server-side path below. Compare the staged file's SHA-256 with the release file before scheduling.
3. Subscribe to `<base>/bridge/response/device/ota_update/schedule` and `<base>/<friendly_name>`. Publish the following payload once, without retain, to `<base>/bridge/request/device/ota_update/schedule`. Use the configured MQTT base topic, the selected probe's IEEE address, and a unique transaction ID.

   ```json
   {
     "id": "<target IEEE>",
     "url": "firmware/fortify-soil/1141-f350-01483001-AY303Z_48.zigbee",
     "transaction": "<unique transaction ID>"
   }
   ```

4. A matching schedule response with `status: ok` confirms queuing. Watch the device state change from `scheduled` to `updating`, then follow the progress to completion. A's 0148 transfer took 11 minutes 44 seconds after it requested the image. If it stays queued, check whether the radio timestamp is advancing and whether the probe has queried for OTA before retrying. A retained MQTT value can outlive the device connection.
5. After reboot, confirm the device announces on Zigbee and read `genBasic.swBuildId` on endpoint 1. For this image expect `3001-0148`. Verify a fresh measurement in Home Assistant using step 5 below. Once the probe is back in its pot, confirm another report from that location. Record whether each observation was in air or soil.

## 5. Verify measurements and recovery

Check a fresh Zigbee2MQTT report and its Home Assistant entities for `soil_raw_adc`, `soil_reference_adc`, and `soil_adc_ratio`. The ratio should equal probe count divided by reference count, rounded to six decimals. On 0148 the main soil percentage uses dry 334 / 2880 and wet 174 / 2757 as its default endpoints. The firmware smooths the displayed percentage over consecutive samples. With the updated converter, `calibrated_soil_moisture` mirrors that percentage when no per-probe overrides are set. On prior builds it requires valid per-probe reference options. Record the installed build and a fresh measurement against the target's label.

To apply a pot's relative scale in Zigbee2MQTT before the OTA finishes, use the updated converter and set the target's device options. For A's pot the values are `soil_relative_scale: true`, `soil_drier_ratio: 0.115972`, and `soil_wetter_ratio: 0.063112`. A fresh pair of raw attributes updates `calibrated_soil_moisture` immediately. This per-probe override uses the raw ratio directly, so it can briefly differ from the firmware's smoothed `soil_moisture` reading.

For recovery, reconnect the Uno as in step 2 and use the same writer, port, verified session and backup digest as in step 3. Replace the `--seed` argument and filename with `--restore-factory-app`. The writer takes the original application from that probe's backup. A's [stock application](firmware/stock/ay303z-rev1-0118082026-stock-app.bin) provides an independent digest comparison for A. Confirm boot, interview, and a fresh report afterward. A physical rollback has yet to be tested.
