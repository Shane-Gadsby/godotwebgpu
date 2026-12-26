// The web half of run.sh: exports the project with a WebGL 2 template, runs it in headed system Chrome on the card and takes a
// picture of each case. Run under xvfb-run (run.sh does).
//
//   node run_web.mjs --editor <godot> --template <zip> --project <dir> --out <dir>
//
// PLAYWRIGHT_DIR=<node_modules> when the worktree has none.

import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const argv = process.argv.slice(2);
const opt = (name) => argv[argv.indexOf(name) + 1];
const [editor, template, project, out] = ["--editor", "--template", "--project", "--out"].map((n) => path.resolve(opt(n)));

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
const page = await browser.newPage({viewport: {width: 640, height: 360}, deviceScaleFactor: 1});
const lines = [];
const shots = [];
page.on("console", (m) => {
	lines.push(m.text());
	const shot = m.text().match(/^shot (\w+)/);
	if (shot) {
		// Half way through the project's wait, when the case has been still for a while.
		shots.push(page.waitForTimeout(500).then(() => page.screenshot({path: path.join(out, shot[1] + ".png")})));
	}
});
page.on("pageerror", (e) => lines.push("pageerror: " + e.message));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
for (let i = 0; i < 600 && !lines.includes("DONE"); i++) {
	await page.waitForTimeout(500);
}
await Promise.all(shots);
await browser.close();
server.close();
fs.writeFileSync(path.join(out, "log.txt"), lines.join("\n") + "\n");

const failed = !lines.includes("DONE") || lines.some((l) => /ERROR|pageerror/.test(l));
for (const l of lines.filter((l) => /^(case|DONE|OpenGL)|ERROR|pageerror/.test(l))) {
	console.log(l);
}
process.exit(failed ? 1 : 0);
