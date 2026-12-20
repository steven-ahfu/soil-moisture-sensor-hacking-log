# Hacking to Fix a Shitty AliExpress Soil Moisture Sensor

This week on e-junk from the AliExpress/Temu/China E-Commerce Industrial Complex, the $5 Zigbee soil moisture sensors I purchased arrived and were... functionally unusable out of the box. :/

<p align="center">
  <img src="assets/soil_sensor_stock.png" height="300" alt="Soil sensor stock image">
  <br>
  <a target="_blank" href="https://www.aliexpress.us/item/3256812533257180.html">
    ZigBee Soil Moisture Tester Humidity Meter Farm Lawn Plants Flower Soil Monitor Sensor Hygrometer Convenient Gardening Tool</a>
</p>

It seemed like a great purchase when the devices connected to my Home Assistant Zigbee2MQTT network with zero issues. However, the sensors didn't work. All four reported 0% moisture in the four plants I'd watered earlier in the day.

I just needed to calibrate them, right? Nope, couldn't do that. Maybe a firmware update will fix it, I thought. Well... the firmware that shipped on the sensors didn't expose an OTA update route, so even if they'd fixed this, getting the devices updated was going to be some new form of punishment in modern society that I'd RNG'd my way into.

Or... maybe I could hack these lil bad boys and flash some working firmware on them.

First, shout-out to Codex for doing... pretty much all of this, to [sweitzja](https://github.com/sweitzja) for the [Fortify firmware](https://github.com/sweitzja/Fortify-Soil-Sensor-ZG-303Z) we based our fix on, and to [pvvx](https://github.com/pvvx) for the underlying [ZigbeeTLc](https://github.com/pvvx/ZigbeeTLc) firmware. And finally, shout-out to this Secret Santa gift I got years ago that had been sitting unused on my shelf. Absolutely incredible foresight and the clutchest moment of the year for me by far.

<p align="center">
  <img src="assets/uno_r3_kit.png" height="300" alt="UNO R3 Project Kit">
</p>

So what came next was the most hacker shit I've done and a pretty fun project. It was an unusable $5 stick anyway. I didn't care if I bricked it.

<p align="center">
  <img src="assets/hacker_time.png" height="400" alt="Hacker Time">
</p>

Codex held my hand through connecting the device to my computer, and painstakingly, through each trial and error until we got data flowing into it from the device.

<p align="center">
  <img src="assets/sensor_setup.png" height="400" alt="Sensor Connected to Computer">
</p>

First, we back up the original firmware, of course. Then Codex analyzes it and in no time finds the bug in the factory firmware. With the default calibration, every corrected probe reading above 2700 becomes 0%. Under one battery-compensation condition, moving from 2700 to 2701 takes the reported moisture from 17% to 0%.

We fix it, add the calibration and OTA update functionality, flash it, verify the Zigbee network connection, put it back together, and then... moment of truth... we get a 20.97% moisture reading! On a bone-dry sensor sitting outside the pot.

Well, that's what calibration is for :)

<p align="center">
  <img src="assets/soiled.png" height="400" alt="Sensor in Soil">
</p>

Here's the guide to the fix, along with the stock firmware, my fixed firmware, and more AI-written slop to assist you if you end up in my shoes.

## Zen and the Art of AliExpress Soil Moisture Sensor Maintenance

### 1. Check which probe and firmware you have

Open the device page in Zigbee2MQTT. My four probes identified as **AOYAN AY-303Z**, hardware revision **1**, factory build **`0118082026`**. The board I opened had a Telink TLSR8250 with 512 KiB of flash and 48 KiB of RAM. If yours has a different chip or pad layout, identify the board before connecting a programmer. The related ZG-303Z was the starting point for this port. [Fortify source revision](https://github.com/sweitzja/Fortify-Soil-Sensor-ZG-303Z/tree/e0488203e546f0596c24137750f9f32bddf7029a) · [ZigbeeTLc source revision](https://github.com/pvvx/ZigbeeTLc/tree/bda98388738e35897bfe230b74211bcecb4dc039)

If you're here because yours keeps saying 0%, check the soil calibration offset first. All four of mine were set to zero. Zigbee2MQTT 2.14.4 passed through the integer the probe sent on Tuya datapoint 3. Probe D could report 37%, 39%, 46%, 52%, 95%, and 100% in a wet-soil experiment and still return to 0% in a pot. Another AY-303Z owner saw 0% in soil watered the previous day. [Tested converter](https://github.com/Koenkk/zigbee-herdsman-converters/blob/v26.139.0/src/devices/hobeian.ts#L1417) · [Owner's report](https://community.home-assistant.io/t/ay-303z-by-aoyan-soil-moisture-sensor/1034563/6)

<details>
<summary>What the factory firmware does with the reading</summary>

On A, the firmware drives PB4, samples PB5 twelve times, applies a supply correction, discards the highest and lowest samples, and averages the remaining ten. With zero user offset, the result follows this curve.

| Corrected average | Reported moisture |
| --- | --- |
| 1899 or lower | 100% |
| 1900 through 2700 | `100 - trunc((average - adjustment - 1900) / 8)`, limited to 0% through 100% |
| 2701 or higher | 0% |

The cutoff is at `0xdcf2` to `0xdd08` in A's factory application. With a supply correction of at least 800, the adjustment is 130. That gives 17% at 2700 and 0% at 2701. The user offset comes afterward. Adding five points turns every clipped zero into 5%, so a dashboard still has no way to tell those readings apart.

</details>

### 2. Pick the file for your install

**0148 is the current custom build.** The wired and OTA files contain the same application. Choose one based on what's already running on your probe.

| What the probe runs now | What to use | Next step |
| --- | --- | --- |
| Stock `AOYAN / AY-303Z` | [0148 wired application](firmware/custom/ay303z-rev1-0148-wired.bin) | Back up the probe, then install over SWire. |
| Custom `Fortify / Soil-Moisture` build 0146 or 0147 | [0148 Zigbee OTA package](firmware/custom/1141-f350-01483001-AY303Z_48.zigbee) | Leave the batteries in and go to step 4. |
| Custom build 0148 | Already current | Go to step 5 to check the readings. |

The stock probes didn't advertise the standard Zigbee OTA client (`0x0019`). The wired install adds that client and a staging area at `0x40000` for the next image. I verified this route on A with a wired install of 0146 followed by a wireless update to 0147. Those pilot builds are in the Git history. [Custom firmware license](firmware/custom/LICENSE)

### 3. Back up a stock probe and flash it by wire

With the Uno unplugged and the probe's batteries out, identify ground, 3.3 V, and SWire. On my board, with the blade pointing up, SWire was the third round pad from the top. I used an Uno R3 with an open-drain A0 signal and a 10 kΩ pull-up to 3.3 V. The wiring table and backup command are in the bench guide. [Bench guide](AGENTS.md) · [Uno sketch](tools/UnoNativeSwire/UnoNativeSwire.ino) · [Backup reader](tools/read_sensor_flash.py)

Read the full 512 KiB twice and compare the files byte for byte. Keep both copies somewhere private. Before writing, check that the programmer is connected to the same unit you backed up. Write the wired application to the application area starting at address zero and verify the written sectors before enabling the boot marker. My Uno writer defaults to A's backup digest. For another matching unit, pass the SHA-256 recorded when you backed up that probe. The TLSRPGM project documents a separate SWire programmer and its supported hardware. [Bench guide](AGENTS.md#3-install-the-wired-image) · [TLSRPGM](https://github.com/pvvx/TLSRPGM)

After verification, unplug USB, disconnect the programmer, reinstall the batteries, and reassemble the sensor.

### 4. Join Zigbee2MQTT or update an already-converted probe

Install the supplied converter in the `external_converters` directory of your Zigbee2MQTT data folder. On new Zigbee2MQTT installations from 2.11.0 onward, external converters require `enable_external_js`. Check that the converter loaded. A joined on batteries without a button press and identified as `Fortify / Soil-Moisture` with endpoints 1 and 2. [Converter](zigbee2mqtt/fortify-soil.mjs) · [Zigbee2MQTT converter setup](https://www.zigbee2mqtt.io/advanced/more/external_converters.html)

For an OTA update, copy the 0148 `.zigbee` file into your Zigbee2MQTT data directory and schedule it using its **server-side path**. Keep the probe near the coordinator. A missed immediate requests but fetched 0148 on its own check-in. The schedule acknowledgment means the update is queued. Follow the transfer, then check the build and a fresh reading after reboot. [OTA request example](AGENTS.md#4-join-and-update-over-zigbee)

### 5. Check the readings in your pot

Look for `soil_raw_adc`, `soil_reference_adc`, and `soil_adc_ratio`. The custom firmware reports the two counts on endpoint 2, cluster `0x0405`, attributes `0xF000` and `0xF001`. Divide the probe count by the reference count to get the ratio. These counts use a different scale from the factory cutoff of 2700. Here are the readings behind the two firmware versions' percentages.

| Condition | Probe / reference counts | Ratio | What I saw |
| --- | ---: | ---: | --- |
| Dry probe in open air | 427 / 2949 | 0.144795 | 20.97% on 0147 |
| Just placed in the first pot | 332 / 2877 | 0.115398 | 23.66% on 0147 |
| Same pot, handheld meter at 6/10 | 326 / 2862 | 0.113906 | 32.10% on 0147 |
| Second pot, dry before watering | 334 / 2880 | 0.115972 | Dry reference, mapped to 0% in 0148 |
| Same pot, just watered | 174 / 2757 | 0.063112 | Wet reference, mapped to 100% in 0148 |

Build 0148 interpolates between those last two ratios and caps the display at either end. To calibrate a different pot, leave the probe at the same depth and record its ratio just before you'd normally water. Water normally, let it drain, and take the second reading. In the device's Zigbee2MQTT options, enable `soil_relative_scale` and enter those readings as `soil_drier_ratio` and `soil_wetter_ratio`. Check that the dry reading repeats over a watering cycle before relying on it for reminders. A handheld meter's 6/10 is a comparison point on its own scale. Measuring the actual percentage of water in the soil would require samples with known water content.

### If you need to return to stock

Use the target probe's own backup and preserve its identity, calibration, and Zigbee storage. The [factory application from A](firmware/stock/ay303z-rev1-0118082026-stock-app.bin) is a 137,012-byte comparison and recovery image for build `0118082026`. Its SHA-256 is `d8dca96f41a9c607112650b4450e3c20fcb365f13472735c858b406e5ef0a024`. I verified it against both of A's full dumps. A physical rollback to stock is still untested.
