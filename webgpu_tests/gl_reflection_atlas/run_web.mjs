// run.sh in a WebGL 2 export, in headed system Chrome on the real card (task 886): the texture memory the probes add, the
// pictures, and the GL calls made in the frames after the probes appear. Every case runs twice: as the device is, and with
// EXT_color_buffer_float hidden, so that the atlas is RGBA16F (twice the memory).
//
//   xvfb-run -a -s "-screen 0 1920x1080x24" node run_web.mjs --template <godot.web.template_release...webgl.zip>
//
// PLAYWRIGHT_DIR=<node_modules> as for the other harnesses. EDITOR_BIN overrides the editor, OUT=<dir> keeps the pictures.

import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, "../..");
const editor = process.env.EDITOR_BIN ?? path.join(ROOT, "bin/godot.linuxbsd.editor.x86_64");
const i = process.argv.indexOf("--template");
const template = i >= 0 ? path.resolve(process.argv[i + 1]) : path.join(ROOT, "bin/godot.web.template_release.wasm32.nothreads.webgl.zip");
if (!fs.existsSync(template)) {
	throw new Error("no web template at " + template);
}

const work = fs.mkdtempSync(path.join(os.tmpdir(), "gl-reflection-atlas-web-"));
const project = path.join(work, "project");
fs.cpSync(path.join(HERE, "project"), project, {recursive: true});
fs.writeFileSync(path.join(project, "export_presets.cfg"), fs.readFileSync(path.join(HERE, "export_presets.template"), "utf8").replaceAll("@TEMPLATE@", template));
const out = path.resolve(process.env.OUT ?? path.join(work, "shots"));
fs.mkdirSync(out, {recursive: true});

function findPlaywright() {
	const cands = [process.env.PLAYWRIGHT_DIR].filter(Boolean);
	const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
	const mainRoot = path.dirname(path.resolve(HERE, common));
	for (const d of fs.readdirSync(path.join(mainRoot, "webgpu_tests"))) {
		cands.push(path.join(mainRoot, "webgpu_tests", d, "node_modules"));
	}
	for (const c of cands) {
		if (fs.existsSync(path.join(c, "playwright", "package.json"))) {
			return c;
		}
	}
	throw new Error("Playwright not found: set PLAYWRIGHT_DIR");
}

const env = {...process.env, XDG_CONFIG_HOME: path.join(work, "xdg/c"), XDG_DATA_HOME: path.join(work, "xdg/d"), XDG_CACHE_HOME: path.join(work, "xdg/k")};
execFileSync(editor, ["--headless", "--path", project, "--import"], {stdio: "ignore", env});
const site = path.join(work, "site");
fs.mkdirSync(site, {recursive: true});
execFileSync(editor, ["--headless", "--path", project, "--export-release", "Web", path.join(site, "index.html")], {stdio: "ignore", env});
if (!fs.existsSync(path.join(site, "index.html"))) {
	throw new Error("the export made no index.html");
}

const types = {".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm", ".pck": "application/octet-stream", ".png": "image/png"};
const server = http.createServer((req, res) => {
	const file = path.join(site, decodeURIComponent(new URL(req.url, "http://x").pathname));
	if (!file.startsWith(site) || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, {"content-type": types[path.extname(file)] || "application/octet-stream"});
	res.end(fs.readFileSync(file));
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));

const pw = createRequire(path.join(findPlaywright(), "x.js"))("playwright");
const browser = await launchChrome({mode: "real", headless: false, webglOnGpu: true, pw});

let failed = false;
async function run(probes, mode, limit, half) {
	const page = await browser.newPage({viewport: {width: 512, height: 512}, deviceScaleFactor: 1});
	await page.addInitScript((half) => {
		const proto = WebGL2RenderingContext.prototype;
		if (half) {
			const supported = proto.getSupportedExtensions;
			proto.getSupportedExtensions = function () {
				return supported.call(this).filter((e) => e !== "EXT_color_buffer_float");
			};
			const get = proto.getExtension;
			proto.getExtension = function (name) {
				return name === "EXT_color_buffer_float" ? null : get.call(this, name);
			};
		}
		window.glCalls = {texStorage2D: 0, createFramebuffer: 0};
		for (const name of Object.keys(window.glCalls)) {
			const real = proto[name];
			proto[name] = function (...args) {
				window.glCalls[name]++;
				return real.apply(this, args);
			};
		}
	}, half);
	const lines = [];
	page.on("console", (m) => lines.push(m.text()));
	page.on("pageerror", (e) => lines.push("pageerror: " + e.message));
	await page.goto(`http://127.0.0.1:${server.address().port}/index.html?probes=${probes}&mode=${mode}`);
	const end = Date.now() + 180000;
	while (Date.now() < end && !lines.some((l) => l.startsWith("RATLAS done"))) {
		await page.waitForTimeout(250);
	}
	const calls = await page.evaluate(() => window.glCalls);
	const name = `${probes}_${mode}${half ? "_half" : ""}`;
	await page.locator("canvas").screenshot({path: path.join(out, name + ".png")});
	await page.close();
	fs.writeFileSync(path.join(work, name + ".log"), lines.join("\n"));
	const mem = Number(lines.map((l) => /^RATLAS probes=.* mem=(\d+)$/.exec(l)).find((m) => m)?.[1] ?? NaN);
	const errors = lines.filter((l) => /^(pageerror|ERROR|USER ERROR|SCRIPT ERROR)|GL_INVALID|Could not create/.test(l));
	const ok = lines.includes("RATLAS done, 0 failed") && mem <= limit && !errors.length;
	failed ||= !ok;
	console.log(`${ok ? "PASS" : "FAIL"} ${name}: ${mem} bytes (at most ${limit}), ${calls.texStorage2D} texStorage2D, ${calls.createFramebuffer} framebuffers`);
	for (const l of lines.filter((l) => l.startsWith("RATLAS FAIL")).concat(errors.slice(0, 3))) {
		console.log("  " + l);
	}
}

for (const half of [false, true]) {
	// The same limits as run.sh, and twice them for the half float format.
	const size = half ? 2 : 1;
	await run(0, "once", 65536, half);
	await run(1, "once", 8500000 * size, half);
	await run(4, "once", 15000000 * size, half);
	await run(16, "once", 41500000 * size, half);
	await run(4, "mixed", 17500000 * size, half);
}
await browser.close();
server.close();
console.log("logs and pictures: " + work);
process.exit(failed ? 1 : 0);
