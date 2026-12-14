// Generates view/html_locale_currency_data.h: how Intl.NumberFormat writes a currency, for the locales html_ui knows. Run in Chrome (the
// data html_ui is held to; Node's ICU differs in a few places), through Playwright:
//   PLAYWRIGHT_DIR=<a node_modules with playwright> node modules/html_ui/tools/gen_currency_data.mjs > modules/html_ui/view/html_locale_currency_data.h
// Without PLAYWRIGHT_DIR (or with --node) it uses the Intl of the Node that runs it.
//
// Per locale: the pattern of an amount in each style (symbol, narrow, code, name, accounting), positive and negative, as a template with
// {s} for the currency's symbol or name and {n} for the number (its absolute value; the sign stays in the template, where the locale
// puts it); and the symbol and narrow symbol of every currency. Per language: the name of every currency in each plural form (Arabic and Hebrew also have two and zero). A locale whose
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
  // The pattern is read off a currency whose symbol has no letter in it ("$", "\u20ac"), so a gap the pattern shows between the number and the symbol
  // is the pattern's own and not CLDR's currencySpacing, which html_ui applies by the symbol it has.
  const neutral = (loc) => codes.find((c) => /^[^\p{L}\p{N}]+$/u.test(new Intl.NumberFormat(loc, {style: "currency", currency: c, currencyDisplay: "narrowSymbol"}).formatToParts(1234.5).find((q) => q.type === "currency").value)) || "USD";
  const template = (loc, style, value, cur) => {
    const display = style === "name" ? "name" : "narrowSymbol";
    const parts = new Intl.NumberFormat(loc, {style: "currency", currency: cur || neutral(loc), currencyDisplay: display, currencySign: style === "accounting" ? "accounting" : "standard"}).formatToParts(value);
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
    const indian = (sign) => {
      const big = new Intl.NumberFormat(loc, {style: "currency", currency: "USD", currencySign: sign}).formatToParts(12345678.9).filter((q) => q.type === "integer");
      return big.length >= 3 && big[big.length - 2].value.length === 2 ? 1 : 0;
    };
    // (ICU's en-IN accounting pattern has no secondary grouping: 1,000,000 where the standard one writes 10,00,000.)
    return [group ? group.value : "", decimal ? decimal.value : ".", small.some((q) => q.type === "group") ? 0 : 1, indian("standard"), indian("accounting")];
  };
  // Currencies whose negative accounting amount is written as the standard one is (Turkish lira in tr: "-\u20ba1.234,50", not "(\u20ba1.234,50)"), as a bit mask.
  const plainAccounting = (loc) => {
    let mask = 0n;
    codes.forEach((c, i) => {
      if (nf(loc, c, "accounting").format(-1234.5) === nf(loc, c, "symbol").format(-1234.5)) mask |= 1n << BigInt(i);
    });
    return mask;
  };
  // Which currencies a name-style amount also writes the symbol of (Turkish: "$1,00 ABD doları", but "1,00 Euro" in plain tr), as a bit mask.
  const nameSymbols = (loc) => {
    let mask = 0n;
    codes.forEach((c, i) => {
      if (nf(loc, c, "name").formatToParts(1234.5).filter((q) => q.type === "currency").length > 1) mask |= 1n << BigInt(i);
    });
    return mask;
  };
  // The bidi marks that stand right around a currency in an amount (at the end of the literal before it, at the start of the one after it).
  const marksAround = (parts, index) => {
    const before = index > 0 && parts[index - 1].type === "literal" ? (parts[index - 1].value.match(/[\u200e\u200f\u061c]+$/) || [""])[0] : "";
    const after = index + 1 < parts.length && parts[index + 1].type === "literal" ? (parts[index + 1].value.match(/^[\u200e\u200f\u061c]+/) || [""])[0] : "";
    return [before, after];
  };
  const currencyPart = (loc, cur, style, value) => {
    const parts = nf(loc, cur, style).formatToParts(value);
    const index = parts.map((q) => q.type).lastIndexOf("currency"); // (a name pattern may write the symbol too, before the name)
    if (index < 0) return cur;
    if (style === "name") return parts[index].value;
    // A Latin symbol among Hebrew or Arabic text is wrapped in marks that the pattern (read off a neutral symbol) does not have: those are the symbol's.
    const base = nf(loc, neutral(loc), style).formatToParts(value);
    const [b0, a0] = marksAround(base, base.map((q) => q.type).lastIndexOf("currency"));
    const [b1, a1] = marksAround(parts, index);
    let k = 0;
    while (k < b0.length && k < b1.length && b0[k] === b1[k]) k++;
    return b1.slice(k) + parts[index].value + (a1.startsWith(a0) ? a1.slice(a0.length) : a1);
  };
  const data = {locales: {}, names: {}};
  for (const loc of [...languages, ...regions]) {
    const e = {pos: [], neg: [], sym: [], num: numbers(loc), mask: String(nameSymbols(loc)), plain: String(plainAccounting(loc))};
    const withSymbol = codes.find((c) => nf(loc, c, "name").formatToParts(1234.5).filter((q) => q.type === "currency").length > 1);
    for (const st of styles) { const cur = st === "name" ? withSymbol : undefined; e.pos.push(template(loc, st, 1234.5, cur)); e.neg.push(template(loc, st, -1234.5, cur)); }
    for (const c of codes) e.sym.push([currencyPart(loc, c, "symbol", 1234.5), currencyPart(loc, c, "narrow", 1234.5)]);
    data.locales[loc] = e;
  }
  // one, few, many and other, then two and zero (only Arabic and Hebrew have them), in that order.
  const candidates = {one: [1, 0, 0.5], few: [2, 3, 4, 22, 23], many: [5, 11, 12, 25, 100], other: [1000, 1.5, 3.5, 2, 5], two: [2], zero: [0]};
  const formNames = ["one", "few", "many", "other", "two", "zero"];
  for (const lang of [...languages, ...regions]) {
    const names = [];
    for (const c of codes) {
      const digits = new Intl.NumberFormat(lang, {style: "currency", currency: c}).resolvedOptions().maximumFractionDigits;
      const pr = new Intl.PluralRules(lang, {minimumFractionDigits: digits, maximumFractionDigits: digits});
      const forms = [];
      for (const form of formNames) {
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
lines.push("struct CurLocaleData {\n\tconst char *key;\n\tconst char *group; // separators of a currency amount\n\tconst char *decimal;\n\tbool min_group_2; // 1234 is not grouped\n\tbool indian; // 12,34,567\n\tbool indian_accounting; // (ICU writes en-IN's accounting amounts without it)\n\tunsigned long long name_symbols; // bit per currency: its name-style amount also writes its symbol (Turkish)\n\tunsigned long long plain_accounting; // bit per currency: a negative accounting amount has no parentheses (tr's lira)\n\tconst char *pos[5];\n\tconst char *neg[5];\n\tconst char *sym[" + codes.length + "][2];\n};");
lines.push("struct CurNameData {\n\tconst char *key;\n\tconst char *forms[" + codes.length + "][4];\n};");
lines.push("struct CurNameExtra {\n\tconst char *key;\n\tconst char *forms[" + codes.length + "][2]; // two, zero\n};");
lines.push("static const CurLocaleData cur_locale_data[] = {");
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const emitted = [];
for (const loc of [...languages, ...regions]) {
  const e = data.locales[loc];
  const lang = loc.split("-")[0];
  if (loc !== lang && languages.includes(lang) && same(e, data.locales[lang])) continue;
  emitted.push(loc);
  lines.push("\t{ " + esc(loc.toLowerCase().replace("-", "_")) + ", " + esc(e.num[0]) + ", " + esc(e.num[1]) + ", " + (e.num[2] ? "true" : "false") + ", " + (e.num[3] ? "true" : "false") + ", " + (e.num[4] ? "true" : "false") + ", " + e.mask + "ull, " + e.plain + "ull" + ",\n\t\t\t{ " + e.pos.map(esc).join(", ") + " },\n\t\t\t{ " + e.neg.map(esc).join(", ") + " },\n\t\t\t{ " + e.sym.map((s) => "{ " + esc(s[0]) + ", " + esc(s[1]) + " }").join(", ") + " } },");
}
lines.push("};");
lines.push("static const CurNameData cur_name_data[] = {");
for (const lang of [...languages, ...regions]) {
  if (!data.names[lang]) continue;
  const base = lang.split("-")[0];
  if (lang !== base && data.names[base] && same(data.names[lang], data.names[base])) continue; // the language's will do
  lines.push("\t{ " + esc(lang.toLowerCase().replace("-", "_")) + ",\n\t\t\t{ " + data.names[lang].map((f) => "{ " + f.slice(0, 4).map(esc).join(", ") + " }").join(", ") + " } },");
}
lines.push("};");
lines.push("static const CurNameExtra cur_name_extra[] = {");
for (const lang of [...languages, ...regions]) {
  if (!data.names[lang] || !data.names[lang].some((f) => f[4] !== null || f[5] !== null)) continue;
  const base = lang.split("-")[0];
  if (lang !== base && data.names[base] && same(data.names[lang], data.names[base])) continue;
  lines.push("\t{ " + esc(lang.toLowerCase().replace("-", "_")) + ",\n\t\t\t{ " + data.names[lang].map((f) => "{ " + esc(f[4]) + ", " + esc(f[5]) + " }").join(", ") + " } },");
}
lines.push("};");
console.log(lines.join("\n"));
console.error(emitted.length + " locales, " + languages.length + " languages, " + codes.length + " currencies");
