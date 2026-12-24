// Pixel harness, Chrome half: a screenshot of every fixture at 400x300, device scale factor 1.
//
//   node chrome_shot.mjs [fixture ...] [--out results/chrome]
//
// Headless Chrome is right here (pb proc browser-headless): the fixtures are plain 2D CSS, a raster of the page, and the GPU
// does not decide a single pixel. The system Chrome when it is installed, else Playwright's own chromium; the output says which.
// Fixtures are served over a local http server on a random free port, as in the parity harness.

import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {chromeExecutable, launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const VIEWPORT = {width: 400, height: 300};

function findPlaywright() {
	const cands = [];
	if (process.env.PLAYWRIGHT_DIR) {
		cands.push(process.env.PLAYWRIGHT_DIR);
	}
	cands.push(path.join(HERE, "node_modules"));
	try {
		const root = execFileSync("git", ["rev-parse", "--show-toplevel"], {cwd: HERE, encoding: "utf8"}).trim();
		const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
		const mainRoot = path.dirname(path.resolve(HERE, common));
		for (const r of [root, mainRoot]) {
			if (fs.existsSync(path.join(r, "webgpu_tests"))) {
				for (const d of fs.readdirSync(path.join(r, "webgpu_tests"))) {
					cands.push(path.join(r, "webgpu_tests", d, "node_modules"));
				}
			}
		}
	} catch (e) {
		/* not in a git checkout */
	}
	for (const c of cands) {
		if (fs.existsSync(path.join(c, "playwright", "package.json"))) {
			return c;
		}
	}
	throw new Error("Playwright not found. Set PLAYWRIGHT_DIR to a node_modules folder that holds `playwright`.\nTried:\n  " + cands.join("\n  "));
}

function serve(rootDir) {
	const types = {".html": "text/html", ".woff2": "font/woff2", ".ttf": "font/ttf", ".css": "text/css", ".png": "image/png", ".svg": "image/svg+xml", ".mp4": "video/mp4"};
	const server = http.createServer((req, res) => {
		const rel = decodeURIComponent(new URL(req.url, "http://x").pathname);
		const file = path.join(rootDir, rel);
		if (!file.startsWith(rootDir) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) {
			res.writeHead(404);
			res.end("not found");
			return;
		}
		// Byte ranges, which a <video> asks for.
		const size = fs.statSync(file).size;
		const range = /^bytes=(\d+)-(\d*)$/.exec(req.headers.range || "");
		if (range) {
			const start = +range[1];
			const end = range[2] ? +range[2] : size - 1;
			res.writeHead(206, {"content-type": types[path.extname(file)] || "application/octet-stream", "content-range": `bytes ${start}-${end}/${size}`, "accept-ranges": "bytes", "content-length": end - start + 1});
			fs.createReadStream(file, {start, end}).pipe(res);
			return;
		}
		res.writeHead(200, {"content-type": types[path.extname(file)] || "application/octet-stream", "cache-control": "no-store", "accept-ranges": "bytes", "content-length": size});
		fs.createReadStream(file).pipe(res);
	});
	return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server)));
}

// <meta name="pixel-actions" content="scroll #a 0 50; move 10 20; down; wait 200">: what to do to the page before its picture
// (make_scrollbar_fixtures.py describes the steps; shot.gd does the same on the engine's side).
//
// `tick <ms>` (task 344) is a `wait` that does not depend on Chrome's clock: the animations that started since the last mouse button
// action are paused and seeked to exactly <ms>, through the Animation domain (which reaches the transitions of a <video>'s controls, in
// a UA shadow tree that document.getAnimations() does not). The engine's side steps its own clock by the same amount (shot.gd).
async function runActions(page) {
	const text = await page.evaluate(() => document.querySelector('meta[name="pixel-actions"]')?.content ?? "");
	let cdp = null;
	let started = [];
	if (/\btick\s/.test(text)) {
		cdp = await page.context().newCDPSession(page);
		cdp.on("Animation.animationStarted", (e) => started.push(e.animation.id));
		await cdp.send("Animation.enable");
	}
	for (const step of text.split(";").map((s) => s.trim()).filter(Boolean)) {
		const [op, ...a] = step.split(/\s+/);
		if (op === "scroll") {
			await page.evaluate(([sel, x, y]) => document.querySelector(sel).scrollTo(x, y), [a[0], +a[1], +a[2]]);
			await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)))); // the scroll lands before the next step
		} else if (op === "move") {
			await page.mouse.move(+a[0], +a[1]);
		} else if (op === "down") {
			await page.mouse.down();
		} else if (op === "up") {
			started = []; // what a button press starts is what `tick` pins; a hover's transitions before it are done
			await page.mouse.up();
		} else if (op === "wait") {
			await page.waitForTimeout(+a[0]);
		} else if (op === "tick") {
			if (!cdp) {
				throw new Error("tick without the Animation domain");
			}
			await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)))); // the animations the press started have been reported
			await page.waitForTimeout(100);
			await cdp.send("Animation.setPlaybackRate", {playbackRate: 0});
			await cdp.send("Animation.seekAnimations", {animations: started, currentTime: +a[0]});
			await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r))));
		} else {
			throw new Error("unknown pixel action: " + step);
		}
	}
	if (text && !cdp) {
		await page.waitForTimeout(60);
	}
}

// A fixture can put a control in a state before the shot: <meta name="godot-state" content="hover:#a"> (hover, active = held down, focus,
// focusvisible = focused after a key press, so a button shows its ring). Several are separated by ";"; one pointer state at a time. `click:#a` (press and release at the centre), `selectall:#a` (focus a text field and select its value), `modal:#dialog` (showModal()), `hover:#a@dx,dy` and `active:#a@dx,dy` point dx, dy from the element's centre.
async function applyStates(page) {
	const content = await page.evaluate(() => document.querySelector('meta[name="godot-state"]')?.content ?? "");
	for (const item of content.split(";").map((s) => s.trim()).filter(Boolean)) {
		const [kind, sel0] = item.split(":");
		// `#a@dx,dy`: the point dx, dy from the element's centre (a half of a spin button), else its centre.
		const [sel, off] = sel0.split("@");
		const at = off ? off.split(",").map(Number) : [0, 0];
		const point = async () => {
			const r = await page.locator(sel).first().boundingBox();
			return {x: r.x + r.width / 2 + at[0], y: r.y + r.height / 2 + at[1]};
		};
		// A part that appears on hover (a spin button) is first reached by way of the control, as a hand does.
		const approach = async () => {
			if (at[0] || at[1]) {
				const r = await page.locator(sel).first().boundingBox();
				await page.mouse.move(r.x + r.width / 2, r.y + r.height / 2);
				await page.waitForTimeout(100);
			}
		};
		if (kind === "hover") {
			await approach();
			const c = await point();
			await page.mouse.move(c.x, c.y);
		} else if (kind === "active") {
			await approach();
			const c = await point();
			await page.mouse.move(c.x, c.y);
			await page.mouse.down();
		} else if (kind === "click") {
			const c = await point();
			await page.mouse.move(c.x, c.y);
			await page.mouse.down();
			await page.mouse.up();
			await page.waitForTimeout(150);
		} else if (kind === "modal") {
			await page.evaluate((s) => document.querySelector(s).showModal(), sel);
		} else if (kind === "focus") {
			await page.focus(sel);
		} else if (kind === "selectall") {
			await page.focus(sel);
			await page.evaluate((s) => document.querySelector(s).select(), sel);
		} else if (kind === "focusvisible") {
			await page.keyboard.press("Shift");
			await page.focus(sel);
		} else {
			throw new Error("unknown godot-state " + kind);
		}
	}
}

let gpuList = null;
function loadGpuList() {
	if (gpuList === null) {
		const f = path.join(HERE, "chrome_gpu.txt");
		gpuList = fs.existsSync(f) ? fs.readFileSync(f, "utf8").split("\n").map((l) => l.replace(/#.*/, "").trim()).filter((l) => l) : [];
	}
	return gpuList;
}

// What a headed Chrome says its WebGPU adapter is ("nvidia lovelace"), "none" when it has none: the fixtures listed are drawn by the
// card only when it is the card. navigator.gpu needs a page on http://127.0.0.1, so this serves one.
async function probeAdapter(b) {
	const page = await b.newPage();
	const server2 = await serve(HERE);
	try {
		await page.goto(`http://127.0.0.1:${server2.address().port}/fixtures/blur_sizes.html`);
		return await page.evaluate(async () => {
			if (!navigator.gpu) {
				return "none (no navigator.gpu)";
			}
			const a = await navigator.gpu.requestAdapter();
			if (!a) {
				return "none";
			}
			const i = a.info || {};
			return `${i.vendor || "?"} ${i.architecture || ""}${a.isFallbackAdapter ? " fallback" : ""}`.trim();
		});
	} finally {
		server2.close();
		await page.close();
	}
}

const names = [];
let outDir = path.join(HERE, "results", "chrome");
const argv = process.argv.slice(2);
for (let i = 0; i < argv.length; i++) {
	if (argv[i] === "--out") {
		outDir = path.resolve(argv[++i]);
	} else {
		names.push(argv[i].replace(/\.html$/, ""));
	}
}
fs.mkdirSync(outDir, {recursive: true});
const all = fs.readdirSync(path.join(HERE, "fixtures")).filter((f) => f.endsWith(".html")).map((f) => f.slice(0, -5)).sort();
const todo = names.length ? names : all;
for (const n of todo) {
	if (!all.includes(n)) {
		throw new Error("no such fixture: " + n);
	}
}
const pw = createRequire(path.join(findPlaywright(), "x.js"))("playwright");
const server = await serve(HERE);
const port = server.address().port;
// The date and time fields follow the machine's locale: the engine formats them as en-US does (the references are made so, as the parity ones are).
process.env.LANG = "en_US.UTF-8";
process.env.LANGUAGE = "en_US:en";
const baseArgs = ["--hide-scrollbars", "--mute-audio", "--disable-lcd-text", "--font-render-hinting=none"];
// A fixture named sb_* is about classic scrollbars: Playwright's headless default hides them, so those run in a Chrome without
// --hide-scrollbars (the same split as the parity harness).
const classicArgs = ["--mute-audio", "--disable-lcd-text", "--font-render-hinting=none", "--force-device-scale-factor=1"];
const args = [...baseArgs, "--force-device-scale-factor=1"];
const systemChrome = chromeExecutable();
let browser, which;
if (fs.existsSync(systemChrome)) {
	browser = await launchChrome({mode: "plain", headless: true, args, pw, executablePath: systemChrome});
	which = "chrome (system)";
} else {
	browser = await launchChrome({mode: "plain", headless: true, args, pw});
	which = "chromium (playwright bundled)";
}
console.log(`chrome_shot: ${which} ${browser.version()}, headless (the rest), ${VIEWPORT.width}x${VIEWPORT.height} dsf 1, ${todo.length} fixtures`);
// A fixture whose name ends in _2x is shot at device scale factor 2 (800x600 pixels): the Godot half draws it in an 800x600 window with
// the canvas scaled 2x, so the SVG and image-set() cases can be judged at the density they exist for.
const gpuNames = todo.filter((n) => gpuListed(n));
const shots = [{scale: 1, browser, names: todo.filter((n) => !n.endsWith("_2x") && !n.startsWith("sb_") && !gpuNames.includes(n))}];
const wantsClassic = todo.filter((n) => n.startsWith("sb_"));
if (wantsClassic.length) {
	const browserClassic = fs.existsSync(systemChrome)
		? await launchChrome({mode: "plain", headless: true, args: classicArgs, pw, executablePath: systemChrome, ignoreDefaultArgs: ["--hide-scrollbars"]})
		: await launchChrome({mode: "plain", headless: true, args: classicArgs, pw, ignoreDefaultArgs: ["--hide-scrollbars"]});
	shots.push({scale: 1, browser: browserClassic, names: wantsClassic, close: true});
}
// Task 801: the fixtures listed in chrome_gpu.txt are shot by a headed Chrome on the real card (pb proc browser-gpu: headed, on a display),
// because headless Chrome rasterises in software and its blur is 4% to 6% narrower than the GPU's (a Gaussian of 94% to 95% of the radius
// at 8 px and over, 103% to 106% at 2 to 4 px; GPU Chrome draws 99% to 101%, which is what a user's Chrome draws). run.sh gives this
// script a display when the list matches. PIXEL_CHROME_GPU=0 shoots everything headless again, which is how the "before" numbers of
// webgpu_notes/pending/801.md were made.
function gpuListed(n) {
	if (process.env.PIXEL_CHROME_GPU === "0" || n.endsWith("_2x") || n.startsWith("sb_")) {
		return false;
	}
	return loadGpuList().some((g) => (g.endsWith("*") ? n.startsWith(g.slice(0, -1)) : n === g));
}
if (gpuNames.length) {
	const argsGpu = [...baseArgs, "--force-device-scale-factor=1"];
	const browserGpu = await launchChrome({mode: "real", headless: false, args: argsGpu, pw, executablePath: systemChrome});
	const adapter = await probeAdapter(browserGpu);
	console.log(`chrome_shot: ${gpuNames.length} fixtures from chrome_gpu.txt: headed ${browserGpu.version()} on ${adapter}`);
	if (!/nvidia|amd|intel/i.test(adapter) || /swiftshader|llvmpipe|software/i.test(adapter)) {
		console.error(`chrome_shot: headed Chrome got no real adapter (${adapter}); its blur would be the software one. Is there a display (xvfb-run) and a free card (pb proc gpu-preflight)?`);
		process.exit(2);
	}
	shots.push({scale: 1, browser: browserGpu, names: gpuNames, close: true});
}
const wants2x = todo.filter((n) => n.endsWith("_2x"));
if (wants2x.length) {
	const args2 = [...baseArgs, "--force-device-scale-factor=2"];
	const browser2 = fs.existsSync(systemChrome)
		? await launchChrome({mode: "plain", headless: true, args: args2, pw, executablePath: systemChrome})
		: await launchChrome({mode: "plain", headless: true, args: args2, pw});
	shots.push({scale: 2, browser: browser2, names: wants2x});
}
// Blink does not lay a <select> out again when a web font arrives after the select's first layout: its text then sits half a pixel
// higher than in a select laid out once the font is there (a clone made after the load, or the same select hidden and shown again,
// has no such offset: task 309). A reference is the settled layout, so every select is laid out again before it is measured or shot.
const settleSelects = () => {
	for (const s of document.querySelectorAll("select")) {
		const style = s.getAttribute("style");
		s.style.display = "none";
		s.getBoundingClientRect();
		if (style === null) {
			s.removeAttribute("style");
		} else {
			s.setAttribute("style", style);
		}
	}
};
let failed = 0;
for (const group of shots) {
	const ctx = await group.browser.newContext({viewport: VIEWPORT, deviceScaleFactor: group.scale});
	for (const n of group.names) {
		const page = await ctx.newPage();
		try {
			// A fixture Chrome cannot draw as it is (the engine's own extensions) has a twin in fixtures/chrome_twins/ that says in plain
			// CSS what the engine must draw; the Chrome shot is taken of that.
			const twin = fs.existsSync(path.join(HERE, "fixtures", "chrome_twins", n + ".html")) ? "chrome_twins/" : "";
			await page.goto(`http://127.0.0.1:${port}/fixtures/${twin}${n}.html`, {waitUntil: "load"});
			await page.evaluate(() => Promise.all([...document.images].map((i) => i.decode())));
			await page.evaluate(() => Promise.all([...document.fonts].map((f) => f.load())));
			await page.evaluate(settleSelects);
			// A <video> shows its bar once it knows its length: wait for the first frame.
			await page.evaluate(() => Promise.all([...document.querySelectorAll("video")].map((v) => (v.readyState >= 2 ? 1 : new Promise((r) => { v.addEventListener("loadeddata", r, {once: true}); setTimeout(r, 5000); })))));
			if (await page.evaluate(() => document.querySelector("video") !== null)) {
				await page.waitForTimeout(800); // the loading spinner of a video's controls fades out
				// ...on Chrome's clock, which a busy machine slows: each video's controls were shot at a different point of their own fade and
				// slide (no timeline, an icon half way up) in about half the runs at a load of 30, and waiting longer settles nothing (the
				// transitions run in a UA shadow tree that neither document.getAnimations() nor a longer wait reaches). Built again after the
				// video has all its data, the controls come up in their end state: 8 of 8 shots identical at that load, against 4 of 8.
				await page.evaluate(() => { for (const v of document.querySelectorAll("video")) { v.controls = false; } });
				await page.waitForTimeout(300);
				await page.evaluate(() => { for (const v of document.querySelectorAll("video")) { v.controls = true; } });
				await page.waitForTimeout(1200);
			}
			await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r))));
			await runActions(page);
			await applyStates(page);
			await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r))));
			await page.screenshot({path: path.join(outDir, n + ".png"), clip: {x: 0, y: 0, ...VIEWPORT}});
			console.log("  " + n);
		} catch (e) {
			console.error(`chrome_shot: ${n}: ${e}`);
			failed++;
		}
		await page.close();
	}
	if (group.scale !== 1 || group.close) {
		await group.browser.close();
	}
}
await browser.close();
server.close();
process.exit(failed ? 1 : 0);
