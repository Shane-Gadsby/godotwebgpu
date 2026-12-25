// Skinning on the Compatibility renderer (task 876). See run.sh.
//
// Pictures: every case is drawn skinned by the renderer and as static meshes skinned in GDScript; they must match.
// --shots <dir> keeps the skinned pictures, --compare <dir> also checks them against ones kept from another template.
// Counts: WebGL calls made while RASTERIZER_DISCARD is on (MeshStorage::update_mesh_instances()) and float texture
// uploads, per frame, with every skeleton posed anew each frame. --counts-only skips the checks and pictures.
import { mkdirSync, writeFileSync, readFileSync } from 'node:fs';
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });

const init = () => {
	const c = window.__gl = { frames: 0, calls: 0, passes: 0, uploads: 0, uploadBytes: 0, names: {} };
	let discard = false;
	const P = WebGL2RenderingContext.prototype;
	for (const name of Object.getOwnPropertyNames(P)) {
		const d = Object.getOwnPropertyDescriptor(P, name);
		if (!d || typeof d.value !== 'function' || name === 'constructor') {
			continue;
		}
		const real = d.value;
		P[name] = function (...a) {
			if ((name === 'enable' || name === 'disable') && a[0] === 0x8c89) {
				discard = name === 'enable';
			} else if (discard) {
				c.calls++;
				c.names[name] = (c.names[name] || 0) + 1;
				if (name === 'beginTransformFeedback') {
					c.passes++;
				}
			}
			// RGBA32F texel data: only the skeletons upload any in this scene once it is running.
			if ((name === 'texImage2D' || name === 'texSubImage2D') && a[7] === 0x1406 && a[8]) {
				const w = name === 'texImage2D' ? a[3] : a[4];
				const h = name === 'texImage2D' ? a[4] : a[5];
				c.uploads++;
				c.uploadBytes += w * h * 16;
			}
			return real.apply(this, a);
		};
	}
	const tick = () => {
		c.frames++;
		requestAnimationFrame(tick);
	};
	requestAnimationFrame(tick);
};

const errors = [];
async function open(query) {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
	page.on('console', (m) => {
		if (/GL_INVALID|WebGL: |INVALID_[A-Z]+|GL ERROR|SHADER ERROR|^ERROR|USER ERROR|Feedback/i.test(m.text())) {
			errors.push(`${query}: ${m.text()}`);
		}
	});
	page.on('pageerror', (e) => errors.push(`${query}: ${e.message}`));
	await page.addInitScript(init);
	await page.goto(`${url}?${query}`);
	await page.waitForFunction(() => window.__ready === true, null, { timeout: 60000 });
	await sleep(500);
	return page;
}

const diff = (a, b) => {
	let worst = 0;
	let off = 0;
	let drawn = 0;
	for (let i = 0; i < a.data.length; i += 4) {
		let d = 0;
		for (let k = 0; k < 3; k++) {
			d = Math.max(d, Math.abs(a.data[i + k] - b.data[i + k]));
		}
		if (Math.abs(a.data[i] - a.data[0]) + Math.abs(a.data[i + 1] - a.data[1]) > 4) {
			drawn++;
		}
		worst = Math.max(worst, d);
		if (d > 8) {
			off++;
		}
	}
	return { worst, off: off / (a.width * a.height), drawn: drawn / (a.width * a.height) };
};

let failed = 0;
const check = (ok, text) => {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${text}`);
	if (!ok) {
		failed++;
	}
};
const percent = (v) => `${(v * 100).toFixed(3)}%`;

const counts = {};
for (const n of [1, 20, 100]) {
	const page = await open(`mode=count&n=${n}`);
	const a = await page.evaluate(() => JSON.parse(JSON.stringify(window.__gl)));
	await sleep(1500);
	const b = await page.evaluate(() => JSON.parse(JSON.stringify(window.__gl)));
	await page.close();
	const frames = b.frames - a.frames;
	const per = (k) => (b[k] - a[k]) / frames;
	const names = {};
	for (const k in b.names) {
		names[k] = +((b.names[k] - (a.names[k] || 0)) / frames).toFixed(2);
	}
	counts[n] = { passes: per('passes'), calls: per('calls'), uploads: per('uploads'), bytes: per('uploadBytes') };
	console.log(`COUNT n=${n}: per frame ${counts[n].passes.toFixed(1)} transform feedback passes, ${counts[n].calls.toFixed(1)} GL calls in the pass, ${counts[n].uploads.toFixed(1)} skeleton uploads, ${Math.round(counts[n].bytes)} bytes (${frames} frames) ${JSON.stringify(names)}`);
}

if (!flag('counts-only')) {
	for (const n of [1, 20, 100]) {
		check(Math.round(counts[n].passes) === n, `n=${n}: one pass per skinned surface`);
		// Six per surface (vertex array, skeleton offset, output buffer, begin, draw, end), a few for the pass as a whole.
		check(counts[n].calls <= 6 * n + 10, `n=${n}: ${counts[n].calls.toFixed(1)} calls, at most ${6 * n + 10}`);
		check(Math.round(counts[n].uploads) === 1, `n=${n}: one upload for all skeletons (${counts[n].uploads.toFixed(1)})`);
	}
	const shots = arg('shots');
	const compare = arg('compare');
	if (shots) {
		mkdirSync(shots, { recursive: true });
	}
	// The normal-mapped cases are not held to the CPU pose: the skinned tangent is wrong, as it was before task 876.
	const tangents = ['w4', 'w8', 'blend', 'blend_only'];
	for (const name of ['w4', 'w4_plain', 'w8', 'notangent', 'blend', 'blend_only', 'canvas']) {
		const pictures = [];
		for (const bake of [0, 1]) {
			const page = await open(`mode=shot&case=${name}&bake=${bake}`);
			const png = await page.screenshot();
			await page.close();
			if (shots) {
				writeFileSync(`${shots}/${name}${bake ? '_cpu' : ''}.png`, png);
			}
			pictures.push(decodePng(png));
		}
		const d = diff(pictures[0], pictures[1]);
		if (!tangents.includes(name)) {
			check(d.drawn > 0.02 && d.off < 0.002, `${name}: skinned pose matches the CPU one (${percent(d.off)} of pixels differ, worst ${d.worst}, ${percent(d.drawn)} drawn)`);
		}
		if (compare) {
			const c = diff(pictures[0], decodePng(readFileSync(`${compare}/${name}.png`)));
			check(c.off < 0.0005, `${name}: same picture as ${compare} (${percent(c.off)} of pixels differ, worst ${c.worst})`);
		}
	}
}
check(errors.length === 0, `no GL or engine errors${errors.length ? `: ${errors.slice(0, 5).join(' | ')}` : ''}`);

await browser.close();
server.close();
console.log(failed ? `gl_skinning: ${failed} FAILED` : 'gl_skinning: passed');
process.exit(failed ? 1 : 0);
