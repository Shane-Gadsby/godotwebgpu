// Look hand-off, Chrome half of the find in page look: Chrome's own find (Ctrl+F in a headed window on Xvfb, driven with xdotool)
// on look/find_in_page.html, the page's pixels taken with CDP. results/look/find_in_page_chrome.png (the first match current) and
// find_in_page_chrome_2.png (after Enter: the second). Run under xvfb-run (pb proc godot-native-window / hidden-display).
//   xvfb-run -a -s "-screen 0 1280x900x24" node look_find_chrome.mjs [query] [next-count]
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
const query = process.argv[2] || "the";
const nexts = Number(process.argv[3] || 1);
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
const sh = (cmd) => execFileSync("bash", ["-c", cmd], {encoding: "utf8"}).trim();
const browser = await launchChrome({mode: "plain", headless: false, args: ["--mute-audio", "--force-device-scale-factor=1", "--font-render-hinting=none", "--window-position=0,0", "--window-size=1000,800", "--no-first-run"]});
const page = await browser.newPage({viewport: {width: 800, height: 600}});
await page.goto(`http://127.0.0.1:${server.address().port}/look/find_in_page.html`);
await page.waitForTimeout(800);
const win = sh("xdotool search --onlyvisible --name . | tail -1"); // (the only window on the hidden display)
sh(`xdotool windowfocus --sync ${win} || true`);
const out = path.join(HERE, "results", "look");
fs.mkdirSync(out, {recursive: true});
sh(`xdotool key --window ${win} ctrl+f`);
await page.waitForTimeout(500);
sh(`xdotool type --delay 80 '${query}'`);
await page.waitForTimeout(800);
await page.screenshot({path: path.join(out, "find_in_page_chrome.png")});
for (let i = 0; i < nexts; i++) {
	sh(`xdotool key Return`);
	await page.waitForTimeout(500);
}
await page.screenshot({path: path.join(out, "find_in_page_chrome_2.png")});
// Back twice from the second match: the last one, which is inside the closed <details> and opens it.
sh(`xdotool key shift+Return`);
await page.waitForTimeout(400);
sh(`xdotool key shift+Return`);
await page.waitForTimeout(700);
await page.screenshot({path: path.join(out, "find_in_page_chrome_3.png")});
sh(`import -window root ${path.join(out, "find_in_page_chrome_window.png")}`);
await browser.close();
server.close();
