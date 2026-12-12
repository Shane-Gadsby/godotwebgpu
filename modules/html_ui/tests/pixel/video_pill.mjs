// The volume pill of <video controls> in Chrome, the walk of video_pill.gd, as a recording (webm; re-encode it to H.264 for the board).
//   node video_pill.mjs <out_dir>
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
const types = {".html": "text/html", ".woff2": "font/woff2", ".png": "image/png", ".mp4": "video/mp4"};
const server = http.createServer((req, res) => {
	const file = path.join(HERE, decodeURIComponent(new URL(req.url, "http://x").pathname));
	if (!file.startsWith(HERE) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) {
		res.writeHead(404);
		res.end();
		return;
	}
	const size = fs.statSync(file).size;
	const range = /^bytes=(\d+)-(\d*)$/.exec(req.headers.range || "");
	const type = types[path.extname(file)] || "application/octet-stream";
	if (range) {
		const start = +range[1];
		const end = range[2] ? +range[2] : size - 1;
		res.writeHead(206, {"content-type": type, "content-range": `bytes ${start}-${end}/${size}`, "accept-ranges": "bytes", "content-length": end - start + 1});
		fs.createReadStream(file, {start, end}).pipe(res);
		return;
	}
	res.writeHead(200, {"content-type": type, "accept-ranges": "bytes", "content-length": size});
	fs.createReadStream(file).pipe(res);
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const outDir = path.resolve(process.argv[2] || path.join(HERE, "results", "video"));
fs.mkdirSync(outDir, {recursive: true});
const args = ["--hide-scrollbars", "--mute-audio", "--disable-lcd-text", "--font-render-hinting=none", "--force-device-scale-factor=1", "--autoplay-policy=no-user-gesture-required"];
const exe = chromeExecutable();
const browser = fs.existsSync(exe) ? await launchChrome({mode: "plain", headless: true, args, pw, executablePath: exe}) : await launchChrome({mode: "plain", headless: true, args, pw});
const ctx = await browser.newContext({viewport: {width: 400, height: 300}, deviceScaleFactor: 1, recordVideo: {dir: outDir, size: {width: 400, height: 300}}});
const page = await ctx.newPage();
await page.goto(`http://127.0.0.1:${server.address().port}/fixtures/chrome_twins/video_controls.html`, {waitUntil: "load"});
await page.evaluate(() => new Promise((r) => { const v = document.querySelector("video"); v.readyState >= 2 ? r() : v.addEventListener("loadeddata", r, {once: true}); }));
await page.waitForTimeout(900);
const wait = (s) => page.waitForTimeout(s * 1000);
await wait(1.0);
await page.mouse.move(60, 100);
await wait(0.8);
await page.mouse.move(210, 142);
await wait(1.4);
await page.mouse.move(60, 100);
await wait(1.2);
await page.mouse.move(210, 142);
await wait(1.0);
await page.mouse.move(160, 142);
await wait(0.3);
await page.mouse.down();
await page.mouse.move(160, 40);
await wait(0.3);
await page.mouse.up();
await wait(2.0);
await page.mouse.move(360, 250);
await wait(0.3);
await page.mouse.move(60, 100);
await page.mouse.down();
await page.mouse.up();
await wait(1.2);
await ctx.close();
await browser.close();
server.close();
