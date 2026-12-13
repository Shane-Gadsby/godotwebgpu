// Generates view/html_locale_number_data.h: how Intl.NumberFormat writes a plain number and a percentage in the locales html_ui knows. Run in
// Chrome (the data html_ui is held to; Node's ICU differs in a few places), through Playwright:
//   PLAYWRIGHT_DIR=<a node_modules with playwright> node modules/html_ui/tools/gen_number_data.mjs > modules/html_ui/view/html_locale_number_data.h
// Without PLAYWRIGHT_DIR (or with --node) it uses the Intl of the Node that runs it, and the header is then not what the tests were made for.
//
// Per locale: the group and decimal separator, the digit that stands for 0, whether 1234 is grouped, the size of the second group (Indian
// grouping), and three patterns with # for the number (its absolute value, in the locale's digits): a negative number, a positive and a
// negative percentage. A locale whose data is the same as its language's is left out (the lookup falls back to the language).
import fs from "node:fs";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {chromeExecutable, launchChrome} from "../../../webgpu_tests/lib/launch.mjs";

const languages = ["en", "de", "fr", "es", "it", "pt", "nl", "ru", "ja", "zh", "ko", "pl", "sv", "tr", "cs", "uk", "hi", "id", "vi", "th", "da", "fi", "nb", "no", "he", "ar", "el", "hu", "sk", "ro", "bg", "hr", "sl", "sr", "lt", "lv", "et", "ca", "eu", "gl", "is", "af", "sw", "fil", "kk", "be", "hy", "ka", "ta", "te", "mr", "gu", "kn", "ml", "pa", "ne", "si", "my", "km", "lo", "mn", "uz", "az", "sq", "mk", "bs", "cy", "ga", "mt", "lb", "ps", "am", "zu", "fa", "ur", "bn", "ms", "or", "as", "ky", "tg", "tk", "so", "ha", "yo", "ig", "xh", "jv", "su", "ceb", "gd", "fy", "eo", "la"];
const regions = ["az-AZ", "be-BY", "bs-BA", "eu-ES", "gl-ES", "hy-AM", "ka-GE", "is-IS", "kk-KZ", "lo-LA", "mk-MK", "sq-AL", "uz-UZ", "lb-LU", "ne-NP", "my-MM", "ps-AF", "pa-IN", "te-IN", "mr-IN", "ml-IN", "kn-IN", "gu-IN", "ta-IN", "bn-BD", "ur-PK", "fa-IR", "hi-IN", "ms-MY", "sw-KE", "af-ZA", "cy-GB", "ga-IE", "mt-MT", "uk-UA", "ro-RO", "bg-BG", "el-GR", "hr-HR", "sl-SI", "lt-LT", "lv-LV", "et-EE", "sk-SK", "sr-RS", "nl-NL", "tr-TR", "fil-PH", "th-TH", "vi-VN", "id-ID", "ca-ES", "es-PE", "es-VE", "es-EC", "es-GT", "es-PR", "en-PH", "en-HK", "en-PK", "en-NG", "en-KE", "en-MY", "pt-AO", "pt-MZ", "zh-SG", "zh-Hant", "zh-Hans", "de-LU", "it-SM", "ko-KP", "nb-SJ", "nn-NO", "ru-UA", "ru-BY", "ru-KZ", "ar-LY", "ar-MR", "ar-SO", "ar-DJ", "ar-KM", "ar-ER", "ar-SS", "fr-DZ", "fr-MA", "fr-TN", "fr-SN", "fr-CI", "fr-CM", "fr-MG", "fr-HT", "fr-MC", "sv-AX", "fi-SE", "da-GL", "he", "am-ET", "zu-ZA", "xh-ZA", "jv-ID", "su-ID", "ceb-PH", "gd-GB", "fy-NL", "en-GB", "en-CA", "en-AU", "en-IN", "en-NZ", "en-IE", "en-ZA", "en-SG", "en-US", "de-AT", "de-CH", "de-LI", "de-DE", "fr-CA", "fr-CH", "fr-BE", "fr-FR", "fr-LU", "es-MX", "es-AR", "es-US", "es-CO", "es-CL", "es-ES", "es-419", "it-CH", "it-IT", "pt-PT", "pt-BR", "nl-BE", "nl-NL", "zh-TW", "zh-HK", "zh-CN", "ja-JP", "ko-KR", "sv-SE", "sv-FI", "ru-RU", "pl-PL", "tr-TR", "hi-IN", "ar-SA", "ar-EG", "ar-AE", "ar-MA", "ar-DZ", "ar-TN", "ar-IQ", "ar-JO", "ar-KW", "ar-LB", "ar-OM", "ar-QA", "ar-BH", "ar-YE", "ar-SY", "ar-SD", "ar-LY", "ar-PS", "he-IL", "da-DK", "fi-FI", "nb-NO", "cs-CZ", "uk-UA", "id-ID", "vi-VN", "th-TH", "el-GR", "hu-HU", "fa-IR", "fa-AF", "ur-PK", "ur-IN", "bn-BD", "bn-IN", "pa-PK", "ms-MY", "sr-RS", "ro-MD", "ca-ES", "eu-ES", "gl-ES", "af-ZA", "lb-LU", "ps-AF", "ne-NP", "ne-IN", "ta-LK", "ta-SG", "kok-IN", "lo-LA", "mk-MK", "bs-BA", "uz-UZ", "az-AZ", "kk-KZ", "be-BY", "hy-AM", "ka-GE", "sq-AL", "is-IS", "mt-MT", "cy-GB", "ga-IE", "sw-KE", "fil-PH", "zu-ZA", "am-ET", "mn-MN", "my-MM", "km-KH", "si-LK"];

function generate(languages, regions) {
  const out = {};
  for (const key of [...languages, ...regions]) {
    const loc = key;
    let nf;
    try {
      nf = (o) => new Intl.NumberFormat(loc, o);
      nf();
    } catch (e) {
      continue;
    }
    const parts = nf({maximumFractionDigits: 3}).formatToParts(-1234567.891);
    const group = parts.find((q) => q.type === "group");
    const decimal = parts.find((q) => q.type === "decimal");
    const zero = nf({useGrouping: false}).formatToParts(0).find((q) => q.type === "integer").value.codePointAt(0);
    const ints = nf().formatToParts(123456789012).filter((q) => q.type === "integer");
    const second = ints.length >= 3 && ints[ints.length - 2].value.length !== ints[ints.length - 1].value.length ? ints[ints.length - 2].value.length : 0;
    const pints = nf({style: "percent"}).formatToParts(1234567890.12).filter((q) => q.type === "integer");
    const psecond = pints.length >= 3 && pints[pints.length - 2].value.length !== pints[pints.length - 1].value.length ? pints[pints.length - 2].value.length : 0;
    const small = nf().formatToParts(1234).some((q) => q.type === "group");
    const five = nf().formatToParts(12345).some((q) => q.type === "group");
    const pattern = (o, value) => nf(o).formatToParts(value).map((q) => (q.type === "integer" ? "#" : q.value)).join("");
    out[key] = [
      group ? group.value : "",
      decimal ? decimal.value : ".",
      zero,
      small ? 0 : (five ? 1 : 2),
      second,
      psecond,
      pattern({}, -5),
      pattern({style: "percent"}, 0.05),
      pattern({style: "percent"}, -0.05),
    ];
  }
  return out;
}

let data;
if (process.env.PLAYWRIGHT_DIR && !process.argv.includes("--node")) {
  const pw = createRequire(path.join(process.env.PLAYWRIGHT_DIR, "x.js"))("playwright");
  // headless: nothing is drawn, only Intl is asked (pb proc browser-headless).
  const launch = {mode: "plain", headless: true, args: [], pw};
  if (fs.existsSync(chromeExecutable())) {
    launch.executablePath = chromeExecutable();
  }
  const browser = await launchChrome(launch);
  const page = await (await browser.newContext()).newPage();
  data = await page.evaluate(new Function("args", generate.toString() + "; return generate(args[0], args[1]);"), [languages, regions]);
  console.error("generated in Chrome " + browser.version());
  await browser.close();
} else {
  data = generate(languages, regions);
  console.error("generated in Node's ICU " + process.versions.icu);
}

const esc = (s) => '"' + [...s].map((ch) => {
  const c = ch.codePointAt(0);
  if (ch === '"' || ch === "\\") {
    return "\\" + ch;
  }
  return c < 128 ? ch : (c > 0xffff ? "\\U" + c.toString(16).padStart(8, "0") : "\\u" + c.toString(16).padStart(4, "0"));
}).join("") + '"';
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const lines = [];
lines.push("#pragma once");
lines.push("");
lines.push("// Generated by modules/html_ui/tools/gen_number_data.mjs from " + (process.env.PLAYWRIGHT_DIR && !process.argv.includes("--node") ? "Chrome's Intl" : "ICU " + process.versions.icu) + ". Do not edit.");
lines.push("// Per locale: the group and decimal separator, the code point of the digit zero, how 1234 is grouped (0 as 1,234, 1 as 12,345 only,");
lines.push("// 2 never), the size of the second group (0: as the first) of a number and of a percentage, and the patterns of a negative number and of a positive and a negative");
lines.push("// percentage, # standing for the number. A locale is listed only where it differs from its language.");
lines.push("struct NumberLocaleData {");
lines.push("\tconst char *key;");
lines.push("\tconst char *group;");
lines.push("\tconst char *decimal;");
lines.push("\tuint32_t zero;");
lines.push("\tuint8_t min_group; // 0: 1234 is grouped, 1: not (CLDR minimumGroupingDigits 2), 2: never");
lines.push("\tuint8_t second; // 2: Indian grouping");
lines.push("\tuint8_t percent_second; // the same, in a percentage (Bengali, Marathi, Telugu and Malayalam group those by threes)");
lines.push("\tconst char *negative;");
lines.push("\tconst char *percent;");
lines.push("\tconst char *negative_percent;");
lines.push("};");
lines.push("static const NumberLocaleData number_locale_data[] = {");
for (const loc of [...languages, ...regions]) {
  const e = data[loc];
  if (!e) {
    continue;
  }
  const lang = loc.split("-")[0];
  if (loc !== lang && data[lang] && same(e, data[lang])) {
    continue;
  }
  lines.push("\t{ " + esc(loc.toLowerCase().replace(/-/g, "_")) + ", " + esc(e[0]) + ", " + esc(e[1]) + ", " + e[2] + ", " + e[3] + ", " + e[4] + ", " + e[5] + ", " + esc(e[6]) + ", " + esc(e[7]) + ", " + esc(e[8]) + " },");
}
lines.push("};");
process.stdout.write(lines.join("\n") + "\n");
