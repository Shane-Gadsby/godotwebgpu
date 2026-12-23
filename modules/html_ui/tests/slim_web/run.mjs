// Web check of the slim build options of html_ui (html_ui_tester, html_ui_3d, html_ui_video_controls, html_ui_hyphenation, lottie): exports this
// folder's project with the worktree's editor and the web template named on the command line (nothing is installed anywhere), opens it in
// headed Chrome on the real adapter and checks, for each part named in --left-out, that the page that uses it still draws and the console
// says once that the part is missing; and, for each part not named, that it is there and says nothing.
//
//   xvfb-run -a -s "-screen 0 1280x720x24" node run.mjs --template <godot.web.template_release.wasm32.nothreads.dlink.zip> [--left-out tester,3d,video,hyphenation,lottie] [--out <dir>]
//
// PLAYWRIGHT_DIR=<node_modules> as for the other harnesses (see tests/lottie/web_check/run.mjs). EDITOR_BIN overrides the editor.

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
const editor = process.env.EDITOR_BIN ?? path.join(ROOT, "bin/godot.linuxbsd.editor.x86_64");
const arg = (name) => {
	const i = process.argv.indexOf(name);
	return i >= 0 ? process.argv[i + 1] : undefined;
};
const template = path.resolve(arg("--template") ?? "");
const leftOut = (arg("--left-out") ?? "").split(",").filter((x) => x);
if (!fs.existsSync(template)) {
	throw new Error("--template <web template zip> is needed");
}
const outDir = arg("--out") ? path.resolve(arg("--out")) : fs.mkdtempSync(path.join(os.tmpdir(), "slim-web-"));
fs.mkdirSync(outDir, {recursive: true});
const project = path.join(outDir, "project");
fs.mkdirSync(project, {recursive: true});
for (const f of ["project.godot", "main.gd", "main.tscn", "circle.json"]) {
	fs.copyFileSync(path.join(HERE, f), path.join(project, f));
}
fs.writeFileSync(path.join(project, "export_presets.cfg"), fs.readFileSync(path.join(HERE, "export_presets.template"), "utf8").replaceAll("@TEMPLATE@", template));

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

execFileSync(editor, ["--headless", "--path", project, "--import"], {stdio: "ignore"});
const site = path.join(outDir, "site");
fs.mkdirSync(site, {recursive: true});
execFileSync(editor, ["--headless", "--path", project, "--export-release", "Web", path.join(site, "index.html")], {stdio: "ignore"});
if (!fs.existsSync(path.join(site, "index.html"))) {
	throw new Error("the export made no index.html");
}
const wasm = fs.readdirSync(site).find((f) => f.endsWith(".wasm"));
const wasmSize = wasm ? fs.statSync(path.join(site, wasm)).size : 0;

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
const browser = await launchChrome({mode: "real", headless: false, pw});
const page = await browser.newPage({viewport: {width: 480, height: 360}});
const lines = [];
const problems = [];
page.on("console", (m) => {
	lines.push(m.text());
	if (m.type() === "error") {
		problems.push(m.text());
	}
});
page.on("pageerror", (e) => problems.push("pageerror: " + e.message));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
const t0 = Date.now();
while (!lines.some((l) => l.includes("SLIMWEB done")) && Date.now() - t0 < 60000) {
	await page.waitForTimeout(250);
}
await page.waitForTimeout(500);
const shot = path.join(outDir, "shot.png");
await page.screenshot({path: shot});
// The page is white with a 30 px black box in a corner: a page that was drawn has its dark pixels.
const dark = await page.evaluate(async (src) => {
	const img = new Image();
	img.src = src;
	await img.decode();
	const c = document.createElement("canvas");
	c.width = img.width;
	c.height = img.height;
	const g = c.getContext("2d");
	g.drawImage(img, 0, 0);
	const d = g.getImageData(0, 0, img.width, img.height).data;
	let n = 0;
	for (let i = 0; i < d.length; i += 4) {
		if (d[i] < 30 && d[i + 1] < 30 && d[i + 2] < 30) {
			n++;
		}
	}
	return n;
}, "data:image/png;base64," + fs.readFileSync(shot).toString("base64"));
await browser.close();
server.close();

console.log(`template ${template} (${fs.statSync(template).size} bytes), exported wasm ${wasmSize} bytes`);
const all = lines.join("\n");
const has = (text) => all.includes(text);
const classes = (all.match(/SLIMWEB classes tester=(\w+) view3d=(\w+) pointer3d=(\w+)/) ?? []).slice(1);
const frames = Number((all.match(/SLIMWEB lottie frames=(-?\d+)/) ?? [])[1] ?? NaN);
const out = leftOut.includes.bind(leftOut);
const checks = [
	["the project ran to its end", has("SLIMWEB done")],
	["the page is drawn (a 30 px black box is in the picture)", dark > 700],
	[out("tester") ? "HtmlUITester is not in the template" : "HtmlUITester is in the template", classes[0] === (out("tester") ? "false" : "true")],
	[out("3d") ? "HtmlView3D and HtmlPointer3D are not in the template" : "HtmlView3D and HtmlPointer3D are in the template", classes[1] === (out("3d") ? "false" : "true") && classes[2] === (out("3d") ? "false" : "true")],
	[out("lottie") ? "a <lottie> has no frames and the console says why once" : "a <lottie> loads", out("lottie") ? frames === 0 && has("no Lottie support") : frames > 0 && !has("no Lottie support")],
	[out("video") ? "a <video controls> says once that the build has no control bar" : "a <video controls> says nothing", out("video") === has("no video control bar")],
	[out("hyphenation") ? "hyphens: auto says once that the build has no built-in patterns" : "hyphens: auto says nothing", out("hyphenation") === has("no built-in hyphenation patterns")],
	["no page errors", problems.filter((p) => p.startsWith("pageerror")).length === 0],
];
for (const [name, ok] of checks) {
	console.log(`${ok ? "PASS" : "FAIL"} ${name}`);
}
for (const p of problems.slice(0, 5)) {
	console.log("  " + p.slice(0, 300));
}
console.log(all.split("\n").filter((l) => l.includes("SLIMWEB") || l.includes("this build has no")).join("\n"));
console.log(`export and shot in ${outDir}`);
process.exit(checks.every((c) => c[1]) ? 0 : 1);
