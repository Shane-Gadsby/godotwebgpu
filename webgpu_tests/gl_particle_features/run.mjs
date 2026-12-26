// Particle features in the Compatibility renderer (task 878). See run.sh.
//
// Counts, from the page's own WebGL calls, a frame: transform feedback passes, draws, buffer and texture bytes uploaded,
// uniform calls and read-backs. Pictures: taken by the page itself after a known number of steps, against the same from
// native Forward+.
import { mkdirSync, writeFileSync, readFileSync, existsSync } from 'node:fs';
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const { server, url } = await serve(arg('dir'));
// `--angle gl` is the second run: ANGLE on OpenGL, so the card's own GLSL compiler builds the shaders, which ANGLE on Vulkan
// does not use (tasks 1023, 1030). It takes the pictures only.
const onGL = arg('angle') === 'gl';
const browser = await launchChrome(onGL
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
{
	const page = await browser.newPage();
	console.log(`${label} on: ` + await page.evaluate(() => {
		const gl = document.createElement('canvas').getContext('webgl2');
		return gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL);
	}));
	await page.close();
}

for (const name of onGL ? [] : ['plain', 'field', 'sdf', 'emit', 'interp', 'sub_constant']) {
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
const diff = (a, b, coverage) => {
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
		if (coverage ? (a.data[i] > 40) !== (b.data[i] > 40) : d > 8) {
			off++;
		}
	}
	return { off: off / (a.width * a.height), drawn: drawn / (a.width * a.height) };
};

// The dimmest of the drawn pixels' red.
const dimmest = (a) => {
	let least = 255;
	for (let i = 0; i < a.data.length; i += 4) {
		if (a.data[i] > 40) {
			least = Math.min(least, a.data[i]);
		}
	}
	return least;
};

if (!flag('counts-only')) {
	const percent = (v) => `${(v * 100).toFixed(2)}%`;
	for (const name of ['field', 'sdf', 'emit', 'emit2d', 'interp', 'sub_constant', 'sub_end', 'sub_collision', 'sub2d', 'sub2d_start', 'sub2d_twice']) {
		const reference = decodePng(readFileSync(`${arg('reference')}/${name}_a.png`));
		const page = await open(`mode=shot&case=${name}`);
		const png = Buffer.from(await page.evaluate(() => window.__shots.a), 'base64');
		await page.close();
		if (shots) {
			writeFileSync(`${shots}/${name}_a${onGL ? '_gl' : ''}.png`, png);
		}
		const native = `${arg('native-gl')}/${name}_a.png`;
		const pictures = [[label, decodePng(png)]];
		if (!onGL) {
			pictures.push(['native', existsSync(native) && decodePng(readFileSync(native))]);
		}
		for (const [where, picture] of pictures) {
			// The fountains' children are added together, three to a request: Forward+ adds in linear light and Compatibility
			// in sRGB, so only where they are is compared with it, and how bright with what three of them should make.
			const added = name === 'sub_end' || name === 'sub_collision';
			const d = picture && diff(picture, reference, added);
			// Of the pixels drawn, at most one in twenty may differ: edges. The native run may be on llvmpipe, whose filtering
			// of the 3D textures moves a few colliding particles.
			check(d && d.drawn > (added ? 0.004 : 0.01) && d.off < d.drawn * (where === 'native' ? 0.12 : 0.05),
					`${name} ${where}: ${d ? `as Forward+ draws it (${percent(d.off)} of pixels differ, ${percent(d.drawn)} drawn)` : 'no picture'}`);
			if (added) {
				const least = picture ? dimmest(picture) : 0;
				// The background (26) and three of 0.2 (51 each).
				check(least >= 170 && least <= 190, `${name} ${where}: every spot has the three children asked for (dimmest ${least})`);
			}
		}
	}
}
check(errors.length === 0, `no GL or engine errors${errors.length ? `: ${errors.slice(0, 5).join(' | ')}` : ''}`);

await browser.close();
server.close();
console.log(failed ? `gl_particle_features ${label}: ${failed} FAILED` : `gl_particle_features ${label}: passed`);
process.exit(failed ? 1 : 0);
