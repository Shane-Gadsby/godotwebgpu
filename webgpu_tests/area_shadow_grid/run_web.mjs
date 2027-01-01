// The web half of run.sh: exports a test project for WebGPU, runs it in headed system Chrome on the card, prints its PASS, FAIL
// and DONE lines and takes a picture. Run under xvfb-run (run.sh does).
//
//   node run_web.mjs --editor <godot> --template <zip> --project <dir> --out <dir> [--firefox]
//
// PLAYWRIGHT_DIR=<node_modules> when the worktree has none.

import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome, launchFirefox} from "../lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const argv = process.argv.slice(2);
const opt = (name) => argv[argv.indexOf(name) + 1];
const [editor, template, project, out] = ["--editor", "--template", "--project", "--out"].map((n) => path.resolve(opt(n)));

fs.writeFileSync(path.join(project, "export_presets.cfg"), `[preset.0]
name="Web"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path=""

[preset.0.options]
custom_template/release="${template}"
html/canvas_resize_policy=2
variant/thread_support=false
variant/extensions_support=${/dlink/.test(template)}
`);
const site = path.join(out, "site");
fs.rmSync(site, {recursive: true, force: true});
fs.mkdirSync(site, {recursive: true});
execFileSync(editor, ["--headless", "--path", project, "--import"], {stdio: "ignore"});
// (Not headless: the export bakes the shaders, which needs the card.)
execFileSync(editor, ["--rendering-driver", "vulkan", "--path", project, "--export-release", "Web", path.join(site, "index.html")], {stdio: "ignore"});

const types = {".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm", ".png": "image/png"};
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

const playwright = [process.env.PLAYWRIGHT_DIR, path.join(HERE, "../screenshot_comparison/node_modules")]
		.find((d) => d && fs.existsSync(path.join(d, "playwright", "package.json")));
if (!playwright) {
	throw new Error("Playwright not found: set PLAYWRIGHT_DIR");
}
const pw = createRequire(path.join(playwright, "x.js"))("playwright");
const browser = argv.includes("--firefox") ? await launchFirefox({headless: false, pw}) : await launchChrome({mode: "real", headless: false, pw});
const page = await browser.newPage({viewport: {width: 1280, height: 720}, deviceScaleFactor: 1});
let failed = false;
let done = "";
page.on("console", (message) => {
	const text = message.text();
	if (/^(PASS|FAIL|DONE|adapter)|SHADER ERROR|WGSL|[Vv]alidation|not valid/.test(text)) {
		console.log(text.slice(0, 400));
	}
	failed ||= /^FAIL|SHADER ERROR|not valid/.test(text);
	done ||= text.startsWith("DONE") ? text : "";
});
page.on("pageerror", (error) => console.log("page error:", error.message.slice(0, 300)));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
for (let i = 0; i < 90 && !done; i++) {
	if (i % 5 === 4) {
		await page.screenshot({path: path.join(out, "web.png")});
	}
	await new Promise((r) => setTimeout(r, 1000));
}
await browser.close();
server.close();
if (!done) {
	console.log("FAIL the page never finished");
}
process.exit(!failed && done.includes("failures=0") ? 0 : 1);
