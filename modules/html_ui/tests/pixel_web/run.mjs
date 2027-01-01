// Web pixel run (task 619): exports a subset of the pixel harness's fixtures to the web with the worktree's editor and the web template named on
// the command line (nothing is installed anywhere), shows each in headed system Chrome on the real adapter (WebGPU) or on the card through ANGLE
// (WebGL 2), takes a 400x300 shot of the page and writes it to results/web-<renderer>/<fixture>.png, where tests/pixel/compare.py judges it against
// the Chrome shot of the same fixture.
//
//   xvfb-run -a -s "-screen 0 1280x720x24" node run.mjs --template <godot.web.template_release...zip> --renderer webgpu|webgl [--out <dir>] [fixture ...]
// --export-only stops after the export (<out>/site), for a harness that shows it elsewhere (webgpu_tests/windows_browsers).
//
// PLAYWRIGHT_DIR=<node_modules> as for the other harnesses. EDITOR_BIN overrides the editor. Without fixture names, the list in fixtures.txt.

import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, "../../../..");
const PIXEL = path.join(HERE, "../pixel");
const editor = process.env.EDITOR_BIN ?? path.join(ROOT, "bin/godot.linuxbsd.editor.x86_64");
const argv = process.argv.slice(2);
const opt = (name, fallback) => {
	const i = argv.indexOf(name);
	return i >= 0 ? argv[i + 1] : fallback;
};
const template = path.resolve(opt("--template", ""));
const renderer = opt("--renderer", "webgpu");
if (!fs.existsSync(template)) {
	throw new Error("--template <web template zip> is needed");
}
if (!["webgpu", "webgl"].includes(renderer)) {
	throw new Error("--renderer is webgpu or webgl");
}
const positional = [];
for (let i = 0; i < argv.length; i++) {
	if (argv[i] === "--export-only") {
		continue;
	} else if (argv[i].startsWith("--")) {
		i++;
	} else {
		positional.push(argv[i].replace(/\.html$/, ""));
	}
}
const fixtures = positional.length
	? positional
	: fs.readFileSync(path.join(HERE, "fixtures.txt"), "utf8").split("\n").map((l) => l.trim()).filter((l) => l && !l.startsWith("#"));
const work = opt("--out") ? path.resolve(opt("--out")) : fs.mkdtempSync(path.join(os.tmpdir(), "pixel-web-"));
const shots = path.join(PIXEL, "results", "web-" + renderer);
fs.mkdirSync(work, {recursive: true});
fs.mkdirSync(shots, {recursive: true});

// The project: the harness's files, the fixtures asked for and the art and shader folders they read from.
const project = path.join(work, "project");
fs.rmSync(project, {recursive: true, force: true});
fs.mkdirSync(path.join(project, "fixtures"), {recursive: true});
for (const f of ["project.godot", "main.gd", "main.tscn"]) {
	fs.copyFileSync(path.join(HERE, f), path.join(project, f));
}
for (const dir of ["art", "shaders", "fonts"]) {
	fs.cpSync(path.join(PIXEL, dir), path.join(project, dir), {recursive: true});
}
for (const f of fixtures) {
	fs.copyFileSync(path.join(PIXEL, "fixtures", f + ".html"), path.join(project, "fixtures", f + ".html"));
}
const preset = fs.readFileSync(path.join(HERE, "export_presets.template"), "utf8").replaceAll("@TEMPLATE@", template).replaceAll("@RENDERER@", renderer === "webgl" ? "1" : "0");
fs.writeFileSync(path.join(project, "export_presets.cfg"), preset);
if (renderer === "webgl") {
	const godot = path.join(project, "project.godot");
	fs.writeFileSync(godot, fs.readFileSync(godot, "utf8").replace('rendering_method.web="forward_plus"', 'rendering_method.web="gl_compatibility"'));
}

function findPlaywright() {
	const cands = [process.env.PLAYWRIGHT_DIR, path.join(HERE, "node_modules")].filter(Boolean);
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
fs.rmSync(site, {recursive: true, force: true});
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

if (argv.includes("--export-only")) {
	server.close();
	console.log("exported to " + work);
	process.exit(0);
}
const pw = createRequire(path.join(findPlaywright(), "x.js"))("playwright");
const browser = await launchChrome({mode: "real", headless: false, webglOnGpu: renderer === "webgl", pw});
const page = await browser.newPage({viewport: {width: 400, height: 300}, deviceScaleFactor: 1});
const problems = [];
let booted = "";
page.on("console", (m) => {
	const t = m.text();
	if (t.includes("PIXELWEB booted")) {
		booted = t;
	}
	if (m.type() === "error") {
		problems.push(t);
	}
});
page.on("pageerror", (e) => problems.push("pageerror: " + e.message));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
await page.waitForFunction(() => window.pixelBooted === true, null, {timeout: 120000});
// The shell's status overlay (loading, "Compiling shaders...") is removed from the page when the engine has started: no shot before that.
await page.waitForFunction(() => document.getElementById("status") === null, null, {timeout: 300000});
console.log("web run: " + booted);
let failed = 0;
for (const f of fixtures) {
	await page.evaluate((name) => {
		window.pixelReady = "";
		window.pixelShow(name);
	}, f);
	try {
		await page.waitForFunction((name) => window.pixelReady === name, f, {timeout: 60000});
	} catch (e) {
		console.log(`  ${f}: never ready`);
		failed++;
		continue;
	}
	await page.waitForTimeout(400);
	await page.screenshot({path: path.join(shots, f + ".png"), clip: {x: 0, y: 0, width: 400, height: 300}});
	console.log(`  ${f}: shot`);
}
await browser.close();
server.close();
console.log(`web pixel run (${renderer}): ${fixtures.length - failed}/${fixtures.length} shots -> ${shots}`);
for (const p of problems.slice(0, 8)) {
	console.log("  console error: " + p.slice(0, 300));
}
process.exit(failed ? 1 : 0);
