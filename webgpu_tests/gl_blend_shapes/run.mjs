// Blend shapes on the Compatibility renderer (task 875). See run.sh.
//
// Pictures: every case is drawn by the renderer and as static meshes computed in GDScript; they must match.
// --shots <dir> keeps the pictures, --compare <dir> also checks them against ones kept from another template.
// Counts: WebGL calls made while RASTERIZER_DISCARD is on (MeshStorage::update_mesh_instances()) and the bytes they
// send, per frame. --counts-only skips the checks and pictures.
import { mkdirSync, writeFileSync, readFileSync } from 'node:fs';
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });

const init = () => {
	const c = window.__gl = { frames: 0, calls: 0, passes: 0, bytes: 0, names: {} };
	const P = WebGL2RenderingContext.prototype;
	let discard = false;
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
				// What the pass itself sends: uniforms, and any buffer or texture data.
				if (/^uniform(Matrix)?[1-4].*v$/.test(name)) {
					// The web build passes its whole heap with an offset and a length.
					const at = a.findIndex((v, i) => i > 0 && typeof v === 'object');
					c.bytes += 4 * (a[at + 2] ?? a[at].length);
				} else if (/^uniform[1-4]/.test(name)) {
					c.bytes += 4 * (a.length - 1);
				} else if (/^(buffer(Sub)?Data|tex(Sub)?Image[23]D)$/.test(name)) {
					c.bytes += a.find((v) => v && v.byteLength !== undefined)?.byteLength || 0;
				}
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

// 4 instances of one mesh, every shape active. skin adds a skeleton that holds still.
const counts = {};
for (const skin of [0, 1]) {
	for (const moving of [1, 0]) {
		for (const shapes of [1, 8, 32]) {
			const page = await open(`mode=count&n=4&shapes=${shapes}&moving=${moving}&skin=${skin}`);
			const a = await page.evaluate(() => JSON.parse(JSON.stringify(window.__gl)));
			await sleep(1500);
			const b = await page.evaluate(() => JSON.parse(JSON.stringify(window.__gl)));
			await page.close();
			const frames = b.frames - a.frames;
			const per = (k) => (b[k] - a[k]) / frames;
			const c = counts[`${skin}${moving}_${shapes}`] = { passes: per('passes'), calls: per('calls'), bytes: per('bytes') };
			const names = {};
			for (const k in b.names) {
				const v = +((b.names[k] - (a.names[k] || 0)) / frames).toFixed(2);
				if (v) {
					names[k] = v;
				}
			}
			console.log(`COUNT ${skin ? 'skinned ' : ''}${moving ? 'changing' : 'still'} shapes=${shapes}: per frame ${c.passes.toFixed(1)} transform feedback passes, ${c.calls.toFixed(1)} GL calls in the pass, ${Math.round(c.bytes)} bytes sent by it (${frames} frames) ${JSON.stringify(names)}`);
		}
	}
}

if (!flag('counts-only')) {
	for (const skin of [0, 1]) {
		for (const shapes of [1, 8, 32]) {
			const moving = counts[`${skin}1_${shapes}`];
			const still = counts[`${skin}0_${shapes}`];
			const label = `${skin ? 'skinned, ' : ''}${shapes} shapes`;
			check(Math.round(moving.passes) === 4, `${label}: one pass per surface (${moving.passes.toFixed(1)} for 4)`);
			// Vertex array, four uniforms, the weights, output buffer, begin, draw, end; a few for the pass as a whole.
			check(moving.calls <= 4 * 10 + 14, `${label}: ${moving.calls.toFixed(1)} calls, at most ${4 * 10 + 14}`);
			check(still.passes === 0 && still.calls === 0, `${label}: nothing done for unchanged weights (${still.calls.toFixed(1)} calls)`);
		}
	}
	const readback = await open('mode=readback&shapes=3');
	const [worst, vertices] = (await readback.evaluate(() => window.__readback || 'NaN 0')).split(' ').map(Number);
	await readback.close();
	check(worst < 0.002 && vertices > 2000, `shapes read back from the GPU as given (worst ${worst}, ${vertices} vertices)`);
	const shots = arg('shots');
	const compare = arg('compare');
	if (shots) {
		mkdirSync(shots, { recursive: true });
	}
	for (const name of ['norm', 'rel', 'notangent', 'plain', 'skin', 'skin8', 'many', 'update', 'update_bones', 'zero', 'canvas']) {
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
		check(d.drawn > 0.02 && d.off < 0.002, `${name}: the pose matches the CPU one (${percent(d.off)} of pixels differ, worst ${d.worst}, ${percent(d.drawn)} drawn)`);
		if (compare) {
			const c = diff(pictures[0], decodePng(readFileSync(`${compare}/${name}.png`)));
			check(c.off < 0.0005, `${name}: same picture as ${compare} (${percent(c.off)} of pixels differ, worst ${c.worst})`);
		}
	}
}
check(errors.length === 0, `no GL or engine errors${errors.length ? `: ${errors.slice(0, 5).join(' | ')}` : ''}`);

await browser.close();
server.close();
console.log(failed ? `gl_blend_shapes: ${failed} FAILED` : 'gl_blend_shapes: passed');
process.exit(failed ? 1 : 0);
