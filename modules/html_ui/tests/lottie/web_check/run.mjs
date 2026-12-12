// Web check of the Lottie element: exports this folder's project with the worktree's editor and nothreads web template (the
// template is named in export_presets.cfg, nothing is installed anywhere), opens it in headed Chrome on the real adapter and checks
// what main.gd prints (LOTTIEWEB lines) and that the dot of the animation is in the screenshot.
//
//   xvfb-run -a -s "-screen 0 1280x720x24" node run.mjs [--out <export dir>]
//
// PLAYWRIGHT_DIR=<node_modules> as for the other harnesses. Needs bin/godot.web.template_release.wasm32.nothreads.zip built from
// this tree (scons platform=web target=template_release dlink_enabled=no webgpu=yes opengl3=no threads=no) and the editor.

import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, "../../../../..");
const editor = process.env.EDITOR_BIN ?? path.join(ROOT, "bin/godot.linuxbsd.editor.x86_64");
const outArg = process.argv.indexOf("--out");
const outDir = outArg >= 0 ? path.resolve(process.argv[outArg + 1]) : fs.mkdtempSync(path.join(os.tmpdir(), "lottie-web-"));
fs.mkdirSync(outDir, {recursive: true});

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

execFileSync(editor, ["--headless", "--path", HERE, "--import"], {stdio: "ignore"});
execFileSync(editor, ["--headless", "--path", HERE, "--export-release", "Web", path.join(outDir, "index.html")], {stdio: "ignore"});
if (!fs.existsSync(path.join(outDir, "index.html"))) {
	throw new Error("the export made no index.html");
}

const types = {".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm", ".pck": "application/octet-stream", ".png": "image/png"};
const server = http.createServer((req, res) => {
	const file = path.join(outDir, decodeURIComponent(new URL(req.url, "http://x").pathname));
	if (!file.startsWith(outDir) || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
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
const page = await browser.newPage({viewport: {width: 400, height: 300}});
const lines = [];
const problems = [];
page.on("console", (m) => {
	lines.push(m.text());
	if (m.type() === "error" || (m.type() === "warning" && m.text().includes("WARNING:"))) {
		problems.push(m.text());
	}
});
page.on("pageerror", (e) => problems.push("pageerror: " + e.message));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
const t0 = Date.now();
while (!lines.some((l) => l.includes("LOTTIEWEB done")) && Date.now() - t0 < 60000) {
	await page.waitForTimeout(250);
}
const shot = path.join(outDir, "shot.png");
await page.screenshot({path: shot});
// The animation is drawn at 200 px (its 100 px composition at 2x) from (20, 20): its red dot must be in that box.
const red = await page.evaluate(async (src) => {
	const img = new Image();
	img.src = src;
	await img.decode();
	const c = document.createElement("canvas");
	c.width = img.width;
	c.height = img.height;
	const g = c.getContext("2d");
	g.drawImage(img, 0, 0);
	const d = g.getImageData(20, 20, 200, 200).data;
	let n = 0;
	for (let i = 0; i < d.length; i += 4) {
		if (d[i] > 200 && d[i + 1] < 60 && d[i + 2] < 60) {
			n++;
		}
	}
	return n;
}, "data:image/png;base64," + fs.readFileSync(shot).toString("base64"));
await browser.close();
server.close();

const out = lines.filter((l) => l.includes("LOTTIEWEB"));
console.log(out.join("\n"));
console.log(`red pixels in the animation's box: ${red}`);
const load = out.find((l) => l.includes("loaded")) ?? "";
const frames = out.find((l) => l.includes("frames ")) ?? "";
const m = frames.match(/frames (\d+) (\d+) playing=(\w+)/);
const checks = [
	["file loaded (60 frames at 30 fps, 2 s)", /frames=60 rate=30\.0 duration=2\.00/.test(load)],
	["the clock moved between two reads", !!m && Number(m[2]) !== Number(m[1]) && m[3] === "true"],
	["the loop event fired", out.some((l) => /loops=[1-9]/.test(l))],
	["the dot is drawn", red > 100],
	["no console errors or warnings", problems.length === 0],
];
for (const [name, ok] of checks) {
	console.log(`${ok ? "PASS" : "FAIL"} ${name}`);
}
for (const p of problems.slice(0, 5)) {
	console.log("  " + p.slice(0, 300));
}
console.log(`export and shot in ${outDir}`);
process.exit(checks.every((c) => c[1]) ? 0 : 1);
