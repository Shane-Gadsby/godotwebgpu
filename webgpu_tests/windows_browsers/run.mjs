// The Windows half of run.sh: a web export shown in the Windows 11 VM's Chrome and Firefox (ANGLE on Direct3D 11).
//   node run.mjs --url <page> [--browser chrome,firefox] [--link-budget 2000] [--stall-budget 5000] [--extra <dir>] [fixture ...]
// First the page is run: every fixture is shown (window.pixelShow, when the page has it), and console errors, a lost
// context and main thread stalls are noted. Then each program the page linked is linked again on its own, one at a time
// and waited for, which times Microsoft's shader compiler: a game no longer waits for it, so only this shows a shader
// that takes minutes. --extra adds the programs of a folder (N-name.fs.glsl with N-name.vs.glsl) to that second step.
import fs from "node:fs";
import {createRequire} from "node:module";
import {execFileSync} from "node:child_process";
import path from "node:path";
import {fileURLToPath} from "node:url";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const argv = process.argv.slice(2);
const options = {url: "", browser: "chrome,firefox", "link-budget": "2000", "stall-budget": "5000", extra: "", "vm-host": "127.0.0.1"};
const fixtures = [];
for (let i = 0; i < argv.length; i++) {
	if (argv[i].startsWith("--")) {
		options[argv[i].slice(2)] = argv[++i];
	} else {
		fixtures.push(argv[i]);
	}
}
const linkBudget = +options["link-budget"];
const stallBudget = +options["stall-budget"];

function findPlaywright() {
	const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
	const mainRoot = path.dirname(path.resolve(HERE, common));
	const dirs = [process.env.PLAYWRIGHT_DIR, path.join(mainRoot, "webgpu_tests/scene_smoketest/node_modules")].filter(Boolean);
	const found = dirs.find((d) => fs.existsSync(path.join(d, "playwright/package.json")));
	if (!found) {
		throw new Error("no playwright: set PLAYWRIGHT_DIR");
	}
	return createRequire(path.join(found, "x.js"))("playwright");
}

// Records what each program was linked from, stalls of the main thread and a lost context.
const INIT = () => {
	const P = window.WebGL2RenderingContext && WebGL2RenderingContext.prototype;
	window.__win = {programs: [], stalls: [], lost: 0};
	if (P) {
		const sources = new WeakMap();
		const attached = new WeakMap();
		const source = P.shaderSource;
		P.shaderSource = function (shader, text) {
			sources.set(shader, text);
			return source.apply(this, arguments);
		};
		const attach = P.attachShader;
		P.attachShader = function (program, shader) {
			attached.set(program, [...(attached.get(program) || []), shader]);
			return attach.apply(this, arguments);
		};
		const link = P.linkProgram;
		P.linkProgram = function (program) {
			const text = (attached.get(program) || []).map((s) => sources.get(s) || "");
			const vertex = text.findIndex((t) => t.includes("gl_Position"));
			if (vertex >= 0 && text.length === 2) {
				window.__win.programs.push({vs: text[vertex], fs: text[1 - vertex], varyings: !!program.__varyings});
			}
			return link.apply(this, arguments);
		};
		const feedback = P.transformFeedbackVaryings;
		P.transformFeedbackVaryings = function (program) {
			program.__varyings = true;
			return feedback.apply(this, arguments);
		};
	}
	let last = performance.now();
	const tick = () => {
		const now = performance.now();
		if (now - last > 400) {
			window.__win.stalls.push(Math.round(now - last));
		}
		last = now;
		requestAnimationFrame(tick);
	};
	requestAnimationFrame(tick);
	addEventListener("webglcontextlost", () => window.__win.lost++, true);
};

const LINK = ([vs, fsrc]) => {
	const gl = window.gl || (window.gl = document.getElementById("c").getContext("webgl2"));
	const salt = "\n// " + Math.random() + "\n"; // Never from the browser's cache.
	const make = (type, text) => {
		const shader = gl.createShader(type);
		gl.shaderSource(shader, text + salt);
		gl.compileShader(shader);
		return shader;
	};
	const start = performance.now();
	const program = gl.createProgram();
	gl.attachShader(program, make(gl.VERTEX_SHADER, vs));
	gl.attachShader(program, make(gl.FRAGMENT_SHADER, fsrc));
	gl.linkProgram(program);
	const ok = gl.getProgramParameter(program, gl.LINK_STATUS);
	return {ok, ms: Math.round(performance.now() - start), lost: gl.isContextLost(), log: ok ? "" : String(gl.getProgramInfoLog(program)).slice(0, 300)};
};

// The uniforms a program declares, to name it in the report.
const describe = (text) => `${text.length} characters, ${[...text.matchAll(/uniform [^;(]*?\bm_(\w+)/g)].slice(0, 4).map((m) => m[1]).join(" ") || "no material uniforms"}`;

const pw = findPlaywright();
let failures = 0;
const fail = (message) => {
	failures++;
	console.log("  FAIL " + message);
};
const extra = [];
if (options.extra) {
	for (const f of fs.readdirSync(options.extra).filter((f) => f.endsWith(".fs.glsl")).sort()) {
		extra.push({fs: fs.readFileSync(path.join(options.extra, f), "utf8"), vs: fs.readFileSync(path.join(options.extra, f.replace(".fs.", ".vs.")), "utf8"), name: f});
	}
}

for (const which of options.browser.split(",")) {
	console.log(`== ${which}`);
	const port = which === "chrome" ? 49401 : 49402;
	const browser = await pw[which === "chrome" ? "chromium" : "firefox"].connect(`ws://${options["vm-host"]}:${port}/${which}`, {timeout: 60000});
	const context = await browser.newContext({viewport: {width: 800, height: 600}});
	await context.addInitScript(INIT);
	const page = await context.newPage();
	const errors = [];
	page.on("console", (m) => {
		if (m.type() === "error") {
			errors.push(m.text().slice(0, 300));
		}
	});
	page.on("pageerror", (e) => errors.push("pageerror: " + e.message.slice(0, 300)));
	const began = Date.now();
	await page.goto(options.url, {waitUntil: "domcontentloaded", timeout: 180000});
	await page.waitForFunction(() => document.getElementById("status") === null, null, {timeout: 600000});
	console.log(`  started in ${((Date.now() - began) / 1000).toFixed(1)} s`);
	for (const fixture of fixtures) {
		await page.evaluate((name) => {
			window.pixelReady = "";
			window.pixelShow(name);
		}, fixture);
		await page.waitForFunction((name) => window.pixelReady === name, fixture, {timeout: 300000}).catch(() => fail(`fixture ${fixture} was never ready`));
	}
	// Programs started by the last pages finish.
	await page.waitForTimeout(5000);
	const seen = await page.evaluate(() => window.__win);
	const worst = Math.max(0, ...seen.stalls);
	console.log(`  ${seen.programs.length} programs, longest main thread stall ${worst} ms`);
	if (worst > stallBudget) {
		fail(`main thread stalled ${worst} ms (budget ${stallBudget})`);
	}
	if (seen.lost) {
		fail("the WebGL context was lost");
	}
	errors.slice(0, 10).forEach((e) => fail("console error: " + e));
	await context.close();

	const bench = await (await browser.newContext()).newPage();
	await bench.setContent("<canvas id=c></canvas>");
	// The first program a browser links also starts Direct3D: not timed.
	await bench.evaluate(LINK, ["#version 300 es\nvoid main(){gl_Position=vec4(0.0);}", "#version 300 es\nprecision highp float;\nout vec4 c;\nvoid main(){c=vec4(1.0);}"]);
	const programs = seen.programs.filter((p) => !p.varyings).concat(extra);
	const done = new Set();
	const times = [];
	for (const program of programs) {
		if (done.has(program.vs + program.fs)) {
			continue;
		}
		done.add(program.vs + program.fs);
		const result = await bench.evaluate(LINK, [program.vs, program.fs]);
		const name = program.name || describe(program.fs);
		times.push([result.ms, name]);
		if (!result.ok) {
			fail(`link failed: ${name}: ${result.log}`);
		} else if (result.ms > linkBudget) {
			fail(`link took ${result.ms} ms (budget ${linkBudget}): ${name}`);
		}
		if (result.lost) {
			fail("the WebGL context was lost linking " + name);
			break;
		}
	}
	times.sort((a, b) => b[0] - a[0]);
	console.log(`  linked alone: ${times.length} programs, slowest ${times.slice(0, 3).map(([ms, n]) => `${ms} ms (${n})`).join("; ")}`);
	if (!times.length) {
		fail("no programs were linked");
	}
	await browser.close();
}
console.log(failures ? `windows_browsers: ${failures} failures` : "windows_browsers: PASS");
process.exit(failures ? 1 : 0);
