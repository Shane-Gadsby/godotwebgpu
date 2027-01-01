// The bytes uploaded to uniform buffers a frame by project/main.gd (board task 858), in a WebGL 2 export in headed system Chrome on the
// real card: 1,000 materials drawn, first with no parameter changing, then with one float of each changing every frame. It also
// records the size of the global shader parameter texture.
//
//   xvfb-run -a -s "-screen 0 1280x720x24" node run_web.mjs --template <godot.web.template_release...webgl.zip> [--report]
//
// MUTATE=1 drops every uniform upload of one value (64 bytes or less, by bufferSubData): the pixel cases must then fail.
// --report prints the numbers without judging them (for the build before the change). PLAYWRIGHT_DIR=<node_modules> as for the
// other harnesses. EDITOR_BIN overrides the editor.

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

const work = fs.mkdtempSync(path.join(os.tmpdir(), "gl-material-web-"));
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
const page = await browser.newPage({viewport: {width: 640, height: 360}, deviceScaleFactor: 1});
await page.addInitScript((mutate) => {
	window.glPhase = "";
	window.glCounts = {globalTexture: 0};
	const proto = WebGL2RenderingContext.prototype;
	const add = (key, value) => {
		window.glCounts[key] = (window.glCounts[key] ?? 0) + value;
	};
	for (const name of ["bufferData", "bufferSubData"]) {
		const call = proto[name];
		proto[name] = function (...args) {
			if (args[0] === this.UNIFORM_BUFFER && window.glPhase) {
				const data = name === "bufferData" ? args[1] : args[2];
				let bytes = typeof data === "number" ? 0 : data.byteLength;
				if (ArrayBuffer.isView(data) && args.length > 3) {
					const offset = args[3];
					bytes = (args[4] || data.length - offset) * data.BYTES_PER_ELEMENT;
				}
				add(window.glPhase + "Bytes", bytes);
				add(window.glPhase + "Calls", 1);
			}
			if (mutate && name === "bufferSubData" && args[0] === this.UNIFORM_BUFFER && ArrayBuffer.isView(args[2]) && (args[4] || args[2].byteLength) <= 64) {
				return;
			}
			return call.apply(this, args);
		};
	}
	const texImage = proto.texImage2D;
	proto.texImage2D = function (...args) {
		if (args[2] === this.RGBA32F && args[3] === 1024) {
			window.glCounts.globalTexture = Math.max(window.glCounts.globalTexture, args[3] * args[4] * 16);
		}
		return texImage.apply(this, args);
	};
}, Boolean(process.env.MUTATE));
const lines = [];
page.on("console", (m) => lines.push(m.text()));
page.on("pageerror", (e) => lines.push("pageerror: " + e.message));
const url = `http://127.0.0.1:${server.address().port}/index.html`;
const until = async (prefix) => {
	const end = Date.now() + 180000;
	while (Date.now() < end && !lines.some((l) => l.startsWith(prefix))) {
		await page.waitForTimeout(500);
	}
};
await page.goto(url + "?bytes");
await until("GLMAT bytes done");
const counts = await page.evaluate(() => window.glCounts);
lines.length = 0;
await page.goto(url);
await until("GLMAT done");
await browser.close();
server.close();
const results = lines.filter((l) => l.startsWith("GLMAT"));
console.log(results.join("\n"));
const per = (key) => Math.round((counts[key] ?? 0) / 60);
console.log(`uniform bytes a frame: idle ${per("idleBytes")} (${per("idleCalls")} calls), 1,000 changes ${per("changeBytes")} (${per("changeCalls")} calls)`);
console.log(`global parameter texture at start: ${counts.globalTexture} bytes`);
fs.writeFileSync(path.join(work, "console.log"), lines.join("\n"));
console.log("console: " + path.join(work, "console.log"));
if (process.argv.includes("--report")) {
	process.exit(0);
}
// One float each: 4 bytes a material, against the whole block (about 144 bytes) without the change.
const perMaterial = (per("changeBytes") - per("idleBytes")) / 1000;
const ok = perMaterial > 0 && perMaterial <= 16 && counts.globalTexture <= 16384;
console.log(`bytes a changed material: ${perMaterial} ${ok ? "PASS" : "FAIL"}`);
process.exit(ok && results.some((l) => l === "GLMAT done, 0 failed") ? 0 : 1);
