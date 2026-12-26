// What the Compatibility renderer uploads for MultiMeshes and particles (task 879). See run.sh.
//
// Counts, from the page's own WebGL calls: bytes of the particle uniform block uploaded a frame (only the attractors and
// colliders in use should go up), bytes of zeros handed to bufferData (WebGL zero-fills a new store itself), and MultiMesh
// buffers replaced every frame still being declared STATIC_DRAW.
// Pictures: a scene whose attractors, colliders or buffer changed after its first steps must match one built that way.
// --shots <dir> keeps the pictures, --compare <dir> also checks them against ones kept from another template.
import { mkdirSync, writeFileSync, readFileSync } from 'node:fs';
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });

const init = () => {
	const c = window.__gl = { frames: 0, block: 0, array: 0, staticUploads: 0, zeros: 0, live: 0 };
	const P = WebGL2RenderingContext.prototype;
	const bound = new Map();
	const sizes = new Map();
	const BLOCK = 6288;
	const wrap = (name, fn) => {
		const real = P[name];
		P[name] = function (...a) {
			fn(this, ...a);
			return real.apply(this, a);
		};
	};
	wrap('bindBuffer', (gl, target, buffer) => bound.set(target, buffer));
	wrap('bindBufferBase', (gl, target, index, buffer) => bound.set(target, buffer));
	wrap('bindBufferRange', (gl, target, index, buffer) => bound.set(target, buffer));
	wrap('deleteBuffer', (gl, buffer) => {
		c.live -= sizes.get(buffer) || 0;
		sizes.delete(buffer);
	});
	const uploaded = (gl, target, view, offset, length) => {
		const elements = length || view.length - (offset || 0);
		const bytes = elements * (view.BYTES_PER_ELEMENT || 1);
		if (target === gl.UNIFORM_BUFFER && sizes.get(bound.get(target)) === BLOCK) {
			c.block += bytes;
		} else if (target === gl.ARRAY_BUFFER) {
			c.array += bytes;
			if (bytes >= 1024) {
				const at = view.byteOffset + (offset || 0) * (view.BYTES_PER_ELEMENT || 1);
				if (new Uint8Array(view.buffer, at, bytes).every((v) => v === 0)) {
					c.zeros += bytes;
				}
			}
		}
	};
	wrap('bufferData', (gl, target, data, usage, offset, length) => {
		const buffer = bound.get(target);
		const size = typeof data === 'number' ? data : (length || data.length - (offset || 0)) * (data.BYTES_PER_ELEMENT || 1);
		c.live += size - (sizes.get(buffer) || 0);
		sizes.set(buffer, size);
		if (typeof data !== 'number' && data) {
			uploaded(gl, target, data, offset, length);
			if (target === gl.ARRAY_BUFFER && usage === gl.STATIC_DRAW && size >= 1024) {
				c.staticUploads++;
			}
		}
	});
	wrap('bufferSubData', (gl, target, at, data, offset, length) => uploaded(gl, target, data, offset, length));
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
		if (!/too many errors/.test(m.text()) && /GL_INVALID|WebGL: |INVALID_[A-Z]+|GL ERROR|SHADER ERROR|^ERROR|USER ERROR|Feedback/i.test(m.text())) {
			errors.push(`${query}: ${m.text()}`);
		}
	});
	page.on('pageerror', (e) => errors.push(`${query}: ${e.message}`));
	await page.addInitScript(init);
	await page.goto(`${url}?${query}`);
	await page.waitForFunction(() => window.__ready === true, null, { timeout: 180000 });
	await sleep(1500);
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

const percent = (v) => `${(v * 100).toFixed(3)}%`;
let failed = 0;
const check = (ok, text) => {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${text}`);
	if (!ok) {
		failed++;
	}
};

for (const [label, query] of [
	['particles', 'mode=count&kind=particles&n=200'],
	['multimesh still', 'mode=count&kind=multimesh&n=500'],
	['buffer still', 'mode=count&kind=buffer&n=500'],
	['buffer 10% changing', 'mode=count&kind=buffer&n=500&still=0'],
]) {
	const page = await open(query);
	const a = await page.evaluate(() => ({ ...window.__gl }));
	await sleep(3000);
	const b = await page.evaluate(() => ({ ...window.__gl }));
	await page.close();
	const frames = b.frames - a.frames;
	const per = (k) => (b[k] - a[k]) / frames;
	console.log(`COUNT ${label}: particle block ${Math.round(per('block'))} B/frame, array ${Math.round(per('array'))} B/frame, ${per('staticUploads').toFixed(1)} STATIC_DRAW uploads/frame, ${b.zeros} B of zeros uploaded, ${b.live} B of buffers alive (${frames} frames)`);
	check(b.zeros === 0, `${label}: ${b.zeros} B of zeros uploaded, none expected`);
	if (label === 'particles') {
		check(per('block') > 0 && per('block') <= 200 * 160, `${label}: ${Math.round(per('block'))} B of particle block a frame for 200 systems without fields, at most ${200 * 160} expected`);
	}
	if (label === 'buffer 10% changing') {
		check(per('array') > 3e6 && per('staticUploads') < 0.5, `${label}: ${per('staticUploads').toFixed(1)} STATIC_DRAW uploads a frame, none expected`);
	}
}

if (!flag('counts-only')) {
	const shots = arg('shots');
	const compare = arg('compare');
	if (shots) {
		mkdirSync(shots, { recursive: true });
	}
	const pictures = new Map();
	for (const name of ['plain', 'attract', 'collide', 'fields', 'sdf2d', 'buffer']) {
		const pair = [];
		for (const churn of [0, 1]) {
			const page = await open(`mode=shot&case=${name}&churn=${churn}`);
			const png = await page.screenshot();
			await page.close();
			if (shots) {
				writeFileSync(`${shots}/${name}${churn ? '_churn' : ''}.png`, png);
			}
			pair.push(decodePng(png));
		}
		pictures.set(name, pair[0]);
		const d = diff(pair[0], pair[1]);
		check(d.drawn > 0.005 && d.off < 0.0005, `${name}: changed later matches built outright (${percent(d.off)} of pixels differ, ${percent(d.drawn)} drawn)`);
		if (compare) {
			const c = diff(pair[0], decodePng(readFileSync(`${compare}/${name}.png`)));
			check(c.off < 0.0005, `${name}: same picture as ${compare} (${percent(c.off)} of pixels differ, worst ${c.worst})`);
		}
	}
	for (const name of ['attract', 'collide', 'fields']) {
		const d = diff(pictures.get(name), pictures.get('plain'));
		check(d.off > 0.001, `${name}: the attractors or colliders change the picture (${percent(d.off)} of pixels differ from plain)`);
	}
}
check(errors.length === 0, `no GL or engine errors${errors.length ? `: ${errors.slice(0, 5).join(' | ')}` : ''}`);

await browser.close();
server.close();
console.log(failed ? `gl_instance_uploads: ${failed} FAILED` : 'gl_instance_uploads: passed');
process.exit(failed ? 1 : 0);
