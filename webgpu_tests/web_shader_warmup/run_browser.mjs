// Runs the exports of export.sh in a real-GPU browser (board task 382) and prints, per export and run: the time to the
// first frame, the frames over 30 ms while the fixture shows its stages, the frame time afterwards, and the processes' memory.
// The browser is launched fresh for every run: nothing of an earlier run (the driver's own shader cache) is warm.
//
// Usage (own display: xvfb-run -a -s "-screen 0 1280x800x24" node run_browser.mjs ...):
//   --dir <exports folder>  --variants off,on,...  [--browser chrome|firefox]  [--runs 3]  [--uncapped]
//   [--angle gl|vulkan]     Chrome's WebGL backend (default gl, what desktop Chrome on Linux uses; ANGLE's Vulkan backend
//                           has no KHR_parallel_shader_compile)
//   [--video <file.mp4>]    one run with an ffmpeg capture of the display (needs --variants with one name)
//   [--out <json>]          the numbers
//   [--revisit]             load each export twice in one browser profile (IndexedDB kept between the two)
//   [--expect-remember]     implies --revisit and --count-gl; fail (exit 1) when the second visit still compiles
//                           programs while the fixture shows its stages (board task 855; export with MENU_FRAMES=600, so
//                           the remembered programs are built before the first stage)
//   [--expect-parallel]     fail (exit 1) when a warm-up variant (on, on_extra) had only one program compiling at a time
//                           in a browser that has KHR_parallel_shader_compile (board task 851); SKIP where it has not
//   [--max-hold <ms>]       fail (exit 1) when a warm-up variant's longest hold of the main thread by one step is over <ms>
//                           (board task 940; the holds vary from run to run, so give --runs 5 and judge the worst)
//   [--count-gl]            count the WebGL calls that build programs (gl_counters.js); not for timing, it costs time
//   [--expect-cheap-builds] implies --count-gl; fail (exit 1) when building a program asks more than the link status, sends
//                           comments, keeps its shader objects, or builds the same pair of sources twice (board task 857;
//                           export with STATE_VARIANTS=1 for the last to mean anything)
//   [--expect-only-bound]   implies --count-gl; fail (exit 1) when a program is missing at a draw (the engine says it could
//                           not bind one, or the page logs a GL error) or, in a variant without warm-up (off, base), when a
//                           program is linked that no draw ever uses (board task 852). A warm-up list may hold programs the
//                           run does not reach, so for on and on_extra only the count is printed
//   [--expect-no-wait]      implies --count-gl; fail (exit 1) when, after the game's first frame, a link status is read
//                           while the browser says the program is still compiling (board task 853). Passes whose result
//                           is kept (sky radiance) are listed and allowed
//   [--expect-same-pixels]  fail (exit 1) unless the frame that turned ambient occlusion off matches one drawn seconds
//                           later, and the later one differs from the last one with it (board task 954; export with SSAO=pixels)
//   [--expect-compile-ahead] implies --count-gl; fail (exit 1) unless the fixture's late shader (export with
//                           LATE_SHADER=1) has a program linked at least 8 frames before it is first drawn with
import { execFileSync, spawn } from 'node:child_process';
import { createReadStream, existsSync, statSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { extname, join, normalize, resolve } from 'node:path';
import { launchChrome, launchFirefox } from '../lib/launch.mjs';

const args = process.argv.slice(2);
const arg = (name, fallback) => {
	const i = args.indexOf(`--${name}`);
	return i >= 0 ? args[i + 1] : fallback;
};
const DIR = resolve(arg('dir', ''));
const VARIANTS = arg('variants', 'off,on').split(',');
const BROWSER = arg('browser', 'chrome');
const RUNS = parseInt(arg('runs', '3'), 10);
const UNCAPPED = args.includes('--uncapped');
const VIDEO = arg('video', '');
const OUT = arg('out', '');
const ANGLE = arg('angle', 'gl');
// ANGLE's OpenGL backend on Xvfb is llvmpipe unless GLX is sent to the NVIDIA card.
if (BROWSER === 'chrome' && ANGLE === 'gl' && existsSync('/proc/driver/nvidia')) {
	process.env.__GLX_VENDOR_LIBRARY_NAME = 'nvidia';
	process.env.__NV_PRIME_RENDER_OFFLOAD = '1';
}
const EXPECT_PARALLEL = args.includes('--expect-parallel');
const MAX_HOLD = parseFloat(arg('max-hold', '0'));
const EXPECT_CHEAP = args.includes('--expect-cheap-builds');
const EXPECT_BOUND = args.includes('--expect-only-bound');
const EXPECT_NO_WAIT = args.includes('--expect-no-wait');
const EXPECT_AHEAD = args.includes('--expect-compile-ahead');
const EXPECT_FIRST_SCENE = args.includes('--expect-first-scene');
const EXPECT_DEVICE = args.includes('--expect-device-filter');
// A browser without float colour buffers (many phones): the extension is hidden from the engine.
const NO_FLOAT = EXPECT_DEVICE || args.includes('--no-float');
const EXPECT_PIXELS = args.includes('--expect-same-pixels');
const COUNT_GL = args.includes('--expect-remember') || EXPECT_DEVICE || EXPECT_CHEAP || EXPECT_BOUND || EXPECT_NO_WAIT || EXPECT_AHEAD || args.includes('--count-gl');
const REVISIT = args.includes('--revisit') || args.includes('--expect-remember');
const EXPECT_REMEMBER = args.includes('--expect-remember');
const TIMEOUT_MS = 180000;
const KEPT_RESULT = /MODE_CUBEMAP|MODE_FILTER_RADIANCE|MODE_CUBE_TO|MODE_GAUSSIAN/;
// Firefox's WebGL on Xvfb is Mesa's llvmpipe unless these find the card (they do not on every machine).
const FF_PREFS = { 'webgl.enable-debug-renderer-info': true, ...(process.env.FF_GPU ? { 'gfx.x11-egl.force-enabled': true, 'webgl.force-enabled': true, 'gfx.webrender.all': true, 'webgl.enable-webgl2': true } : {}) };
const FF_ENV = process.env.FF_GPU ? { MOZ_X11_EGL: '1', MOZ_DISABLE_RDD_SANDBOX: '1', __NV_PRIME_RENDER_OFFLOAD: '1' } : {};

const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };
const server = createServer((req, res) => {
	const path = normalize(join(DIR, decodeURIComponent(req.url.split('?')[0])));
	if (!path.startsWith(DIR) || !existsSync(path) || statSync(path).isDirectory()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, { 'Content-Type': TYPES[extname(path)] || 'application/octet-stream', 'Content-Length': statSync(path).size, 'Cache-Control': 'no-store' });
	createReadStream(path).pipe(res);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const PORT = server.address().port;

function gpuMemoryMiB() {
	try {
		return parseInt(execFileSync('nvidia-smi', ['--query-gpu=memory.used', '--format=csv,noheader,nounits'], { encoding: 'utf8' }).trim(), 10);
	} catch {
		return -1;
	}
}

// Resident memory of the browser's processes by role, from ps: the GPU process holds the compiled programs.
function processMemory(rootPids) {
	const rows = execFileSync('ps', ['-eo', 'pid,ppid,rss,args'], { encoding: 'utf8' }).split('\n').slice(1);
	const procs = rows.map((l) => l.trim().match(/^(\d+)\s+(\d+)\s+(\d+)\s+(.*)$/)).filter(Boolean).map((m) => ({ pid: +m[1], ppid: +m[2], rss: +m[3], args: m[4] }));
	const mine = new Set(rootPids);
	let grew = true;
	while (grew) {
		grew = false;
		for (const p of procs) {
			if (!mine.has(p.pid) && mine.has(p.ppid)) {
				mine.add(p.pid);
				grew = true;
			}
		}
	}
	const out = { gpu: 0, renderer: 0, total: 0 };
	for (const p of procs) {
		if (!mine.has(p.pid)) {
			continue;
		}
		out.total += p.rss;
		if (/--type=gpu-process/.test(p.args)) {
			out.gpu += p.rss;
		}
		if (/--type=renderer|-contentproc/.test(p.args)) {
			out.renderer += p.rss;
		}
	}
	return Object.fromEntries(Object.entries(out).map(([k, v]) => [k, Math.round(v / 1024)]));
}

// The browser Playwright started (the one with its pipe), not another browser on the machine.
function browserRootPids(before) {
	const rows = execFileSync('ps', ['-eo', 'pid,ppid,args'], { encoding: 'utf8' }).split('\n').slice(1);
	return rows.map((l) => l.trim().match(/^(\d+)\s+(\d+)\s+(.*)$/)).filter(Boolean)
		.filter((m) => !before.has(+m[1]) && /--remote-debugging-pipe|-juggler-pipe/.test(m[3]) && !/--type=|-contentproc/.test(m[3]))
		.map((m) => +m[1]);
}

function listPids() {
	return new Set(execFileSync('ps', ['-eo', 'pid'], { encoding: 'utf8' }).split('\n').slice(1).map((s) => +s.trim()).filter(Boolean));
}

async function visitPage(browser, variant, record, before, gpuBefore) {
	const page = await browser.newPage({ viewport: { width: 960, height: 540 } });
	if (COUNT_GL) {
		await page.addInitScript({ path: new URL('./gl_counters.js', import.meta.url).pathname });
	}
	if (NO_FLOAT) {
		await page.addInitScript(() => {
			const p = WebGL2RenderingContext.prototype;
			const hidden = /color_buffer_(half_)?float|texture_float_linear|float_blend/;
			const list = p.getSupportedExtensions;
			p.getSupportedExtensions = function () {
				return list.call(this).filter((name) => !hidden.test(name));
			};
			const get = p.getExtension;
			p.getExtension = function (name) {
				return hidden.test(name) ? null : get.call(this, name);
			};
		});
	}
	const lines = [];
	const marks = { warmup: [] };
	const t0 = Date.now();
	let finalProgress = '';
	page.on('console', (msg) => {
		const text = msg.text();
		lines.push(text);
		if (text.startsWith('RESULT ') || text.startsWith('STEADY ') || text.startsWith('SSAOPIXELS') || text.startsWith('FIRSTFRAME') || text.includes('[ShaderWarmup]') || text.startsWith('HELDDRAWS') || text.includes('OpenGL API') || text.includes('WebGL')) {
			marks.warmup.push(text.slice(0, 300));
		}
	});
	let video = null;
	if (record) {
		video = spawn('ffmpeg', ['-y', '-loglevel', 'error', '-f', 'x11grab', '-framerate', '60', '-video_size', '1000x700', '-i', `${process.env.DISPLAY}+0,0`, '-c:v', 'libx264', '-preset', 'veryfast', '-crf', '20', '-pix_fmt', 'yuv420p', record], { stdio: 'ignore' });
		await new Promise((r) => setTimeout(r, 500));
	}
	const labelPoll = setInterval(async () => {
		try {
			finalProgress = await page.evaluate(() => (document.querySelector('#status-label, .status-label, #status') || {}).textContent || '');
		} catch { /* page busy */ }
	}, 200);
	await page.goto(`http://127.0.0.1:${PORT}/${variant}/index.html`, { waitUntil: 'commit' });
	const deadline = Date.now() + TIMEOUT_MS;
	let steady = null;
	while (Date.now() < deadline) {
		steady = lines.find((l) => l.startsWith('STEADY '));
		if (steady) {
			break;
		}
		await new Promise((r) => setTimeout(r, 200));
	}
	clearInterval(labelPoll);
	// With --revisit, time for the list of the programs compiled during play to reach IndexedDB.
	await new Promise((r) => setTimeout(r, REVISIT ? 4000 : 500));
	const roots = browserRootPids(before);
	const mem = processMemory(roots);
	const glCounts = COUNT_GL ? await page.evaluate(() => window.__glCounts()) : null;
	const neverDrawn = COUNT_GL ? await page.evaluate(() => window.__glNeverDrawn()) : null;
	const linkedNames = COUNT_GL ? await page.evaluate(() => window.__glLinked()) : null;
	const glWaits = COUNT_GL ? await page.evaluate(() => window.__glWaits()) : null;
	const glLate = COUNT_GL ? await page.evaluate(() => window.__glLate()) : null;
	const gpuAfter = gpuMemoryMiB();
	const jsHeap = BROWSER === 'chrome' ? await page.evaluate(() => (performance.memory ? Math.round(performance.memory.usedJSHeapSize / 1048576) : -1)).catch(() => -1) : -1;
	if (video) {
		video.kill('SIGINT');
		await new Promise((r) => video.on('exit', r));
	}
	const first = lines.find((l) => l.startsWith('FIRSTFRAME'));
	let renderer = '';
	let parallelExtension = false;
	try {
		const probe = await browser.newPage();
		await probe.goto('about:blank');
		parallelExtension = await probe.evaluate(() => !!document.createElement('canvas').getContext('webgl2')?.getExtension('KHR_parallel_shader_compile'));
		renderer = await probe.evaluate(() => {
			const gl = document.createElement('canvas').getContext('webgl2');
			const ext = gl && gl.getExtension('WEBGL_debug_renderer_info');
			return ext ? gl.getParameter(ext.UNMASKED_RENDERER_WEBGL) : (gl ? gl.getParameter(gl.RENDERER) : 'no webgl2');
		});
	} catch { /* the page may be busy */ }

	const result = lines.find((l) => l.startsWith('RESULT '));
	await page.close();
	const out = { variant, browser: BROWSER, gl_renderer: renderer, wall_s: (Date.now() - t0) / 1000, mem_mib: mem, gpu_mib_delta: gpuAfter - gpuBefore, js_heap_mib: jsHeap, parallel_extension: parallelExtension };
	if (glCounts) {
		out.gl = glCounts;
		out.never_drawn = neverDrawn;
		out.linked = linkedNames;
		out.waits = glWaits.waits;
		out.late = glLate;
	}
	const warmed = lines.map((l) => l.match(/\[ShaderWarmup\] Compiled \d+ shader programs in (\d+) ms/)).find(Boolean);
	const overlap = lines.map((l) => l.match(/\[ShaderWarmup\] At most (\d+) programs compiling at once; longest hold of the main thread ([\d.]+) ms/)).find(Boolean);
	if (warmed) {
		out.warmup_ms = +warmed[1];
	}
	const counts = lines.map((l) => l.match(/\[ShaderWarmup\] Compiled (\d+) shader programs in \d+ ms before the game started \((\d+) already there, \d+ failed\), (\d+) left/)).find(Boolean);
	const behind = lines.map((l) => l.match(/\[ShaderWarmup\] Compiled (\d+) more behind the game in (\d+) ms/)).find(Boolean);
	if (counts) {
		out.before_start = +counts[1];
		out.left_behind = +counts[3];
	}
	if (behind) {
		out.behind = +behind[1];
		out.behind_ms = +behind[2];
	}
	if (overlap) {
		out.peak_in_flight = +overlap[1];
		out.longest_hold_ms = +overlap[2];
	}
	const held = lines.filter((l) => l.startsWith('HELDDRAWS')).pop();
	out.held_draws = held ? +held.split(' ')[1] : 0;
	const remembered = lines.map((l) => l.match(/\[ShaderWarmup\] (\d+) shader programs remembered/)).find(Boolean);
	out.remembered = remembered ? +remembered[1] : 0;
	if (first) {
		out.first_frame_ms = parseFloat(first.match(/page_ms=([\d.]+)/)?.[1]);
	}
	if (result) {
		const d = JSON.parse(result.slice(7));
		Object.assign(out, { median_ms: d.median_ms, worst_ms: d.worst_ms, hitches: d.hitches, hitch_excess_ms: d.hitch_excess_ms, times: d.times, stage_frames: d.stage_frames });
	}
	if (steady) {
		const d = JSON.parse(steady.slice(7));
		out.steady_median_ms = d.median_ms;
		out.steady_mean_ms = d.mean_ms;
		out.steady_p95_ms = d.p95_ms;
	}
	const pixels = lines.find((l) => l.startsWith('SSAOPIXELS '));
	if (pixels) {
		out.ssao_pixels = JSON.parse(pixels.slice(11));
	}
	out.bind_errors = lines.filter((l) => /unable to bind shader|compilation failed|linking failed|GL_INVALID|Condition "!spec" is true|useProgram: /.test(l)).slice(0, 8);
	out.log = marks.warmup.filter((l) => !l.startsWith('RESULT') && !l.startsWith('STEADY')).slice(0, 8);
	if (!result) {
		out.error = 'no RESULT line';
		out.tail = lines.slice(-12);
	}
	return out;
}

// A visit is one load of the game. With --revisit, two visits share one browser profile, so the second finds what the
// first left in user:// (IndexedDB).
async function runOnce(variant, record) {
	const before = listPids();
	const gpuBefore = gpuMemoryMiB();
	const profile = REVISIT ? { userDataDir: true, launchOptions: { viewport: { width: 960, height: 540 } } } : {};
	const browser = BROWSER === 'firefox'
		? await launchFirefox({ webgpu: false, headless: false, prefs: FF_PREFS, userDataDir: REVISIT || undefined, launchOptions: { env: { ...process.env, ...FF_ENV } } })
		: await launchChrome({ mode: 'real', headless: false, webglOnGpu: ANGLE === 'vulkan', uncapped: UNCAPPED, args: ['--window-position=0,0', '--window-size=1000,700'], ...profile });
	const visits = [];
	for (let visit = 1; visit <= (REVISIT ? 2 : 1); visit++) {
		const out = await visitPage(browser, variant, visit === 1 ? record : '', before, gpuBefore);
		if (REVISIT) {
			out.visit = visit;
		}
		visits.push(out);
	}
	await browser.close();
	return visits;
}

const all = [];
for (let run = 0; run < RUNS; run++) {
	for (const variant of VARIANTS) {
		for (const o of await runOnce(variant, VIDEO && run === 0 ? VIDEO : '')) {
		all.push(o);
		if (o.gl) {
			console.log(`    gl ${o.variant} ${JSON.stringify(o.gl)}`);
			console.log(`    ${o.never_drawn.length} of ${o.gl.linkProgram} programs never drawn with`);
			if (run === 0) {
				for (const name of o.never_drawn) {
					console.log(`      never drawn: ${name}`);
				}
			}
		}
		if (REVISIT) {
			console.log(`    ${o.variant} visit ${o.visit}: linked after the first frame ${o.gl?.linkedInPlay}, during the stages ${o.gl?.linkedInStages}, draw waits ${o.waits?.length}, draws left out ${o.held_draws}, remembered ${o.remembered}, first frame ${o.first_frame_ms?.toFixed(0)} ms`);
		}
		const t = o.times ? o.times.length : 0;
		console.log(`${BROWSER} ${variant.padEnd(9)} run ${run}: first frame ${o.first_frame_ms?.toFixed(0)} ms, hitches (>30 ms) ${o.hitches} (+${o.hitch_excess_ms?.toFixed(0)} ms), worst ${o.worst_ms?.toFixed(0)} ms, median ${o.median_ms?.toFixed(1)} ms, steady median ${o.steady_median_ms?.toFixed(2)} ms mean ${o.steady_mean_ms?.toFixed(2)} ms, mem gpu proc ${o.mem_mib.gpu} MiB, renderer ${o.mem_mib.renderer} MiB, total ${o.mem_mib.total} MiB, gpu delta ${o.gpu_mib_delta} MiB ${o.error || ''}`);
		if (o.log?.length && run === 0) {
			console.log('    ' + o.log.join('\n    '));
		}
		}
	}
}
if (OUT) {
	writeFileSync(OUT, JSON.stringify(all, null, 1));
}
server.close();
if (EXPECT_REMEMBER) {
	for (let i = 0; i + 1 < all.length; i += 2) {
		const [a, b] = [all[i], all[i + 1]];
		const bad = [];
		if (!a.gl || !b.gl || a.error || b.error) {
			bad.push('no programs counted');
		} else if (!a.parallel_extension) {
			console.log(`SKIP remembered programs (${a.variant}): this browser has no KHR_parallel_shader_compile`);
			continue;
		} else {
			if (a.gl.linkedInStages < 10) {
				bad.push(`the first visit compiled only ${a.gl.linkedInStages} programs in play (export with MENU_FRAMES=600)`);
			}
			if (b.gl.linkedInStages > 0) {
				bad.push(`the second visit still compiled ${b.gl.linkedInStages} programs in play`);
			}
		}
		console.log(`${bad.length ? 'FAIL' : 'PASS'} remembered programs (${a.variant}): ${bad.join('; ') || `${a.gl.linkedInStages} compiled in play, ${b.gl.linkedInStages} the second time (${b.remembered} remembered)`}`);
		if (bad.length) {
			process.exitCode = 1;
		}
	}
}
if (EXPECT_PARALLEL) {
	const warm = all.filter((o) => o.variant.startsWith('on'));
	if (!warm.length || warm.some((o) => o.peak_in_flight === undefined)) {
		console.log('FAIL parallel compile: no warm-up run reported how many programs compiled at once');
		process.exitCode = 1;
	} else if (!warm.some((o) => o.parallel_extension)) {
		console.log('SKIP parallel compile: this browser has no KHR_parallel_shader_compile');
	} else {
		const low = warm.filter((o) => o.peak_in_flight <= 1);
		console.log(`${low.length ? 'FAIL' : 'PASS'} parallel compile: at most ${warm.map((o) => o.peak_in_flight).join(', ')} programs at once`);
		if (low.length) {
			process.exitCode = 1;
		}
	}
}
if (MAX_HOLD > 0) {
	for (const variant of VARIANTS.filter((v) => v.startsWith('on'))) {
		const holds = all.filter((o) => o.variant === variant).map((o) => o.longest_hold_ms);
		const bad = !holds.length || holds.some((h) => h === undefined || h > MAX_HOLD);
		console.log(`${bad ? 'FAIL' : 'PASS'} longest hold (${variant}): ${holds.map((h) => `${h} ms`).join(', ') || 'none reported'} (limit ${MAX_HOLD} ms)`);
		if (bad) {
			process.exitCode = 1;
		}
	}
}
if (EXPECT_CHEAP) {
	for (const o of all) {
		const g = o.gl;
		const bad = [];
		if (!g || !g.linkProgram || o.error) {
			bad.push('no programs counted');
		} else {
			if (g.shaderStatus) {
				bad.push(`${g.shaderStatus} shader status queries (only the link status is needed)`);
			}
			if (g.commentLines) {
				bad.push(`${g.commentLines} comment lines sent`);
			}
			// Every program whose result was read lets both of its shader objects go. (One begun early and never drawn
			// with is not read, and keeps them.)
			if (g.deleteShader < 2 * g.linkStatus) {
				bad.push(`${g.deleteShader} shader objects deleted for ${g.linkStatus} finished programs`);
			}
			if (g.duplicatePrograms) {
				bad.push(`${g.duplicatePrograms} programs built twice from the same sources`);
			}
		}
		console.log(`${bad.length ? 'FAIL' : 'PASS'} cheap builds (${o.variant}): ${bad.join('; ') || `${g.linkProgram} programs`}`);
		if (bad.length) {
			process.exitCode = 1;
		}
	}
}
if (EXPECT_NO_WAIT) {
	for (const o of all) {
		if (!o.gl || !o.gl.linkProgram || o.error) {
			console.log(`FAIL no draw waits (${o.variant}): no programs counted`);
			process.exitCode = 1;
		} else if (!o.parallel_extension) {
			console.log(`SKIP no draw waits (${o.variant}): this browser has no KHR_parallel_shader_compile`);
		} else {
			// Engine passes whose result is kept (sky radiance, its filter) wait by design.
			const bad = o.waits.filter((w) => !KEPT_RESULT.test(w.name));
			console.log(`${bad.length ? 'FAIL' : 'PASS'} no draw waits (${o.variant}): ${bad.length} waits, ${o.waits.length - bad.length} more in passes that must`);
			if (bad.length) {
				process.exitCode = 1;
			}
		}
	}
}
if (EXPECT_PIXELS) {
	for (const o of all) {
		const p = o.ssao_pixels;
		// on_vs_late shows that the comparison sees ambient occlusion at all.
		const ok = p && p.off_vs_late === 0 && p.on_vs_late > 1000;
		console.log(`${ok ? 'PASS' : 'FAIL'} same pixels (${o.variant}): ${p ? `${p.off_vs_late} pixels differ between the frame that turned SSAO off and one ${p.frames_between} frames later, ${p.on_vs_late} between the frames with and without it` : 'no SSAOPIXELS line'}`);
		if (!ok) {
			process.exitCode = 1;
		}
	}
}
if (EXPECT_AHEAD) {
	for (const o of all) {
		const ahead = (o.late || []).filter((p) => p.drawn >= 0 && p.drawn - p.linked >= 8);
		if (!o.parallel_extension) {
			console.log(`SKIP compile ahead (${o.variant}): this browser has no KHR_parallel_shader_compile`);
		} else {
			console.log(`${ahead.length ? 'PASS' : 'FAIL'} compile ahead (${o.variant}): ${(o.late || []).map((p) => (p.drawn < 0 ? 'one never drawn with' : `linked ${p.drawn - p.linked} frames before its first draw`)).join(', ') || 'the late shader was never linked'}`);
			if (!ahead.length) {
				process.exitCode = 1;
			}
		}
	}
}
if (EXPECT_BOUND) {
	for (const o of all) {
		const bad = [];
		if (!o.gl || !o.gl.linkProgram || o.error) {
			bad.push('no programs counted');
		} else {
			bad.push(...o.bind_errors);
			const warmed = o.variant.startsWith('on');
			if (!warmed && o.never_drawn.length) {
				bad.push(`${o.never_drawn.length} of ${o.gl.linkProgram} programs linked and never drawn with`);
			}
		}
		console.log(`${bad.length ? 'FAIL' : 'PASS'} only bound programs (${o.variant}): ${bad.join('; ') || `${o.gl.linkProgram} linked, ${o.never_drawn.length} not drawn`}`);
		if (bad.length) {
			process.exitCode = 1;
		}
	}
}
if (EXPECT_FIRST_SCENE) {
	// Board task 854: with the option on, the game starts with programs still to compile, and they are all compiled behind
	// it. A preset that does not name the option (`default`) has it off.
	for (const o of all) {
		if (o.variant === 'off' || o.variant === 'base') {
			continue;
		}
		if (o.variant === 'default') {
			const off = o.before_start === undefined;
			console.log(`${off ? 'PASS' : 'FAIL'} first scene (default): ${off ? 'no warm-up, the option is off by default' : 'a preset that does not name the option compiled while loading'}`);
			if (!off) {
				process.exitCode = 1;
			}
			continue;
		}
		let bad = '';
		if (o.before_start === undefined) {
			bad = 'no warm-up, or it did not say what it left for behind the game';
		} else if (!o.parallel_extension) {
			console.log(`SKIP first scene (${o.variant}): this browser has no KHR_parallel_shader_compile`);
			continue;
		} else if (!o.left_behind) {
			bad = 'the game waited for every listed program';
		} else if (o.behind === undefined) {
			bad = `${o.left_behind} programs left behind the game never finished`;
		}
		console.log(`${bad ? 'FAIL' : 'PASS'} first scene (${o.variant}): ${bad || `${o.before_start} before the game, ${o.behind} of ${o.left_behind} behind it in ${o.behind_ms} ms`}`);
		if (bad) {
			process.exitCode = 1;
		}
	}
}
if (EXPECT_DEVICE) {
	// Board task 854: a list recorded with float colour buffers, replayed without them, builds the RGBA 2D shadow programs.
	for (const o of all) {
		const canvas = (o.linked || []).filter((name) => name.includes('CanvasData'));
		const bad = canvas.filter((name) => !name.includes('USE_RGBA_SHADOWS'));
		const ok = canvas.length && !bad.length && !o.error;
		console.log(`${ok ? 'PASS' : 'FAIL'} device filter (${o.variant}): ${bad.length} of ${canvas.length} canvas programs built for float colour buffers`);
		if (!ok) {
			process.exitCode = 1;
		}
	}
}
