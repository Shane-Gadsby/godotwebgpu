// View transition frames, Chrome half: starts the page's view transition (<meta name="vt-change" content="selector|attribute|value">
// is the change the update callback makes), pauses every animation and shoots the page with the animations at each time of
// <meta name="vt-times" content="0,150,300"> (milliseconds), results/chrome/<page>_t<ms>.png.
//
//   node vt_chrome.mjs <page> [--out results/chrome]       (page: a name in vt/, without .html)
//
// Headless Chrome is right (pb proc browser-headless): view transitions are a raster of the page, no GPU is involved.

import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {chromeExecutable, launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));

function findPlaywright() {
	const cands = [process.env.PLAYWRIGHT_DIR, path.join(HERE, "node_modules")].filter(Boolean);
	try {
		const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
		const root = path.dirname(path.resolve(HERE, common));
		for (const r of [path.resolve(HERE, "../../../.."), root]) {
			const dir = path.join(r, "webgpu_tests");
			if (fs.existsSync(dir)) {
				for (const d of fs.readdirSync(dir)) {
					cands.push(path.join(dir, d, "node_modules"));
				}
			}
		}
	} catch (e) {
		/* not a checkout */
	}
	for (const c of cands) {
		if (fs.existsSync(path.join(c, "playwright", "package.json"))) {
			return c;
		}
	}
	throw new Error("Playwright not found; set PLAYWRIGHT_DIR");
}

const argv = process.argv.slice(2);
let outDir = path.join(HERE, "results", "chrome");
const pages = [];
let size = {width: 400, height: 300};
let fps = 0; // > 0: every frame of the transition at this rate, results/chrome/<page>_f<number>.png (for a video), not the page's own times
for (let i = 0; i < argv.length; i++) {
	if (argv[i] === "--out") {
		outDir = path.resolve(argv[++i]);
	} else if (argv[i] === "--size") {
		const [w, h] = argv[++i].split("x").map(Number);
		size = {width: w, height: h};
	} else if (argv[i] === "--fps") {
		fps = Number(argv[++i]);
	} else {
		pages.push(argv[i].replace(/\.html$/, ""));
	}
}
fs.mkdirSync(outDir, {recursive: true});
const server = http.createServer((req, res) => {
	const file = path.join(HERE, decodeURIComponent(new URL(req.url, "http://x").pathname));
	if (!file.startsWith(HERE) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) {
		res.writeHead(404);
		res.end();
		return;
	}
	const types = {".html": "text/html", ".woff2": "font/woff2", ".png": "image/png", ".css": "text/css"};
	res.writeHead(200, {"content-type": types[path.extname(file)] || "application/octet-stream", "cache-control": "no-store"});
	fs.createReadStream(file).pipe(res);
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const port = server.address().port;
const pw = createRequire(path.join(findPlaywright(), "x.js"))("playwright");
const launch = {mode: "plain", headless: true, args: ["--hide-scrollbars", "--mute-audio", "--disable-lcd-text", "--font-render-hinting=none", "--force-device-scale-factor=1"], pw};
if (fs.existsSync(chromeExecutable())) {
	launch.executablePath = chromeExecutable();
}
const browser = await launchChrome(launch);
console.log("vt_chrome: chrome " + browser.version());
for (const name of pages) {
	const ctx = await browser.newContext({viewport: size, deviceScaleFactor: 1});
	const page = await ctx.newPage();
	page.on("pageerror", (e) => console.error("pageerror: " + e.message));
	// A page with <meta name="vt-navigate" content="other_page"> is left for that page (a cross-document transition: both have `@view-transition
	// { navigation: auto }`); the new page's animations are paused when its transition is ready.
	await page.addInitScript(() => {
		window.addEventListener("pagereveal", async (e) => {
			if (e.viewTransition) {
				window.__vt = e.viewTransition;
				await e.viewTransition.ready;
				document.getAnimations().forEach((a) => a.pause());
				window.__vtReady = true;
			}
		});
	});
	await page.goto(`http://127.0.0.1:${port}/vt/${name}.html`, {waitUntil: "load"});
	await page.evaluate(() => document.fonts.ready);
	let times = await page.evaluate(() => (document.querySelector('meta[name="vt-times"]')?.content || "0,150,300").split(",").map(Number));
	const duration = await page.evaluate(() => Number(document.querySelector('meta[name="vt-duration"]')?.content || 0));
	if (fps > 0) {
		times = [];
		for (let t = 0; t <= duration; t += 1000 / fps) {
			times.push(Math.round(t * 1000) / 1000);
		}
	}
	const target = await page.evaluate(() => document.querySelector('meta[name="vt-navigate"]')?.content || "");
	if (target) {
		await page.evaluate((t) => {
			location.href = `${t}.html`;
		}, target);
		await page.waitForFunction(() => window.__vtReady === true, null, {timeout: 10000});
	} else {
		await page.evaluate(async () => {
			const changes = [...document.querySelectorAll('meta[name="vt-change"]')].map((m) => m.content.split("|"));
			window.__vt = document.startViewTransition(() => {
				for (const [sel, attr, value] of changes) {
					document.querySelector(sel).setAttribute(attr, value);
				}
			});
			await window.__vt.ready;
			document.getAnimations().forEach((a) => a.pause());
		});
	}
	for (const t of times) {
		await page.evaluate((ms) => {
			document.getAnimations().forEach((a) => {
				a.currentTime = ms;
			});
			return new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
		}, t);
		const label = fps > 0 ? `${name}_f${String(times.indexOf(t)).padStart(4, "0")}` : `${name}_t${t}`;
		await page.screenshot({path: path.join(outDir, `${label}.png`), clip: {x: 0, y: 0, ...size}});
		if (fps <= 0) {
			console.log(`  ${label}`);
		}
	}
	await ctx.close();
}
await browser.close();
server.close();
