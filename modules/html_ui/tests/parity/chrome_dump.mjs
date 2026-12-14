// Parity harness, Chrome half: dumps the DOM geometry of every fixture in the DESIGN.md "Layout dump" format.
//
//   node chrome_dump.mjs [fixture-name ...] [--out references] [--fixtures fixtures] [--quiet]
//
// Headless Chrome is right here (pb proc browser-headless): only DOM geometry is read, nothing GPU-rendered matters.
// The system Chrome (channel "chrome") is used when installed, else Playwright's own chromium; the output says which.
// Fixtures are served over a local http server on a random free port so `@font-face` URLs work as in a page.

import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {chromeExecutable, launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));

export const VIEWPORT = {width: 800, height: 600};

// ---- find an existing Playwright install rather than installing another copy ----
function findPlaywright() {
	const cands = [];
	if (process.env.PLAYWRIGHT_DIR) {
		cands.push(process.env.PLAYWRIGHT_DIR);
	}
	cands.push(path.join(HERE, "node_modules"));
	let root = null;
	try {
		root = execFileSync("git", ["rev-parse", "--show-toplevel"], {cwd: HERE, encoding: "utf8"}).trim();
		const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
		const mainRoot = path.dirname(path.resolve(HERE, common));
		for (const r of [root, mainRoot]) {
			if (fs.existsSync(path.join(r, "webgpu_tests"))) {
				for (const d of fs.readdirSync(path.join(r, "webgpu_tests"))) {
					cands.push(path.join(r, "webgpu_tests", d, "node_modules"));
				}
			}
		}
	} catch (e) {
		/* not in a git checkout: only the explicit candidates */
	}
	for (const c of cands) {
		if (fs.existsSync(path.join(c, "playwright", "package.json"))) {
			return c;
		}
	}
	throw new Error("Playwright not found. Set PLAYWRIGHT_DIR to a node_modules folder that holds `playwright` (e.g. webgpu_tests/screenshot_comparison/node_modules), or run `npm i playwright` here.\nTried:\n  " + cands.join("\n  "));
}

// Blink does not lay a <select> out again when a web font arrives after the select's first layout: its text then sits half a pixel
// higher than in a select laid out once the font is there (a clone made after the load, or the same select hidden and shown again,
// has no such offset: task 309). A reference is the settled layout, so every select is laid out again before it is measured or shot.
const settleSelects = () => {
	for (const s of document.querySelectorAll("select")) {
		const style = s.getAttribute("style");
		s.style.display = "none";
		s.getBoundingClientRect();
		if (style === null) {
			s.removeAttribute("style");
		} else {
			s.setAttribute("style", style);
		}
	}
};

// ---- the in-page walker (a function body evaluated in the page) ----
// Border box via getBoundingClientRect plus scroll offsets (page space), text fragments via Range.getClientRects of
// each child text node. Skips <head> and everything display:none or display:contents (no box), and <br>/<wbr>
// (their only "box" is a zero-width line-break marker). Path: tag names with :nth-child(n) from html down, but the
// singletons html and body carry no suffix (the DESIGN.md example: "html>body>div:nth-child(2)").
function pageWalker() {
	const r3 = (v) => Math.round(v * 1000) / 1000;
	const sx = window.scrollX, sy = window.scrollY;
	// <meta name="parity-scroll">: the fixture is about scrollable overflow, so every scroll container (overflow hidden, scroll or auto,
	// html and body aside) also reports scrollWidth and scrollHeight; compare.mjs checks them when the reference has them.
	const wantScroll = !!document.querySelector('meta[name="parity-scroll"]');
	const SCROLLY = new Set(["hidden", "scroll", "auto"]);
	const boxes = [];
	const SKIP_TAGS = new Set(["head", "br", "wbr", "script", "style", "link", "meta", "title", "template", "noscript"]);
	function nth(el) {
		let n = 1;
		for (let s = el.previousElementSibling; s; s = s.previousElementSibling) {
			n++;
		}
		return n;
	}
	// content-visibility does nothing on a table, a row, a row group or a column (Chrome 159 lays them out and paints them whole); a cell and a
	// caption skip their contents.
	const CV_IGNORED = new Set(["table", "inline-table", "table-row", "table-row-group", "table-header-group", "table-footer-group", "table-column", "table-column-group"]);
	function cvHidden(cs) {
		return cs.contentVisibility === "hidden" && !CV_IGNORED.has(cs.display);
	}
	function walk(el, parentPath) {
		const tag = el.tagName.toLowerCase();
		if (SKIP_TAGS.has(tag)) {
			return;
		}
		const cs = getComputedStyle(el);
		if (cs.display === "none") {
			return;
		}
		const seg = tag === "html" || tag === "body" ? tag : tag + ":nth-child(" + nth(el) + ")";
		const p = parentPath ? parentPath + ">" + seg : seg;
		if (cs.display !== "contents") {
			const b = el.getBoundingClientRect();
			const text = [];
			for (const n of el.childNodes) {
				if (n.nodeType !== Node.TEXT_NODE) {
					continue;
				}
				const range = document.createRange();
				range.selectNodeContents(n);
				for (const q of range.getClientRects()) {
					if (q.width === 0 && q.height === 0) {
						continue;
					}
					text.push([r3(q.x + sx), r3(q.y + sy), r3(q.width), r3(q.height)]);
				}
			}
			// content-visibility: hidden (hidden=until-found): the contents are skipped, not laid out, so Chrome reports nothing sensible for
			// them; the dump stops at the box, with no text and no descendants (LayoutTree::dump does the same).
			// content-visibility: auto is skipped when its contents are off screen: Chrome says so through checkVisibility() of a child
			// element (false in a subtree the element's own content-visibility skips), so a fixture's auto element has one.
			const skipped = cvHidden(cs) || (cs.contentVisibility === "auto" && el.firstElementChild && !el.firstElementChild.checkVisibility({contentVisibilityAuto: true}));
			if (skipped) {
				text.length = 0;
			}
			const entry = {path: p, id: el.id || "", tag: tag, x: r3(b.x + sx), y: r3(b.y + sy), w: r3(b.width), h: r3(b.height), text: text};
			if (wantScroll && tag !== "html" && tag !== "body" && (SCROLLY.has(cs.overflowX) || SCROLLY.has(cs.overflowY))) {
				entry.scroll = [el.scrollWidth, el.scrollHeight];
			}
			boxes.push(entry);
		}
		if (cvHidden(cs) || (cs.contentVisibility === "auto" && el.firstElementChild && !el.firstElementChild.checkVisibility({contentVisibilityAuto: true}))) {
			return;
		}
		for (const c of el.children) {
			walk(c, p);
		}
	}
	walk(document.documentElement, "");
	return {viewport: [window.innerWidth, window.innerHeight], boxes: boxes};
}

// <meta name="parity-open" content="modal:#d; popover:#p@#invoker; show:#e">: what a fixture opens before it is measured
// (a modal dialog, a popover with its invoker as the source, a dialog in place). godot_dump.gd reads the same meta, so both
// sides open the same things; the elements go to the top layer.
function parityOpen() {
	const meta = document.querySelector('meta[name="parity-open"]');
	if (!meta) {
		return;
	}
	for (const item of meta.content.split(";")) {
		const m = item.trim().match(/^(\w+):(#[\w-]+)(?:@(#[\w-]+))?$/);
		if (!m) {
			continue;
		}
		const el = document.querySelector(m[2]);
		const src = m[3] ? document.querySelector(m[3]) : null;
		if (m[1] === "modal") {
			el.showModal();
		} else if (m[1] === "show") {
			el.show();
		} else if (m[1] === "popover") {
			if (src) {
				el.showPopover({source: src});
			} else {
				el.showPopover();
			}
		}
	}
}

function serve(rootDir) {
	const types = {".html": "text/html", ".woff2": "font/woff2", ".ttf": "font/ttf", ".css": "text/css", ".png": "image/png", ".svg": "image/svg+xml"};
	const server = http.createServer((req, res) => {
		const rel = decodeURIComponent(new URL(req.url, "http://x").pathname);
		const file = path.join(rootDir, rel);
		if (!file.startsWith(rootDir) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) {
			res.writeHead(404);
			res.end("not found");
			return;
		}
		res.writeHead(200, {"content-type": types[path.extname(file)] || "application/octet-stream", "cache-control": "no-store"});
		fs.createReadStream(file).pipe(res);
	});
	return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server)));
}

// A Chrome profile that has the hyphenation dictionaries (`hyphen-data/`, installed by the component updater; headless Chrome with
// Playwright's default flags never loads them). They are copied from the user's Chrome (CHROME_HYPHEN_DATA, else ~/.config/google-chrome/
// hyphen-data), which keeps the run offline; when there is none the profile is empty and the update downloads them, which
// waitForHyphenation() waits for.
function hyphenProfile() {
	const dir = fs.mkdtempSync(path.join(os.tmpdir(), "chrome-hyphen-profile-"));
	const src = process.env.CHROME_HYPHEN_DATA || path.join(os.homedir(), ".config", "google-chrome", "hyphen-data");
	if (fs.existsSync(src)) {
		fs.cpSync(src, path.join(dir, "hyphen-data"), {recursive: true});
	}
	return dir;
}

// Waits until hyphens: auto breaks a long word in an English box, which says the dictionary is loaded (it arrives after start-up).
async function waitForHyphenation(ctx, port) {
	const page = await ctx.newPage();
	await page.goto(`http://127.0.0.1:${port}/`);
	for (let i = 0; i < 120; i++) {
		const hyphenated = await page.evaluate(() => {
			const d = document.createElement("div");
			d.lang = "en";
			d.style.cssText = "hyphens:auto;width:30px;font:16px sans-serif;position:absolute";
			d.textContent = "dictionary";
			document.body.appendChild(d);
			const lines = d.getBoundingClientRect().height > 30;
			d.remove();
			return lines;
		});
		if (hyphenated) {
			await page.close();
			return;
		}
		await new Promise((r) => setTimeout(r, 1000));
	}
	throw new Error("Chrome has no hyphenation dictionary: copy its hyphen-data folder from a Chrome that has it and set CHROME_HYPHEN_DATA, or let this one reach the network");
}

export async function main(argv) {
	const names = [];
	let outDir = path.join(HERE, "references");
	let fixDir = path.join(HERE, "fixtures");
	let quiet = false;
	for (let i = 0; i < argv.length; i++) {
		if (argv[i] === "--out") {
			outDir = path.resolve(argv[++i]);
		} else if (argv[i] === "--fixtures") {
			fixDir = path.resolve(argv[++i]);
		} else if (argv[i] === "--quiet") {
			quiet = true;
		} else {
			names.push(argv[i].replace(/\.html$/, ""));
		}
	}
	fs.mkdirSync(outDir, {recursive: true});
	const all = fs.readdirSync(fixDir).filter((f) => f.endsWith(".html")).map((f) => f.slice(0, -5)).sort();
	const todo = names.length ? names : all;
	for (const n of todo) {
		if (!all.includes(n)) {
			throw new Error("no such fixture: " + n);
		}
	}

	const pwDir = findPlaywright();
	const require = createRequire(path.join(pwDir, "x.js"));
	const pw = require("playwright");

	const server = await serve(HERE);
	const port = server.address().port;
	let failed = 0;
	// Fixtures named sb_* are about classic scrollbars, which take room in Chrome: those run without --hide-scrollbars (and the
	// Godot side sets HtmlView.scrollbar_style to classic for them). Fixtures named hyph_* need Chrome's hyphenation dictionaries, which
	// a fresh profile does not have: they run in a profile that holds them (hyphenProfile()). Every other fixture hides the bars, as it
	// always did.
	// Fixtures named lanes_* use display: grid-lanes, which Chrome 159 only has behind --enable-experimental-web-platform-features.
	const kinds = [{name: "plain", match: (n) => !n.startsWith("sb_") && !n.startsWith("hyph_") && !n.startsWith("lanes_")}, {name: "classic", match: (n) => n.startsWith("sb_")}, {name: "hyphen", match: (n) => n.startsWith("hyph_")}, {name: "lanes", match: (n) => n.startsWith("lanes_")}];
	for (const kind of kinds) {
		const classic = kind.name === "classic";
		const group = todo.filter(kind.match);
		if (!group.length) {
			continue;
		}
		let browser, ctx, channelUsed, version, profile;
		// headless: true on purpose: DOM geometry only, no GPU involved (pb proc browser-headless).
		// The engine formats dates and times as en-US does (12-hour times, month first), so the references do too, whatever the machine's locale is.
		process.env.LANG = "en_US.UTF-8";
		process.env.LANGUAGE = "en_US:en";
		const args = ["--lang=en-US", "--mute-audio", "--disable-background-timer-throttling", "--disable-renderer-backgrounding", "--disable-backgrounding-occluded-windows", "--force-device-scale-factor=1"];
		if (!classic) {
			args.unshift("--hide-scrollbars");
		}
		if (kind.name === "lanes") {
			args.push("--enable-experimental-web-platform-features");
		}
		// Playwright adds --hide-scrollbars to a headless Chrome by itself: classic scrollbars need it gone. It adds
		// --disable-component-update too, which is what keeps the hyphenation dictionaries from loading.
		const ignoreDefaultArgs = classic ? ["--hide-scrollbars"] : [];
		const systemChrome = chromeExecutable();
		const hyphen = kind.name === "hyphen";
		if (hyphen) {
			ignoreDefaultArgs.push("--disable-component-update");
		}
		// webgpu_tests/lib/launch.mjs is the one place a Playwright launch is made. 'plain' mode with the system Chrome when it is
		// installed, else Playwright's own chromium; either way headless is spelled out.
		const launch = {mode: "plain", headless: true, args, pw, ignoreDefaultArgs};
		if (fs.existsSync(systemChrome)) {
			launch.executablePath = systemChrome;
			channelUsed = "chrome (system)";
		} else {
			channelUsed = "chromium (playwright bundled)";
		}
		if (hyphen) {
			profile = hyphenProfile();
			launch.userDataDir = profile;
			launch.launchOptions = {viewport: VIEWPORT, deviceScaleFactor: 1};
			ctx = await launchChrome(launch);
			version = await (await ctx.newPage()).evaluate(() => navigator.userAgent.match(/Chrome\/([\d.]+)/)[1]);
			await waitForHyphenation(ctx, port);
		} else {
			browser = await launchChrome(launch);
			version = browser.version();
			ctx = await browser.newContext({viewport: VIEWPORT, deviceScaleFactor: 1});
		}
		console.log(`chrome_dump: ${channelUsed} ${version}, headless, ${VIEWPORT.width}x${VIEWPORT.height} dsf 1, http://127.0.0.1:${port}/, ${group.length} fixtures${classic ? ", classic scrollbars" : ""}${hyphen ? ", with hyphenation dictionaries" : ""}`);

		for (const n of group) {
			const page = await ctx.newPage();
			const problems = [];
			page.on("pageerror", (e) => problems.push("pageerror: " + e.message));
			page.on("requestfailed", (r) => problems.push("request failed: " + r.url()));
			try {
				await page.goto(`http://127.0.0.1:${port}/fixtures/${n}.html`, {waitUntil: "load"});
				// Load every declared face (a bold face the page does not use stays "unloaded" otherwise), then settle.
				await page.evaluate(() => Promise.all([...document.fonts].map((f) => f.load())));
				await page.evaluate(() => document.fonts.ready);
				// The fonts must really have loaded: a silent system-font fallback would make the reference meaningless.
				const fonts = await page.evaluate(() => [...document.fonts].map((f) => f.family + " " + f.weight + " " + f.status));
				if (!fonts.length || fonts.some((f) => !f.endsWith(" loaded"))) {
					problems.push("fonts not loaded: " + JSON.stringify(fonts));
				}
				await page.evaluate(settleSelects);
				await page.evaluate(parityOpen);
				await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r))));
				// content-visibility: auto elements are unlocked by an intersection observer, a frame or two after the first layout, and each
				// one that opens moves the ones below it: wait until the sizes stop changing.
				await page.evaluate(async () => {
					if (!document.documentElement.outerHTML.includes("content-visibility")) {
						return;
					}
					let last = "";
					for (let i = 0; i < 40; i++) {
						await new Promise((r) => setTimeout(r, 50));
						const now = document.documentElement.scrollHeight + ":" + [...document.querySelectorAll("*")].filter((e) => e.firstElementChild && !e.firstElementChild.checkVisibility({contentVisibilityAuto: true})).length;
						if (now === last && i > 3) {
							break;
						}
						last = now;
					}
				});
				const dump = await page.evaluate(pageWalker);
				dump.fixture = n;
				// <meta name="parity-tolerance" content="1.1">: a fixture whose Chrome numbers come from rules that are only measured (ruby
				// annotation offsets) says so; compare.mjs then allows that many px for it instead of the default.
				dump.tolerance = await page.evaluate(() => {
					const m = document.querySelector('meta[name="parity-tolerance"]');
					return m ? parseFloat(m.content) : 0;
				});
				dump.generator = {browser: channelUsed, version: version};
				if (dump.viewport[0] !== VIEWPORT.width || dump.viewport[1] !== VIEWPORT.height) {
					problems.push("viewport is " + dump.viewport.join("x"));
				}
				if (!problems.length) {
					fs.writeFileSync(path.join(outDir, n + ".json"), JSON.stringify(dump, null, 1) + "\n");
				}
				if (!quiet && !problems.length) {
					console.log(`  ${n}: ${dump.boxes.length} boxes`);
				}
			} catch (e) {
				problems.push(String(e));
			}
			if (problems.length) {
				failed++;
				console.error(`  ${n}: FAILED ${problems.join("; ")}`);
			}
			await page.close();
		}
		await (browser || ctx).close();
		if (profile) {
			fs.rmSync(profile, {recursive: true, force: true});
		}
	}
	server.close();
	if (failed) {
		console.error(`chrome_dump: ${failed} fixture(s) failed`);
		process.exitCode = 1;
	}
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
	main(process.argv.slice(2)).catch((e) => {
		console.error(e.message || e);
		process.exit(1);
	});
}
