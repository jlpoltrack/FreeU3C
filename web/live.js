// Live values, shared with the firmware: src/live.h holds the same layout, change both.
const Live = {
  REPORT_ID: 5, SIZE: 60, VERSION: 1, POLL_MS: 30, LOG_MAX: 40000, // about 20 minutes

  // Without a thermometer its field has what the search for a sensor saw: src/imu.h.
  // In the firmware's order (src/imu.c), with the thermometer formulas from the makers' public drivers.
  SENSORS: [
    { name: "Bosch BMI160", celsius: (v) => 23 + v / 512 },
    { name: "TDK ICM-40607", celsius: (v) => 25 + v / 132.48 },
    { name: "TDK ICM-42670-P", celsius: (v) => 25 + v / 128 },
    { name: "QST QMI8658", celsius: (v) => v / 256 },
    { name: "Unknown, ID 0x86", celsius: () => null },
  ],
  BLUETOOTH: ["off", "starting", "waiting to be paired", "calling the known host", "connected", "failed"],

  // bytes: without the report ID. Null while the controller has nothing to show yet.
  decode(bytes) {
    if (bytes.length !== this.SIZE) throw new Error("The controller sent an unexpected reply.");
    if (bytes[0] === 0) return null;
    if (bytes[0] !== this.VERSION) throw new Error("The controller's firmware needs a different version of this page.");
    const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const list = (at, n, signed = true) => Array.from({ length: n }, (_, i) => (signed ? v.getInt16(at + 2 * i, true) : v.getUint16(at + 2 * i, true)));
    const sensor = this.SENSORS[bytes[2] - 1];
    const flag = (bit) => (bytes[1] & bit) !== 0;
    return {
      usbPower: flag(1), charged: flag(2), usbHost: flag(4), playing: flag(8), saveFailed: flag(16), radioBuiltIn: flag(32),
      sensor: (sensor ? sensor.name : "none found") + (sensor && sensor.celsius(0) !== null ? "" : `, search ${v.getUint16(50, true).toString(16).padStart(4, "0")}`), bluetooth: this.BLUETOOTH[bytes[3]] || "?",
      sensorSilent: !sensor && bytes[50] === 0xc0 && [0xff, 0xa5].includes(bytes[51]), // fitted (the bus is up), but answers nothing
      ms: v.getUint32(4, true), buttons: v.getUint32(8, true), sent: v.getUint32(12, true),
      raw: list(16, 4, false), stick: list(24, 4).map((x) => x / 32767),
      accel: list(32, 3).map((x) => x / 4096), gyro: list(38, 3).map((x) => x / 16.384), gyroZero: list(44, 3).map((x) => x / 16.384),
      sensorTemp: sensor ? sensor.celsius(v.getInt16(50, true)) : null, chipTemp: v.getUint16(52, true),
      batteryMv: v.getUint16(54, true), batteryPercent: bytes[56], asserts: bytes[57], longestMs: bytes[58], profile: bytes[59] + 1,
    };
  },

  csv(samples) {
    const head = ["ms", "buttons", "sent", "rawLX", "rawLY", "rawRX", "rawRY", "LX", "LY", "RX", "RY", "accelX_g", "accelY_g", "accelZ_g",
                  "gyroX_dps", "gyroY_dps", "gyroZ_dps", "zeroX_dps", "zeroY_dps", "zeroZ_dps", "sensor", "sensor_C", "chipTemp_raw",
                  "battery_mV", "battery_percent", "bluetooth", "asserts", "longest_ms", "profile"];
    const row = (s) => [s.ms, `0x${s.buttons.toString(16)}`, `0x${s.sent.toString(16)}`, ...s.raw, ...s.stick.map((x) => x.toFixed(4)),
                        ...s.accel.map((x) => x.toFixed(4)), ...[...s.gyro, ...s.gyroZero].map((x) => x.toFixed(2)), `"${s.sensor}"`,
                        s.sensorTemp === null ? "" : s.sensorTemp.toFixed(1), s.chipTemp, s.batteryMv, s.batteryPercent, s.bluetooth,
                        s.asserts, s.longestMs, s.profile];
    return [head, ...samples.map(row)].map((r) => r.join(",")).join("\n") + "\n";
  },
};
if (typeof module !== "undefined") module.exports = Live;
