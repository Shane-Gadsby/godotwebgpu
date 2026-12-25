// project/main.gd in a WebGL 2 export, in headed system Chrome on the real card (board task 883).
//
//   xvfb-run -a -s "-screen 0 1920x1080x24" node run.mjs --template <godot.web.template_release...webgl.zip>
//
// Checks (the default): every kind of texture draws what was last uploaded to it, and updating an ImageTexture of the same
// size every frame makes one texSubImage2D per mip level and no texImage2D or texParameter call. --bench [kind,...]
// instead times update() and the frame. --angle gl|vulkan picks Chrome's WebGL backend (default gl). --site <folder> serves
// an export already made, --export-only <folder> makes one and stops. PLAYWRIGHT_DIR=<node_modules>, EDITOR_BIN overrides
// the editor. Native: export a .pck and run `<template> --rendering-method gl_compatibility --main-pack x.pck -- mode=check`.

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
const opt = (name) => {
	const i = process.argv.indexOf(`--${name}`);
	return i >= 0 ? (process.argv[i + 1] ?? "") : undefined;
};
const bench = process.argv.includes("--bench");
const angle = opt("angle") ?? "gl";
if (angle === "gl") {
	// On a hidden display the GL backend would otherwise land on llvmpipe.
	process.env.__GLX_VENDOR_LIBRARY_NAME ??= "nvidia";
	process.env.__NV_PRIME_RENDER_OFFLOAD ??= "1";
}

function exportSite(out) {
	const editor = process.env.EDITOR_BIN ?? path.join(ROOT, "bin/godot.linuxbsd.editor.x86_64");
	const template = path.resolve(opt("template") ?? path.join(ROOT, "bin/godot.web.template_release.wasm32.nothreads.dlink.webgl.zip"));
	if (!fs.existsSync(template)) {
		throw new Error("no web template at " + template);
	}
	const work = fs.mkdtempSync(path.join(os.tmpdir(), "gl-texture-update-"));
	const project = path.join(work, "project");
	fs.cpSync(path.join(HERE, "project"), project, {recursive: true});
	fs.writeFileSync(path.join(project, "export_presets.cfg"), fs.readFileSync(path.join(HERE, "export_presets.template"), "utf8").replaceAll("@TEMPLATE@", template));
	const env = {...process.env, XDG_CONFIG_HOME: path.join(work, "xdg/c"), XDG_DATA_HOME: path.join(work, "xdg/d"), XDG_CACHE_HOME: path.join(work, "xdg/k")};
	execFileSync(editor, ["--headless", "--path", project, "--import"], {stdio: "ignore", env});
	fs.mkdirSync(out, {recursive: true});
	execFileSync(editor, ["--headless", "--path", project, "--export-release", "Web", path.join(out, "index.html")], {stdio: "ignore", env});
	if (!fs.existsSync(path.join(out, "index.html"))) {
		throw new Error("the export made no index.html");
	}
}

if (opt("export-only") !== undefined) {
	exportSite(path.resolve(opt("export-only")));
	process.exit(0);
}
let site = opt("site") && path.resolve(opt("site"));
if (!site) {
	site = path.join(fs.mkdtempSync(path.join(os.tmpdir(), "gl-readback-site-")), "site");
	exportSite(site);
}

function findPlaywright() {
	const cands = [process.env.PLAYWRIGHT_DIR].filter(Boolean);
	if (!cands.length) {
		const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
		const mainRoot = path.dirname(path.resolve(HERE, common));
		for (const d of fs.readdirSync(path.join(mainRoot, "webgpu_tests"))) {
			cands.push(path.join(mainRoot, "webgpu_tests", d, "node_modules"));
		}
	}
	for (const c of cands) {
		if (fs.existsSync(path.join(c, "playwright", "package.json"))) {
			return c;
		}
	}
	throw new Error("Playwright not found: set PLAYWRIGHT_DIR");
}

const types = {".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm", ".pck": "application/octet-stream", ".png": "image/png"};
const server = http.createServer((req, res) => {
	let file = path.join(site, decodeURIComponent(new URL(req.url, "http://x").pathname));
	if (!file.startsWith(site) || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, {"content-type": types[path.extname(file)] || "application/octet-stream"});
	res.end(fs.readFileSync(file));
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));

// Counts the GL calls of the frames, and times the main thread's animation frame callbacks.
function instrument() {
	const proto = WebGL2RenderingContext.prototype;
	const counts = {};
	for (const name of ["createTexture", "texImage2D", "texImage3D", "texSubImage2D", "texSubImage3D", "texStorage2D", "texStorage3D",
			"compressedTexImage2D", "compressedTexSubImage2D", "texParameteri", "texParameterf", "pixelStorei"]) {
		const real = proto[name];
		proto[name] = function (...args) {
			counts[name] = (counts[name] || 0) + 1;
			return real.apply(this, args);
		};
	}
	window.glTake = () => {
		const out = {...counts};
		for (const k of Object.keys(counts)) {
			delete counts[k];
		}
		return out;
	};
	let busy = 0;
	let frames = 0;
	const raf = window.requestAnimationFrame.bind(window);
	window.requestAnimationFrame = (callback) => raf((time) => {
		const start = performance.now();
		callback(time);
		busy += performance.now() - start;
		frames++;
	});
	window.glFrameStart = () => {
		busy = 0;
		frames = 0;
	};
	window.glFrameTake = () => (frames ? busy / frames : -1);
}

const pw = createRequire(path.join(findPlaywright(), "x.js"))("playwright");
const browser = await launchChrome({mode: "real", headless: false, args: [`--use-angle=${angle}`], pw});

async function load(query, last) {
	const page = await browser.newPage({viewport: {width: 400, height: 300}, deviceScaleFactor: 1});
	await page.addInitScript(instrument);
	const lines = [];
	page.on("console", (m) => lines.push(m.text()));
	page.on("pageerror", (e) => lines.push("pageerror: " + e.message));
	await page.goto(`http://127.0.0.1:${server.address().port}/index.html${query}`);
	const end = Date.now() + 180000;
	while (Date.now() < end && !lines.some((l) => l.startsWith(last))) {
		await page.waitForTimeout(500);
	}
	const renderer = await page.evaluate(() => {
		const gl = document.createElement("canvas").getContext("webgl2");
		const ext = gl.getExtension("WEBGL_debug_renderer_info");
		return gl.getParameter(ext ? ext.UNMASKED_RENDERER_WEBGL : gl.RENDERER);
	});
	await page.close();
	if (/llvmpipe|SwiftShader/.test(renderer)) {
		console.log("FAIL: software renderer " + renderer);
		process.exit(1);
	}
	return {lines, renderer};
}

let failed = 0;
const check = (name, ok, detail) => {
	console.log(`${ok ? "PASS" : "FAIL"} ${name} ${detail}`);
	failed += ok ? 0 : 1;
};
const glErrors = (lines) => lines.filter((l) => /GL_INVALID|WebGL: |pageerror|^ERROR|^SCRIPT ERROR/.test(l));

if (bench) {
	const kinds = (opt("bench") && !opt("bench").startsWith("--") ? opt("bench") : "256,1024,2048,mips256,viewport,animated").split(",");
	const out = {};
	for (const kind of kinds) {
		const {lines, renderer} = await load(`?mode=bench&kind=${kind}`, "GLBENCH");
		const line = lines.find((l) => l.startsWith("GLBENCH"));
		if (!line) {
			console.log(lines.join("\n"));
			check("bench_" + kind, false, "no result");
			break;
		}
		out[kind] = JSON.parse(line.slice(8));
		console.log("RENDERER " + renderer);
	}
	console.log("BENCH " + JSON.stringify(out));
} else {
	const pictures = await load("?mode=check", "GLTEX done");
	console.log("renderer: " + pictures.renderer);
	console.log(pictures.lines.filter((l) => l.startsWith("GLTEX")).join("\n"));
	check("pictures", pictures.lines.includes("GLTEX done, 0 failed"), "");
	check("no_gl_errors", !glErrors(pictures.lines).length, glErrors(pictures.lines).slice(0, 5).join(" | "));
	const counted = await load("?mode=counts", "GLTEX done");
	// What a frame that updates nothing sets, which no update may add to.
	let stillParameters = 0;
	for (const line of counted.lines.filter((l) => l.startsWith("GLTEX counts"))) {
		console.log(line);
		const kind = line.split(" ")[2];
		const calls = JSON.parse(line.slice(line.indexOf("{")));
		// Over 20 frames. A 256 texture with mipmaps has 9 levels.
		const levels = {"256": 1, "1024": 1, "2048": 1, "mips256": 9}[kind] ?? 0;
		const allocations = ["createTexture", "texImage2D", "texImage3D", "texStorage2D", "texStorage3D", "compressedTexImage2D"].reduce((n, k) => n + (calls[k] || 0), 0);
		const parameters = (calls.texParameteri || 0) + (calls.texParameterf || 0);
		if (kind === "still") {
			stillParameters = parameters;
		}
		check(`counts_${kind}`, !allocations && (calls.texSubImage2D || 0) === 20 * levels && parameters <= stillParameters, JSON.stringify(calls));
	}
	check("counted_all", counted.lines.filter((l) => l.startsWith("GLTEX counts")).length === 7, "");
	check("no_gl_errors_counting", !glErrors(counted.lines).length, glErrors(counted.lines).slice(0, 5).join(" | "));
	console.log(failed ? "gl_texture_update: FAIL" : "gl_texture_update: PASS");
}
await browser.close();
server.close();
process.exit(failed ? 1 : 0);
