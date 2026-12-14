// Look hand-off, Chrome half: a screenshot of look/game_ui.html at 800x600 (what Chrome makes of it: the -godot-* properties are
// unknown to it, so the StyleBox panels and the glow button come out plain). results/look/chrome.png
//
//   node look_chrome.mjs [page ...]      other pages of look/ (fx_frosted_hud, fx_dropshadow_icons, fx_blend_sampler: filter,
//                                        backdrop-filter and mix-blend-mode, which Chrome draws the same way): results/look/<page>_chrome.png
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {chromeExecutable, launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const cands = [process.env.PLAYWRIGHT_DIR, path.join(HERE, "node_modules")].filter(Boolean);
try {
	const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
	const mainRoot = path.dirname(path.resolve(HERE, common));
	for (const d of fs.readdirSync(path.join(mainRoot, "webgpu_tests"))) {
		cands.push(path.join(mainRoot, "webgpu_tests", d, "node_modules"));
	}
} catch (e) {}
const pwDir = cands.find((c) => fs.existsSync(path.join(c, "playwright", "package.json")));
if (!pwDir) {
	throw new Error("Playwright not found; set PLAYWRIGHT_DIR");
}
const pw = createRequire(path.join(pwDir, "x.js"))("playwright");
const types = {".html": "text/html", ".woff2": "font/woff2", ".png": "image/png"};
const server = http.createServer((req, res) => {
	const file = path.join(HERE, decodeURIComponent(new URL(req.url, "http://x").pathname));
	if (!file.startsWith(HERE) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, {"content-type": types[path.extname(file)] || "application/octet-stream"});
	fs.createReadStream(file).pipe(res);
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const args = ["--hide-scrollbars", "--mute-audio", "--force-device-scale-factor=1", "--font-render-hinting=none", "--lang=en-US"];
if (process.env.CHROME_EXPERIMENTAL) {
	args.push("--enable-experimental-web-platform-features"); // Chrome 159 has text-transform: full-width and full-size-kana behind this
}
const exe = chromeExecutable();
const browser = await launchChrome({mode: "plain", headless: true, args, pw, ...(fs.existsSync(exe) ? {executablePath: exe} : {})});
const pages = process.argv.slice(2).length ? process.argv.slice(2) : ["game_ui"];
const page = await (await browser.newContext({viewport: {width: 800, height: 600}, deviceScaleFactor: 1})).newPage();
fs.mkdirSync(path.join(HERE, "results", "look"), {recursive: true});
for (const name of pages) {
	await page.goto(`http://127.0.0.1:${server.address().port}/look/${name}.html`, {waitUntil: "load"});
	await page.evaluate(() => Promise.all([...document.fonts].map((f) => f.load())));
	await page.evaluate(() => document.fonts.ready);
	const out = name === "game_ui" ? "chrome.png" : `${name}_chrome.png`;
	await page.screenshot({path: path.join(HERE, "results", "look", out), clip: {x: 0, y: 0, width: 800, height: 600}});
	console.log(`look_chrome: results/look/${out}`);
}
await browser.close();
server.close();
