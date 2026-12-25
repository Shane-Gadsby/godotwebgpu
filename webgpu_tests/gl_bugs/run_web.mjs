// The cases of project/main.gd (board task 907) in a WebGL 2 export, in headed system Chrome on the real card. Two extensions are hidden from
// the engine (OES_texture_float_linear, EXT_texture_norm16) so that the RGBA16 half-float fallback runs, and every compressedTexImage3D call
// with data that is not all zeros is counted: none of the engine's calls should upload any, as its arrays are filled with sub-image calls.
//
//   xvfb-run -a -s "-screen 0 1280x720x24" node run_web.mjs --template <godot.web.template_release...webgl.zip>
//
// PLAYWRIGHT_DIR=<node_modules> as for the other harnesses. EDITOR_BIN overrides the editor.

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
const template = i >= 0 ? path.resolve(process.argv[i + 1]) : path.join(ROOT, "bin/godot.web.template_release.wasm32.nothreads.dlink.webgl.zip");
if (!fs.existsSync(template)) {
	throw new Error("no web template at " + template);
}

const work = fs.mkdtempSync(path.join(os.tmpdir(), "gl-bugs-web-"));
const project = path.join(work, "project");
fs.cpSync(path.join(HERE, "project"), project, {recursive: true});
fs.writeFileSync(path.join(project, "export_presets.cfg"), fs.readFileSync(path.join(HERE, "export_presets.template"), "utf8").replaceAll("@TEMPLATE@", template));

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
const page = await browser.newPage({viewport: {width: 400, height: 300}, deviceScaleFactor: 1});
await page.addInitScript(() => {
	const hidden = ["OES_texture_float_linear", "EXT_texture_norm16"];
	const proto = WebGL2RenderingContext.prototype;
	const supported = proto.getSupportedExtensions;
	proto.getSupportedExtensions = function () {
		return supported.call(this).filter((e) => !hidden.includes(e));
	};
	const get = proto.getExtension;
	proto.getExtension = function (name) {
		return hidden.includes(name) ? null : get.call(this, name);
	};
	window.glDirtyUploads = 0;
	const upload = proto.compressedTexImage3D;
	proto.compressedTexImage3D = function (...args) {
		const [data, offset, length] = args.slice(7);
		if (ArrayBuffer.isView(data)) {
			const bytes = new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
			const part = length ? bytes.subarray(offset, offset + length) : bytes.subarray(offset || 0);
			if (part.some((b) => b !== 0)) {
				window.glDirtyUploads++;
			}
		}
		return upload.apply(this, args);
	};
});
const lines = [];
page.on("console", (m) => lines.push(m.text()));
page.on("pageerror", (e) => lines.push("pageerror: " + e.message));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
const end = Date.now() + 180000;
while (Date.now() < end && !lines.some((l) => l.startsWith("GLBUG done"))) {
	await page.waitForTimeout(500);
}
const dirty = await page.evaluate(() => window.glDirtyUploads);
await browser.close();
server.close();
const results = lines.filter((l) => l.startsWith("GLBUG"));
console.log(results.join("\n"));
console.log(`compressedTexImage3D calls with data that is not zero: ${dirty} ${dirty ? "FAIL" : "PASS"}`);
fs.writeFileSync(path.join(work, "console.log"), lines.join("\n"));
console.log("console: " + path.join(work, "console.log"));
process.exit(results.some((l) => l === "GLBUG done, 0 failed") && !dirty ? 0 : 1);
