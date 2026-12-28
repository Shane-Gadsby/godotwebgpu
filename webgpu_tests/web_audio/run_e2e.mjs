/**
 * Web audio end to end: runs fixture_project natively (headless, Stream playback) and in Chrome from ./export.sh's
 * exports (Sample playback by default, plus explicit Stream players). main.gd checks itself — finish times and
 * positions through loops, seeks, pitch and pause; Ogg/MP3 samples; bus layouts and runtime bus edits; 2D, 3D and
 * polyphonic players; Stream playback with a capture effect, a generator and a randomizer — and prints an
 * [AUDIO-CHECK] verdict. Here the web verdict must be PASS, every boolean check must agree with the native run, and
 * the page must log no error or warning.
 *
 * Numbers are checked against what native playback does by definition, not against the native run: headless
 * native uses the dummy audio driver, whose positions wander by up to 100 ms between runs. Sample-exact parity of
 * the loop modes and the mixer is run_tests.mjs's job.
 *
 * The nothreads export is served without COOP/COEP headers, as such exports usually are (TASKS.md §3 trap 22),
 * the threaded one with them.
 *
 * Usage: ./export.sh && node run_e2e.mjs [--only nothreads|threads] [--chrome <path>] [--browser chrome|firefox] [--console]
 *
 * --browser firefox runs Playwright's Firefox with WebGPU switched on, headed (run it under xvfb-run). It cannot
 * composite a WebGPU canvas on Xvfb, but the audio checks do not need the picture.
 */

import { spawnSync } from 'child_process';
import { createServer } from 'http';
import { existsSync, readFileSync, statSync } from 'fs';
import { dirname, extname, join } from 'path';
import { fileURLToPath } from 'url';
import { launchChrome, launchFirefox } from '../lib/launch.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, '..', '..');
const args = process.argv.slice(2);
const option = (name) => {
	const i = args.indexOf(name);
	return i >= 0 ? args[i + 1] : undefined;
};
const only = option('--only');
const echoConsole = args.includes('--console'); // Echo the page's console, for triage.
const editor = process.env.EDITOR_BIN ?? join(root, 'bin/godot.linuxbsd.editor.x86_64');

function parse(lines) {
	const results = {};
	for (const line of lines) {
		const m = line.match(/AUDIOTEST (\S+) (.*)$/);
		if (m) {
			results[m[1]] = m[2].trim();
		}
	}
	return results;
}

function runNative() {
	const run = spawnSync(editor, ['--headless', '--path', join(here, 'fixture_project')], { encoding: 'utf8', timeout: 360000 });
	const results = parse((run.stdout ?? '').split('\n'));
	results.warnings = `${run.stdout}\n${run.stderr}`.split('\n').filter((l) => l.startsWith('WARNING:'));
	return results;
}

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };
function serve(dir, isolated) {
	return new Promise((resolve) => {
		const server = createServer((req, res) => {
			const path = join(dir, decodeURIComponent(new URL(req.url, 'http://x').pathname));
			if (!existsSync(path) || !statSync(path).isFile()) {
				res.writeHead(404);
				res.end();
				return;
			}
			const headers = { 'Content-Type': MIME[extname(path)] ?? 'application/octet-stream' };
			if (isolated) {
				headers['Cross-Origin-Opener-Policy'] = 'same-origin';
				headers['Cross-Origin-Embedder-Policy'] = 'require-corp';
			}
			res.writeHead(200, headers);
			res.end(readFileSync(path));
		});
		server.listen(0, '127.0.0.1', () => resolve(server));
	});
}

async function runWeb(browser, name, isolated) {
	const dir = join(here, 'exports', name);
	if (!existsSync(join(dir, 'index.html'))) {
		return null;
	}
	const server = await serve(dir, isolated);
	const page = await browser.newPage();
	const lines = [];
	const errors = [];
	page.on('console', (msg) => {
		lines.push(msg.text());
		if (echoConsole) {
			console.log(`    [${name}] ${msg.type()}: ${msg.text().slice(0, 400)}`);
		}
		// The engine's warnings fail too (WebLogger sends them to console.warn as "WARNING: ..."); a native run
		// of this project prints none. The browser's own notices (the WebGL probe's lost context) do not.
		if (msg.type() === 'error' || (msg.type() === 'warning' && msg.text().includes('WARNING:'))) {
			errors.push(`${msg.type()}: ${msg.text()}`);
		}
	});
	page.on('pageerror', (e) => {
		errors.push(`pageerror: ${e.message}`);
		if (echoConsole) {
			console.log(`    [${name}] pageerror: ${e.message}\n${e.stack ?? ''}`); // now, not at the end: it usually stops the page
		}
	});
	// Counts the HRTF worklet nodes the driver makes: its pool is 8 voices, and each voice a playback takes is replaced.
	await page.addInitScript(() => {
		window.hrtfWorklet = { table: 0, voices: 0 };
		const Original = window.AudioWorkletNode;
		if (Original) {
			window.AudioWorkletNode = class extends Original {
				constructor(context, name, options) {
					super(context, name, options);
					if (name === 'godot-hrtf-table') {
						window.hrtfWorklet.table++;
					} else if (name === 'godot-hrtf-voice') {
						window.hrtfWorklet.voices++;
					}
				}
			};
		}
	});
	// Counts the low-pass filters the driver makes for occlusion (the only lowpass BiquadFilterNode it uses).
	await page.addInitScript(() => {
		window.occlusionFilters = 0;
		const descriptor = Object.getOwnPropertyDescriptor(BiquadFilterNode.prototype, 'type');
		Object.defineProperty(BiquadFilterNode.prototype, 'type', {
			configurable: true,
			get() {
				return descriptor.get.call(this);
			},
			set(value) {
				if (value === 'lowpass') {
					window.occlusionFilters++;
				}
				descriptor.set.call(this, value);
			},
		});
	});
	// Counts the convolvers the driver makes for the reverb (one for each impulse response it is given).
	await page.addInitScript(() => {
		window.convolvers = 0;
		const original = BaseAudioContext.prototype.createConvolver;
		BaseAudioContext.prototype.createConvolver = function () {
			window.convolvers++;
			return original.call(this);
		};
	});
	// main.gd listens to what reaches the output, for what no AudioServer effect can hear (a Sample playback's reverb):
	// everything connected to a context's destination goes through an analyser.
	await page.addInitScript(() => {
		const connect = AudioNode.prototype.connect;
		AudioNode.prototype.connect = function (target, ...rest) {
			if (!(target instanceof AudioDestinationNode)) {
				return connect.call(this, target, ...rest);
			}
			const context = this.context;
			if (!context.godotTap) {
				const analyser = context.createAnalyser();
				analyser.fftSize = 32768;
				connect.call(analyser, target);
				context.godotTap = analyser;
				const data = new Float32Array(analyser.fftSize);
				// Left and right apart, for what is panned.
				const splitter = context.createChannelSplitter(2);
				const ears = [context.createAnalyser(), context.createAnalyser()];
				connect.call(analyser, splitter);
				ears.forEach((ear, i) => {
					ear.fftSize = 32768;
					connect.call(splitter, ear, i);
				});
				window.godotAudioTap = {
					ears() {
						return ears.map((ear) => {
							ear.getFloatTimeDomainData(data);
							return Math.sqrt(data.reduce((sum, v) => sum + v * v, 0) / data.length);
						}).join(' ');
					},
					rms() {
						analyser.getFloatTimeDomainData(data);
						return Math.sqrt(data.reduce((sum, v) => sum + v * v, 0) / data.length);
					},
				};
			}
			connect.call(this, context.godotTap, ...rest);
			return target;
		};
	});
	await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
	const deadline = Date.now() + 360000;
	// Web Audio waits for a user gesture; main.gd waits for the audio clock to move.
	await page.waitForSelector('#canvas');
	await page.waitForTimeout(2000);
	await page.click('#canvas').catch(() => {});
	while (Date.now() < deadline && !lines.some((l) => l.includes('AUDIOTEST done'))) {
		await page.waitForTimeout(250);
	}
	const hrtfWorklet = await page.evaluate(() => window.hrtfWorklet).catch(() => ({ table: 0, voices: 0 }));
	const occlusionFilters = await page.evaluate(() => window.occlusionFilters).catch(() => 0);
	const convolvers = await page.evaluate(() => window.convolvers).catch(() => 0);
	await page.close();
	server.close();
	const verdict = lines.find((l) => l.includes('[AUDIO-CHECK]')) ?? '';
	return { results: parse(lines), errors, verdict, hrtfWorklet, occlusionFilters, convolvers };
}

// Engine warnings a web run must print exactly once (main.gd's _limitation_warnings()); any other fails.
const EXPECTED_WARNINGS = [
	{ name: 'bus effects bypassed by Sample playback', pattern: 'Bus "Fx" has audio effects' },
	{ name: 'long stream decoded whole as a Sample', pattern: 'plays as a Sample: on the web that decodes the whole stream' },
];

function compare(label, native, web) {
	let failed = 0;
	for (const expected of EXPECTED_WARNINGS) {
		const count = web.errors.filter((e) => e.includes(expected.pattern)).length;
		const pass = count === 1;
		failed += pass ? 0 : 1;
		console.log(`${pass ? 'PASS' : 'FAIL'}  [${label}] warns once: ${expected.name} (${count}x)`);
	}
	web.errors = web.errors.filter((e) => !EXPECTED_WARNINGS.some((w) => e.includes(w.pattern) || e.startsWith('warning:    at:')));
	// main.gd checks the numbers itself; here the booleans must also agree with the native run.
	for (const key of Object.keys(native).filter((k) => k !== 'warnings')) {
		const n = native[key];
		const w = web.results[key];
		const isBool = n === 'true' || n === 'false';
		const pass = w !== undefined && (!isBool || n === w);
		failed += pass ? 0 : 1;
		console.log(`${pass ? 'PASS' : 'FAIL'}  [${label}] ${key}: web ${w ?? '(missing)'}, native ${n}`);
	}
	// What only the export can check (main.gd fails its verdict when one is false), listed so that a run shows it was made.
	for (const key of Object.keys(web.results).filter((k) => (k.startsWith('reverb_sample') || k.startsWith('diffraction_')) && !(k in native))) {
		console.log(`${web.results[key] === 'false' ? 'FAIL' : 'PASS'}  [${label}] ${key}: web ${web.results[key]}`);
		failed += web.results[key] === 'false' ? 1 : 0;
	}
	// main.gd turns HRTF on with a 3D Sample player playing: the worklet has its table and has given a voice out
	// (the pool is 8 and is topped up when one is taken).
	const usedWorklet = web.hrtfWorklet.table === 1 && web.hrtfWorklet.voices > 8;
	failed += usedWorklet ? 0 : 1;
	console.log(`${usedWorklet ? 'PASS' : 'FAIL'}  [${label}] HRTF worklet used: ${web.hrtfWorklet.table} table holder, ${web.hrtfWorklet.voices} voices made`);
	// main.gd's occlusion run puts a wall between a 3D Sample playback and the listener: the playback has taken a
	// low-pass node (one per playback that took part, and the run starts a handful).
	const usedFilter = web.occlusionFilters >= 1;
	failed += usedFilter ? 0 : 1;
	console.log(`${usedFilter ? 'PASS' : 'FAIL'}  [${label}] occlusion low-pass used: ${web.occlusionFilters} filter(s) made`);
	// main.gd's reverb run puts a 3D Sample playback in a closed room and then on open ground: each impulse response
	// the tracer hands over made a ConvolverNode (a room at three qualities, and the ground).
	const usedConvolver = web.convolvers >= 2;
	failed += usedConvolver ? 0 : 1;
	console.log(`${usedConvolver ? 'PASS' : 'FAIL'}  [${label}] reverb convolvers used: ${web.convolvers} made`);
	if (!web.verdict.includes('PASS')) {
		failed++;
	}
	console.log(`${web.verdict.includes('PASS') ? 'PASS' : 'FAIL'}  [${label}] ${web.verdict || '(no [AUDIO-CHECK] verdict)'}`);
	for (const e of web.errors) {
		failed++;
		console.log(`FAIL  [${label}] console ${e.slice(0, 300)}`);
	}
	return failed;
}

const native = runNative();
if (native.warnings.length) {
	console.error('native run printed warnings:', native.warnings);
	process.exit(1);
}
if (!native.done) {
	console.error('native run did not finish; got:', native);
	process.exit(1);
}

// Headed system Chrome with the Vulkan flags, as every real-GPU tier launches it (TASKS §3 trap 43): headless Chrome
// lost its WebGPU adapter entirely with Chrome 156.0.8078.79 ("WebGPU adapter not found", 2026-10-30). Run under
// xvfb-run (local_ci.sh does) to keep the window off the desktop. CI=1 runs the software adapter instead.
const browser = option('--browser') === 'firefox'
	? await launchFirefox({
		headless: !!process.env.CI,
		prefs: { 'dom.webgpu.workers.enabled': true, 'media.autoplay.default': 0, 'media.autoplay.blocking_policy': 0 },
	})
	: await launchChrome({ mode: 'auto', executablePath: option('--chrome') });
let failed = 0;
let ran = 0;
for (const [name, isolated] of [['nothreads', false], ['threads', true]]) {
	if (only && only !== name) {
		continue;
	}
	const web = await runWeb(browser, name, isolated);
	if (!web) {
		console.log(`SKIP  [${name}] no export (run ./export.sh)`);
		continue;
	}
	ran++;
	failed += compare(name, native, web);
}
await browser.close();
console.log(failed ? `\n${failed} failure(s)` : `\nall passed (${ran} export(s))`);
process.exit(failed || !ran ? 1 : 0);
