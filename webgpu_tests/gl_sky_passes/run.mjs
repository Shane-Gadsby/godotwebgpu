// The sky's work a frame with half and quarter resolution passes on the Compatibility renderer (task 893). See run.sh.
// Counts, a frame: the sky's draws by pass, and the pixels of each (the viewport's: the full resolution pass draws only
// where the sky shows, so its number is the most it can be).
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';
import { writeFileSync, mkdirSync } from 'node:fs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });

const init = () => {
	const c = window.__gl = { frames: 0, draws: {}, pixels: {} };
	const P = WebGL2RenderingContext.prototype;
	const kinds = new WeakMap(); // shader or program -> pass
	let program = null;
	let size = 0;
	const wrap = (name, before) => {
		const real = P[name];
		P[name] = function (...a) {
			before(a);
			return real.apply(this, a);
		};
	};
	wrap('shaderSource', ([shader, source]) => {
		if (!source.includes('AT_QUARTER_RES_PASS') || !source.includes('frag_color')) {
			return;
		}
		const cube = /^#define USE_CUBEMAP_PASS/m.test(source) ? 'cube_' : '';
		const pass = /^#define USE_HALF_RES_PASS/m.test(source) ? 'half' : /^#define USE_QUARTER_RES_PASS/m.test(source) ? 'quarter' : 'full';
		kinds.set(shader, cube + pass);
	});
	wrap('attachShader', ([p, shader]) => {
		if (kinds.has(shader)) {
			kinds.set(p, kinds.get(shader));
		}
	});
	wrap('useProgram', ([p]) => (program = p));
	wrap('viewport', ([, , w, h]) => (size = w * h));
	wrap('drawArrays', ([, , count]) => {
		const kind = program && kinds.get(program);
		if (count === 3 && kind) {
			c.draws[kind] = (c.draws[kind] || 0) + 1;
			c.pixels[kind] = (c.pixels[kind] || 0) + size;
		}
	});
	const tick = () => {
		c.frames++;
		requestAnimationFrame(tick);
	};
	requestAnimationFrame(tick);
};

let failed = 0;
const check = (ok, text) => {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${text}`);
	failed += ok ? 0 : 1;
};
const errors = [];
const shots = arg('shots');
if (shots) {
	mkdirSync(shots, { recursive: true });
}

async function count(name, query, width, height) {
	// A small page under Xvfb (a big one is copied to the X server every frame); the engine sizes the canvas itself.
	const page = await browser.newPage({ viewport: { width: 320, height: 180 } });
	page.on('console', (m) => {
		if (!/too many errors/.test(m.text()) && /GL_INVALID|WebGL: |INVALID_[A-Z]+|GL ERROR|SHADER ERROR|^ERROR|USER ERROR|Feedback/i.test(m.text())) {
			errors.push(`${name}: ${m.text()}`);
		}
	});
	page.on('pageerror', (e) => errors.push(`${name}: ${e.message}`));
	await page.addInitScript(init);
	await page.goto(`${url}?${query}&width=${width}&height=${height}`);
	await page.waitForFunction(() => window.__ready === true, null, { timeout: 120000 });
	await sleep(1000);
	const read = () => page.evaluate(() => JSON.parse(JSON.stringify(window.__gl)));
	const a = await read();
	await sleep(2000);
	const b = await read();
	if (shots) {
		writeFileSync(`${shots}/${name}.png`, await page.screenshot());
	}
	await page.close();
	const frames = b.frames - a.frames;
	const r = { draws: {}, pixels: {} };
	for (const k of Object.keys(b.draws).sort()) {
		r.draws[k] = (b.draws[k] - (a.draws[k] || 0)) / frames;
		r.pixels[k] = (b.pixels[k] - (a.pixels[k] || 0)) / frames;
	}
	console.log(`COUNT ${name} ${width}x${height}: ${Object.keys(r.draws).map((k) => `${k} ${r.draws[k].toFixed(2)} draws ${(r.pixels[k] / 1e6).toFixed(3)} Mpx`).join(', ') || 'no sky draws'} (${frames} frames)`);
	return r;
}

for (const [width, height] of [[1920, 1080], [3840, 2160]]) {
	const full = await count('full', 'sky=full', width, height);
	const half = await count('half', 'sky=half', width, height);
	const still = await count('half_still', 'sky=half&still=1', width, height);
	if (flag('counts-only')) {
		continue;
	}
	const area = width * height;
	const about = (value, expected) => Math.abs(value - expected) < 0.05 * expected + 0.01;
	for (const [name, r] of [['half', half], ['half_still', still]]) {
		check(about(r.draws.full || 0, 1) && about(r.draws.half || 0, 1) && about(r.draws.quarter || 0, 1), `${name} ${width}x${height}: one draw of each pass a frame`);
		check(about(r.pixels.half || 0, area / 4) && about(r.pixels.quarter || 0, area / 16), `${name} ${width}x${height}: the passes are a quarter and a sixteenth of the screen`);
	}
	check(about(half.draws.cube_half || 0, 6) && about(half.draws.cube_quarter || 0, 6), `half ${width}x${height}: an animated sky draws six faces of each pass for its radiance`);
	check(about(half.pixels.cube_half || 0, 6 * 128 * 128) && about(half.pixels.cube_quarter || 0, 6 * 64 * 64), `half ${width}x${height}: at half and a quarter of the radiance size`);
	check(!still.draws.cube_half && !still.draws.cube_full, `half_still ${width}x${height}: a sky that stands still leaves its radiance alone`);
	check(!full.draws.half && !full.draws.quarter && !full.draws.cube_half, `full ${width}x${height}: no passes for a sky that asks for none`);
}
// Without a float target the passes hold 8 bits a channel. A dark sky kept in one must not band (task 982): a column of
// it is compared with the same column drawn through half float passes.
async function dimColumn(name, floatTargets) {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
	page.on('console', (m) => {
		if (!/too many errors/.test(m.text()) && /GL_INVALID|WebGL: |INVALID_[A-Z]+|GL ERROR|SHADER ERROR|^ERROR|USER ERROR|Feedback/i.test(m.text())) {
			errors.push(`${name}: ${m.text()}`);
		}
	});
	if (!floatTargets) {
		await page.addInitScript(() => {
			const P = WebGL2RenderingContext.prototype;
			const hidden = /EXT_color_buffer_(half_)?float/;
			const supported = P.getSupportedExtensions;
			P.getSupportedExtensions = function () {
				return supported.call(this).filter((e) => !hidden.test(e));
			};
			const get = P.getExtension;
			P.getExtension = function (e) {
				return hidden.test(e) ? null : get.call(this, e);
			};
		});
	}
	await page.goto(`${url}?sky=dim&spheres=0&still=1&width=640&height=360`);
	await page.waitForFunction(() => window.__ready === true, null, { timeout: 120000 });
	await sleep(1000);
	const png = await page.screenshot();
	if (shots) {
		writeFileSync(`${shots}/${name}.png`, png);
	}
	const column = await page.evaluate(async (data) => {
		const image = new Image();
		image.src = `data:image/png;base64,${data}`;
		await image.decode();
		const canvas = new OffscreenCanvas(image.width, image.height);
		const context = canvas.getContext('2d');
		context.drawImage(image, 0, 0);
		const pixels = context.getImageData(image.width >> 1, 0, 1, image.height).data;
		return Array.from({ length: image.height }, (_, i) => pixels[4 * i]);
	}, png.toString('base64'));
	await page.close();
	console.log(`COUNT ${name}: ${new Set(column).size} levels from ${Math.min(...column)} to ${Math.max(...column)}`);
	return column;
}

if (!flag('counts-only')) {
	const wide = await dimColumn('dim_float', true);
	const narrow = await dimColumn('dim_no_float', false);
	const worst = Math.max(...wide.map((v, i) => Math.abs(v - narrow[i])));
	check(Math.max(...wide) > 25 && new Set(wide).size > 25, 'dim sky: the reference column is a gradient');
	check(worst <= 3, `dim sky without float targets: ${worst} steps at most from the half float passes`);
}

check(errors.length === 0, `no GL or engine errors${errors.length ? `: ${errors.slice(0, 5).join(' | ')}` : ''}`);
await browser.close();
server.close();
console.log(failed ? `gl_sky_passes web: ${failed} FAILED` : 'gl_sky_passes web: passed');
process.exit(failed ? 1 : 0);
