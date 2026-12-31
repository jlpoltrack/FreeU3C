// Settings report shared with the firmware: src/settings.h holds the same layout, change both.
const Settings = {
  REPORT_ID: 2, VERSION: 4, SIZE: 16, // size without the report ID, which WebHID passes separately
  USAGE_PAGE: 0xff3c, USAGE: 1,

  // Asks the firmware to hand over to the bootloader: src/hid_report.h has the same bytes.
  BOOT_REPORT_ID: 3, BOOT_REPORT: Uint8Array.of(0x42, 0x4f, 0x4f, 0x54, 0, 0, 0),

  encode({ btReportMs, profile, perMode, vibration }) {
    const inRange = (v, lo, hi) => Number.isInteger(v) && v >= lo && v <= hi;
    if (!inRange(btReportMs, 5, 50) || !inRange(profile, 0, 3) || !inRange(vibration, 0, 100)) {
      throw new Error("A setting is out of range.");
    }
    const report = new Uint8Array(this.SIZE); // the rest is the firmware's version, which only it sets, and spare: 0
    report.set([this.VERSION, btReportMs, profile, perMode ? 1 : 0, vibration]);
    return report;
  },

  // Above 0 if version a is newer than b, 0 if the same. null is older than any.
  compare(a, b) {
    const number = (v) => (v ?? "0.0.0").split(".").reduce((sum, part) => sum * 256 + Number(part), 0);
    return number(a) - number(b);
  },

  decode(bytes) {
    // Browsers normally put the report ID first; accept both forms.
    const b = bytes.length === this.SIZE + 1 && bytes[0] === this.REPORT_ID ? bytes.slice(1) : bytes;
    if (b.length !== this.SIZE) throw new Error("The controller sent an unexpected reply.");
    if (b[0] !== this.VERSION) throw new Error("The controller's firmware needs a different version of this page.");
    const firmware = b[5] || b[6] || b[7] ? `${b[5]}.${b[6]}.${b[7]}` : null; // null: from before 0.1.0
    return { btReportMs: b[1], profile: b[2], perMode: b[3] === 1, vibration: b[4], firmware };
  },
};
if (typeof module !== "undefined") module.exports = Settings;
