// Puts our 3C firmware into the settings page, so nobody has to look for the file:
//   node tools/page_firmware.mjs build/private/ultimate3c-full.bin
//       Its part before the microcode, all ours, goes into web/ultimate3c-template.js: the page adds the microcode from the user's own pad.
//       With the version from src/version.h, so run it from the commit that was built. Then run tools/page_version.mjs
//       All of it goes into web/ultimate3c-full.js, which git ignores: PRIVATE, it holds 8BitDo's microcode.
// Only the build whose hash is in web/flash3c.js.
import { readFileSync, writeFileSync } from "node:fs";
import { createRequire } from "node:module";

const Flash3C = createRequire(import.meta.url)("../web/flash3c.js");
const bytes = readFileSync(process.argv[2]);
const { name } = await Flash3C.checkImage(bytes); // throws for any other file
if (name !== "ultimate3c-full") throw new Error(`${name} isn't the complete image`);
const write = (file, comment, constant, data, more = "") => writeFileSync(new URL(`../web/${file}.js`, import.meta.url), `// ${comment}\nconst ${constant} = "${data.toString("base64")}";\n${more}`);
write(name, "PRIVATE, don't share: our firmware for the 3C with 8BitDo's radio microcode. Written by tools/page_firmware.mjs.", "ULTIMATE3C_FULL", bytes);
const part = (n) => new RegExp(`VERSION_${n} (\\d+)U`).exec(readFileSync(new URL("../src/version.h", import.meta.url), "utf8"))[1];
write("ultimate3c-template", "Our complete firmware for the 3C up to the radio microcode, which isn't in here. Written by tools/page_firmware.mjs; empty: not used.",
    "ULTIMATE3C_TEMPLATE", bytes.subarray(0, Flash3C.HOLE), `const ULTIMATE3C_VERSION = "${["MAJOR", "MINOR", "PATCH"].map(part).join(".")}";\n`);
