// project/main.gd in a WebGL 2 export, in headed system Chrome on the real card (board task 881).
//
//   xvfb-run -a -s "-screen 0 1920x1080x24" node run_web.mjs --template <godot.web.template_release...webgl.zip>
//
// Checks (the default): get_image_async() reads through a pack buffer and a fence (no readPixels to client memory), its
// images equal get_image()'s byte for byte, it arrives on a screen where nothing else changes, and reading a
// transparent (RGBA8) render target makes no scratch texture. --bench [kind,...] instead times get_image()/get_image_async() of a 1920x1080 target
// every frame (project/main.gd for the kinds). --angle gl|vulkan picks Chrome's WebGL backend (default gl). --site <folder> serves an export already made,
// --export-only <folder> makes one and stops. PLAYWRIGHT_DIR=<node_modules>, EDITOR_BIN overrides the editor.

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
	const work = fs.mkdtempSync(path.join(os.tmpdir(), "gl-readback-"));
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

// Counts the GL calls a read makes, and times the main thread's animation frame callbacks.
function instrument() {
	const proto = WebGL2RenderingContext.prototype;
	const counts = {};
	const count = (key) => (counts[key] = (counts[key] || 0) + 1);
	for (const name of ["createTexture", "createFramebuffer", "drawArrays", "fenceSync", "clientWaitSync", "getBufferSubData"]) {
		const real = proto[name];
		proto[name] = function (...args) {
			count(name);
			return real.apply(this, args);
		};
	}
	const readPixels = proto.readPixels;
	proto.readPixels = function (...args) {
		count(typeof args[6] === "number" ? "readPixelsToBuffer" : "readPixelsToMemory");
		return readPixels.apply(this, args);
	};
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

async function load(query, size, last) {
	const page = await browser.newPage({viewport: {width: size[0], height: size[1]}, deviceScaleFactor: 1});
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
	return {lines, renderer};
}

let code = 0;
if (bench) {
	const kinds = (opt("bench") && !opt("bench").startsWith("--") ? opt("bench") : "none,viewport,viewport_async,texture,none_full,viewport_full,viewport_async_full").split(",");
	const out = {};
	for (const kind of kinds) {
		const {lines, renderer} = await load(`?mode=bench&kind=${kind}`, kind.endsWith("_full") ? [1920, 1080] : [320, 180], "GLBENCH");
		const line = lines.find((l) => l.startsWith("GLBENCH"));
		if (!line || /llvmpipe|SwiftShader/.test(renderer)) {
			console.log(lines.join("\n"));
			console.log("FAIL: " + (line ? "software renderer " + renderer : "no result for " + kind));
			code = 1;
			break;
		}
		out[kind] = JSON.parse(line.slice(8));
		console.log("RENDERER " + renderer);
	}
	console.log("BENCH " + JSON.stringify(out));
} else {
	const {lines, renderer} = await load("", [400, 300], "GLREAD done");
	const results = lines.filter((l) => l.startsWith("GLREAD"));
	console.log("renderer: " + renderer);
	console.log(results.join("\n"));
	if (/llvmpipe|SwiftShader/.test(renderer)) {
		console.log("gl_readback: FAIL, software renderer");
		process.exit(1);
	}
	let failed = results.some((l) => l === "GLREAD done, 0 failed") ? 0 : 1;
	const check = (name, ok, detail) => {
		console.log(`${ok ? "PASS" : "FAIL"} ${name} ${detail}`);
		failed += ok ? 0 : 1;
	};
	const calls = (line) => JSON.parse(line.slice(line.indexOf("{"), line.lastIndexOf("}") + 1));
	const transparent = results.find((l) => l.startsWith("GLREAD sync transparent "));
	const t = transparent ? calls(transparent) : null;
	check("sync_transparent_reads_the_target", t && !t.createTexture && !t.drawArrays, JSON.stringify(t));
	const asyncLine = results.find((l) => l.startsWith("GLREAD async calls"));
	const c = asyncLine ? calls(asyncLine) : {};
	check("async_reads_into_a_buffer", !c.readPixelsToMemory && c.readPixelsToBuffer === 6 && c.fenceSync >= 6 && c.getBufferSubData === 6, JSON.stringify(c));
	const errors = lines.filter((l) => /GL_INVALID|WebGL: |pageerror|^ERROR/.test(l) && !l.includes("GLREAD"));
	check("no_gl_errors", !errors.length, errors.slice(0, 5).join(" | "));
	code = failed ? 1 : 0;
	console.log(failed ? "gl_readback: FAIL" : "gl_readback: PASS");
}
await browser.close();
server.close();
process.exit(code);
