// run.sh in a WebGPU export, in headed system Chrome on the real card (task 1148): Forward+ and Mobile, the texture
// memory the probes add and every ball keeping its picture through each growth of the reflection atlas.
//
//   xvfb-run -a -s "-screen 0 1920x1080x24" node run_web.mjs --template <godot.web.template_release...zip>
//
// PLAYWRIGHT_DIR=<node_modules> as for the other harnesses. EDITOR_BIN overrides the editor, OUT=<dir> keeps the pictures.

import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, "../..");
const editor = process.env.EDITOR_BIN ?? path.join(ROOT, "bin/godot.linuxbsd.editor.x86_64");
const i = process.argv.indexOf("--template");
const template = i >= 0 ? path.resolve(process.argv[i + 1]) : path.join(ROOT, "bin/godot.web.template_release.wasm32.nothreads.dlink.zip");
if (!fs.existsSync(template)) {
	throw new Error("no web template at " + template);
}

const work = fs.mkdtempSync(path.join(os.tmpdir(), "reflection-atlas-growth-web-"));
const out = path.resolve(process.env.OUT ?? path.join(work, "shots"));
fs.mkdirSync(out, {recursive: true});
const env = {...process.env, XDG_CONFIG_HOME: path.join(work, "xdg/c"), XDG_DATA_HOME: path.join(work, "xdg/d"), XDG_CACHE_HOME: path.join(work, "xdg/k")};
const TYPES = {".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm"};

let failed = false;
const browser = await launchChrome({mode: "real"});
for (const method of ["forward_plus", "mobile"]) {
	const project = path.join(work, method);
	fs.cpSync(path.join(HERE, "project"), project, {recursive: true});
	fs.appendFileSync(path.join(project, "project.godot"), `renderer/rendering_method.web="${method}"\n`);
	fs.writeFileSync(path.join(project, "export_presets.cfg"), fs.readFileSync(path.join(HERE, "export_presets.template"), "utf8").replaceAll("@TEMPLATE@", template));
	const site = path.join(work, "site_" + method);
	fs.mkdirSync(site);
	execFileSync(editor, ["--headless", "--path", project, "--import"], {stdio: "ignore", env});
	// Not headless: the export bakes shaders, which takes a RenderingDevice.
	execFileSync(editor, ["--rendering-driver", "vulkan", "--audio-driver", "Dummy", "--path", project, "--export-release", "Web", path.join(site, "index.html")], {stdio: "ignore", env});
	const server = http.createServer((request, response) => {
		const file = path.join(site, decodeURIComponent(new URL(request.url, "http://x").pathname));
		if (!fs.existsSync(file) || !fs.statSync(file).isFile()) {
			response.writeHead(404).end();
			return;
		}
		response.writeHead(200, {"Content-Type": TYPES[path.extname(file)] ?? "application/octet-stream"});
		fs.createReadStream(file).pipe(response);
	});
	await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
	const page = await browser.newPage({viewport: {width: 512, height: 512}});
	const lines = [];
	page.on("console", (m) => lines.push(m.text()));
	page.on("pageerror", (e) => lines.push("pageerror: " + e.message));
	await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
	const end = Date.now() + 180000;
	while (Date.now() < end && !lines.some((l) => l.startsWith("RAGROW done"))) {
		await page.waitForTimeout(250);
	}
	await page.locator("canvas").screenshot({path: path.join(out, method + ".png")});
	await page.close();
	server.close();
	fs.writeFileSync(path.join(work, method + ".log"), lines.join("\n"));
	const errors = lines.filter((l) => /^(pageerror|ERROR|USER ERROR|SCRIPT ERROR)|WebGPU.*(error|invalid)/i.test(l));
	const ok = lines.includes("RAGROW done, 0 failed") && !errors.length;
	failed ||= !ok;
	console.log(`${ok ? "PASS" : "FAIL"} ${method}`);
	for (const l of lines.filter((l) => l.startsWith("RAGROW")).concat(errors.slice(0, 5))) {
		console.log("  " + l);
	}
}
await browser.close();
console.log("logs and pictures: " + work);
process.exit(failed ? 1 : 0);
