// Loads the gl_rect_batches export in real-GPU Chrome. Counts the WebGL calls a frame and a rect batch costs, and checks
// that the cases picture is the same whether neighbouring rects share a batch or each is a batch of its own.
// And (task 916) that rects of different textures share a batch, with the same pictures as the export in `--apart`, whose
// batches end at every change of texture.
// node run.mjs --dir <site> --apart <site> --out <dir> [--counts-only]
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

const out = arg('out', 'gl_polygons_out');
mkdirSync(out, { recursive: true });
let failed = false;
const check = (ok, what) => { failed ||= !ok; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };

async function load(query, fn, dir = arg('dir')) {
	const b = await open(dir, query, { uncapped: false, size: '640x360', init });
	try {
		const t0 = Date.now();
		while (!b.logs.some((l) => l.includes('[GLRECTS] ready')) && Date.now() - t0 < 90000) await sleep(250);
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

const all = {};
for (const q of ['mix=1', 'n=100&mip', 'n=1000&mip', 'n=100', 'n=1000', 'n=1000&group=250', 'text=1', 'panels=1', 'ui=1', 'mats=100', 'mats=1000']) all[q] = await count(q);
for (const [q, c] of Object.entries(all)) console.log(`${q}: ${c.total.toFixed(0)} GL calls a frame, ${(c.drawElementsInstanced || 0).toFixed(0)} instanced draws`);
// 900 more sprites, each a batch of its own.
const [a, b] = [all['n=100&mip'], all['n=1000&mip']];
const per = (k) => ((b[k] || 0) - (a[k] || 0)) / 900;
const names = Object.keys(b).filter((k) => Math.abs(per(k)) > 0.001).sort((x, y) => per(y) - per(x));
console.log('each rect batch: ' + names.map((k) => `${k} ${per(k).toFixed(2)}`).join(', '));
const shared = all['n=1000'].drawElementsInstanced || 0;
check(shared <= 2, `1000 sprites of 4 textures in turn: ${shared.toFixed(0)} draws (at most 2)`);
check(per('drawElementsInstanced') > 0.99, `under a mipmap filter each sprite is a batch (${per('drawElementsInstanced').toFixed(2)} draws a sprite)`);
check(per('bindVertexArray') < 0.01, `${per('bindVertexArray').toFixed(2)} vertex array binds a batch (none)`);
check(per('enableVertexAttribArray') + per('vertexAttribDivisor') < 0.01, 'no attribute enables or divisors a batch');
const pointers = per('vertexAttribPointer') + per('vertexAttribIPointer');
check(pointers < 8.01, `${pointers.toFixed(2)} attribute pointers a batch (at most 8)`);
// Sprites with 4 materials in turn: a batch binds its texture and the material's own (every other material has one), and
// the three map units only for the texture with maps of its own (1 sprite in 7: twice each, to it and back).
const maps = ((all['mats=1000'].bindTexture || 0) - (all['mats=100'].bindTexture || 0)) / 900;
console.log(`mats: ${all['mats=1000'].bindTexture.toFixed(0)} bindTexture a frame with 1000 sprites, ${maps.toFixed(2)} a batch`);
check(maps < 2.6, `${maps.toFixed(2)} texture binds a batch across materials (the default maps stay bound)`);
writeFileSync(join(out, 'counts.json'), JSON.stringify(all, null, 1));

if (!flag('counts-only')) {
	const shot = async (query, dir, suffix = '') => load(query, async (page) => {
		const png = await page.screenshot();
		writeFileSync(join(out, query.replace(/[&=]/g, '_') + suffix + '.png'), png);
		return png.toString('base64');
	}, dir);
	const joined = await shot('cases=1');
	const apart = await shot('cases=1&split=1');
	const compare = (x, y) => load('n=1', (page) => page.evaluate(async ([x, y]) => {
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
	}, [x, y]));
	const [differing, drawn] = await compare(joined, apart);
	for (const q of ['mix=1', 'cases=1', 'n=1000', 'mats=200']) {
		const [d, n] = await compare(await shot(q), await shot(q, arg('apart'), '_apart'));
		check(d === 0 && n > 5000, `${q}: ${d} pixels differ from batches of one texture (${n} drawn)`);
	}
	await shot('mats=200');
	await shot('mats=200&big=1');
	check(differing === 0 && drawn > 20000, `cases: ${differing} pixels differ between shared and separate batches (${drawn} drawn)`);
}
process.exit(failed ? 1 : 0);
