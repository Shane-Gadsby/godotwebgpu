// Loads the gl_polygon_runs export in real-GPU Chrome. Checks that the cases picture is the same whether each polygon is
// drawn on its own or in runs, and counts the WebGL calls and draws a polygon costs a frame.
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

const out = arg('out', 'gl_polygon_runs_out');
mkdirSync(out, { recursive: true });
let failed = false;
const check = (ok, what) => { failed ||= !ok; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };

async function load(query, fn) {
	const b = await open(arg('dir'), query, { uncapped: false, size: '640x360', init });
	try {
		const t0 = Date.now();
		while (!b.logs.some((l) => l.includes('[GLPOLYGONRUNS] ready')) && Date.now() - t0 < 90000) await sleep(250);
		await sleep(1000);
		const errors = b.logs.filter((l) => /error|PAGEERROR|warning.*GL/i.test(l));
		if (errors.length || Date.now() - t0 >= 90000) check(false, `${query}: ${errors.slice(0, 5).join(' | ') || 'not ready'}`);
		return await fn(b.page);
	} finally { await b.close(); }
}

const count = (query) => load(query, async (page) => {
	await page.evaluate(() => { window.__calls.on = true; });
	await sleep(1500);
	const c = await page.evaluate(() => window.__calls);
	return Object.fromEntries(Object.entries(c.n).map(([k, v]) => [k, v / c.frames]));
});

const draws = (c) => Object.entries(c).filter(([k]) => /^draw(Arrays|Elements)/.test(k)).reduce((s, [, v]) => s + v, 0);
const all = {};
// The limit on the calls each of the last 900 polygons costs. Two textures turn about never make a run.
for (const [mode, limit] of [['same', 0.6], ['vcol', 0.6], ['mixed', 5.5], ['lines', 0.8], ['polygon2d', 31]]) {
	for (const n of [100, 1000]) all[`${mode} n=${n}`] = await count(`n=${n}&mode=${mode}`);
	const [a, b] = [all[`${mode} n=100`], all[`${mode} n=1000`]];
	const each = (b.total - a.total) / 900;
	console.log(`${mode}: GL calls a frame at 100 / 1000: ${a.total.toFixed(0)} / ${b.total.toFixed(0)}, draws ${draws(a).toFixed(0)} / ${draws(b).toFixed(0)}`);
	check(each <= limit, `${mode}: ${each.toFixed(2)} GL calls a polygon (at most ${limit})`);
}
writeFileSync(join(out, 'counts.json'), JSON.stringify(all, null, 1));

if (!flag('counts-only')) {
	const shot = async (query) => load(query, async (page) => {
		const png = await page.screenshot();
		writeFileSync(join(out, query.replace(/&/g, '_') + '.png'), png);
		return png.toString('base64');
	});
	const runs = await shot('cases=1');
	const single = await shot('cases=1&split=1');
	const [differing, drawn] = await load('n=1', (page) => page.evaluate(async ([x, y]) => {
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
	}, [runs, single]));
	check(differing === 0 && drawn > 40000, `cases: ${differing} pixels differ between runs and single polygons (${drawn} drawn)`);
	const [a, b] = [await count('cases=1'), await count('cases=1&split=1')];
	check(draws(a) < draws(b) / 4, `cases: ${draws(a).toFixed(0)} draws a frame in runs, ${draws(b).toFixed(0)} split`);
}
process.exit(failed ? 1 : 0);
