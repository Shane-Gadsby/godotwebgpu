// Scroll probe, Chrome half: for every element with an id in fixtures/<name>.html (and "doc", the document's scrolling element) writes
// scrollWidth/Height, clientWidth/Height, the scroll position at rest, after scrolling as far as possible towards the start (-1e5) and
// as far as possible towards the end (+1e5), to references/<name>.json. godot_probe.gd reads the same fixtures and writes the same
// shape with HtmlView; compare.mjs checks the two. Chrome runs headless with --hide-scrollbars (Playwright's default), so a bar takes no room.
//
//   node probe.mjs [fixture ...]
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {chromeExecutable, launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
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
const names = process.argv.slice(2).map((n) => n.replace(/\.html$/, ""));
if (names.length === 0) {
	for (const f of fs.readdirSync(path.join(HERE, "fixtures"))) {
		if (f.endsWith(".html")) {
			names.push(f.slice(0, -5));
		}
	}
}
const server = http.createServer((req, res) => {
	const file = path.join(HERE, "fixtures", path.basename(decodeURIComponent(new URL(req.url, "http://x").pathname)));
	if (!fs.existsSync(file)) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, {"content-type": "text/html"});
	fs.createReadStream(file).pipe(res);
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const exe = chromeExecutable();
const browser = await launchChrome({mode: "plain", headless: true, args: ["--mute-audio", "--force-device-scale-factor=1"], pw, ...(fs.existsSync(exe) ? {executablePath: exe} : {})});
const page = await browser.newPage({viewport: {width: 800, height: 600}, deviceScaleFactor: 1});
for (const name of names) {
	await page.goto(`http://127.0.0.1:${server.address().port}/${name}.html`);
	await page.waitForTimeout(100);
	const out = await page.evaluate(() => {
		const r = (v) => Math.round(v * 100) / 100;
		const result = {};
		const items = [["doc", document.scrollingElement], ...[...document.querySelectorAll("[id]")].map((e) => [e.id, e])];
		for (const [id, el] of items) {
			const at = () => [r(el.scrollLeft), r(el.scrollTop)];
			const entry = {scroll: [el.scrollWidth, el.scrollHeight], client: [el.clientWidth, el.clientHeight], rest: at()};
			el.scrollTo(-1e5, -1e5);
			entry.min = at();
			el.scrollTo(1e5, 1e5);
			entry.max = at();
			el.scrollTo(0, 0);
			result[id] = entry;
		}
		return result;
	});
	fs.writeFileSync(path.join(HERE, "references", `${name}.json`), JSON.stringify(out, null, 1) + "\n");
	console.log(`probe: ${name}: ${Object.keys(out).length} elements`);
}
await browser.close();
server.close();
