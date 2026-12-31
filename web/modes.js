// The five modes: buttons and lights as in docs/power-on.md, IDs as in src/mode.c.
const Modes = {
  LIST: [
    { name: "Generic", hold: "B", lights: [1], ids: ["1209:0001"] },
    { name: "Xbox Elite", hold: "X", lights: [2, 3], ids: ["045e:0b05", "045e:0b22"], note: "Mac: BT Only" },
    { name: "Xbox", hold: "R1 + X", lights: [2], ids: ["045e:02e0", "045e:0b13"], note: "Mac: BT Only" },
    { name: "Switch Pro", hold: "Y", lights: [3], ids: ["057e:2009"] },
    { name: "DualShock 4", hold: "A", lights: [4], ids: ["054c:05c4"] },
  ],

  // Which modes a gamepad could be in, from the browser's name for it. A real controller has the same IDs, so this is only a guess.
  guess(id) {
    const found = /vendor:\s*([0-9a-f]{4})\s+product:\s*([0-9a-f]{4})/i.exec(id);
    const ids = found ? `${found[1]}:${found[2]}`.toLowerCase() : "";
    if (ids === "2dc8:310b" || (!found && /xinput/i.test(id))) return ["Xbox Elite", "Xbox"]; // the same over USB
    return this.LIST.filter((m) => m.ids.includes(ids)).map((m) => m.name);
  },
};
if (typeof module !== "undefined") module.exports = Modes;
