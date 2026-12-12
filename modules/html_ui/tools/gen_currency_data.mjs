// Generates view/html_locale_currency_data.h: how Intl.NumberFormat writes a currency, for the locales html_ui knows. Run in Chrome (the
// data html_ui is held to; Node's ICU differs in a few places), through Playwright:
//   PLAYWRIGHT_DIR=<a node_modules with playwright> node modules/html_ui/tools/gen_currency_data.mjs > modules/html_ui/view/html_locale_currency_data.h
// Without PLAYWRIGHT_DIR (or with --node) it uses the Intl of the Node that runs it.
//
// Per locale: the pattern of an amount in each style (symbol, narrow, code, name, accounting), positive and negative, as a template with
// {s} for the currency's symbol or name and {n} for the number (its absolute value; the sign stays in the template, where the locale
// puts it); and the symbol and narrow symbol of every currency. Per language: the name of every currency in each plural form. A locale whose
// data is the same as its language's is left out (the lookup falls back to the language).
import fs from "node:fs";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {chromeExecutable, launchChrome} from "../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const src = fs.readFileSync(path.join(HERE, "..", "view", "html_locale_format.cpp"), "utf8");
const codes = [...src.matchAll(/^\s*\{ "([A-Z]{3})", /gm)].map((m) => m[1]);
const languages = ["en", "de", "fr", "es", "it", "pt", "nl", "ru", "ja", "zh", "ko", "pl", "sv", "tr", "cs", "uk", "hi", "id", "vi", "th", "da", "fi", "nb", "he", "ar", "el", "hu"];
const regions = ["en-GB", "en-CA", "en-AU", "en-IN", "en-NZ", "de-AT", "de-CH", "fr-CA", "fr-CH", "fr-BE", "es-MX", "es-AR", "es-US", "es-CO", "es-CL", "it-CH", "pt-PT", "nl-BE", "zh-TW", "zh-HK", "pt-BR", "de-DE", "fr-FR", "es-ES", "ja-JP", "zh-CN", "ko-KR", "en-US", "sv-SE", "it-IT", "ru-RU", "pl-PL", "tr-TR", "nl-NL", "hi-IN", "ar-SA", "ar-EG", "he-IL", "da-DK", "fi-FI", "nb-NO", "cs-CZ", "uk-UA", "id-ID", "vi-VN", "th-TH", "el-GR", "hu-HU"];
const styles = ["symbol", "narrow", "code", "name", "accounting"];

// The page-side generator (a function body evaluated in the browser, or here).
function generate(codes, languages, regions) {
  const styles = ["symbol", "narrow", "code", "name", "accounting"];
  const disp = {symbol: "symbol", narrow: "narrowSymbol", code: "code", name: "name", accounting: "symbol"};
  const nf = (loc, cur, style, extra) => new Intl.NumberFormat(loc, Object.assign({style: "currency", currency: cur, currencyDisplay: disp[style], currencySign: style === "accounting" ? "accounting" : "standard"}, extra || {}));
  const NUM = new Set(["integer", "group", "decimal", "fraction"]);
  // The pattern is read off an amount in the narrow symbol (one currency sign, so none of the space a letter symbol gets between it and the
  // number, which is the locale's currencySpacing and which html_ui applies by the symbol it has).
  const template = (loc, style, value) => {
    const display = style === "name" ? "name" : "narrowSymbol";
    const parts = new Intl.NumberFormat(loc, {style: "currency", currency: "USD", currencyDisplay: display, currencySign: style === "accounting" ? "accounting" : "standard"}).formatToParts(value);
    const last = parts.map((q) => q.type).lastIndexOf("currency");
    let out = "", number = false;
    parts.forEach((p, i) => {
      if (NUM.has(p.type)) { if (!number) { out += "{n}"; number = true; } return; }
      // A name pattern that also writes the symbol (Turkish): {y} is the symbol, {s} the name.
      out += p.type === "currency" ? (i === last ? "{s}" : "{y}") : p.value;
    });
    return out;
  };
  // The separators the locale writes a currency amount with.
  const numbers = (loc) => {
    const parts = nf(loc, "USD", "symbol").formatToParts(1234567.89);
    const group = parts.find((q) => q.type === "group");
    const decimal = parts.find((q) => q.type === "decimal");
    const ints = parts.filter((q) => q.type === "integer");
    const small = nf(loc, "USD", "symbol").formatToParts(1234);
    return [group ? group.value : "", decimal ? decimal.value : ".", small.some((q) => q.type === "group") ? 0 : 1, ints.length >= 3 && ints[ints.length - 2].value.length === 2 ? 1 : 0];
  };
  const currencyPart = (loc, cur, style, value) => {
    const parts = nf(loc, cur, style).formatToParts(value);
    const p = parts.filter((q) => q.type === "currency").pop(); // (a name pattern may write the symbol too, before the name)
    return p ? p.value : cur;
  };
  const data = {locales: {}, names: {}};
  for (const loc of [...languages, ...regions]) {
    const e = {pos: [], neg: [], sym: [], num: numbers(loc)};
    for (const st of styles) { e.pos.push(template(loc, st, 1234.5)); e.neg.push(template(loc, st, -1234.5)); }
    for (const c of codes) e.sym.push([currencyPart(loc, c, "symbol", 1234.5), currencyPart(loc, c, "narrow", 1234.5)]);
    data.locales[loc] = e;
  }
  const candidates = {one: [1], few: [2, 3, 4, 22, 23], many: [5, 11, 12, 25, 100], other: [1000, 1.5, 3.5, 2, 5]};
  for (const lang of [...languages, ...regions]) {
    const cats = new Intl.PluralRules(lang).resolvedOptions().pluralCategories;
    if (cats.includes("zero") || cats.includes("two")) continue; // html_ui's plural forms are one, few, many and other
    const names = [];
    for (const c of codes) {
      const digits = new Intl.NumberFormat(lang, {style: "currency", currency: c}).resolvedOptions().maximumFractionDigits;
      const pr = new Intl.PluralRules(lang, {minimumFractionDigits: digits, maximumFractionDigits: digits});
      const forms = [];
      for (const form of ["one", "few", "many", "other"]) {
        const v = candidates[form].find((x) => pr.select(x) === form);
        forms.push(v === undefined ? null : currencyPart(lang, c, "name", v));
      }
      names.push(forms);
    }
    data.names[lang] = names;
  }
  return data;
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
  data = await page.evaluate(new Function("args", generate.toString() + "; return generate(args[0], args[1], args[2]);"), [codes, languages, regions]);
  console.error("generated in Chrome " + browser.version());
  await browser.close();
} else {
  data = generate(codes, languages, regions);
  console.error("generated in Node's ICU " + process.versions.icu);
}

const esc = (s) => s === null || s === undefined ? "nullptr" : '"' + [...s].map((ch) => { const c = ch.codePointAt(0); return c < 128 && ch !== '"' && ch !== "\\" ? ch : (ch === '"' || ch === "\\" ? "\\" + ch : "\\u" + (c > 0xffff ? c.toString(16).padStart(8, "0") : c.toString(16).padStart(4, "0"))); }).join("") + '"';
// "\u" escapes in a narrow string literal are UTF-8 encoded by the compiler; write them as `u8`-free universal-character-names.
const lines = [];
lines.push("// Generated by modules/html_ui/tools/gen_currency_data.mjs from " + (process.env.PLAYWRIGHT_DIR && !process.argv.includes("--node") ? "Chrome's Intl" : "ICU " + process.versions.icu) + ". Do not edit.");
lines.push("// Per locale: the pattern of an amount ({s} the symbol or name, {n} the absolute number) in the styles symbol, narrow, code, name and");
lines.push("// accounting, positive and negative, then each currency's symbol and narrow symbol, in the order of the currencies table. Per language:");
lines.push("// the name of each currency in the plural forms one, few, many and other (a locale only where its names differ from its language's).");
lines.push("static const int cur_data_count = " + codes.length + ";");
lines.push("static const char *const cur_data_codes[] = { " + codes.map(esc).join(", ") + " };");
lines.push("struct CurLocaleData {\n\tconst char *key;\n\tconst char *group; // separators of a currency amount\n\tconst char *decimal;\n\tbool min_group_2; // 1234 is not grouped\n\tbool indian; // 12,34,567\n\tconst char *pos[5];\n\tconst char *neg[5];\n\tconst char *sym[" + codes.length + "][2];\n};");
lines.push("struct CurNameData {\n\tconst char *key;\n\tconst char *forms[" + codes.length + "][4];\n};");
lines.push("static const CurLocaleData cur_locale_data[] = {");
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const emitted = [];
for (const loc of [...languages, ...regions]) {
  const e = data.locales[loc];
  const lang = loc.split("-")[0];
  if (loc !== lang && languages.includes(lang) && same(e, data.locales[lang])) continue;
  emitted.push(loc);
  lines.push("\t{ " + esc(loc.toLowerCase().replace("-", "_")) + ", " + esc(e.num[0]) + ", " + esc(e.num[1]) + ", " + (e.num[2] ? "true" : "false") + ", " + (e.num[3] ? "true" : "false") + ",\n\t\t\t{ " + e.pos.map(esc).join(", ") + " },\n\t\t\t{ " + e.neg.map(esc).join(", ") + " },\n\t\t\t{ " + e.sym.map((s) => "{ " + esc(s[0]) + ", " + esc(s[1]) + " }").join(", ") + " } },");
}
lines.push("};");
lines.push("static const CurNameData cur_name_data[] = {");
for (const lang of [...languages, ...regions]) {
  if (!data.names[lang]) continue;
  const base = lang.split("-")[0];
  if (lang !== base && data.names[base] && same(data.names[lang], data.names[base])) continue; // the language's will do
  lines.push("\t{ " + esc(lang.toLowerCase().replace("-", "_")) + ",\n\t\t\t{ " + data.names[lang].map((f) => "{ " + f.map(esc).join(", ") + " }").join(", ") + " } },");
}
lines.push("};");
console.log(lines.join("\n"));
console.error(emitted.length + " locales, " + languages.length + " languages, " + codes.length + " currencies");
