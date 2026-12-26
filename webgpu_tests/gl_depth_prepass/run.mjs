// Draws the export with the depth pre-pass as the browser's GPU gets it, and again with the GPU reported as a phone's
// (the masked renderer name the browser gives, the real one behind WEBGL_debug_renderer_info). See run.sh.
import { writeFileSync } from 'node:fs';
import { serve, arg } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });
let failures = 0;
const check = (ok, what) => {
	console.log(`${ok ? 'PASS' : 'FAIL'}  ${what}`);
	failures += ok ? 0 : 1;
};

async function render(mode, phone) {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
	const logs = [];
	page.on('console', (m) => m.location().url.endsWith('/favicon.ico') || logs.push(`${m.type()}: ${m.text()}`));
	page.on('pageerror', (e) => logs.push(`pageerror: ${e.message}`));
	await page.addInitScript((isPhone) => {
		const gl = WebGL2RenderingContext.prototype;
		if (isPhone) {
			const get = gl.getParameter;
			gl.getParameter = function (name) {
				if (name === 0x1f01) {
					return 'WebKit WebGL';
				}
				if (name === 0x9246) {
					return 'Adreno (TM) 740';
				}
				return get.call(this, name);
			};
		}
		// What one frame does, split at the pre-pass, which is the only thing that turns every colour write off.
		const rec = (window.__rec = { on: false, inPrepass: false, frame: null });
		const fresh = () => ({ prepasses: 0, pre: {}, rest: {}, depths: [], seen: new Set() });
		const wrap = (name, note) => {
			const real = gl[name];
			gl[name] = function (...a) {
				if (rec.on) {
					note(rec.frame, a);
				}
				return real.apply(this, a);
			};
		};
		const count = (key) => (f) => { const c = rec.inPrepass ? f.pre : f.rest; c[key] = (c[key] || 0) + 1; };
		wrap('colorMask', (f, a) => {
			const off = !a[0] && !a[1] && !a[2] && !a[3];
			if (off) {
				f.prepasses++;
			}
			rec.inPrepass = off;
		});
		const switches = count('programs');
		wrap('useProgram', (f, a) => {
			switches(f);
			if (rec.inPrepass && a[0]) {
				f.seen.add(a[0]);
			}
		});
		wrap('bindTexture', count('textures'));
		wrap('bindVertexArray', count('vertexArrays'));
		const materialBinds = count('materials');
		for (const name of ['bindBufferBase', 'bindBufferRange']) {
			wrap(name, (f, a) => { if (a[0] === 0x8a11 && a[1] === 3 && a[2]) { materialBinds(f); } });
		}
		for (const name of ['drawElements', 'drawElementsInstanced', 'drawArrays', 'drawArraysInstanced']) {
			wrap(name, count('draws'));
		}
		// The world transforms of the pre-pass, in the order drawn: the camera is at z = 10, looking down -z.
		wrap('uniformMatrix4fv', (f, a) => {
			const data = a[2], at = a[3] || 0;
			const identity = data[at + 12] === 0 && data[at + 13] === 0 && data[at + 14] === 0;
			if (rec.inPrepass && !identity) {
				f.depths.push(Math.hypot(data[at + 12], data[at + 13], 10 - data[at + 14]));
			}
		});
		// Since 844 the world transform goes in the object data block (object_data_inc.glsl): three rows of four float
		// bits, the origin in each row's last word.
		wrap('uniform4uiv', (f, a) => {
			if (!rec.inPrepass) {
				return;
			}
			const words = a[1], at = a[2] || 0;
			if (!words || words.length < at + 12) {
				return;
			}
			const bits = new Float32Array(new Uint32Array([words[at + 3], words[at + 7], words[at + 11]]).buffer);
			if (bits[0] !== 0 || bits[1] !== 0 || bits[2] !== 0) {
				f.depths.push(Math.hypot(bits[0], bits[1], 10 - bits[2]));
			}
		});
		window.__frame = () => new Promise((resolve) => requestAnimationFrame(() => {
			rec.frame = fresh();
			rec.inPrepass = false;
			rec.on = true;
			requestAnimationFrame(() => { rec.on = false; resolve({ ...rec.frame, seen: rec.frame.seen.size }); });
		}));
	}, phone);
	await page.goto(`${url}?${mode}`);
	await page.waitForFunction(() => window.GL_PREPASS_DONE, null, { timeout: 120000 });
	const frame = await page.evaluate(() => window.__frame());
	const picture = await page.screenshot();
	if (arg('out')) {
		writeFileSync(`${arg('out')}/${mode}${phone ? '_phone' : ''}.png`, picture);
	}
	// Compared in the page, which can decode a PNG.
	const data = picture.toString('base64');
	const bad = logs.filter((l) => /^(error|pageerror)|SHADER ERROR/.test(l));
	check(bad.length === 0, `${mode}${phone ? ' phone' : ''}: no errors${bad.length ? `: ${bad[0]}` : ''}`);
	await page.close();
	return { frame, data };
}

async function differing(a, b) {
	const page = await browser.newPage();
	const n = await page.evaluate(async ([x, y]) => {
		const pixels = async (data) => {
			const image = await createImageBitmap(await (await fetch(`data:image/png;base64,${data}`)).blob());
			const context = new OffscreenCanvas(image.width, image.height).getContext('2d');
			context.drawImage(image, 0, 0);
			return context.getImageData(0, 0, image.width, image.height).data;
		};
		const [p, q] = [await pixels(x), await pixels(y)];
		let count = 0;
		for (let i = 0; i < p.length; i += 4) {
			if (Math.abs(p[i] - q[i]) > 2 || Math.abs(p[i + 1] - q[i + 1]) > 2 || Math.abs(p[i + 2] - q[i + 2]) > 2) {
				count++;
			}
		}
		return count;
	}, [a, b]);
	await page.close();
	return n;
}

const results = {};
for (const mode of ['plain', 'mixed', 'depthtex', 'lit', 'ssao']) {
	results[mode] = { card: await render(mode, false), phone: await render(mode, true) };
	const { card, phone } = results[mode];
	console.log(mode, 'card', JSON.stringify({ ...card.frame, depths: card.frame.depths.length }));
	console.log(mode, 'phone', JSON.stringify({ ...phone.frame, depths: phone.frame.depths.length }));
	check(card.frame.prepasses === 1, `${mode}: the card draws the pre-pass`);
	if (mode === 'ssao') {
		check(phone.frame.prepasses === 1, 'ssao: the phone draws it too, for ambient occlusion');
	} else {
		check(phone.frame.prepasses === (mode === 'depthtex' ? 1 : 0), mode === 'depthtex' ? 'depthtex: the phone draws it for depth_prepass_alpha depth that is read' : `${mode}: the phone leaves the pre-pass out`);
		const n = await differing(card.data, phone.data);
		check(n === 0, `${mode}: the same picture with and without the pre-pass (${n} pixels differ)`);
	}
}

const { frame } = results.plain.card;
check(frame.pre.draws >= 40, `plain: the pre-pass draws every surface (${frame.pre.draws})`);
check((frame.pre.programs || 0) <= 1, `plain: one program in the pre-pass (${frame.pre.programs})`);
check((frame.pre.materials || 0) <= 1, `plain: one material in the pre-pass (${frame.pre.materials})`);
check((frame.pre.textures || 0) === 0, `plain: no texture in the pre-pass (${frame.pre.textures || 0})`);
// Near first, to within the quarter octave the order is kept to.
const { depths } = frame;
let back = 0;
for (let i = 1; i < depths.length; i++) {
	back += depths[i] < depths[i - 1] / 1.2 ? 1 : 0;
}
check(depths.length >= 40 && back === 0, `plain: the pre-pass draws near to far (${depths.length} draws, ${back} jump nearer)`);
// Sorted by state alone, the color pass binds each of the ten materials once, whatever the depths.
check(frame.rest.materials === 10, `plain: the color pass binds each material once (${frame.rest.materials})`);
// Ten shaders make their own depth (all but depth_draw_always), beside the shared program, plain and instanced.
// Four kinds of shader, each with and without the lamp's light: eight programs, and the tonemapping after them.
const lit = results.lit.card.frame.rest.programs;
check(lit <= 10, `lit: the color pass keeps the surfaces of one program together (${lit} program switches)`);
check(results.mixed.card.frame.seen <= 12, `mixed: only surfaces with depth of their own bring a program (${results.mixed.card.frame.seen})`);

await browser.close();
server.close();
console.log(failures ? `gl_depth_prepass: FAILED (${failures})` : 'gl_depth_prepass: passed');
process.exit(failures ? 1 : 0);
