// Web Animations parity, Chrome half: plays every scenario of scenarios.json in headless Chrome and writes what each property of
// #a computes to at the sampled times (references.json), the way a script sees it: every animation of the element is paused and
// given the sample as its currentTime. The Godot half (tests/test_html_ui_web_animations.h) replays the same scenarios.
//
//   node chrome_reference.mjs [scenario ...]            (headless Chrome: pb proc browser-headless, nothing is drawn by the GPU)
//
// Offset-path scenarios (offset_path.json) are read the same way and also record the element's getBoundingClientRect().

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
	const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
	const mainRoot = path.dirname(path.resolve(HERE, common));
	for (const r of [mainRoot, path.resolve(HERE, "../../../..")]) {
		const wt = path.join(r, "webgpu_tests");
		if (fs.existsSync(wt)) {
			for (const d of fs.readdirSync(wt)) {
				cands.push(path.join(wt, d, "node_modules"));
			}
		}
	}
	for (const c of cands) {
		if (fs.existsSync(path.join(c, "playwright", "package.json"))) {
			return c;
		}
	}
	throw new Error("Playwright not found: set PLAYWRIGHT_DIR to a node_modules folder that has it");
}

// Runs in the page: plays one scenario and samples it.
async function play([pageHtml, sc]) {
	document.open();
	document.write(pageHtml + (sc.css ? "<style>" + sc.css + "</style>" : "") + (sc.html || ""));
	document.close();
	const el = document.getElementById(sc.target || "a");
	await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
	if (sc.toggle_class) {
		el.classList.add(sc.toggle_class);
	}
	for (const a of sc.animations) {
		el.animate(a.keyframes, a.options);
	}
	const anims = el.getAnimations();
	for (const a of anims) {
		a.pause();
	}
	const out = {kinds: anims.map((a) => a.constructor.name + ":" + a.playState), samples: []};
	for (const t of sc.times) {
		for (const a of anims) {
			a.currentTime = t;
		}
		const cs = getComputedStyle(el);
		const s = {t};
		for (const p of sc.props) {
			s[p] = cs.getPropertyValue(p);
		}
		if (sc.rect) {
			const r = el.getBoundingClientRect();
			s.rect = [r.x, r.y, r.width, r.height];
		}
		out.samples.push(s);
	}
	return out;
}

async function main(argv) {
	const pw = createRequire(path.join(findPlaywright(), "x.js"))("playwright");
	const systemChrome = chromeExecutable();
	const opts = {mode: "plain", headless: true, args: ["--mute-audio", "--force-device-scale-factor=1", "--hide-scrollbars"], pw};
	if (fs.existsSync(systemChrome)) {
		opts.executablePath = systemChrome;
	}
	const browser = await launchChrome(opts);
	console.log("chrome_reference: Chrome " + browser.version() + ", headless");
	const ctx = await browser.newContext({viewport: {width: 800, height: 600}, deviceScaleFactor: 1});
	for (const file of ["scenarios", "offset_path"]) {
		const src = path.join(HERE, file + ".json");
		if (!fs.existsSync(src)) {
			continue;
		}
		const spec = JSON.parse(fs.readFileSync(src, "utf8"));
		const refs = {chrome: browser.version(), scenarios: {}};
		for (const sc of spec.scenarios) {
			if (argv.length && !argv.includes(sc.name)) {
				continue;
			}
			const page = await ctx.newPage();
			await page.goto("about:blank");
			refs.scenarios[sc.name] = await page.evaluate(play, [spec.page, sc]).catch((e) => ({error: String(e)}));
			await page.close();
			console.log("  " + file + "/" + sc.name + (refs.scenarios[sc.name].error ? " ERROR " + refs.scenarios[sc.name].error : ""));
		}
		const outPath = path.join(HERE, file + "_references.json");
		let merged = refs;
		if (argv.length && fs.existsSync(outPath)) {
			merged = JSON.parse(fs.readFileSync(outPath, "utf8"));
			Object.assign(merged.scenarios, refs.scenarios);
		}
		fs.writeFileSync(outPath, JSON.stringify(merged, null, "\t") + "\n");
	}
	await browser.close();
}

main(process.argv.slice(2)).catch((e) => {
	console.error(e);
	process.exit(1);
});
