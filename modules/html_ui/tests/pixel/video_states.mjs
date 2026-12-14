// <video controls> in its states in Chrome (the twin page of fixtures/video_controls.html, mp4 for the ogv), 400x300, dsf 1:
// results/video/<state>_chrome.png, the same walk as video_states.gd, and with --video a recording of the movie walk (webm).
//   node video_states.mjs [--video out_dir]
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
const video = process.argv.includes("--video") ? path.resolve(process.argv[process.argv.indexOf("--video") + 1]) : "";
const outDir = path.join(HERE, "results", "video");
fs.mkdirSync(outDir, {recursive: true});
const args = ["--hide-scrollbars", "--mute-audio", "--disable-lcd-text", "--font-render-hinting=none", "--force-device-scale-factor=1", "--autoplay-policy=no-user-gesture-required"];
const exe = chromeExecutable();
const browser = fs.existsSync(exe) ? await launchChrome({mode: "plain", headless: true, args, pw, executablePath: exe}) : await launchChrome({mode: "plain", headless: true, args, pw});
const ctx = await browser.newContext({viewport: {width: 400, height: 300}, deviceScaleFactor: 1, ...(video ? {recordVideo: {dir: video, size: {width: 400, height: 300}}} : {})});
const page = await ctx.newPage();
await page.goto(`http://127.0.0.1:${server.address().port}/fixtures/chrome_twins/video_controls.html`, {waitUntil: "load"});
await page.evaluate(() => new Promise((r) => { const v = document.querySelector("video"); v.readyState >= 2 ? r() : v.addEventListener("loadeddata", r, {once: true}); }));
await page.waitForTimeout(900);
const wait = (s) => page.waitForTimeout(s * 1000);
async function shot(name) {
	await wait(0.15);
	await page.screenshot({path: path.join(outDir, name + "_chrome.png")});
	console.log("  chrome: " + name);
}
async function click(x, y) {
	await page.mouse.move(x, y);
	await wait(0.1);
	await page.mouse.down();
	await wait(0.1);
	await page.mouse.up();
	await wait(0.1);
}
if (video) {
	await page.mouse.move(60, 100);
	await wait(0.8);
	await page.mouse.move(34, 142);
	await wait(0.7);
	await click(34, 142);
	await wait(1.5);
	await page.mouse.move(100, 168);
	await wait(0.5);
	await page.mouse.down();
	for (let x = 100; x < 260; x += 8) {
		await page.mouse.move(x, 168);
		await wait(0.066);
	}
	await page.mouse.up();
	await wait(0.8);
	await page.mouse.move(210, 142);
	await wait(0.8);
	await page.mouse.move(160, 142);
	await page.mouse.down();
	for (let x = 160; x > 134; x -= 4) {
		await page.mouse.move(x, 142);
		await wait(0.066);
	}
	await page.mouse.up();
	await wait(0.8);
	await click(212, 142);
	await wait(0.8);
	await click(212, 142);
	await wait(0.6);
	await click(34, 142);
	await wait(1.0);
	await page.mouse.move(380, 280);
	await wait(3.5);
	await page.mouse.move(100, 90);
	await wait(1.0);
} else {
	await shot("rest");
	await page.mouse.move(34, 142);
	await wait(0.4);
	await shot("hover_play");
	await page.mouse.move(210, 142);
	await wait(0.6);
	await shot("hover_volume");
	await page.mouse.move(100, 168);
	await wait(0.4);
	await shot("hover_timeline");
	await click(100, 168);
	await shot("scrubbed");
	await click(34, 142);
	await wait(1.2);
	await shot("playing");
	await wait(3.0);
	await shot("playing_hidden");
	await page.mouse.move(60, 100);
	await wait(0.3);
	await click(210, 142);
	await page.mouse.move(60, 100);
	await wait(0.8);
	await shot("muted");
}
await ctx.close();
await browser.close();
server.close();
