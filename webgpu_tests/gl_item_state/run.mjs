// Loads the gl_item_state export in real-GPU Chrome. Counts the WebGL calls a frame that a Polygon2D costs and the draws
// of rects whose modulate differs, and checks that the cases picture equals its reference.
// node run.mjs --dir <site> --out <dir> [--counts-only]
import { writeFileSync, mkdirSync } from 'fs';
import { join } from 'path';
import { open, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';

const init = () => {
	const counts = (window.__calls = { on: false, frames: 0, n: {} });
	const add = (k) => { counts.n[k] = (counts.n[k] || 0) + 1; };
	const P = WebGL2RenderingContext.prototype;
	for (const name of Object.getOwnPropertyNames(P)) {
		const d = Object.getOwnPropertyDescriptor(P, name);
		if (!d || typeof d.value !== 'function' || name === 'constructor') continue;
		const o = d.value;
		P[name] = function (...a) {
			if (counts.on) {
				add('total');
				add(name);
			}
			return o.apply(this, a);
		};
	}
	const raf = window.requestAnimationFrame.bind(window);
	window.requestAnimationFrame = (cb) => raf((t) => { if (counts.on) counts.frames++; cb(t); });
};

const out = arg('out', 'gl_item_state_out');
mkdirSync(out, { recursive: true });
let failed = false;
const check = (ok, what) => { failed ||= !ok; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };

async function load(query, fn) {
	const b = await open(arg('dir'), query, { uncapped: false, size: '640x360', init });
	try {
		const t0 = Date.now();
		while (!b.logs.some((l) => l.includes('[GLITEMS] ready')) && Date.now() - t0 < 90000) await sleep(250);
		await sleep(1000);
		const errors = b.logs.filter((l) => /error|PAGEERROR|warning.*GL/i.test(l));
		if (errors.length || Date.now() - t0 >= 90000) check(false, `${query}: ${errors.slice(0, 5).join(' | ') || 'not ready'}`);
		return await fn(b.page);
	} finally { await b.close(); }
}

const count = (query) => load(query, async (page) => {
	await page.evaluate(() => { window.__calls.on = true; });
	await sleep(1500);
	const c = await page.evaluate(() => { window.__calls.on = false; return window.__calls; });
	check(c.frames >= 10, `${query}: ${c.frames} frames counted`);
	return Object.fromEntries(Object.entries(c.n).map(([k, v]) => [k, v / c.frames]));
});

const draws = (c) => Object.entries(c).filter(([k]) => k.startsWith('draw')).reduce((a, [, v]) => a + v, 0);
const all = {};
for (const q of ['poly=1', 'poly=200', 'rects=1&every=4', 'rects=1000&every=4']) {
	all[q] = await count(q);
	console.log(`${q}: ${all[q].total.toFixed(0)} GL calls, ${draws(all[q]).toFixed(0)} draws a frame`);
}
const each = (all['poly=200'].total - all['poly=1'].total) / 199;
const names = Object.keys(all['poly=200']).filter((k) => k !== 'total' && all['poly=200'][k] - (all['poly=1'][k] || 0) > 1);
console.log('  each Polygon2D: ' + names.map((k) => `${k} ${((all['poly=200'][k] - (all['poly=1'][k] || 0)) / 199).toFixed(2)}`).join(', '));
check(each <= 8, `${each.toFixed(2)} GL calls a Polygon2D (at most 8)`);
const extra = draws(all['rects=1000&every=4']) - draws(all['rects=1&every=4']);
check(extra <= 1, `${extra.toFixed(0)} more draws for 1000 rects than for 1, their modulate changing every 4 (at most 1)`);
writeFileSync(join(out, 'counts.json'), JSON.stringify(all, null, 1));

if (!flag('counts-only')) {
	const shot = async (query) => load(query, async (page) => {
		const png = await page.screenshot();
		writeFileSync(join(out, query.replace(/[&=]/g, '_') + '.png'), png);
		return png.toString('base64');
	});
	const cases = await shot('cases=1');
	const reference = await shot('cases=1&ref=1');
	const [differing, drawn] = await load('poly=1', (page) => page.evaluate(async ([x, y]) => {
		const pixels = async (s) => {
			const image = await createImageBitmap(await (await fetch('data:image/png;base64,' + s)).blob());
			const c = new OffscreenCanvas(image.width, image.height).getContext('2d');
			c.drawImage(image, 0, 0);
			return c.getImageData(0, 0, image.width, image.height).data;
		};
		const [a, b] = [await pixels(x), await pixels(y)];
		let differing = 0, drawn = 0;
		for (let i = 0; i < a.length; i += 4) {
			if (a[i] !== b[i] || a[i + 1] !== b[i + 1] || a[i + 2] !== b[i + 2]) differing++;
			if (Math.abs(a[i] - a[0]) + Math.abs(a[i + 1] - a[1]) + Math.abs(a[i + 2] - a[2]) > 8) drawn++;
		}
		return [differing, drawn];
	}, [cases, reference]));
	check(differing === 0 && drawn > 20000, `cases: ${differing} pixels differ from the reference (${drawn} drawn)`);
}
process.exit(failed ? 1 : 0);
