// Puts a version into the addresses of the settings page's scripts and style sheet, so a browser never mixes old and new files:
//   node tools/page_version.mjs
// The version is a hash of those files. tests/test_web_settings.mjs fails when it is out of date.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";
import { fileURLToPath } from "node:url";

const PAGE = new URL("../web/index.html", import.meta.url);
const LINK = /(src|href)="([\w-]+\.(?:js|css))(?:\?v=\w*)?"/g;

export function versioned() {
  const html = readFileSync(PAGE, "utf8");
  const hash = createHash("sha256");
  for (const [, , name] of html.matchAll(LINK)) hash.update(readFileSync(new URL(name, PAGE)));
  const version = hash.digest("hex").slice(0, 8);
  return { html, wanted: html.replace(LINK, (_, attribute, name) => `${attribute}="${name}?v=${version}"`) };
}

if (process.argv[1] === fileURLToPath(import.meta.url)) writeFileSync(PAGE, versioned().wanted);
