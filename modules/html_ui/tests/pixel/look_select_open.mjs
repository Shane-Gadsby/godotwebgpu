// Look hand-off, Chrome half: look/<page>.html with the picker of #s1 opened by a click and the pointer over #c1 (the third option),
// as look_select_open.gd does it for HtmlView. results/look/<page>_chrome.png
//   node look_select_open.mjs select_base_default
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
const args = ["--hide-scrollbars", "--mute-audio", "--force-device-scale-factor=1", "--font-render-hinting=none"];
const exe = chromeExecutable();
const browser = await launchChrome({mode: "plain", headless: true, args, pw, ...(fs.existsSync(exe) ? {executablePath: exe} : {})});
const name = process.argv[2] || "select_base_default";
const page = await (await browser.newContext({viewport: {width: 800, height: 600}, deviceScaleFactor: 1})).newPage();
fs.mkdirSync(path.join(HERE, "results", "look"), {recursive: true});
await page.goto(`http://127.0.0.1:${server.address().port}/look/${name}.html`, {waitUntil: "load"});
await page.evaluate(() => Promise.all([...document.fonts].map((f) => f.load())));
await page.evaluate(() => document.fonts.ready);
// A <select> keeps the layout it had before a web font arrived (task 309): lay each out again.
await page.evaluate(() => {
	for (const s of document.querySelectorAll("select")) {
		s.style.display = "none";
		s.getBoundingClientRect();
		s.style.display = "";
	}
});
const centre = async (sel) => page.evaluate((s) => { const r = document.querySelector(s).getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; }, sel);
const [x, y] = await centre("#s1");
await page.mouse.click(x, y);
await page.waitForTimeout(300);
const [hx, hy] = await centre("#c1");
await page.mouse.move(hx, hy);
await page.waitForTimeout(300);
const out = `${name}_chrome.png`;
await page.screenshot({path: path.join(HERE, "results", "look", out), clip: {x: 0, y: 0, width: 800, height: 600}});
console.log(`look_select_open: results/look/${out}`);
await browser.close();
server.close();
