// The parity run in a browser: the same fixtures, references and comparison as run.sh, laid out by a web template in headed Chrome.
// The native run cannot see a fault that only the wasm compiler makes: from 12 December 2026 every scroll container on the web had a
// wrong scroll size, from an index past a struct member (task 1227), with the native run at 0 failures.
//
//   xvfb-run -a -s "-screen 0 1280x720x24" node run_web.mjs --template <godot.web.template_release.wasm32.nothreads.dlink.zip> [--out <dir>] [fixture ...]
//
// web_missing_fonts.txt lists the fixtures that cannot match in a web build, which has no system fonts; any other failure is a real one.
// EDITOR_BIN and PLAYWRIGHT_DIR as for the other web checks (tests/slim_web/run.mjs). Exit 1 on a failure, or a fixture without a dump.

import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";
import {compareDirs} from "./compare.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, "../../../..");
const editor = process.env.EDITOR_BIN ?? path.join(ROOT, "bin/godot.linuxbsd.editor.x86_64");
const opts = {};
const only = [];
for (let i = 2; i < process.argv.length; i++) {
	const a = process.argv[i];
	if (a.startsWith("--")) {
		opts[a.slice(2)] = process.argv[++i];
	} else {
		only.push(a.replace(/\.html$/, ""));
	}
}
const template = path.resolve(opts.template ?? "");
if (!opts.template || !fs.existsSync(template)) {
	throw new Error("--template <web template zip> is needed");
}
const outDir = opts.out ? path.resolve(opts.out) : fs.mkdtempSync(path.join(os.tmpdir(), "parity-web-"));
const project = path.join(outDir, "project"), site = path.join(outDir, "site"), results = path.join(outDir, "results");
for (const d of [project, site, results]) {
	fs.rmSync(d, {recursive: true, force: true});
	fs.mkdirSync(d, {recursive: true});
}
for (const d of ["fixtures", "fonts"]) {
	fs.cpSync(path.join(HERE, d), path.join(project, d), {recursive: true});
}
for (const f of ["parity_view.gd", "web_main.gd", "web_main.tscn"]) {
	fs.copyFileSync(path.join(HERE, f), path.join(project, f));
}
// The layout is what is measured: the lightest renderer draws it.
fs.writeFileSync(path.join(project, "project.godot"), fs.readFileSync(path.join(HERE, "project.godot"), "utf8")
	.replace("[application]\n", '[application]\n\nrun/main_scene="res://web_main.tscn"')
	.replace('"gl_compatibility"', '"mobile"'));
fs.writeFileSync(path.join(project, "export_presets.cfg"), fs.readFileSync(path.join(HERE, "../slim_web/export_presets.template"), "utf8")
	.replaceAll("@TEMPLATE@", template).replace('include_filter=""', 'include_filter="fixtures/*,fonts/*"'));

function findPlaywright() {
	const cands = [process.env.PLAYWRIGHT_DIR].filter(Boolean);
	const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
	const tests = path.join(path.dirname(path.resolve(HERE, common)), "webgpu_tests");
	for (const d of fs.readdirSync(tests)) {
		cands.push(path.join(tests, d, "node_modules"));
	}
	const found = cands.find((c) => fs.existsSync(path.join(c, "playwright", "package.json")));
	if (!found) {
		throw new Error("Playwright not found: set PLAYWRIGHT_DIR");
	}
	return found;
}

const names = only.length ? only : fs.readdirSync(path.join(HERE, "references")).filter((f) => f.endsWith(".json")).map((f) => f.slice(0, -5));
execFileSync(editor, ["--headless", "--path", project, "--import"], {stdio: "ignore"});
execFileSync(editor, ["--headless", "--path", project, "--export-release", "Web", path.join(site, "index.html")], {stdio: "ignore"});

const types = {".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm"};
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
const page = await browser.newPage({viewport: {width: 800, height: 600}, locale: "en-US"});
const problems = [];
let done = false, last = Date.now();
page.on("console", (m) => m.type() === "error" && problems.push(m.text()));
page.on("pageerror", (e) => problems.push("pageerror: " + e.message));
await page.exposeFunction("parityResult", (n, json) => {
	last = Date.now();
	fs.writeFileSync(path.join(results, path.basename(n) + ".json"), json);
});
await page.exposeFunction("parityDone", () => {
	done = true;
});
await page.addInitScript((list) => {
	window.parityFixtures = list;
}, names.join(","));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
while (!done && Date.now() - last < 30000) { // 30 s without a fixture: it is stuck
	await page.waitForTimeout(200);
}
await browser.close();
server.close();

const refs = path.join(HERE, "references");
const web = compareDirs(refs, results, names);
fs.writeFileSync(path.join(outDir, "report.json"), JSON.stringify(web, null, "\t"));
const listed = new Set(fs.readFileSync(path.join(HERE, "web_missing_fonts.txt"), "utf8").split("\n").filter((l) => l && !l.startsWith("#")));
const undumped = (f) => !fs.existsSync(path.join(results, f.name + ".json"));
const bad = web.fixtures.filter((f) => !f.ok && (!listed.has(f.name) || undumped(f)));
for (const f of bad) {
	console.log(`FAIL ${f.name}: ${f.error ?? JSON.stringify(f.worst).slice(0, 220)}`);
}
const surprises = web.fixtures.filter((f) => f.ok && listed.has(f.name)).map((f) => f.name);
if (surprises.length) {
	console.log(`listed in web_missing_fonts.txt but matching: ${surprises.join(" ")}`);
}
console.log(`parity on the web: ${bad.length} failed of ${names.length} (${web.failed - bad.length} more lack a font), ${done ? "finished" : "NOT finished"} -> ${outDir}`);
if (!done) {
	console.log(problems.slice(0, 8).map((p) => "  " + p.slice(0, 300)).join("\n"));
}
process.exit(bad.length || !done ? 1 : 0);
