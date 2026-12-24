// Web check of the documentation site's HTML and CSS playground (board task 662): serves a built docs site, opens the
// playground page in headed Chrome (WebGL 2 on the real adapter), types CSS and checks that both panes changed, that the
// link in the address opens the same text, that a heavy text still gets an answer, and that every HTML and CSS example of a
// manual page has an "Open in the playground" link that opens it.
//
//   xvfb-run -a -s "-screen 0 1600x1000x24" node run.mjs --site <godotwebgpu-docs/_build/html> [--out <dir>]
//
// The site comes from `./godot-webgpu-site.sh build` in the docs repository (the export is in _static/playground/engine/).
// PLAYWRIGHT_DIR=<node_modules> as for the other harnesses (see tests/lottie/web_check/run.mjs).

import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const arg = (name) => {
	const i = process.argv.indexOf(name);
	return i >= 0 ? process.argv[i + 1] : undefined;
};
const site = path.resolve(arg("--site") ?? "");
if (!fs.existsSync(path.join(site, "tutorials/ui/html_ui/playground.html"))) {
	throw new Error("--site <built docs site (_build/html)> is needed, with tutorials/ui/html_ui/playground.html");
}
const outDir = arg("--out") ? path.resolve(arg("--out")) : fs.mkdtempSync(path.join(os.tmpdir(), "playground-"));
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

const types = {".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".wasm": "application/wasm", ".pck": "application/octet-stream", ".png": "image/png", ".svg": "image/svg+xml", ".woff2": "font/woff2", ".json": "application/json"};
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
const base = `http://127.0.0.1:${server.address().port}`;

const pw = createRequire(path.join(findPlaywright(), "x.js"))("playwright");
const browser = await launchChrome({mode: "real", headless: false, pw});
const page = await browser.newPage({viewport: {width: 1600, height: 1000}});
const problems = [];
const results = [];
const check = (name, ok, detail = "") => {
	results.push({name, ok});
	console.log(`${ok ? "PASS" : "FAIL"} ${name}${detail ? " (" + detail + ")" : ""}`);
};
page.on("console", (m) => {
	if (m.type() === "error") {
		problems.push(m.text() + " @ " + m.location().url);
	}
});
page.on("pageerror", (e) => problems.push("pageerror: " + e.message));

// The colour at (x, y) of a frame's screenshot (the frame's own element, so the page around it does not count).
async function pixel(frameSelector, x, y) {
	const png = await page.locator(frameSelector).screenshot();
	return page.evaluate(async ([src, px, py]) => {
		const img = new Image();
		img.src = src;
		await img.decode();
		const c = document.createElement("canvas");
		c.width = img.width;
		c.height = img.height;
		const g = c.getContext("2d");
		g.drawImage(img, 0, 0);
		return Array.from(g.getImageData(px, py, 1, 1).data).slice(0, 3);
	}, ["data:image/png;base64," + png.toString("base64"), x, y]);
}

// The engine has answered the last text; the canvas is presented a frame later, so give the browser that before a pixel is read.
async function drawn(timeout = 90000) {
	await page.waitForFunction(() => {
		const r = document.getElementById("godot-playground");
		return r && r.dataset.sent && r.dataset.drawn === r.dataset.sent;
	}, null, {timeout});
	await page.waitForTimeout(300);
}

const near = (c, want, tol = 24) => c.every((v, i) => Math.abs(v - want[i]) <= tol);

// 1. The page loads, the engine starts and draws the default text; the browser pane has it too.
await page.goto(`${base}/tutorials/ui/html_ui/playground.html`);
await drawn();
check("the Godot pane draws the default text", true, await page.locator("#pg-engine-status").textContent());
const before = {godot: await pixel("#pg-engine", 4, 4), browser: await pixel("#pg-browser", 4, 4)};
check("both panes start on the default dark background", near(before.godot, [30, 36, 51]) && near(before.browser, [30, 36, 51]), JSON.stringify(before));
await page.screenshot({path: path.join(outDir, "playground.png")});

// 2. Typing CSS changes both panes.
await page.locator("#pg-css").click();
await page.keyboard.press("Control+A");
await page.keyboard.type("body { margin: 0; background: #ff0000; }");
await drawn();
const after = {godot: await pixel("#pg-engine", 4, 4), browser: await pixel("#pg-browser", 4, 4)};
check("typed CSS reaches the Godot pane", near(after.godot, [255, 0, 0]), JSON.stringify(after.godot));
check("typed CSS reaches the browser pane", near(after.browser, [255, 0, 0]), JSON.stringify(after.browser));
await page.screenshot({path: path.join(outDir, "playground-red.png")});

// 3. The link in the address holds the text: reopened, it gives the same editors and the same colour.
const url = page.url();
check("the address holds the text, compressed", /#v1=[A-Za-z0-9_-]+$/.test(url), url.slice(-60));
await page.goto("about:blank");
await page.goto(url);
await drawn();
check("a reopened link restores the CSS", (await page.locator("#pg-css").inputValue()).includes("#ff0000"));
check("a reopened link draws it in the Godot pane", near(await pixel("#pg-engine", 4, 4), [255, 0, 0]));

// 4. The HTML editor reaches both panes too (a coloured box with a known size).
await page.locator("#pg-html").click();
await page.keyboard.press("Control+A");
await page.keyboard.type('<div style="width: 60px; height: 60px; background: #00ff00"></div>');
await drawn();
check("typed HTML reaches the Godot pane", near(await pixel("#pg-engine", 30, 30), [0, 255, 0]));
check("typed HTML reaches the browser pane", near(await pixel("#pg-browser", 30, 30), [0, 255, 0]));
check("the browser pane is sandboxed without scripts or requests", await page.evaluate(() => {
	const f = document.getElementById("pg-browser");
	return f.getAttribute("sandbox") === "" && f.srcdoc.includes("Content-Security-Policy");
}));

// 5. A heavy text (20,000 elements, over the view's limit of 5,000) still gets an answer, and the engine draws the next text.
await page.locator("#pg-html").click();
await page.keyboard.press("Control+A");
await page.evaluate(() => {
	const box = document.getElementById("pg-html");
	box.value = "<b>x</b>".repeat(20000);
	box.dispatchEvent(new Event("input"));
});
await drawn();
check("a text over the element limit is answered", true, await page.locator("#pg-engine-status").textContent());
await page.evaluate(() => {
	const box = document.getElementById("pg-html");
	box.value = '<div style="width: 60px; height: 60px; background: #0000ff"></div>';
	box.dispatchEvent(new Event("input"));
});
await drawn();
check("the engine draws the next text after it", near(await pixel("#pg-engine", 30, 30), [0, 0, 255]));

// 6. The manual's examples: every HTML and CSS block of a page has a link, and a link opens its block.
const manual = `${base}/tutorials/ui/html_ui/first_html_ui.html`;
await page.goto(manual);
const counts = await page.evaluate(() => ({
	blocks: document.querySelectorAll("div.highlight-html, div.highlight-css").length,
	links: document.querySelectorAll("p.playground-open a").length,
}));
check("every HTML and CSS example has a playground link", counts.blocks > 0 && counts.blocks === counts.links, JSON.stringify(counts));
await page.waitForFunction(() => document.querySelector("p.playground-open a").href.includes("#v"));
const firstHtml = await page.evaluate(() => document.querySelector("div.highlight-html pre").textContent.trim().split("\n")[0]);
await page.locator("p.playground-open a").first().click();
await page.waitForSelector("#pg-html");
await drawn();
check("a manual link opens its example", (await page.locator("#pg-html").inputValue()).split("\n")[0].trim() === firstHtml.trim(), firstHtml);
await page.screenshot({path: path.join(outDir, "playground-from-manual.png")});

// Not the playground's: the docs server's missing favicon, and an engine message that the first page with a class selector prints on
// every build since 23 December ("Unicode parsing error ... Unexpected NUL character", native too; webgpu_notes/pending/662.md). Listed so
// a fix shows up as a line that no longer appears, and the exclusion can go.
const known = (p) => p.includes("/favicon.ico") || p.includes("Unexpected NUL character");
const unknown = problems.filter((p) => !known(p));
if (problems.length > unknown.length) {
	console.log(`NOTE ${problems.length - unknown.length} known console error(s) left out`);
}
check("no console errors", unknown.length === 0, unknown.slice(0, 3).join(" | "));
await browser.close();
server.close();
const failed = results.filter((r) => !r.ok).length;
console.log(`${results.length - failed}/${results.length} checks passed; screenshots in ${outDir}`);
process.exit(failed ? 1 : 0);
