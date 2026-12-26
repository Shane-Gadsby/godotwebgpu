// The WebGL 2 side of board task 840, in a real browser:
//   idle      nothing measures: no query object is made or used, and the GL calls of a frame are counted
//             (compare the printed list with the one of an earlier template: `--only idle`)
//   counters  the pipeline compilation monitors of a release export
//   gpu       a viewport's measured GPU time, which also drives dynamic resolution (needs EXT_disjoint_timer_query_webgl2)
//
//   node run_web.mjs --site <exported site> [--only <case>]
import { serve, arg, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';

const site = await serve(arg('site'));
const only = arg('only', '');
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });

// Counts every WebGL call by name while `window.__counting` is set, frame by frame.
const init = () => {
	const calls = {};
	const proto = WebGL2RenderingContext.prototype;
	for (const name of Object.getOwnPropertyNames(proto)) {
		const d = Object.getOwnPropertyDescriptor(proto, name);
		if (typeof d.value !== 'function' || name === 'constructor') {
			continue;
		}
		proto[name] = function (...args) {
			calls[name] = (calls[name] || 0) + 1;
			return d.value.apply(this, args);
		};
	}
	const raf = window.requestAnimationFrame.bind(window);
	let frames = 0;
	window.requestAnimationFrame = (cb) => raf((t) => {
		frames++;
		cb(t);
	});
	window.__gl = () => ({ frames, calls: { ...calls } });
};

const failures = [];
const check = (ok, what) => {
	console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}`);
	if (!ok) {
		failures.push(what);
	}
};
const QUERY_CALLS = ['createQuery', 'beginQuery', 'endQuery', 'getQueryParameter', 'queryCounterEXT'];

async function run(name) {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 }, deviceScaleFactor: 1 });
	const lines = [];
	const errors = [];
	page.on('pageerror', (e) => errors.push(e.message));
	page.on('console', (m) => {
		if (m.text().startsWith('GLOBS')) {
			lines.push(m.text());
			console.log('    ' + m.text());
		}
		// The export has no icon for the browser to fetch.
		if (m.type() === 'error' && !m.text().startsWith('Failed to load resource')) {
			errors.push(m.text());
		}
	});
	await page.addInitScript(init);
	await page.goto(`${site.url}?case=${name}`);
	const end = Date.now() + 120000;
	while (!lines.some((l) => l.startsWith(`GLOBS done ${name}`)) && Date.now() < end) {
		await sleep(200);
	}
	check(lines.some((l) => l.startsWith(`GLOBS done ${name}, 0 failed`)), `${name}: every check of the game passes`);
	if (name === 'idle') {
		await sleep(1000);
		const a = await page.evaluate(() => window.__gl());
		await sleep(2000);
		const b = await page.evaluate(() => window.__gl());
		const frames = b.frames - a.frames;
		const per = {};
		let total = 0;
		for (const k of Object.keys(b.calls).sort()) {
			const n = (b.calls[k] - (a.calls[k] || 0)) / frames;
			if (n > 0) {
				per[k] = +n.toFixed(2);
				total += n;
			}
		}
		console.log(`    idle GL calls a frame: ${total.toFixed(2)} ${JSON.stringify(per)}`);
		check(QUERY_CALLS.every((k) => !b.calls[k]), 'idle: no query call since the page loaded');
	}
	if (name === 'gpu') {
		// What measuring costs: the calls of a frame of the one measured viewport.
		const a = await page.evaluate(() => window.__gl());
		await sleep(2000);
		const b = await page.evaluate(() => window.__gl());
		const per = Object.fromEntries([...QUERY_CALLS, 'getParameter'].map((k) => [k, +(((b.calls[k] || 0) - (a.calls[k] || 0)) / (b.frames - a.frames)).toFixed(2)]));
		console.log(`    query calls a frame ${JSON.stringify(per)}, query objects made ${b.calls.createQuery || 0}`);
		check(per.beginQuery > 0 && per.beginQuery === per.endQuery && (b.calls.createQuery || 0) < 16, 'gpu: queries are paired and reused');
	}
	check(errors.length === 0, `${name}: no errors on the console ${errors.slice(0, 3).join(' | ')}`);
	await page.close();
}

try {
	for (const name of ['idle', 'counters', 'gpu']) {
		if (!only || only === name) {
			await run(name);
		}
	}
} finally {
	await browser.close();
	site.server.close();
}
console.log(failures.length ? `${failures.length} FAILED` : 'PASS');
process.exit(failures.length ? 1 : 0);
