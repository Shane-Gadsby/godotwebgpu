// What the WebGL 2 export allocates and copies each frame (task 880): a render target has a depth buffer only when 3D is
// drawn straight into it, depth is resolved and copied only for a reader, and an effect's buffers go when it is off.
//
//
// And what it tells the GPU nobody reads (task 834, glInvalidateFramebuffer): only a phone or tablet is told, so a desktop
// load must make no call. Each mode is loaded again with an Android user agent for the calls a frame and what each covers,
// and once more with the wrapper clearing whatever is invalidated to garbage (magenta, depth that hides everything), as a
// tile-based GPU is free to leave it: the picture must not change.
//
//   run.sh <webgl template zip> <work dir> [editor]      (exports ./project, then runs this under xvfb-run)
//   node run.mjs --dir <site> [--counts-only] [--shots <dir>] [--only <mode>] [--mutate]
// --mutate also spoils the colour wherever depth is invalidated, to see the garbage check fail.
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

const init = ({ poison, mutate }) => {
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
	const NAMES = { 0x8ce0: 'color', 0x8d00: 'depth', 0x821a: 'depth_stencil' };
	const TARGETS = { 0x8ca8: 'read ', 0x8ca9: 'draw ', 0x8d40: '' };
	const inval = window.__inval = {};
	window.__invalErrors = 0;
	const realInvalidate = P.invalidateFramebuffer;
	// Leaves what a tile-based GPU may leave in an invalidated attachment: anything.
	const spoil = (gl, target, list) => {
		const draw = gl.getParameter(gl.DRAW_FRAMEBUFFER_BINDING);
		const fbo = target === gl.READ_FRAMEBUFFER ? gl.getParameter(gl.READ_FRAMEBUFFER_BINDING) : draw;
		const scissor = gl.isEnabled(gl.SCISSOR_TEST);
		const colorMask = gl.getParameter(gl.COLOR_WRITEMASK);
		const depthMask = gl.getParameter(gl.DEPTH_WRITEMASK);
		const stencilMask = gl.getParameter(gl.STENCIL_WRITEMASK);
		gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, fbo);
		gl.disable(gl.SCISSOR_TEST);
		gl.colorMask(true, true, true, true);
		gl.depthMask(true);
		gl.stencilMask(0xff);
		for (const a of list) {
			if (a === gl.COLOR_ATTACHMENT0) {
				gl.clearBufferfv(gl.COLOR, 0, [1, 0, 1, 1]);
			} else if (a === gl.DEPTH_STENCIL_ATTACHMENT) {
				gl.clearBufferfi(gl.DEPTH_STENCIL, 0, 1, 0x55); // Nearest, for the reverse-Z 3D passes.
			} else {
				gl.clearBufferfv(gl.DEPTH, 0, [0]); // Nearest, for the 2D shadow pass.
			}
		}
		gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, draw);
		if (scissor) {
			gl.enable(gl.SCISSOR_TEST);
		}
		gl.colorMask(...colorMask);
		gl.depthMask(depthMask);
		gl.stencilMask(stencilMask);
	};
	P.invalidateFramebuffer = function (target, attachments) {
		const list = Array.from(attachments);
		const key = TARGETS[target] + list.map((a) => NAMES[a] || a).join('+');
		inval[key] = (inval[key] || 0) + 1;
		realInvalidate.call(this, target, list);
		if (this.getError() !== 0) {
			window.__invalErrors++;
		}
		if (poison) {
			spoil(this, target, mutate && list.some((a) => a === this.DEPTH_STENCIL_ATTACHMENT || a === this.DEPTH_ATTACHMENT) ? [...list, this.COLOR_ATTACHMENT0] : list);
		}
	};
	window.__frames = 0;
	const raf = window.requestAnimationFrame.bind(window);
	window.requestAnimationFrame = (cb) => raf((t) => {
		window.__frames++;
		cb(t);
	});
};

const RT = 640 * 360 * 4; // One full-size depth buffer.
const SUB = 320 * 180 * 4;
// depth: live depth bytes; depthBlits and texImages: per frame once steady. inval: invalidate calls a frame on a phone, by what they cover.
const DS = 'depth_stencil';
const RESOLVE = { 'draw color': 1, 'read color': 1 }; // Nothing to load into, then the multisample buffers are done with.
const RESOLVE_D = { 'draw color': 1, 'read color+depth_stencil': 1 };
// Default levels (2 to 4): three passes for the first level, two for each of the three below it, two up.
const GLOW = 11;
const PLAIN = { [DS]: 1 };
const MODES = {
	views2d: { depth: 0, depthBlits: 0, inval: {} },
	shadows2d: { inval: { depth: 2 } }, // A point and a directional light's occluder depth.
	plain: { depth: RT, depthBlits: 0, inval: PLAIN },
	screen: { depth: 2 * RT, depthBlits: 1, inval: PLAIN }, // The target's and the depth texture the shader reads.
	glow: { depth: RT, depthBlits: 0, inval: { [DS]: 1, color: GLOW + 1 } }, // The internal buffer's only; the last is post's.
	glow_off: { depth: RT, depthBlits: 0, same: 'plain', inval: PLAIN },
	msaa: { depthBlits: 0, inval: { [DS]: 1, ...RESOLVE } },
	msaa_glow: { depthBlits: 0, inval: { [DS]: 1, ...RESOLVE, color: GLOW + 1 } },
	msaa_ssao: { depthBlits: 1, inval: { [DS]: 1, ...RESOLVE } }, // SSAO reads the pre-pass, before the 3D pass ends.
	msaa_shafts: { depthBlits: 1, inval: { ...RESOLVE_D, color: 4 } }, // And the light shafts, three passes.
	ssao: { depth: RT, depthBlits: 0, inval: PLAIN }, // No post pass, and nobody reads the depth after the 3D pass.
	shafts: { depthBlits: 0, inval: { color: 4 } },
	shafts_off: { depth: RT, depthBlits: 0, same: 'plain', inval: PLAIN },
	finish: { inval: { [DS]: 1, 'draw color': 1, color: 1 } },
	finish_off: { depth: RT, same: 'plain', inval: PLAIN },
	views3d_finish: { texImages: 0, depth: SUB + 256 * 144 * 4, inval: { [DS]: 2, 'draw color': 2, color: 2 } },
};

const PHONE = 'Mozilla/5.0 (Linux; Android 16; K) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/154.0.0.0 Mobile Safari/537.36';

async function load(mode, poison, phone = false) {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 }, deviceScaleFactor: 1, ...(phone ? { userAgent: PHONE } : {}) });
	const errors = [];
	page.on('pageerror', (e) => errors.push(e.message));
	page.on('console', (m) => {
		if (m.type() === 'error' && !m.text().startsWith('Failed to load resource')) {
			errors.push(m.text());
		}
	});
	await page.addInitScript(init, { poison, mutate: flag('mutate') });
	await page.goto(`${url}index.html?mode=${mode}`);
	return { page, errors };
}

// The invalidate calls a frame between two samples. A frame may straddle either, so round to the nearest tenth and drop
// what rounds to nothing.
const perFrame = (a, b) => Object.fromEntries(Object.keys(b.inval).sort()
		.map((k) => [k, Math.round((b.inval[k] - (a.inval[k] || 0)) / Math.max(b.frames - a.frames, 1) * 10) / 10])
		.filter(([, n]) => n > 0));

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
	const { page, errors } = await load(mode, false);
	await page.waitForFunction(() => window.glState === 'ready', null, { timeout: 120000 });
	await sleep(1500);
	const a = await page.evaluate(() => ({ calls: { ...window.__calls }, frames: window.__frames, inval: { ...window.__inval } }));
	await sleep(2000);
	const b = await page.evaluate(() => ({ calls: { ...window.__calls }, frames: window.__frames, inval: { ...window.__inval }, invalErrors: window.__invalErrors, alloc: window.__alloc() }));
	const frames = Math.max(b.frames - a.frames, 1);
	const per = (k) => +((b.calls[k] - a.calls[k]) / frames).toFixed(2);
	if (flag('list')) {
		console.log(`  depth buffers: ${b.alloc.list.join(', ')}`);
	}
	const r = { inval: perFrame(a, b), total: b.alloc.total, depth: b.alloc.depth, blits: per('blit'), depthBlits: per('depthBlit'), texImages: per('texImage') };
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
	const phone = await load(mode, false, true);
	await phone.page.waitForFunction(() => window.glState === 'ready', null, { timeout: 120000 });
	await sleep(1500);
	const sample = () => phone.page.evaluate(() => ({ frames: window.__frames, inval: { ...window.__inval }, invalErrors: window.__invalErrors }));
	const c = await sample();
	await sleep(2000);
	const d = await sample();
	r.phoneInval = perFrame(c, d);
	console.log(`${mode} on a phone: ${JSON.stringify(r.phoneInval)}`);
	if (!flag('counts-only')) {
		const sorted = (o) => JSON.stringify(Object.fromEntries(Object.entries(o).sort()));
		check(sorted(r.inval) === '{}', `${mode}: a desktop GPU is told nothing (${sorted(r.inval)})`);
		check(sorted(r.phoneInval) === sorted(want.inval), `${mode}: invalidates ${sorted(r.phoneInval)} a frame (want ${sorted(want.inval)})`);
		check(d.invalErrors === 0, `${mode}: no GL error from an invalidation (${d.invalErrors})`);
		const kept = decodePng(await phone.page.screenshot());
		const spoiled = await load(mode, true, true);
		await spoiled.page.waitForFunction(() => window.glState === 'ready', null, { timeout: 120000 });
		await sleep(1500);
		const image = await spoiled.page.screenshot();
		if (shots) {
			writeFileSync(`${shots}/${mode}.spoiled.png`, image);
		}
		check(Buffer.compare(Buffer.from(decodePng(image).data), Buffer.from(kept.data)) === 0, `${mode}: same picture with everything invalidated spoiled`);
		await spoiled.page.close();
	}
	check(phone.errors.length === 0, `${mode}: no console errors on a phone ${phone.errors.slice(0, 3).join(' | ')}`);
	await phone.page.close();
}
if (shots) {
	writeFileSync(`${shots}/results.json`, JSON.stringify(results, null, '\t'));
}
await browser.close();
server.close();
console.log(failures.length ? `gl buffers: ${failures.length} FAILED` : 'gl buffers: passed');
process.exit(failures.length ? 1 : 0);
