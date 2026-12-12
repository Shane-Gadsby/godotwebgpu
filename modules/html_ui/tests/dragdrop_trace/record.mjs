// Records what Chrome does for a drag, as the reference of the [HtmlUI][DragDrop] "chrome trace" tests (task 216).
//
//   node record.mjs [--out chrome_trace.json] [scenario ...]
//
// Real pointer input through the DevTools protocol: Input.dispatchMouseEvent presses and moves (Input.setInterceptDrags turns
// the drag that starts into Input.dragIntercepted), then Input.dispatchDragEvent (dragEnter, dragOver, drop, dragCancel)
// plays the pointer over the page, and the mouse release ends it. Headless Chrome is right: nothing is rendered by a GPU.
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {createRequire} from "node:module";
import {chromeExecutable, launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));

function findPlaywright() {
	const cands = [process.env.PLAYWRIGHT_DIR, path.join(HERE, "node_modules")].filter(Boolean);
	const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
	const mainRoot = path.dirname(path.resolve(HERE, common));
	for (const r of [mainRoot]) {
		for (const d of fs.readdirSync(path.join(r, "webgpu_tests"))) {
			cands.push(path.join(r, "webgpu_tests", d, "node_modules"));
		}
	}
	for (const c of cands) {
		if (fs.existsSync(path.join(c, "playwright", "package.json"))) {
			return c;
		}
	}
	throw new Error("Playwright not found; set PLAYWRIGHT_DIR");
}

// Each scenario: the page's configuration (cfg, see fixture.html), then steps. "down x y" presses the left button, "move x y" is the
// first mouse move (it starts the drag), "over x y" is the pointer over the page during the drag (the first one is Chrome's
// dragEnter followed by dragOver, as a real browser sends them; the others are dragOver), "drop x y" releases over the page and
// "cancel" is Input.dispatchDragEvent's dragCancel. Every drop is at the position of the step before it.
const OVER = {over: {b: true}};
const SCENARIOS = {
	accept_drop: {cfg: {over: {b: true}, effect: {b: "move"}}, steps: ["down 50 50", "move 50 60", "over 50 150", "over 50 160", "drop 50 160"]},
	accept_drop_prevented: {cfg: {over: {b: true}, drop: {b: true}, effect: {b: "move"}}, steps: ["down 50 50", "move 50 60", "over 50 150", "drop 50 150"]},
	accept_drop_prevented_copy: {cfg: {over: {b: true}, drop: {b: true}, effect: {b: "copy"}, effectAllowed: "copyMove"}, steps: ["down 50 50", "move 50 60", "over 50 150", "drop 50 150"]},
	effect_not_allowed: {cfg: {over: {b: true}, drop: {b: true}, effect: {b: "link"}, effectAllowed: "copyMove"}, steps: ["down 50 50", "move 50 60", "over 50 150", "drop 50 150"]},
	effect_none: {cfg: {over: {b: true}, drop: {b: true}, effect: {b: "none"}}, steps: ["down 50 50", "move 50 60", "over 50 150", "drop 50 150"]},
	nothing_accepts: {cfg: {}, steps: ["down 50 50", "move 50 60", "over 50 150", "over 50 250", "over 50 251", "drop 50 251"]},
	enter_only: {cfg: {enter: {b: true}}, steps: ["down 50 50", "move 50 60", "over 50 150", "over 50 151", "drop 50 151"]},
	enter_only_drop_listener: {cfg: {enter: {b: true}, drop: {b: true}}, steps: ["down 50 50", "move 50 60", "over 50 150", "drop 50 150"]},
	cancel: {cfg: {over: {b: true}}, steps: ["down 50 50", "move 50 60", "over 50 150", "cancel"]},
	nested_parent_accepts: {cfg: {over: {p: true}, effect: {p: "move"}}, steps: ["down 50 50", "move 50 60", "over 210 10", "over 211 10", "over 260 60", "over 261 61", "over 210 10", "over 211 10", "over 50 150", "over 50 151", "drop 50 151"]},
	nested_child_accepts: {cfg: {over: {q: true}}, steps: ["down 50 50", "move 50 60", "over 210 10", "over 260 60", "over 261 61", "over 210 10"]},
	nested_drop_on_child: {cfg: {over: {p: true}, effect: {p: "move"}}, steps: ["down 50 50", "move 50 60", "over 260 60", "over 261 61", "drop 261 61"]},
	body_accepts: {cfg: {over: {body: true}, effect: {body: "move"}}, steps: ["down 50 50", "move 50 60", "over 50 150", "over 50 151", "drop 50 151"]},
	page_background: {cfg: {over: {body: true}, effect: {body: "move"}}, steps: ["down 50 50", "move 50 60", "over 700 500", "over 701 500", "drop 701 500"]},
	text_input: {cfg: {over: {t: true}, effect: {t: "move"}}, steps: ["down 50 50", "move 50 60", "over 300 270", "over 301 270", "drop 301 270"]},
	dragstart_prevented: {cfg: {dragstartPrevent: true, over: {b: true}}, steps: ["down 50 50", "move 50 60"]},
	same_target_repeat: {cfg: {over: {b: true}, effect: {b: "move"}}, steps: ["down 50 50", "move 50 60", "over 50 150", "over 50 151", "over 50 152", "over 50 153", "drop 50 153"]},
	self_target: {cfg: {over: {a: true}, effect: {a: "move"}}, steps: ["down 50 50", "move 50 60", "over 50 70", "over 50 71", "drop 50 71"]},
	two_accepting: {cfg: {over: {b: true, c: true}, effect: {b: "move", c: "copy"}}, steps: ["down 50 50", "move 50 60", "over 50 150", "over 50 250", "over 50 251", "drop 50 251"]},
	leave_to_nothing_then_back: {cfg: {over: {b: true}, effect: {b: "move"}}, steps: ["down 50 50", "move 50 60", "over 50 150", "over 50 151", "over 600 400", "over 601 400", "over 50 150", "over 50 151", "drop 50 151"]},
};
// The default drop effect for each effectAllowed, with no modifier key (the drop zone cancels dragover and writes nothing).
for (const allowed of ["uninitialized", "none", "copy", "copyLink", "copyMove", "all", "link", "linkMove", "move"]) {
	SCENARIOS[`default_effect_${allowed}`] = {cfg: {over: {b: true}, effectAllowed: allowed === "uninitialized" ? null : allowed}, steps: ["down 50 50", "move 50 60", "over 50 150", "over 50 151", "drop 50 151"]};
}

function serve() {
	const html = fs.readFileSync(path.join(HERE, "fixture.html"));
	const server = http.createServer((req, res) => {
		res.writeHead(200, {"content-type": "text/html"});
		res.end(html);
	});
	return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server)));
}

async function run(page, cdp, name, sc) {
	await page.goto(page.url(), {waitUntil: "load"});
	await page.evaluate((cfg) => {
		Object.assign(window.cfg, cfg);
		window.log.length = 0;
	}, sc.cfg);
	let data = null;
	cdp.removeAllListeners("Input.dragIntercepted");
	cdp.on("Input.dragIntercepted", (e) => {
		data = e.data;
	});
	const settle = () => page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r))));
	const mouse = async (type, x, y, extra) => {
		await cdp.send("Input.dispatchMouseEvent", {type, x, y, button: "left", buttons: type === "mouseReleased" ? 0 : 1, clickCount: type === "mouseMoved" ? 0 : 1, ...extra});
	};
	let started = false;
	let entered = false;
	for (const s of sc.steps) {
		const [op, xs, ys, ms] = s.split(" ");
		const x = Number(xs), y = Number(ys), modifiers = Number(ms || 0);
		if (op === "down") {
			await mouse("mousePressed", x, y);
		} else if (op === "move") {
			await mouse("mouseMoved", x, y);
			await settle();
			if (data === null) {
				await mouse("mouseMoved", x, y + 1);
				await mouse("mouseMoved", x, y + 2);
				await new Promise((r) => setTimeout(r, 100));
			}
			started = started || data !== null;
		} else if (op === "enter") {
			await cdp.send("Input.dispatchDragEvent", {type: "dragEnter", x, y, data, modifiers});
			entered = true;
		} else if (op === "over") {
			if (!data) throw new Error(name + ": no drag was intercepted");
			if (!entered) {
				await cdp.send("Input.dispatchDragEvent", {type: "dragEnter", x, y, data, modifiers});
				entered = true;
			}
			await cdp.send("Input.dispatchDragEvent", {type: "dragOver", x, y, data, modifiers});
		} else if (op === "drop") {
			if (!data) throw new Error(name + ": no drag was intercepted");
			await cdp.send("Input.dispatchDragEvent", {type: "drop", x, y, data, modifiers});
		} else if (op === "cancel") {
			await cdp.send("Input.dispatchDragEvent", {type: "dragCancel", x: 0, y: 0, data});
		}
		await settle();
		await new Promise((res) => setTimeout(res, Number(process.env.STEP_MS || 0)));
	}
	if (data) {
		await mouse("mouseReleased", 1, 1);
	}
	await settle();
	await new Promise((r) => setTimeout(r, 100));
	const log = await page.evaluate(() => window.log);
	// One string per event: "type@target dropEffect", then " cancelled" when a listener cancelled it.
	return {steps: sc.steps, cfg: sc.cfg, events: log.map((e) => `${e.type}@${e.target} ${e.dropEffect}${e.prevented ? " cancelled" : ""}`)};
}

const argv = process.argv.slice(2);
let out = null;
const names = [];
for (let i = 0; i < argv.length; i++) {
	if (argv[i] === "--out") out = argv[++i];
	else names.push(argv[i]);
}
const pwDir = findPlaywright();
const pw = createRequire(path.join(pwDir, "x.js"))("playwright");
const server = await serve();
const url = `http://127.0.0.1:${server.address().port}/`;
const browser = await launchChrome({mode: "plain", headless: true, pw, args: ["--mute-audio", "--force-device-scale-factor=1", "--disable-background-timer-throttling", "--disable-renderer-backgrounding", "--disable-backgrounding-occluded-windows"], executablePath: fs.existsSync(chromeExecutable()) ? chromeExecutable() : undefined});
const result = {generator: {browser: "chrome", version: browser.version()}, scenarios: {}};
try {
	const ctx = await browser.newContext({viewport: {width: 800, height: 600}, deviceScaleFactor: 1});
	const page = await ctx.newPage();
	await page.goto(url, {waitUntil: "load"});
	const cdp = await ctx.newCDPSession(page);
	await cdp.send("Input.setInterceptDrags", {enabled: true});
	for (const [name, sc] of Object.entries(SCENARIOS)) {
		if (names.length && !names.includes(name)) continue;
		const r = await run(page, cdp, name, sc);
		result.scenarios[name] = r;
		console.log(name + ": " + r.events.join(", "));
	}
} finally {
	await browser.close();
	server.close();
}
if (out) {
	// One event per line, so a change in what Chrome does reads as a diff.
	const lines = [`{"generator": ${JSON.stringify(result.generator)}, "scenarios": {`];
	const entries = Object.entries(result.scenarios);
	entries.forEach(([name, s], i) => {
		lines.push(` ${JSON.stringify(name)}: {"steps": ${JSON.stringify(s.steps)}, "cfg": ${JSON.stringify(s.cfg)}, "events": [`);
		lines.push(s.events.map((e) => `  ${JSON.stringify(e)}`).join(",\n"));
		lines.push(` ]}${i + 1 < entries.length ? "," : ""}`);
	});
	lines.push("}}");
	fs.writeFileSync(out, lines.join("\n") + "\n");
}
