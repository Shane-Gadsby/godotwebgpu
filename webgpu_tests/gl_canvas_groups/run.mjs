// Loads the gl_canvas_groups export in real-GPU Chrome and counts, a frame, the framebuffer changes, the clears and the
// pixels they cover, and the copies of the render target that canvas groups cost. Saves a picture of each case.
// node run.mjs --dir <site> --out <dir> [--counts-only]
import { writeFileSync, mkdirSync } from 'fs';
import { join } from 'path';
import { open, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';

const init = () => {
	const counts = (window.__calls = { on: false, frames: 0, binds: 0, clears: 0, clearPixels: 0, copies: 0, copyPixels: 0, draws: 0 });
	const P = WebGL2RenderingContext.prototype;
	const s = { fbo: null, scissor: false, box: [0, 0, 0, 0], viewport: [0, 0, 0, 0], v4: [0, 0, 0, 0] };
	const wrap = (name, fn) => {
		const o = P[name];
		P[name] = function (...a) { fn.apply(this, a); return o.apply(this, a); };
	};
	wrap('bindFramebuffer', function (target, fbo) {
		if (target === this.READ_FRAMEBUFFER) return;
		if (counts.on && fbo !== s.fbo) counts.binds++;
		s.fbo = fbo;
	});
	wrap('enable', function (c) { if (c === this.SCISSOR_TEST) s.scissor = true; });
	wrap('disable', function (c) { if (c === this.SCISSOR_TEST) s.scissor = false; });
	wrap('scissor', (...a) => { s.box = a; });
	wrap('viewport', (...a) => { s.viewport = a; });
	wrap('uniform4f', (loc, ...v) => { s.v4 = v; });
	wrap('clear', () => {
		if (!counts.on) return;
		counts.clears++;
		const [, , w, h] = s.scissor ? s.box : s.viewport;
		counts.clearPixels += w * h;
	});
	// The canvas draws instanced: a plain six-vertex draw is a full-screen-quad copy, its section in the last vec4.
	wrap('drawArrays', (mode, first, count) => {
		if (!counts.on) return;
		counts.draws++;
		if (count === 6) {
			counts.copies++;
			counts.copyPixels += Math.abs(s.v4[2] * s.v4[3]) * s.viewport[2] * s.viewport[3];
		}
	});
	wrap('drawArraysInstanced', () => { if (counts.on) counts.draws++; });
	wrap('drawElementsInstanced', () => { if (counts.on) counts.draws++; });
	const raf = window.requestAnimationFrame.bind(window);
	window.requestAnimationFrame = (cb) => raf((t) => { if (counts.on) counts.frames++; cb(t); });
};

const out = arg('out', 'gl_canvas_groups_out');
mkdirSync(out, { recursive: true });
let failed = false;
const check = (ok, what) => { failed ||= !ok; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };

async function load(query, fn) {
	const b = await open(arg('dir'), query, { uncapped: false, size: '640x360', init });
	try {
		const t0 = Date.now();
		while (!b.logs.some((l) => l.includes('[GLGROUPS] ready')) && Date.now() - t0 < 90000) await sleep(250);
		await sleep(1000);
		const errors = b.logs.filter((l) => /error|PAGEERROR|warning.*GL/i.test(l));
		if (errors.length || Date.now() - t0 >= 90000) check(false, `${query}: ${errors.slice(0, 5).join(' | ') || 'not ready'}`);
		return await fn(b.page);
	} finally { await b.close(); }
}

const cases = [];
for (const n of [1, 10, 50]) {
	cases.push(`n=${n}`, `n=${n}&mode=clip`, `n=${n}&mode=draw`, `n=${n}&nested=1`, `n=${n}&mode=clip&nested=1`);
}
cases.push('n=10&overlap=1', 'html=1', 'cases=1');

const all = {};
for (const q of cases) {
	all[q] = await load(q, async (page) => {
		await page.evaluate(() => { window.__calls.on = true; });
		await sleep(1500);
		const c = await page.evaluate(() => { window.__calls.on = false; return window.__calls; });
		check(c.frames >= 10, `${q}: ${c.frames} frames counted`);
		if (!flag('counts-only')) writeFileSync(join(out, q.replace(/[&=]/g, '_') + '.png'), await page.screenshot());
		const per = (k) => c[k] / c.frames;
		return { binds: per('binds'), clears: per('clears'), clearPixels: per('clearPixels'), copies: per('copies'), copyPixels: per('copyPixels'), draws: per('draws') };
	});
}

console.log('\ncase                      fbo changes  clears  clear px (screens)  copies  copy px (screens)  draws');
const screen = 640 * 360;
for (const [q, c] of Object.entries(all)) {
	console.log(`${q.padEnd(26)} ${c.binds.toFixed(1).padStart(10)} ${c.clears.toFixed(1).padStart(7)} ${(c.clearPixels / screen).toFixed(2).padStart(19)} ${c.copies.toFixed(1).padStart(7)} ${(c.copyPixels / screen).toFixed(2).padStart(18)} ${c.draws.toFixed(1).padStart(6)}`);
}
writeFileSync(join(out, 'counts.json'), JSON.stringify(all, null, 1));

// The frame's own clear of the render target is one screen; fifty groups in one run add their own area, not fifty screens.
for (const q of ['n=50', 'n=50&mode=clip']) {
	const many = all[q];
	check(many.clearPixels / screen < 3, `${q}: ${(many.clearPixels / screen).toFixed(2)} screens cleared a frame (fewer than 3)`);
	check(many.binds <= all['n=1'].binds, `${q}: ${many.binds.toFixed(1)} framebuffer changes a frame (as one group: ${all['n=1'].binds.toFixed(1)})`);
}
// 30 opacity boxes share their passes; the 10 rounded clips have a mask material and do not.
check(all['html=1'].binds <= 26, `html=1: ${all['html=1'].binds.toFixed(1)} framebuffer changes a frame (at most 26, 58 without runs)`);
process.exit(failed ? 1 : 0);
