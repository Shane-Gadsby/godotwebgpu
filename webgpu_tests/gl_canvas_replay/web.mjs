// The web half of run.sh: exports ./project (copied to <work>/project by run.sh) with the editor and the WebGL 2 template given,
// draws it in headed system Chrome on the card, once with canvas replay and once with ?no_replay, and writes the pictures to
// <work>/on and <work>/off and the console to <work>/on.log and <work>/off.log, as the native runs do.
//   xvfb-run -a node web.mjs <editor binary> <web template zip> <work dir>
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const [editor, template, work] = process.argv.slice(2).map((a) => path.resolve(a));
const project = path.join(work, "project");
const preset = fs.readFileSync(path.join(HERE, "../../modules/html_ui/tests/pixel_web/export_presets.template"), "utf8")
	.replaceAll("@TEMPLATE@", template).replaceAll("@RENDERER@", "1");
fs.writeFileSync(path.join(project, "export_presets.cfg"), preset);
execFileSync(editor, ["--headless", "--path", project, "--import"], {stdio: "ignore"});
const site = path.join(work, "site");
fs.mkdirSync(site, {recursive: true});
execFileSync(editor, ["--headless", "--path", project, "--export-release", "Web", path.join(site, "index.html")], {stdio: "ignore"});
const index = path.join(site, "index.html");
// The same clock in both runs.
fs.writeFileSync(index, fs.readFileSync(index, "utf8").replace('"args":[]', '"args":["--fixed-fps","60"]'));

const types = {".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm", ".png": "image/png"};
const server = http.createServer((request, response) => {
	const file = path.join(site, decodeURIComponent(new URL(request.url, "http://x").pathname));
	if (!file.startsWith(site) || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
		response.writeHead(404);
		response.end();
		return;
	}
	response.writeHead(200, {"content-type": types[path.extname(file)] || "application/octet-stream"});
	response.end(fs.readFileSync(file));
});
await new Promise((done) => server.listen(0, "127.0.0.1", done));

const require = createRequire(path.join(process.env.PLAYWRIGHT_DIR ?? HERE, "x.js"));
const browser = await launchChrome({mode: "real", headless: false, webglOnGpu: true, pw: require("playwright")});
let failed = false;
try {
	for (const [name, query] of [["on", ""], ["off", "?no_replay"]]) {
		const page = await browser.newPage({viewport: {width: 640, height: 360}, deviceScaleFactor: 1});
		const log = [];
		page.on("console", (message) => log.push(message.text()));
		page.on("pageerror", (error) => log.push("ERROR: " + error.message));
		await page.goto(`http://127.0.0.1:${server.address().port}/index.html${query}`);
		const deadline = Date.now() + 300000;
		while (!log.includes("DONE") && Date.now() < deadline) {
			await page.waitForTimeout(500);
		}
		const renderer = await page.evaluate(() => {
			const gl = document.createElement("canvas").getContext("webgl2");
			return gl.getParameter(gl.getExtension("WEBGL_debug_renderer_info").UNMASKED_RENDERER_WEBGL);
		});
		console.log(`web ${name}: ${renderer}`);
		if (/swiftshader|llvmpipe/i.test(renderer)) {
			console.log("web: not on the card");
			failed = true;
		}
		for (const [shot, data] of await page.evaluate(() => window.shots ?? [])) {
			fs.writeFileSync(path.join(work, name, shot + ".png"), Buffer.from(data, "base64"));
		}
		fs.writeFileSync(path.join(work, name + ".log"), log.join("\n") + "\n");
		await page.close();
	}
} finally {
	await browser.close();
	server.close();
}
process.exit(failed ? 1 : 0);
