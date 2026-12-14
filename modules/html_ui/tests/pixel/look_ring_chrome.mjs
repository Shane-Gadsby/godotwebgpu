// Focus ring in forced colours, Chrome's half (see look_ring.gd): look/forced_ring.html at 400x200 with forced-colors: active, once
// without focus and then with each focusable focused by Tab.   node look_ring_chrome.mjs <out dir> [light|dark]
// Headless Chrome is right (pb proc browser-headless): a raster of a 2D page, nothing the GPU decides. Its forced-colours palette is
// its own emulation (Highlight is a translucent dark blue), not the Windows high contrast theme the engine's palette follows, so
// look_ring_compare.py compares where the ring is and how wide, not its exact colour.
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
const out = process.argv[2] || "/tmp";
const scheme = process.argv[3] || "light";
fs.mkdirSync(out, {recursive: true});
const server = http.createServer((req, res) => {
	const file = path.join(HERE, decodeURIComponent(new URL(req.url, "http://x").pathname));
	if (!file.startsWith(HERE) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, {"content-type": "text/html"});
	fs.createReadStream(file).pipe(res);
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const args = ["--hide-scrollbars", "--mute-audio", "--force-device-scale-factor=1", "--font-render-hinting=none"];
const exe = chromeExecutable();
const browser = await launchChrome({mode: "plain", headless: true, args, pw, ...(fs.existsSync(exe) ? {executablePath: exe} : {})});
const context = await browser.newContext({viewport: {width: 400, height: 200}, deviceScaleFactor: 1, forcedColors: "active", colorScheme: scheme});
const page = await context.newPage();
await page.goto(`http://127.0.0.1:${server.address().port}/look/forced_ring.html`, {waitUntil: "load"});
await page.screenshot({path: path.join(out, `chrome_${scheme}_0.png`)});
for (let n = 1; n <= 8; n++) {
	await page.keyboard.press("Tab");
	await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r))));
	await page.screenshot({path: path.join(out, `chrome_${scheme}_${n}.png`)});
}
console.error("Chrome", browser.version());
await browser.close();
server.close();
