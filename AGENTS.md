# Reflashing the AOYAN AY-303Z

Use this guide for the AOYAN AY-303Z revision 1 with the Telink TLSR8250, 512 KiB flash and 48 KiB RAM. The full sequence was verified on sensor A, from factory build `0118082026` to Fortify `3001-0147`. B, C and D last identified as stock. Check the target's current build before deciding where to start. Work on one probe at a time and give the owner one physical step at a time.

## Choose the image before touching the probe

**0148 is the current calibrated release.** Use the `.bin` in `firmware/custom/` for a wired install or the `.zigbee` there for an OTA update. The latter wraps the same application for wireless delivery. The stock application is in `firmware/stock/`. The 0146 and 0147 pilot binaries remain available in Git history.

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

Match the physical label to its friendly name and IEEE address in Zigbee2MQTT. Keep the address in the private bench record. Stock units identify as `AOYAN / AY-303Z` and the three remaining probes did not advertise OTA client cluster `0x0019`. Start those units at step 2. For a battery-powered `Fortify / Soil-Moisture` already on `3001-0146` or `3001-0147`, go straight to step 4. For a unit already on `3001-0148`, verify its reports at step 5.

The Uno sketch and reader ship in `tools/`. The original A-specific writer, `install_sensor_a.py`, and its tests are in the author's separate Home Assistant bench checkout at `../zigbee2mqtt/firmware/fortify-soil/`. A standalone clone can use the bundled reader to make backups. For a first install on another unit, identify a compatible SWire writer with verified readback before opening it.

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

Wait for the CPU halt, boot header, and two identical 524,288-byte reads. Save the exact session path the reader prints. The current reader names every session `sensor-A-*` even when another probe is attached. The parent label and verified device identity distinguish the backups. Keep both full reads outside Home Assistant and Git.

## 3. Install the wired image

**The current writer is pinned to sensor A's full backup hash.** For B, C or D, the backup step works, but the writer needs per-device support before the first erase. Compare the new unit's application and board layout with A. Verify its own two backups and match its live factory identity pages at `0x76000` and `0x77000` to those backups. Preserve those checks when adapting the writer and run its readback and failure-path tests in `test/test_install_sensor_a.py`. Using A's backup on another probe can overwrite device-specific data.

For the original bench unit A, set `$verifiedSession` to its verified backup session and reuse the actual `$probePort` from step 2. The following command assumes the author's Home Assistant checkout and runs from the root of this sensor repository.

```powershell
$benchTools = (Resolve-Path '../zigbee2mqtt/firmware/fortify-soil').Path
uv run --no-project --with pyserial==3.5 python "$benchTools/install_sensor_a.py" --port $probePort --backups $verifiedSession --seed ./firmware/custom/ay303z-rev1-0148-wired.bin
```

The writer preserves bytes outside the application sectors, verifies every written sector, programs the boot marker last, and verifies the final boot page. A's install verified 33 sectors. If a readback fails, keep the backups and fix the connection before retrying on the same unit. After a successful release, unplug the Uno, detach all three leads, then install the batteries and reassemble the sensor.

## 4. Join and update over Zigbee

Copy [zigbee2mqtt/fortify-soil.mjs](zigbee2mqtt/fortify-soil.mjs) into the server's Zigbee2MQTT data directory as `external_converters/fortify-soil.mjs` and confirm it loaded. Keep the existing device entry, open a short permit-join window if needed, and watch for the target's interview. A joined on batteries without a button press. Check for `Fortify / Soil-Moisture`, endpoints 1 and 2, and the installed build. A successful wired install of 0148 already supplies the current application. Skip straight to step 5 in that case.

For OTA, copy [the 0148 package](firmware/custom/1141-f350-01483001-AY303Z_48.zigbee) to `firmware/fortify-soil/` inside the server's Zigbee2MQTT data directory. The `url` below points to that server-side copy. Other server paths work if the request matches. Use the configured MQTT base topic. Subscribe to `<base>/bridge/response/device/ota_update/update` and the target's state topic before publishing to `<base>/bridge/request/device/ota_update/update`. Substitute the actual target IEEE and a unique transaction ID.

```json
{
  "id": "<target IEEE>",
  "url": "firmware/fortify-soil/1141-f350-01483001-AY303Z_48.zigbee",
  "transaction": "<unique transaction ID>"
}
```

Keep the probe on batteries near the coordinator. A's first pilot transfer timed out around 10% and resumed after it was moved closer. Check for an active transfer before retrying. Success means a matching response with `status: ok`, target build `3001-0148`, and a successful interview or fresh device reports after reboot.

## 5. Verify measurements and recovery

Check a fresh Zigbee2MQTT report and its Home Assistant entities for `soil_raw_adc`, `soil_reference_adc`, and `soil_adc_ratio`. The ratio should equal probe count divided by reference count, rounded to six decimals. On 0148 the main soil percentage uses dry 334 / 2880 and wet 174 / 2757 as its default endpoints. The firmware smooths the displayed percentage over consecutive samples. With the updated converter, `calibrated_soil_moisture` mirrors that percentage when no per-probe overrides are set. On prior builds it requires valid per-probe reference options. Record the installed build and a fresh measurement against the target's label.

To apply a pot's relative scale in Zigbee2MQTT before the OTA finishes, use the updated converter and set the target's device options. For A's pot the values are `soil_relative_scale: true`, `soil_drier_ratio: 0.115972`, and `soil_wetter_ratio: 0.063112`. A fresh pair of raw attributes updates `calibrated_soil_moisture` immediately. This per-probe override uses the raw ratio directly, so it can briefly differ from the firmware's smoothed `soil_moisture` reading.

For a failed application on the original unit A, reconnect the Uno as in step 2 and use the same bench writer, port, and verified session as in step 3. Replace the `--seed` argument and its filename with `--restore-factory-app`. The writer takes the original application from that probe's backup. Use the [stock application](firmware/stock/ay303z-rev1-0118082026-stock-app.bin) for an independent digest comparison. Preserve factory records and Zigbee storage during recovery. Confirm boot, interview, and a fresh report afterward. A physical rollback has yet to be tested.
