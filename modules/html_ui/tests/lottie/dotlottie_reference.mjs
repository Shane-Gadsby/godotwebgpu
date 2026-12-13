// Reference pictures from dotlottie-web (the dotLottie player of LottieFiles: ThorVG and dotlottie-rs in WebAssembly) in Chrome, for what
// lottie-web cannot show alike: text in a font the file only names (it draws that with the browser's font; ThorVG draws the fallback font
// it ships), fonts held in the file, and merge paths. The unit tests (test_html_ui_lottie_fonts.h) compare this module's frames with them.
//
//   DOTLOTTIE_WEB=<the dist folder of the @lottiefiles/dotlottie-web npm package> node dotlottie_reference.mjs [case ...]
//
// writes references/dl_<case>_f<frame>.png from dotlottie_references.json (the files are .json or .lottie in samples/; made with 0.83.2).
// Headless Chrome is right here (pb proc browser-headless): a 2D canvas, no GPU. Playwright is found as reference.mjs finds it.

import fs from "node:fs";
import http from "node:http";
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

const dist = process.env.DOTLOTTIE_WEB;
if (!dist || !fs.existsSync(path.join(dist, "index.js"))) {
	throw new Error("Set DOTLOTTIE_WEB to the dist folder of @lottiefiles/dotlottie-web (npm pack it and unpack).");
}
const spec = JSON.parse(fs.readFileSync(path.join(HERE, "dotlottie_references.json"), "utf8"));
const only = process.argv.slice(2);
const outDir = path.join(HERE, "references");
fs.mkdirSync(outDir, {recursive: true});

const server = http.createServer((req, res) => {
	const url = decodeURIComponent(req.url.split("?")[0]);
	let file = null;
	let type = "application/octet-stream";
	if (url === "/") {
		res.setHeader("content-type", "text/html");
		res.end("<!doctype html><body style='margin:0;background:transparent'></body>");
		return;
	}
	if (url.startsWith("/sample/")) {
		file = path.join(HERE, "samples", path.basename(url));
	} else if (url.startsWith("/dist/")) {
		file = path.join(dist, path.basename(url));
		type = file.endsWith(".js") ? "text/javascript" : file.endsWith(".wasm") ? "application/wasm" : type;
	}
	if (file && fs.existsSync(file)) {
		res.setHeader("content-type", type);
		res.end(fs.readFileSync(file));
	} else {
		res.statusCode = 404;
		res.end();
	}
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const origin = `http://127.0.0.1:${server.address().port}`;

const pw = createRequire(path.join(findPlaywright(), "x.js"))("playwright");
const systemChrome = chromeExecutable();
const args = ["--hide-scrollbars", "--mute-audio", "--disable-lcd-text", "--force-device-scale-factor=1"];
const browser = fs.existsSync(systemChrome)
	? await launchChrome({mode: "plain", headless: true, args, pw, executablePath: systemChrome})
	: await launchChrome({mode: "plain", headless: true, args, pw});
console.log(`reference: chrome ${browser.version()}, dotlottie-web ${JSON.parse(fs.readFileSync(path.join(dist, "..", "package.json"), "utf8")).version}`);
for (const c of spec.cases) {
	if (only.length && !only.includes(c.name)) {
		continue;
	}
	const context = await browser.newContext({viewport: {width: 800, height: 600}, deviceScaleFactor: 1});
	const page = await context.newPage();
	page.on("pageerror", (e) => console.log("  page error:", e.message));
	await page.goto(origin + "/");
	await page.evaluate(
		async ({origin, file, size}) => {
			const mod = await import(origin + "/dist/index.js");
			mod.DotLottie.setWasmUrl(origin + "/dist/dotlottie-player.wasm");
			const canvas = document.createElement("canvas");
			canvas.id = "c";
			canvas.width = size[0];
			canvas.height = size[1];
			canvas.style.width = size[0] + "px";
			canvas.style.height = size[1] + "px";
			canvas.style.display = "block";
			document.body.appendChild(canvas);
			window.player = new mod.DotLottie({canvas, src: origin + "/sample/" + file, autoplay: false, loop: false});
			await new Promise((r, j) => {
				window.player.addEventListener("load", r);
				window.player.addEventListener("loadError", (e) => j(new Error("load error " + JSON.stringify(e))));
			});
		},
		{origin, file: c.file, size: c.size},
	);
	for (const f of c.frames) {
		await page.evaluate((n) => window.player.setFrame(n), f);
		await page.evaluate(() => new Promise((r) => setTimeout(r, 200)));
		const file = path.join(outDir, `dl_${c.name}_f${f}.png`);
		await page.locator("#c").screenshot({path: file, omitBackground: true});
		console.log("  " + path.relative(HERE, file));
	}
	await context.close();
}
await browser.close();
server.close();
