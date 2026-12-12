// Loads an exported web page in Chrome and waits for web_check.gd's `WEBCHECK result` line; exits 1 unless every check passed.
//
//   node web_run.mjs <export folder> [real|software]
//
// real: headed Chrome on the card (run it under xvfb-run, pb proc browser-gpu): WebGPU Forward+. software: headless, the swiftshader
// adapter: Forward Mobile (the adapter has too few sampled textures for Forward+).
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(process.argv[2] || ".");
const mode = process.argv[3] || "real";
const cands = [process.env.PLAYWRIGHT_DIR, path.join(HERE, "node_modules")].filter(Boolean);
try {
	const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
	const mainRoot = path.dirname(path.resolve(HERE, common));
	for (const d of fs.readdirSync(path.join(mainRoot, "webgpu_tests"))) {
		cands.push(path.join(mainRoot, "webgpu_tests", d, "node_modules"));
	}
} catch (e) {}
const pwDir = cands.find((c) => fs.existsSync(path.join(c, "playwright", "package.json")));
if (!pwDir) {
	throw new Error("Playwright not found; set PLAYWRIGHT_DIR");
}
const pw = createRequire(path.join(pwDir, "x.js"))("playwright");
const types = {".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm", ".png": "image/png"};
const server = http.createServer((req, res) => {
	const file = path.join(root, decodeURIComponent(new URL(req.url, "http://x").pathname));
	fs.readFile(file, (e, body) => {
		if (e) {
			res.writeHead(404);
			res.end();
		} else {
			res.writeHead(200, {"content-type": types[path.extname(file)] || "application/octet-stream"});
			res.end(body);
		}
	});
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const browser = await launchChrome({mode, headless: mode !== "real", pw});
const page = await (await browser.newContext({viewport: {width: 400, height: 300}})).newPage();
let result = "";
page.on("console", (m) => {
	const t = m.text();
	if (t.includes("WEBCHECK")) {
		console.log(t);
		if (t.includes("WEBCHECK result") || t.includes("WEBCHECK no picture")) {
			result = t;
		}
	}
});
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
for (let i = 0; i < 180 && !result; i++) {
	await new Promise((r) => setTimeout(r, 1000));
}
await browser.close();
server.close();
const m = result.match(/result (\d+)\/(\d+)/);
process.exit(m && m[1] === m[2] ? 0 : 1);
