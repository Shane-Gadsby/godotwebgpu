// The web half of run.sh: exports the project with a WebGL 2 template, runs it in headed system Chrome on the card and compares the shadow
// mask the page prints with native Vulkan's. Run under xvfb-run (run.sh does).
//
//   node run_web.mjs --editor <godot> --template <zip> --project <dir> --reference <mask.png> --out <dir>
//
// PLAYWRIGHT_DIR=<node_modules> when the worktree has none.

import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../lib/launch.mjs";
import {decodePng} from "../screenshot_comparison/png.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const argv = process.argv.slice(2);
const opt = (name) => argv[argv.indexOf(name) + 1];
const [editor, template, project, reference, out] = ["--editor", "--template", "--project", "--reference", "--out"].map((n) => path.resolve(opt(n)));

fs.writeFileSync(path.join(project, "export_presets.cfg"), `[preset.0]
name="Web"
platform="Web"
runnable=true
export_filter="all_resources"
export_path=""

[preset.0.options]
custom_template/release="${template}"
variant/thread_support=false
variant/renderer=1
shader_warmup/compile_shaders_while_loading=false
`);
const site = path.join(out, "site");
fs.rmSync(site, {recursive: true, force: true});
fs.mkdirSync(site, {recursive: true});
execFileSync(editor, ["--headless", "--path", project, "--import"], {stdio: "ignore"});
execFileSync(editor, ["--headless", "--path", project, "--export-release", "Web", path.join(site, "index.html")], {stdio: "ignore"});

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
const browser = await launchChrome({mode: "real", headless: false, webglOnGpu: true, pw});
const page = await browser.newPage({viewport: {width: 400, height: 300}, deviceScaleFactor: 1});
const lines = [];
page.on("console", (m) => lines.push(m.text()));
page.on("pageerror", (e) => lines.push("pageerror: " + e.message));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
for (let i = 0; i < 600 && !lines.some((l) => l.startsWith("RESULT")); i++) {
	await page.waitForTimeout(500);
}
await page.screenshot({path: path.join(out, "shadowed.png")});
await browser.close();
server.close();
fs.writeFileSync(path.join(out, "log.txt"), lines.join("\n") + "\n");

let failed = false;
for (const l of lines.filter((l) => /^(shadowed|RESULT|OpenGL)|ERROR|Dual paraboloid|pageerror/.test(l))) {
	console.log(l);
	failed ||= /ERROR|pageerror/.test(l);
}
failed ||= !lines.includes("RESULT PASS");
const mask = lines.find((l) => l.startsWith("MASK "));
if (mask) {
	fs.writeFileSync(path.join(out, "mask.png"), Buffer.from(mask.slice(5), "base64"));
	const a = decodePng(fs.readFileSync(path.join(out, "mask.png")));
	const b = decodePng(fs.readFileSync(reference));
	let different = 0;
	for (let i = 0; i < a.data.length; i += 4) {
		different += (a.data[i] > 127) !== (b.data[i] > 127) ? 1 : 0;
	}
	const mismatch = different / (a.width * a.height);
	console.log(`mismatch with native Vulkan: ${(mismatch * 100).toFixed(3)}%`);
	failed ||= mismatch > 0.01;
} else {
	failed = true;
}
process.exit(failed ? 1 : 0);
