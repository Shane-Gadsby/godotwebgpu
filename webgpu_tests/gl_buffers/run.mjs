// What the WebGL 2 export allocates and copies each frame (task 880): a render target has a depth buffer only when 3D is
// drawn straight into it, depth is resolved and copied only for a reader, and an effect's buffers go when it is off.
//
//   run.sh <webgl template zip> <work dir> [editor]      (exports ./project, then runs this under xvfb-run)
//   node run.mjs --dir <site> [--counts-only] [--shots <dir>] [--only <mode>]
//
// Counts come from a wrapper around the page's WebGL2RenderingContext: live texture and renderbuffer bytes from the
// allocation calls, and blits and texture allocations per frame once the scene is steady. --counts-only prints them
// without checking (for a template without the change); --shots saves a screenshot of each mode, to compare templates.
import { mkdirSync, writeFileSync } from 'node:fs';
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });

const init = () => {
	const BPP = { 0x8058: 4, 0x8059: 4, 0x881a: 8, 0x88f0: 4, 0x81a6: 4, 0x8cac: 4, 0x8229: 1, 0x822b: 2, 0x8814: 16, 0x8c3a: 4, 0x822e: 4, 0x822d: 2, 0x81a5: 2 };
	// DEPTH24_STENCIL8 only: the Compatibility render buffers (the 16-bit ones are Emscripten's own canvas buffer).
	const DEPTH = new Set([0x88f0]);
	const live = new Map(); // object -> {levels, depth}
	const c = window.__calls = { blit: 0, depthBlit: 0, texImage: 0 };
	const bound = {};
	window.__alloc = () => {
		let total = 0;
		let depth = 0;
		const list = [];
		for (const t of live.values()) {
			let bytes = 0;
			for (const b of t.levels.values()) {
				bytes += b;
			}
			total += bytes;
			if (t.depth) {
				depth += bytes;
				list.push(t.desc);
			}
		}
		return { total, depth, list };
	};
	const P = WebGL2RenderingContext.prototype;
	const wrap = (name, before) => {
		const real = P[name];
		P[name] = function (...a) {
			before.apply(this, a);
			return real.apply(this, a);
		};
	};
	let unit = 0;
	wrap('activeTexture', (u) => { unit = u; });
	wrap('bindTexture', (target, tex) => { bound[unit + ':' + target] = tex; });
	wrap('bindRenderbuffer', (target, rb) => { bound.rb = rb; });
	const record = (obj, level, bytes, format, desc) => {
		if (!obj) {
			return;
		}
		let t = live.get(obj);
		if (!t) {
			live.set(obj, t = { levels: new Map(), depth: false });
		}
		t.depth = DEPTH.has(format);
		t.desc = desc;
		t.levels.set(level, bytes);
	};
	const faceTarget = (target) => (target >= 0x8515 && target <= 0x851a ? 0x8513 : target);
	const texOf = (target) => bound[unit + ':' + faceTarget(target)];
	wrap('texImage2D', (target, level, format, w, h) => {
		c.texImage++;
		// The sized-format form only (render targets and effect buffers); image uploads are not counted.
		if (typeof h === 'number' && BPP[format]) {
			record(texOf(target), target + ':' + level, w * h * BPP[format], format, `tex ${w}x${h}`);
		}
	});
	wrap('texImage3D', (target, level, format, w, h, d) => {
		c.texImage++;
		if (BPP[format]) {
			record(texOf(target), level, w * h * d * BPP[format], format, `tex ${w}x${h}x${d}`);
		}
	});
	wrap('texStorage2D', (target, levels, format, w, h) => record(texOf(target), 0, w * h * (BPP[format] || 4), format, `tex ${w}x${h}`));
	wrap('renderbufferStorage', (target, format, w, h) => record(bound.rb, 0, w * h * (BPP[format] || 4), format, `rb ${w}x${h}`));
	wrap('renderbufferStorageMultisample', (target, samples, format, w, h) => record(bound.rb, 0, w * h * samples * (BPP[format] || 4), format, `rb ${w}x${h}x${samples}`));
	wrap('deleteTexture', (t) => live.delete(t));
	wrap('deleteRenderbuffer', (t) => live.delete(t));
	wrap('blitFramebuffer', (...a) => {
		c.blit++;
		if (a[8] & 0x100) {
			c.depthBlit++;
		}
	});
	window.__frames = 0;
	const raf = window.requestAnimationFrame.bind(window);
	window.requestAnimationFrame = (cb) => raf((t) => {
		window.__frames++;
		cb(t);
	});
};

const RT = 640 * 360 * 4; // One full-size depth buffer.
const SUB = 320 * 180 * 4;
// depth: live depth bytes; depthBlits and texImages: per frame once steady.
const MODES = {
	views2d: { depth: 0, depthBlits: 0 },
	plain: { depth: RT, depthBlits: 0 },
	screen: { depth: 2 * RT, depthBlits: 1 }, // The target's and the depth texture the shader reads.
	glow: { depth: RT, depthBlits: 0 }, // The internal buffer's only.
	glow_off: { depth: RT, depthBlits: 0, same: 'plain' },
	msaa: { depthBlits: 0 },
	msaa_glow: { depthBlits: 0 },
	msaa_ssao: { depthBlits: 1 }, // The resolve SSAO reads.
	msaa_shafts: { depthBlits: 1 }, // And the light shafts.
	ssao: { depth: RT, depthBlits: 0 },
	shafts: { depthBlits: 0 },
	shafts_off: { depth: RT, depthBlits: 0, same: 'plain' },
	finish: {},
	finish_off: { depth: RT, same: 'plain' },
	views3d_finish: { texImages: 0, depth: SUB + 256 * 144 * 4 },
};

const failures = [];
const check = (ok, what) => {
	console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}`);
	if (!ok) {
		failures.push(what);
	}
};

const shots = arg('shots', '');
if (shots) {
	mkdirSync(shots, { recursive: true });
}
const results = {};
const pictures = {};
for (const [mode, want] of Object.entries(MODES)) {
	if (arg('only', '') && arg('only', '') !== mode) {
		continue;
	}
	const page = await browser.newPage({ viewport: { width: 640, height: 360 }, deviceScaleFactor: 1 });
	const errors = [];
	page.on('pageerror', (e) => errors.push(e.message));
	page.on('console', (m) => {
		if (m.type() === 'error' && !m.text().startsWith('Failed to load resource')) {
			errors.push(m.text());
		}
	});
	await page.addInitScript(init);
	await page.goto(`${url}index.html?mode=${mode}`);
	await page.waitForFunction(() => window.glState === 'ready', null, { timeout: 120000 });
	await sleep(1500);
	const a = await page.evaluate(() => ({ calls: { ...window.__calls }, frames: window.__frames }));
	await sleep(2000);
	const b = await page.evaluate(() => ({ calls: { ...window.__calls }, frames: window.__frames, alloc: window.__alloc() }));
	const frames = Math.max(b.frames - a.frames, 1);
	const per = (k) => +((b.calls[k] - a.calls[k]) / frames).toFixed(2);
	if (flag('list')) {
		console.log(`  depth buffers: ${b.alloc.list.join(', ')}`);
	}
	const r = { total: b.alloc.total, depth: b.alloc.depth, blits: per('blit'), depthBlits: per('depthBlit'), texImages: per('texImage') };
	results[mode] = r;
	console.log(`${mode}: ${JSON.stringify(r)}`);
	const png = await page.screenshot();
	pictures[mode] = decodePng(png);
	if (shots) {
		writeFileSync(`${shots}/${mode}.png`, png);
	}
	if (!flag('counts-only')) {
		for (const k of ['depth', 'depthBlits', 'texImages']) {
			if (want[k] !== undefined) {
				check(Math.abs(r[k] - want[k]) < (k === 'depth' ? 1 : 0.05), `${mode}: ${k} is ${r[k]} (want ${want[k]})`);
			}
		}
		if (want.same && pictures[want.same]) {
			check(r.total === results[want.same].total, `${mode}: allocates what ${want.same} does (${r.total}, ${results[want.same].total})`);
			check(Buffer.compare(Buffer.from(pictures[mode].data), Buffer.from(pictures[want.same].data)) === 0, `${mode}: same picture as ${want.same}`);
		}
	}
	check(errors.length === 0, `${mode}: no console errors ${errors.slice(0, 3).join(' | ')}`);
	await page.close();
}
if (shots) {
	writeFileSync(`${shots}/results.json`, JSON.stringify(results, null, '\t'));
}
await browser.close();
server.close();
console.log(failures.length ? `gl buffers: ${failures.length} FAILED` : 'gl buffers: passed');
process.exit(failures.length ? 1 : 0);
