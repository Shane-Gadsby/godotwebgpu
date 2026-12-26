// The radiance map work of an animated sky on the Compatibility renderer (task 888). See run.sh.
// Counts, a frame: the sky's cube map face draws, the radiance filter draws and their texture fetches
// (pixels drawn times the shader's sample_count).
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';
import { writeFileSync, mkdirSync } from 'node:fs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });

const init = () => {
	const c = window.__gl = { frames: 0, faces: 0, filters: 0, fetches: 0, levels: {} };
	const P = WebGL2RenderingContext.prototype;
	const kinds = new WeakMap(); // shader -> kind, program -> kind
	const samples = new WeakMap(); // program -> last sample_count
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
		if (source.includes('sample_directions_mip') && !source.includes('#define MODE_DIRECT_WRITE')) {
			kinds.set(shader, 'filter');
		} else if (source.includes('#define USE_CUBEMAP_PASS')) {
			kinds.set(shader, 'face');
		}
	});
	wrap('attachShader', ([p, shader]) => {
		if (kinds.has(shader)) {
			kinds.set(p, kinds.get(shader));
		}
	});
	wrap('useProgram', ([p]) => (program = p));
	wrap('uniform1ui', ([, v]) => program && samples.set(program, v));
	wrap('viewport', ([, , w, h]) => (size = w * h));
	wrap('drawArrays', ([, , count]) => {
		const kind = program && kinds.get(program);
		if (count !== 3 || !kind) {
			return;
		}
		if (kind === 'face') {
			c.faces++;
		} else {
			c.filters++;
			c.fetches += size * samples.get(program);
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
const results = {};
const shots = arg('shots');
if (shots) {
	mkdirSync(shots, { recursive: true });
}

async function count(name, query) {
	const page = await browser.newPage({ viewport: { width: 960, height: 540 } });
	page.on('console', (m) => {
		if (!/too many errors/.test(m.text()) && /GL_INVALID|WebGL: |INVALID_[A-Z]+|GL ERROR|SHADER ERROR|^ERROR|USER ERROR|Feedback/i.test(m.text())) {
			errors.push(`${name}: ${m.text()}`);
		}
	});
	page.on('pageerror', (e) => errors.push(`${name}: ${e.message}`));
	await page.addInitScript(init);
	await page.goto(`${url}?${query}`);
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
	const per = (k) => (b[k] - a[k]) / (b.frames - a.frames);
	const r = results[name] = { faces: per('faces'), filters: per('filters'), fetches: per('fetches') };
	console.log(`COUNT ${name}: per frame ${r.faces.toFixed(2)} sky face draws, ${r.filters.toFixed(2)} filter draws, ${(r.fetches / 1e6).toFixed(3)} M filter fetches (${b.frames - a.frames} frames)`);
	return r;
}

const plain = await count('plain', 'plain=1');
const still = await count('still', 'still=1'); // Reads TIME, so it is still drawn again each frame.
const auto = await count('animated', 'mode=0');
const hq = await count('animated_hq', 'mode=0&hq=1');
const realtime = await count('animated_realtime', 'mode=3');
const quality = await count('animated_quality', 'mode=1');
const incremental = await count('animated_incremental', 'mode=2');
const big = await count('animated_512', 'size=512');

if (!flag('counts-only')) {
	check(plain.faces === 0 && plain.fetches === 0, 'a sky that does not read TIME is left alone');
	for (const [name, r] of [['animated', auto], ['animated_realtime', realtime], ['still', still]]) {
		// Every frame, as Forward+ draws a real-time sky: the reflections do not lag.
		check(r.faces > 5.9 && r.filters > 35.5, `${name}: the sky and its radiance levels are drawn every frame`);
		check(r.fetches < 0.9e6, `${name}: ${(r.fetches / 1e6).toFixed(3)} M filter fetches a frame, under 0.9 M`);
	}
	check(hq.fetches > 1.5e6, `animated_hq: fast_filter_high_quality keeps every sample (${(hq.fetches / 1e6).toFixed(3)} M)`);
	check(quality.fetches > 1.5e6, `animated_quality: the quality mode keeps every sample (${(quality.fetches / 1e6).toFixed(3)} M)`);
	check(incremental.faces < 1.5 && incremental.filters < 8, 'animated_incremental: one level a frame');
	check(big.fetches < 0.9e6 * 4, `animated_512: ${(big.fetches / 1e6).toFixed(3)} M filter fetches a frame`);
}
check(errors.length === 0, `no GL or engine errors${errors.length ? `: ${errors.slice(0, 5).join(' | ')}` : ''}`);
await browser.close();
server.close();
console.log(failed ? `gl_sky_realtime web: ${failed} FAILED` : 'gl_sky_realtime web: passed');
process.exit(failed ? 1 : 0);
