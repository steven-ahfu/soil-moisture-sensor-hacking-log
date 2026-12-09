import {definitions} from "zigbee-herdsman-converters/devices/zigbeetlc";
import {access, presets} from "zigbee-herdsman-converters/lib/exposes";

// Fortify retains ZigbeeTLc's endpoint layout and adds two uint16 attributes on EP2.
const base = definitions.find((device) => device.model === "ZG-303Z-z");
if (!base) throw new Error("The installed Zigbee2MQTT converter library lacks ZG-303Z-z support");

const rawAttribute = 0xf000;
const referenceAttribute = 0xf001;
const heartbeatSeconds = 600;
const samples = new WeakMap();
const referenceOptions = ["soil_drier_ratio", "soil_wetter_ratio", "soil_drier_percent", "soil_wetter_percent"];

function calibratedMoisture(ratio, options) {
    const {soil_drier_ratio: dry, soil_wetter_ratio: wet} = options;
    const relative = options.soil_relative_scale === true;
    const low = relative ? 0 : options.soil_drier_percent;
    const high = relative ? 100 : options.soil_wetter_percent;
    if (![ratio, dry, wet, low, high].every(Number.isFinite)) return null;
    if (dry <= wet || wet <= 0 || low < 0 || high > 100 || low >= high) return null;
    if (ratio < wet) return relative ? 100 : null;
    if (ratio > dry) return relative ? 0 : null;
    const value = low + ((dry - ratio) / (dry - wet)) * (high - low);
    return Math.round(value * 10) / 10;
}

const rawSoil = {
    cluster: "msRelativeHumidity",
    type: ["attributeReport", "readResponse"],
    convert(_model, message, _publish, options) {
        if (message.endpoint.ID !== 2) return;
        const data = message.data;
        const build = message.device.softwareBuildID ?? "";
        const useFirmwareScale = /^3001-[0-9a-f]{4}$/i.test(build) && Number.parseInt(build.slice(5), 16) >= 0x0148
            && !options?.soil_relative_scale && referenceOptions.every((key) => options?.[key] == null);
        const result = {};
        if (useFirmwareScale && "measuredValue" in data) {
            const value = data.measuredValue;
            result.calibrated_soil_moisture = Number.isInteger(value) && value >= 0 && value <= 10000 ? value / 100 : null;
        }
        if (!(rawAttribute in data || referenceAttribute in data)) return result;
        const now = Date.now();
        const pair = samples.get(message.device) ?? {};
        samples.set(message.device, pair);
        for (const [id, name] of [[rawAttribute, "soil_raw_adc"], [referenceAttribute, "soil_reference_adc"]]) {
            if (!(id in data)) continue;
            const count = data[id];
            const valid = Number.isInteger(count) && count > 0 && count < 0xffff;
            result[name] = valid ? count : null;
            pair[name] = valid ? {count, time: now} : undefined;
        }
        const raw = pair.soil_raw_adc;
        const reference = pair.soil_reference_adc;
        const maxAge = 2 * heartbeatSeconds * 1000;
        const ratio = raw && reference && now - Math.min(raw.time, reference.time) <= maxAge
            ? raw.count / reference.count : null;
        result.soil_adc_ratio = ratio === null ? null : Number(ratio.toFixed(6));
        if (!useFirmwareScale) result.calibrated_soil_moisture = calibratedMoisture(result.soil_adc_ratio, options ?? {});
        return result;
    },
};

function calibrationPoint(name, description, percent = false) {
    const option = presets.numeric(name, access.SET).withDescription(description).withValueMin(0);
    return percent ? option.withUnit("%").withValueMax(100).withValueStep(0.1) : option.withValueStep(0.000001);
}

export default {
    fingerprint: [{manufacturerName: "Fortify", modelID: "Soil-Moisture"}],
    model: "Soil-Moisture",
    vendor: "Fortify",
    ota: true,
    description: "ZigbeeTLc soil probe with raw counts and per-probe soil calibration",
    extend: [...base.extend],
    fromZigbee: [rawSoil],
    exposes: [
        presets.numeric("soil_raw_adc", access.STATE).withDescription("Capacitive probe reading before the firmware moisture curve"),
        presets.numeric("soil_reference_adc", access.STATE).withDescription("Electrical reference reading for the probe"),
        presets.numeric("soil_adc_ratio", access.STATE).withDescription("Probe count divided by reference count; decreases as soil gets wetter"),
        presets.numeric("calibrated_soil_moisture", access.STATE).withUnit("%")
            .withHomeAssistant({deviceClass: "moisture"})
            .withDescription("Relative soil moisture on firmware 3001-0148 or later. Per-probe reference options override the firmware scale."),
    ],
    options: [
        presets.binary("soil_relative_scale", access.SET, true, false)
            .withDescription("Map the drier and wetter reference ratios to 0% and 100% for this pot. Values beyond either reference stay at the nearest endpoint."),
        calibrationPoint("soil_drier_ratio", "ADC ratio in the drier reference sample"),
        calibrationPoint("soil_drier_percent", "Known water percentage of the drier sample", true),
        calibrationPoint("soil_wetter_ratio", "ADC ratio in the wetter reference sample"),
        calibrationPoint("soil_wetter_percent", "Known water percentage of the wetter sample", true),
    ],
    async configure(device, coordinatorEndpoint) {
        const endpoint = device.getEndpoint(2);
        await endpoint.bind("msRelativeHumidity", coordinatorEndpoint);
        await endpoint.configureReporting("msRelativeHumidity", [rawAttribute, referenceAttribute].map((ID) => ({
            attribute: {ID, type: 0x21},
            minimumReportInterval: 10,
            maximumReportInterval: heartbeatSeconds,
            reportableChange: 10,
        })));
        await endpoint.read("msRelativeHumidity", [rawAttribute, referenceAttribute]);
    },
};
