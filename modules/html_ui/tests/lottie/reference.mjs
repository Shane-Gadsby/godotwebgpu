// Reference pictures for the Lottie tests: lottie-web (MIT) in Chrome draws fixed frames of the sample animations, and the unit
// tests (test_html_ui_lottie.h) compare ThorVG's frames with them.
//
//   LOTTIE_WEB=<lottie.min.js> node reference.mjs [case ...]       # writes references/<case>_f<frame>.png
//
// LOTTIE_WEB is the SVG-renderer build of lottie-web (`build/player/lottie.min.js` of github.com/airbnb/lottie-web, or the npm
// package `lottie-web`); the pictures were made with 5.13.0 (commit bede03d2). Headless Chrome is right here (pb proc browser-headless): an SVG raster,
// no GPU involved. Playwright is found like the pixel harness finds it (PLAYWRIGHT_DIR=<node_modules>). Each frame is the animation
// laid out in its `size` (the composition's ratio), transparent background, device scale factor 1, then screenshotted.

import fs from "node:fs";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {chromeExecutable, launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));

function findPlaywright() {
	const cands = [];
	if (process.env.PLAYWRIGHT_DIR) {
		cands.push(process.env.PLAYWRIGHT_DIR);
	}
	cands.push(path.join(HERE, "node_modules"));
	try {
		const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
		const mainRoot = path.dirname(path.resolve(HERE, common));
		for (const d of fs.readdirSync(path.join(mainRoot, "webgpu_tests"))) {
			cands.push(path.join(mainRoot, "webgpu_tests", d, "node_modules"));
		}
	} catch (e) {
		/* not in a git checkout */
	}
	for (const c of cands) {
		if (fs.existsSync(path.join(c, "playwright", "package.json"))) {
			return c;
		}
	}
	throw new Error("Playwright not found. Set PLAYWRIGHT_DIR to a node_modules folder that holds `playwright`.");
}

const lottieJs = process.env.LOTTIE_WEB;
if (!lottieJs || !fs.existsSync(lottieJs)) {
	throw new Error("Set LOTTIE_WEB to lottie-web's lottie.min.js (build/player of github.com/airbnb/lottie-web).");
}
const spec = JSON.parse(fs.readFileSync(path.join(HERE, "references.json"), "utf8"));
const only = process.argv.slice(2);
const outDir = path.join(HERE, "references");
fs.mkdirSync(outDir, {recursive: true});

const pw = createRequire(path.join(findPlaywright(), "x.js"))("playwright");
const systemChrome = chromeExecutable();
const args = ["--hide-scrollbars", "--mute-audio", "--disable-lcd-text", "--force-device-scale-factor=1"];
const browser = fs.existsSync(systemChrome)
	? await launchChrome({mode: "plain", headless: true, args, pw, executablePath: systemChrome})
	: await launchChrome({mode: "plain", headless: true, args, pw});
console.log(`reference: chrome ${browser.version()}, lottie-web ${lottieJs}`);
const ctx = await browser.newContext({viewport: {width: 800, height: 600}, deviceScaleFactor: 1});
for (const c of spec.cases) {
	if (only.length && !only.includes(c.name)) {
		continue;
	}
	const data = JSON.parse(fs.readFileSync(path.join(HERE, c.file), "utf8"));
	const page = await ctx.newPage();
	await page.setContent(`<!doctype html><body style="margin:0;background:transparent"><div id="a" style="width:${c.size[0]}px;height:${c.size[1]}px"></div></body>`);
	await page.addScriptTag({path: lottieJs});
	await page.evaluate((d) => {
		window.anim = window.lottie.loadAnimation({container: document.getElementById("a"), renderer: "svg", loop: false, autoplay: false, animationData: d});
		return new Promise((r) => (window.anim.isLoaded ? r() : window.anim.addEventListener("DOMLoaded", r)));
	}, data);
	for (const f of c.frames) {
		await page.evaluate((n) => window.anim.goToAndStop(n, true), f);
		await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r))));
		const file = path.join(outDir, `${c.name}_f${f}.png`);
		await page.locator("#a").screenshot({path: file, omitBackground: true});
		console.log("  " + path.relative(HERE, file));
	}
	await page.close();
}
await browser.close();
