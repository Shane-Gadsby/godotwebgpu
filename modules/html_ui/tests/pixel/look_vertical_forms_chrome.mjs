// Look hand-off, Chrome half of the vertical form controls look (task 360): the same states as look_vertical_forms.gd, in headless Chrome (a raster of the page; the
// GPU decides no pixel). results/look/forms_vertical_chrome_<id>.png
//   node look_vertical_forms_chrome.mjs
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const cands = [process.env.PLAYWRIGHT_DIR, path.join(HERE, "node_modules")].filter(Boolean);
const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
const mainRoot = path.dirname(path.resolve(HERE, common));
for (const d of fs.readdirSync(path.join(mainRoot, "webgpu_tests"))) {
	cands.push(path.join(mainRoot, "webgpu_tests", d, "node_modules"));
}
const pwDir = cands.find((c) => fs.existsSync(path.join(c, "playwright", "package.json")));
const types = {".html": "text/html", ".woff2": "font/woff2"};
const server = http.createServer((req, res) => {
	const file = path.join(HERE, decodeURIComponent(new URL(req.url, "http://x").pathname));
	if (!file.startsWith(HERE) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, {"content-type": types[path.extname(file)] || "application/octet-stream"});
	fs.createReadStream(file).pipe(res);
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const browser = await launchChrome({mode: "plain", headless: true, args: ["--mute-audio", "--force-device-scale-factor=1", "--font-render-hinting=none"]});
const page = await browser.newPage({viewport: {width: 800, height: 600}});
await page.goto(`http://127.0.0.1:${server.address().port}/look/forms_vertical.html`);
await page.waitForTimeout(600);
const out = path.join(HERE, "results", "look");
fs.mkdirSync(out, {recursive: true});
const states = [["a1", 2, 9], ["a2", 9, 9], ["a3", 20, 50], ["c1", 0, 0], ["b1", 2, 9], ["b3", 20, 50], ["d1", 0, 0]];
for (const [id, a, b] of states) {
	await page.evaluate(([id, a, b]) => {
		const e = document.getElementById(id);
		e.focus();
		e.setSelectionRange(a, b);
	}, [id, a, b]);
	await page.waitForTimeout(150);
	await page.screenshot({path: path.join(out, `forms_vertical_chrome_${id}.png`)});
}
await page.evaluate(() => {
	const e = document.getElementById("a3");
	e.focus();
	e.setSelectionRange(20, 50);
});
await page.keyboard.type("xy");
await page.waitForTimeout(150);
await page.screenshot({path: path.join(out, "forms_vertical_chrome_a3_typed.png")});
await browser.close();
server.close();
