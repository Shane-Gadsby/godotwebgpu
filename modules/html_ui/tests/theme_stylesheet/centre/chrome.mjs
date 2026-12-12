// Chrome's half of button_centre.sh: the same page (style.css linked) at 640x100, the buttons' rectangles and a picture.
// node chrome.mjs <folder with style.css> <out.png>
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {createRequire} from "node:module";
import {execFileSync} from "node:child_process";
import {fileURLToPath} from "node:url";
import {chromeExecutable, launchChrome} from "../../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const [root, out] = process.argv.slice(2);
const cands = [process.env.PLAYWRIGHT_DIR].filter(Boolean);
const common = path.dirname(path.resolve(HERE, execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim()));
for (const base of [execFileSync("git", ["rev-parse", "--show-toplevel"], {cwd: HERE, encoding: "utf8"}).trim(), common]) {
	for (const d of fs.existsSync(path.join(base, "webgpu_tests")) ? fs.readdirSync(path.join(base, "webgpu_tests")) : []) {
		cands.push(path.join(base, "webgpu_tests", d, "node_modules"));
	}
}
const pwDir = cands.find((c) => fs.existsSync(path.join(c, "playwright", "package.json")));
if (!pwDir) {
	throw new Error("Playwright not found; set PLAYWRIGHT_DIR to a node_modules folder");
}
const pw = createRequire(path.join(pwDir, "x.js"))("playwright");
const html = "<!DOCTYPE html><html><head><link rel='stylesheet' href='style.css'><style>body{margin:0;background:#14161c}.page{padding:20px}.row{display:flex;gap:8px}.page button{font:inherit}</style></head><body><div class='page'><div class='row'><button>Button</button><button class='accent'>Accent</button><button class='danger'>Danger</button><button disabled>Disabled</button></div></div></body></html>";
const server = http.createServer((req, res) => {
	const url = new URL(req.url, "http://x").pathname;
	if (url === "/page.html") {
		res.writeHead(200, {"content-type": "text/html"}).end(html);
		return;
	}
	const file = path.join(root, decodeURIComponent(url));
	if (!fs.existsSync(file) || fs.statSync(file).isDirectory()) {
		res.writeHead(404).end();
		return;
	}
	res.writeHead(200, {"content-type": "text/css"});
	fs.createReadStream(file).pipe(res);
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const browser = await launchChrome({mode: "plain", headless: true, args: ["--hide-scrollbars", "--force-device-scale-factor=1", "--font-render-hinting=none"], pw, executablePath: chromeExecutable()});
const page = await browser.newPage({viewport: {width: 640, height: 100}});
await page.goto(`http://127.0.0.1:${server.address().port}/page.html`);
await page.waitForTimeout(500);
const rects = await page.evaluate(() => [...document.querySelectorAll("button")].map((b) => {
	const r = b.getBoundingClientRect();
	return [b.textContent, r.x, r.y, r.width, r.height];
}));
console.log("RECTS " + JSON.stringify({chrome: rects}));
await page.screenshot({path: out});
await browser.close();
server.close();
