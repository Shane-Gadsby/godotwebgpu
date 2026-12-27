// GPUParticles trails in the Compatibility renderer (task 909). See run.sh.
//
// Counts, from the page's own WebGL calls, a frame: transform feedback passes, draws, buffer and texture bytes uploaded,
// uniform calls and read-backs. Pictures: taken by the page itself after a known number of steps, against the same from
// native Forward+.
import { mkdirSync, writeFileSync, readFileSync, existsSync } from 'node:fs';
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const nativeOnly = flag('native-only');
const { server, url } = nativeOnly ? {} : await serve(arg('dir'));
// `--angle gl` is the second run: ANGLE on OpenGL, so the card's own GLSL compiler builds the shaders. Pictures only.
const onGL = arg('angle') === 'gl';
const browser = nativeOnly ? null : await launchChrome(onGL
	? { mode: 'real', headless: false, args: ['--use-angle=gl', '--disable-gpu-shader-disk-cache'] }
	: { mode: 'real', headless: false, webglOnGpu: true });
const label = onGL ? 'WebGL 2 on OpenGL' : 'WebGL 2';

const init = () => {
	const c = window.__gl = { frames: 0, passes: 0, draws: 0, buffer: 0, texture: 0, uniforms: 0, reads: 0 };
	const P = WebGL2RenderingContext.prototype;
	const wrap = (name, count) => {
		const real = P[name];
		P[name] = function (...a) {
			count(this, ...a);
			return real.apply(this, a);
		};
	};
	wrap('beginTransformFeedback', () => c.passes++);
	for (const name of ['drawArrays', 'drawElements', 'drawArraysInstanced', 'drawElementsInstanced']) {
		wrap(name, () => c.draws++);
	}
	const size = (data, offset, length) => data && data.byteLength !== undefined ? (length || data.length - (offset || 0)) * (data.BYTES_PER_ELEMENT || 1) : 0;
	wrap('bufferSubData', (gl, target, at, data, offset, length) => c.buffer += size(data, offset, length));
	wrap('bufferData', (gl, target, data, usage, offset, length) => c.buffer += size(data, offset, length));
	wrap('texSubImage2D', (gl, ...a) => {
		// Only the float uploads: the emission requests.
		if (a[7] === gl.FLOAT) {
			c.texture += a[4] * a[5] * 16;
		}
	});
	for (const name of Object.getOwnPropertyNames(P).filter((p) => /^uniform[1-4](f|i|ui)v?$|^uniformMatrix/.test(p))) {
		wrap(name, () => c.uniforms++);
	}
	wrap('getBufferSubData', () => c.reads++);
	const tick = () => {
		c.frames++;
		requestAnimationFrame(tick);
	};
	requestAnimationFrame(tick);
};

const errors = [];
async function open(query) {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
	const note = (text) => {
		if (/GL_INVALID|WebGL: |INVALID_[A-Z]+|SHADER ERROR|USER ERROR|^ERROR/i.test(text) && !/too many errors|performance warning/.test(text)) {
			errors.push(`${query}: ${text}`);
		}
	};
	const cdp = await page.context().newCDPSession(page);
	cdp.on('Log.entryAdded', (e) => note(e.entry.text));
	await cdp.send('Log.enable');
	page.on('console', (m) => note(m.text()));
	page.on('pageerror', (e) => errors.push(`${query}: ${e.message}`));
	await page.addInitScript(init);
	await page.goto(`${url}?${query}`);
	await page.waitForFunction(() => window.__ready === true, null, { timeout: 180000 });
	return page;
}

let failed = 0;
const check = (ok, text) => {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${text}`);
	if (!ok) {
		failed++;
	}
};
const shots = arg('shots');
if (shots) {
	mkdirSync(shots, { recursive: true });
}
if (browser) {
	const page = await browser.newPage();
	console.log(`${label} on: ` + await page.evaluate(() => {
		const gl = document.createElement('canvas').getContext('webgl2');
		return gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL);
	}));
	await page.close();
}

const CASES = ['ribbon', 'tube', 'billboard', 'local', 'reverse', 'lifetime', 'depth', 'custom', 'emit', 'trails2d'];
for (const name of onGL || nativeOnly ? [] : ['plain', 'ribbon', 'billboard']) {
	const page = await open(`mode=count&case=${name}`);
	await sleep(1000);
	const a = await page.evaluate(() => ({ ...window.__gl }));
	await sleep(2000);
	const b = await page.evaluate(() => ({ ...window.__gl }));
	await page.close();
	const f = b.frames - a.frames;
	const per = Object.fromEntries(Object.keys(a).filter((k) => k !== 'frames').map((k) => [k, +((b[k] - a[k]) / f).toFixed(2)]));
	console.log(`COUNTS ${name} a frame: ${JSON.stringify(per)}`);
	check(per.passes > 0 && per.reads === 0, `${name}: particles step and nothing is read back`);
}

// How much of the picture differs from the reference, and how much of the reference is drawn on.
const diff = (a, b) => {
	let off = 0;
	let drawn = 0;
	for (let i = 0; i < a.data.length; i += 4) {
		let d = 0;
		for (let k = 0; k < 3; k++) {
			d = Math.max(d, Math.abs(a.data[i + k] - b.data[i + k]));
		}
		if (Math.abs(b.data[i] - b.data[0]) + Math.abs(b.data[i + 1] - b.data[1]) + Math.abs(b.data[i + 2] - b.data[2]) > 8) {
			drawn++;
		}
		if (d > 8) {
			off++;
		}
	}
	return { off: off / (a.width * a.height), drawn: drawn / (a.width * a.height) };
};

if (!flag('counts-only')) {
	const percent = (v) => `${(v * 100).toFixed(2)}%`;
	for (const name of CASES) {
		const reference = decodePng(readFileSync(`${arg('reference')}/${name}_a.png`));
		const pictures = [];
		if (!nativeOnly) {
			const page = await open(`mode=shot&case=${name}`);
			const png = Buffer.from(await page.evaluate(() => window.__shots.a), 'base64');
			await page.close();
			if (shots) {
				writeFileSync(`${shots}/${name}_a${onGL ? '_gl' : ''}.png`, png);
			}
			pictures.push([label, decodePng(png)]);
		}
		if (!onGL) {
			const native = `${arg('native-gl')}/${name}_a.png`;
			pictures.push(['native', existsSync(native) && decodePng(readFileSync(native))]);
		}
		for (const [where, picture] of pictures) {
			const d = picture && diff(picture, reference);
			// Of the pixels drawn, at most one in twenty-five may differ: edges. Without trails the reference has a few dots
			// where it should have ribbons, and most of its pixels are then missing.
			check(d && d.drawn > 0.015 && d.off < d.drawn * 0.04,
					`${name} ${where}: ${d ? `as Forward+ draws it (${percent(d.off)} of pixels differ, ${percent(d.drawn)} drawn)` : 'no picture'}`);
		}
	}
}
// The native runs print theirs to their logs.
if (!onGL && !flag('counts-only')) {
	for (const name of CASES) {
		const log = `${arg('native-gl')}/${name}.log`;
		const line = existsSync(log) && readFileSync(log, 'utf8').split('\n').find((l) => /GL_INVALID|SHADER ERROR|^ERROR|compilation failed/.test(l));
		if (line) {
			errors.push(`native ${name}: ${line}`);
		}
	}
}
check(errors.length === 0, `no GL or engine errors${errors.length ? `: ${errors.slice(0, 5).join(' | ')}` : ''}`);

if (browser) {
	await browser.close();
	server.close();
}
console.log(failed ? `gl_particle_trails ${nativeOnly ? 'native' : label}: ${failed} FAILED` : `gl_particle_trails ${nativeOnly ? 'native' : label}: passed`);
process.exit(failed ? 1 : 0);
