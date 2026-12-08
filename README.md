# Why my AOYAN AY-303Z soil probes kept reporting 0%

<p align="center">
  <img src="soil_sensor.png" height="500" alt="Soil sensor">
</p>

[ZigBee Soil Moisture Tester Humidity Meter Farm Lawn Plants Flower Soil Monitor Sensor Hygrometer Convenient Gardening Tool](https://www.aliexpress.us/item/3256812533257180.html)

All four of my AOYAN AY-303Z soil probes reported 0% in Home Assistant. One was in a pot where a handheld meter read 3.5/10, right on its dry/moist boundary. I wanted to know whether I could trust a watering reminder built on that zero.

I found a cutoff in the factory firmware. With the default calibration, every corrected probe reading above 2700 becomes 0%. Under one battery-compensation condition, moving from 2700 to 2701 takes the reported moisture from 17% to 0%. I got one probe reporting its underlying measurements and verified a wireless firmware update on that unit. Its accuracy across a watering cycle is still an open question.

## Which firmware file should I use?

**Use build 0148 for the calibrated firmware. Pick one file for the way you are installing it.** Both current files carry the same application. The `.zigbee` file adds the header and packaging Zigbee2MQTT needs to send it wirelessly.

| Use case | File | What it does |
| --- | --- | --- |
| Stock probe, first install over the Uno | [AY303Z_48.bin](AY303Z_48.bin) | Installs the calibrated firmware and OTA client by wire. The existing bench installer is still specific to A. |
| Probe already running custom build 0146 or 0147 | [1141-f350-01483001-AY303Z_48.zigbee](1141-f350-01483001-AY303Z_48.zigbee) | Updates the probe wirelessly to the same calibrated application. No intermediate update is needed. |
| Reproduce the original pilot | [AY303Z_46.bin](AY303Z_46.bin) and [1141-f350-01473001-AY303Z_47.zigbee](1141-f350-01473001-AY303Z_47.zigbee) | Historical wired and OTA builds with the earlier moisture estimate. Keep them for comparison. |
| Restore the original AOYAN application | [AOYAN-AY-303Z-rev1-0118082026-stock-app.bin](AOYAN-AY-303Z-rev1-0118082026-stock-app.bin) | Factory recovery reference. Use the target probe's own verified backup for a restore. |

Build 0148 maps A's dry-pot ratio (334 / 2880, about 0.115972) to 0% and its just-watered ratio (174 / 2757, about 0.063112) to 100%. It interpolates between the two and caps the display at either end. The raw counts remain available. This is a relative scale from one pot; a just-watered reference can shift as the pot drains. See [AGENTS.md](AGENTS.md) for the bench procedure and [LICENSE-firmware](LICENSE-firmware) for the custom firmware license.

## Where the zero came from

My four probes identified as AY-303Z hardware revision 1, factory build `0118082026`. All four had a soil calibration offset of zero. Zigbee2MQTT 2.14.4 passed the integer from Tuya datapoint 3 straight through as soil moisture. Probe D reported 37%, 39%, 46%, 52%, 95%, and 100% during a wet-soil experiment. Seeing those intermediate values helped narrow down the problem. Another owner of the same model also reported 0% in soil watered the previous day. [Zigbee2MQTT converter at the tested version](https://github.com/Koenkk/zigbee-herdsman-converters/blob/v26.139.0/src/devices/hobeian.ts#L1417) · [AY-303Z owner's report](https://community.home-assistant.io/t/ay-303z-by-aoyan-soil-moisture-sensor/1034563/6)

I took two independent 512 KiB flash reads from probe A. They matched byte for byte. The original application in both reads was 137,012 bytes with SHA-256 `d8dca96f41a9c607112650b4450e3c20fcb365f13472735c858b406e5ef0a024`. Owners comparing build `0118082026` can use that digest to identify the exact application I tested while keeping their device's full backup private.

In that factory application, the moisture routine drives PB4, samples PB5 twelve times, applies a supply correction, discards the highest and lowest samples, and averages the remaining ten. The order of the next steps matters.

| Corrected average | Factory behavior with zero user offset |
| --- | --- |
| 1899 or lower | Reports 100%. |
| 1900 through 2700 | Applies a battery-dependent adjustment, converts to an integer percentage, and clamps it to the 0% to 100% range. |
| 2701 or higher | Reports 0%. Every reading in this range produces the same output. |

The cutoff is at `0xdcf2` to `0xdd08` in A's factory application. The midrange calculation is `100 - trunc((average - adjustment - 1900) / 8)`. With a supply correction of at least 800, the adjustment is 130. That gives 17% at 2700. At 2701 the cutoff runs first. The user offset is applied afterward, so adding five points would turn every clipped zero into the same 5%. The factory reports contain no raw counts that could tell me which side of the cutoff my earlier pot readings came from.

## What I changed on probe A

I used the Fortify work on the related ZG-303Z and its ZigbeeTLc base. My AOYAN board carries a Telink TLSR8250 with 512 KiB of flash and 48 KiB of RAM. The AOYAN build uses the chip's RAM limit for startup and stack placement, the board's PB7 button input, and space in flash for a second application image. [Fortify source revision](https://github.com/sweitzja/Fortify-Soil-Sensor-ZG-303Z/tree/e0488203e546f0596c24137750f9f32bddf7029a) · [ZigbeeTLc source revision](https://github.com/pvvx/ZigbeeTLc/tree/bda98388738e35897bfe230b74211bcecb4dc039)

The first install used an Arduino Uno R3 as a programmer. On A, the third round pad from the top with the blade pointing up carried Telink's single-wire programming signal (SWire). I kept the full factory backups private. The installer checked the attached probe against its backup, wrote the application, and verified all 33 sectors before enabling the boot marker.

The replacement publishes a probe count and an electrical reference count on Zigbee endpoint 2, cluster `0x0405`, attributes `0xF000` and `0xF001`. My Zigbee2MQTT converter exposes both counts and divides the first by the second to get `soil_adc_ratio`. The factory and replacement firmware use different measurement scales. The factory cutoff of 2700 applies only to the factory routine.

### Why the first flash needed a wire

For a standard Zigbee over-the-air (OTA) update, the running firmware needs a client that can request an image, receive it, and install it. B, C, and D still run the factory build. None advertised the OTA Upgrade client cluster (`0x0019`) in its Zigbee interview. Zigbee2MQTT therefore had no verified wireless route for the first install on these units.

The wired image gave A that client and a staging area at `0x40000`. After reassembly, A joined on battery power without a button press. The first wireless transfer timed out around 10%. I moved A closer to the coordinator, the transfer resumed, and Zigbee2MQTT confirmed the upgrade from `3001-0146` to `3001-0147`. A rebooted, completed its interview, and reported fresh probe readings in Home Assistant. [Wired first install, build 0146](AY303Z_46.bin) · [Zigbee OTA update, build 0147](1141-f350-01473001-AY303Z_47.zigbee) · [Custom firmware license](LICENSE-firmware)

### Returning to the factory application

I saved the [stock application from A, build 0118082026](AOYAN-AY-303Z-rev1-0118082026-stock-app.bin) for recovery. Its 137,012 bytes match the application in both of my factory backups. If a bad application prevents a matching probe from booting, a wired programmer can still reach its flash through SWire. A repair should write only the application area and preserve the probe's own factory records.

The file contains no backup of the rest of the chip. Anyone planning a first flash should keep their own full dump in case their device-specific records also need restoring. I've verified the stock file byte for byte. A physical rollback to stock is still untested.

## What A measured in a pot

| Condition | Probe count | Reference count | Probe / reference | Firmware estimate |
| --- | ---: | ---: | ---: | ---: |
| Dry probe in open air | 427 | 2949 | 0.144795 | 20.97% |
| Just placed in the pot | 332 | 2877 | 0.115398 | 23.66% |
| Same pot, handheld meter at 6/10 | 326 | 2862 | 0.113906 | 32.10% |

The raw signal changed as soon as I put A in the pot. The displayed estimate continued rising and then held at 32.1% for over ten minutes. The handheld meter gave me a comparison point on its own scale. I hadn't measured how much water the mix held, so I couldn't use 6/10 to calibrate A to 60%. I also had no reason to expect a freshly watered pot to read 100%.

For a watering reminder, the measurement I care about is A's ratio when I would normally water this plant. I'll record it just before watering and again after the pot has drained, keeping the probe at the same depth. If the readings return to a similar range at the next watering point and consistently separate from the drained readings, I can set a threshold for that pot. An absolute moisture percentage would need reference samples with independently measured water content. As of December 8, 2026, the wired install, OTA, and raw readings are verified on A. The watering threshold and the other three conversions are still pending.
