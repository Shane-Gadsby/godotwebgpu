// Regenerates the data of ../test_html_ui_counter_style_chrome.h: the marker text real Chrome gives each predefined counter style.
//
//   node chrome_markers.mjs            (PLAYWRIGHT_DIR=<node_modules with playwright> if it is not found by itself)
//
// A list item with `value=N` per value, one <ol> per style, read from the accessibility tree's ListMarker nodes (Chrome draws the
// marker as a pseudo-element no script can read). Headless Chrome is right here: nothing is rendered by the GPU.
import fs from "node:fs";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const HEADER = path.join(HERE, "..", "test_html_ui_counter_style_chrome.h");

function findPlaywright() {
	const cands = [process.env.PLAYWRIGHT_DIR];
	const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
	const roots = [execFileSync("git", ["rev-parse", "--show-toplevel"], {cwd: HERE, encoding: "utf8"}).trim(), path.dirname(path.resolve(HERE, common))];
	for (const r of roots) {
		const t = path.join(r, "webgpu_tests");
		if (fs.existsSync(t)) {
			for (const d of fs.readdirSync(t)) cands.push(path.join(t, d, "node_modules"));
		}
	}
	for (const c of cands) {
		if (c && fs.existsSync(path.join(c, "playwright", "package.json"))) return c;
	}
	throw new Error("Playwright not found: set PLAYWRIGHT_DIR to a node_modules folder that holds it");
}

const names = `decimal decimal-leading-zero arabic-indic armenian upper-armenian lower-armenian bengali cambodian khmer cjk-decimal devanagari georgian gujarati gurmukhi hebrew kannada lao malayalam mongolian myanmar oriya persian lower-roman upper-roman tamil telugu thai tibetan lower-alpha lower-latin upper-alpha upper-latin lower-greek hiragana hiragana-iroha katakana katakana-iroha disc circle square disclosure-open disclosure-closed cjk-earthly-branch cjk-heavenly-stem japanese-informal japanese-formal korean-hangul-formal korean-hanja-informal korean-hanja-formal simp-chinese-informal simp-chinese-formal trad-chinese-informal trad-chinese-formal cjk-ideographic ethiopic-numeric ethiopic-halehame ethiopic-halehame-am ethiopic-halehame-ti-er ethiopic-halehame-ti-et hangul hangul-consonant urdu`.split(/\s+/);
const values = [-12345, -12, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 19, 20, 21, 25, 26, 27, 29, 30, 40, 49, 50, 90, 99, 100, 101, 110, 111, 123, 200, 999, 1000, 1001, 1010, 1100, 1234, 2000, 2024, 3999, 4000, 5000, 9999, 10000, 10999, 11000, 19999, 20000, 99999, 123456, 1000000];
// Past the range the specification gives them, these styles go on with algorithms of Chrome's own (a ten-thousands group, "אפס" for 0).
const limited = new Set(["armenian", "upper-armenian", "lower-armenian", "korean-hangul-formal", "korean-hanja-informal", "korean-hanja-formal", "japanese-informal", "japanese-formal", "simp-chinese-informal", "simp-chinese-formal", "trad-chinese-informal", "trad-chinese-formal", "cjk-ideographic"]);
const kept = (name, v) => !(limited.has(name) && Math.abs(v) > 9999) && !(name === "hebrew" && (v === 0 || v > 10999));

const require = createRequire(findPlaywright() + "/");
const {chromium} = require("playwright");
const browser = await chromium.launch({channel: "chrome", headless: true});
const page = await browser.newPage();
await page.setContent("<!DOCTYPE html>" + names.map((n) => `<ol style="list-style-type:${n}">${values.map((v) => `<li value=${v}>x</li>`).join("")}</ol>`).join(""));
const cdp = await page.context().newCDPSession(page);
await cdp.send("Accessibility.enable");
const {nodes} = await cdp.send("Accessibility.getFullAXTree");
const byId = new Map(nodes.map((n) => [n.nodeId, n]));
const markers = [];
(function walk(id) {
	const n = byId.get(id);
	if (!n) return;
	if (n.role?.value === "ListMarker") markers.push(n.name?.value);
	for (const c of n.childIds || []) walk(c);
})(nodes[0].nodeId);
console.error("Chrome", browser.version());
await browser.close();
if (markers.length !== names.length * values.length) throw new Error(`expected ${names.length * values.length} markers, got ${markers.length}`);

const lit = (s) => s.replace(/\\/g, "\\\\").replace(/"/g, '\\"').replace(/\t/g, "\\t").replace(/\n/g, "\\n");
let body = "static const ChromeStyle chrome_styles[] = {\n";
names.forEach((n, i) => {
	const lines = [];
	values.forEach((v, j) => {
		if (kept(n, v)) lines.push(`${v}\t${markers[i * values.length + j]}`);
	});
	body += `\t{ "${n}", "${lit(lines.join("\n"))}" },\n`;
});
body += "};\n";
const src = fs.readFileSync(HEADER, "utf8");
const a = src.indexOf("static const ChromeStyle chrome_styles[] = {");
const b = src.indexOf("};\n", a) + 3;
fs.writeFileSync(HEADER, src.slice(0, a) + body + src.slice(b));
