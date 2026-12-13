// Reference event sequences for the state machine tests: dotlottie-web (the dotLottie player of LottieFiles, MIT, running dotlottie-rs
// in WebAssembly) in Chrome plays state_machine_scenarios.json on samples/statemachine.lottie and logs every event the machine makes.
// test_html_ui_lottie_state_machine.h plays the same steps through view/dotlottie_state_machine.* and compares the logs.
//
//   DOTLOTTIE_WEB=<the dist folder of the @lottiefiles/dotlottie-web npm package> node state_machine_reference.mjs
//   SET=state_machine_extras ... node state_machine_reference.mjs    # the other scenario set (backgroundColor, SetTheme, OpenUrl)
//
// (npm pack @lottiefiles/dotlottie-web, then dist/ is package/dist; the references were made with 0.83.2). Playwright is found like
// reference.mjs finds it (PLAYWRIGHT_DIR=<node_modules>). Headless Chrome is right: a 2D canvas, no GPU (pb proc browser-headless).
//
// SET names the scenario set: <SET>_scenarios.json in, <SET>_reference.json out (default state_machine). A scenario file may carry a
// `config` (the openUrlPolicy) for stateMachineSetConfig(); window.open is replaced by a recorder (event `open:<url>|<target>`); the
// step `probe` waits for a frame and reads canvas pixels (`points`), recorded with the active theme under `probes`.
//
// An event is written as a short string: start, stop, transition:<from>><to>, enter:<state>, exit:<state>, input:<name>:<old>><new>,
// fired:<name>, custom:<message>, error:<message>. Each step also records the state the machine is in after it.

import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import {createRequire} from "node:module";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
import {chromeExecutable, launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));

function findPlaywright() {
	const cands = [];
	if (process.env.PLAYWRIGHT_DIR) {
		cands.push(process.env.PLAYWRIGHT_DIR);
	}
	cands.push(path.join(HERE, "node_modules"));
	try {
		const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
		const mainRoot = path.dirname(path.resolve(HERE, common));
		for (const d of fs.readdirSync(path.join(mainRoot, "webgpu_tests"))) {
			cands.push(path.join(mainRoot, "webgpu_tests", d, "node_modules"));
		}
	} catch (e) {
		/* not in a git checkout */
	}
	for (const c of cands) {
		if (fs.existsSync(path.join(c, "playwright", "package.json"))) {
			return c;
		}
	}
	throw new Error("Playwright not found. Set PLAYWRIGHT_DIR to a node_modules folder that holds `playwright`.");
}

const dist = process.env.DOTLOTTIE_WEB;
if (!dist || !fs.existsSync(path.join(dist, "index.js"))) {
	throw new Error("Set DOTLOTTIE_WEB to the dist folder of @lottiefiles/dotlottie-web (npm pack it and unpack).");
}
const SET = process.env.SET || "state_machine";
const spec = JSON.parse(fs.readFileSync(path.join(HERE, `${SET}_scenarios.json`), "utf8"));
const only = process.argv.slice(2);

// A page that serves the player and the sample (the module and its wasm are fetched, so a file:// page would not do).
const server = http.createServer((req, res) => {
	const url = decodeURIComponent(req.url.split("?")[0]);
	let file = null;
	let type = "application/octet-stream";
	if (url === "/") {
		res.setHeader("content-type", "text/html");
		res.end("<!doctype html><body style='margin:0'><canvas id='c' width='100' height='100' style='width:100px;height:100px'></canvas></body>");
		return;
	}
	if (url === "/sample.lottie") {
		file = path.join(HERE, spec.file);
	} else if (url.startsWith("/dist/")) {
		file = path.join(dist, path.basename(url));
		type = file.endsWith(".js") ? "text/javascript" : file.endsWith(".wasm") ? "application/wasm" : type;
	}
	if (file && fs.existsSync(file)) {
		res.setHeader("content-type", type);
		res.end(fs.readFileSync(file));
	} else {
		res.statusCode = 404;
		res.end();
	}
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const origin = `http://127.0.0.1:${server.address().port}`;

const pw = createRequire(path.join(findPlaywright(), "x.js"))("playwright");
const systemChrome = chromeExecutable();
const args = ["--hide-scrollbars", "--mute-audio", "--disable-lcd-text", "--force-device-scale-factor=1"];
const browser = fs.existsSync(systemChrome)
	? await launchChrome({mode: "plain", headless: true, args, pw, executablePath: systemChrome})
	: await launchChrome({mode: "plain", headless: true, args, pw});
const version = JSON.parse(fs.readFileSync(path.join(dist, "..", "package.json"), "utf8")).version;
console.log(`reference: chrome ${browser.version()}, dotlottie-web ${version}`);

const out = {player: `@lottiefiles/dotlottie-web ${version}`, chrome: browser.version(), scenarios: {}};
for (const sc of spec.scenarios) {
	if (only.length && !only.includes(sc.name)) {
		continue;
	}
	const page = await (await browser.newContext({viewport: {width: 200, height: 200}})).newPage();
	page.on("pageerror", (e) => console.log("  page error:", e.message));
	await page.goto(origin + "/");
	const result = await page.evaluate(
		async ({origin, steps, machine, config}) => {
			const mod = await import(origin + "/dist/index.js");
			mod.DotLottie.setWasmUrl(origin + "/dist/dotlottie-player.wasm");
			const log = [];
			const states = [];
			const probes = [];
			window.open = (u, t) => {
				log.push(`open:${u}|${t}`);
				return null;
			};
			const canvas = document.getElementById("c");
			const player = new mod.DotLottie({canvas, src: origin + "/sample.lottie", autoplay: false, loop: false});
			await new Promise((r, j) => {
				player.addEventListener("load", r);
				player.addEventListener("loadError", (e) => j(new Error("load error " + JSON.stringify(e))));
			});
			const fmt = (v) => (typeof v === "number" ? String(Math.round(v * 1000) / 1000) : String(v));
			const on = (type, f) => player.addEventListener(type, (e) => log.push(f(e)));
			on("stateMachineStart", () => "start");
			on("stateMachineStop", () => "stop");
			on("stateMachineTransition", (e) => `transition:${e.fromState}>${e.toState}`);
			on("stateMachineStateEntered", (e) => `enter:${e.state}`);
			on("stateMachineStateExit", (e) => `exit:${e.state}`);
			for (const t of ["Numeric", "Boolean", "String"]) {
				on(`stateMachine${t}InputValueChange`, (e) => `input:${e.inputName}:${fmt(e.oldValue)}>${fmt(e.newValue)}`);
			}
			on("stateMachineInputFired", (e) => `fired:${e.inputName}`);
			on("stateMachineCustomEvent", (e) => `custom:${e.eventName}`);
			on("stateMachineError", (e) => `error:${e.error}`);
			if (config) {
				player.stateMachineSetConfig({openUrlPolicy: {whitelist: config.whitelist, requireUserInteraction: config.requireUserInteraction}});
			}
			if (!player.stateMachineLoad(machine)) {
				throw new Error("state machine did not load");
			}
			const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
			for (const s of steps) {
				switch (s.op) {
					case "start":
						player.stateMachineStart();
						break;
					case "stop":
						player.stateMachineStop();
						break;
					case "input":
						if (typeof s.value === "boolean") {
							player.stateMachineSetBooleanInput(s.name, s.value);
						} else if (typeof s.value === "number") {
							player.stateMachineSetNumericInput(s.name, s.value);
						} else {
							player.stateMachineSetStringInput(s.name, s.value);
						}
						break;
					case "reset":
						player.stateMachineResetInput(s.name);
						break;
					case "fire":
						player.stateMachineFireEvent(s.name);
						break;
					case "override":
						player.stateMachineOverrideState(s.state);
						break;
					case "pointer": {
						const f = {down: "PostPointerDownEvent", up: "PostPointerUpEvent", move: "PostPointerMoveEvent", enter: "PostPointerEnterEvent", exit: "PostPointerExitEvent", click: "PostClickEvent"}[s.kind];
						player["stateMachine" + f](s.x, s.y);
						break;
					}
					case "wait":
						await sleep(s.ms);
						break;
					case "probe": {
						await sleep(120); // a frame or several: the state machine's loop draws what changed
						const ctx = canvas.getContext("2d");
						probes.push({
							step: states.length,
							theme: player.activeThemeId ?? "",
							px: s.points.map(([x, y]) => Array.from(ctx.getImageData(x, y, 1, 1).data)),
						});
						break;
					}
				}
				states.push(s.op + (s.name ? ":" + s.name : "") + "=" + player.stateMachineGetCurrentState());
			}
			player.destroy();
			return {events: log, states, ...(probes.length ? {probes} : {})};
		},
		{origin, steps: sc.steps, machine: spec.machine, config: spec.config ?? null},
	);
	out.scenarios[sc.name] = result;
	console.log(`  ${sc.name}: ${result.events.length} events`);
	await page.context().close();
}
await browser.close();
server.close();
const file = path.join(HERE, `${SET}_reference.json`);
if (only.length && fs.existsSync(file)) {
	const old = JSON.parse(fs.readFileSync(file, "utf8"));
	out.scenarios = {...old.scenarios, ...out.scenarios};
}
fs.writeFileSync(file, JSON.stringify(out, null, "\t") + "\n");
console.log("wrote " + path.relative(HERE, file));
