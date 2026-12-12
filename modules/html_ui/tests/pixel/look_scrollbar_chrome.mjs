// Look hand-off video, Chrome half: plays look/sb_buttons.timeline.json over look/sb_buttons.html in headless Chrome with classic scrollbars
// (no --hide-scrollbars), 400x300, and writes the frames of its screencast (with their times) to <out>.mp4 at 30 fps.
//
//   node look_scrollbar_chrome.mjs <out.mp4>
import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {chromeExecutable, launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const out = path.resolve(process.argv[2] || "sb_chrome.mp4");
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
const timeline = JSON.parse(fs.readFileSync(path.join(HERE, "look", `${process.env.LOOK || "sb_buttons"}.timeline.json`), "utf8"));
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
const exe = chromeExecutable();
const browser = await launchChrome({mode: "plain", headless: true, args: ["--mute-audio", "--force-device-scale-factor=1", "--font-render-hinting=none"], pw, ignoreDefaultArgs: ["--hide-scrollbars"], ...(fs.existsSync(exe) ? {executablePath: exe} : {})});
const ctx = await browser.newContext({viewport: {width: 400, height: 300}, deviceScaleFactor: 1});
const page = await ctx.newPage();
await page.goto(`http://127.0.0.1:${server.address().port}/look/${process.env.LOOK || "sb_buttons"}.html`);
await page.waitForTimeout(300);
const cdp = await ctx.newCDPSession(page);
const frames = [];
cdp.on("Page.screencastFrame", async (f) => {
	frames.push({t: f.metadata.timestamp, data: f.data});
	await cdp.send("Page.screencastFrameAck", {sessionId: f.sessionId}).catch(() => {});
});
await cdp.send("Page.startScreencast", {format: "png", everyNthFrame: 1});
const t0 = Date.now();
let pos = [380, 280];
let down = false;
await page.mouse.move(pos[0], pos[1]);
let move = null;
let next = 0;
const steps = timeline.steps;
while ((Date.now() - t0) / 1000 < timeline.seconds) {
	const t = (Date.now() - t0) / 1000;
	while (next < steps.length && steps[next][0] <= t) {
		const s = steps[next++];
		if (s[1] === "moveto") {
			move = {from: pos, to: [s[2], s[3]], start: s[0], dur: s[4]};
		} else if (s[1] === "down") {
			down = true;
			await page.mouse.down();
		} else {
			down = false;
			await page.mouse.up();
		}
	}
	if (move) {
		const k = Math.min(1, Math.max(0, (t - move.start) / move.dur));
		const np = [move.from[0] + (move.to[0] - move.from[0]) * k, move.from[1] + (move.to[1] - move.from[1]) * k];
		await page.mouse.move(np[0], np[1]);
		pos = np;
		if (k >= 1) {
			move = null;
		}
	}
	await page.waitForTimeout(8);
}
await cdp.send("Page.stopScreencast");
await browser.close();
server.close();
// Frames with their times, to a constant 30 fps by holding each until the next arrives.
const dir = fs.mkdtempSync(path.join(os.tmpdir(), "sb-chrome-"));
const base = frames[0].t;
const list = [];
frames.forEach((f, i) => {
	fs.writeFileSync(path.join(dir, `f${i}.png`), Buffer.from(f.data, "base64"));
	const dur = i + 1 < frames.length ? frames[i + 1].t - f.t : 0.1;
	list.push(`file 'f${i}.png'\nduration ${dur.toFixed(4)}`);
});
list.push(`file 'f${frames.length - 1}.png'`);
fs.writeFileSync(path.join(dir, "list.txt"), list.join("\n") + "\n");
execFileSync("ffmpeg", ["-y", "-loglevel", "error", "-f", "concat", "-i", path.join(dir, "list.txt"), "-vf", "fps=30,format=yuv420p", "-c:v", "libx264", "-crf", "16", "-movflags", "+faststart", out]);
fs.rmSync(dir, {recursive: true, force: true});
console.log(`${out}: ${frames.length} frames over ${(frames[frames.length - 1].t - base).toFixed(1)} s`);
