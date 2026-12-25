// MultiMesh and particle draws on the Compatibility renderer (task 848). See run.sh.
//
// Counts: WebGL calls a frame. Once a scene has been drawn, no instanced draw may set up vertex attributes again.
// Pictures: a scene reached by reallocating what had been drawn must match the same scene built outright.
// --shots <dir> keeps the pictures, --compare <dir> also checks them against ones kept from another template.
import { mkdirSync, writeFileSync, readFileSync } from 'node:fs';
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });

const init = () => {
	const c = window.__gl = { frames: 0, names: {}, vaos: 0 };
	const P = WebGL2RenderingContext.prototype;
	for (const name of Object.getOwnPropertyNames(P)) {
		const d = Object.getOwnPropertyDescriptor(P, name);
		if (!d || typeof d.value !== 'function' || name === 'constructor') {
			continue;
		}
		const real = d.value;
		P[name] = function (...a) {
			c.names[name] = (c.names[name] || 0) + 1;
			if (name === 'createVertexArray') {
				c.vaos++;
			} else if (name === 'deleteVertexArray' && a[0]) {
				c.vaos--;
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
		if (!/too many errors/.test(m.text()) && /GL_INVALID|WebGL: |INVALID_[A-Z]+|GL ERROR|SHADER ERROR|^ERROR|USER ERROR|Feedback/i.test(m.text())) {
			errors.push(`${query}: ${m.text()}`);
		}
	});
	page.on('pageerror', (e) => errors.push(`${query}: ${e.message}`));
	await page.addInitScript(init);
	await page.goto(`${url}?${query}`);
	await page.waitForFunction(() => window.__ready === true, null, { timeout: 120000 });
	await sleep(1000);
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

const sizes = arg('sizes', '1,50,500').split(',').map(Number);
for (const kind of ['multimesh', 'particles']) {
	for (const still of [1, 0]) {
		for (const n of sizes) {
			const page = await open(`mode=count&kind=${kind}&n=${n}&still=${still}`);
			const a = await page.evaluate(() => JSON.parse(JSON.stringify(window.__gl)));
			await sleep(1500);
			const b = await page.evaluate(() => JSON.parse(JSON.stringify(window.__gl)));
			await page.close();
			const frames = b.frames - a.frames;
			const names = {};
			let calls = 0;
			let setup = 0;
			let draws = 0;
			for (const k in b.names) {
				const v = (b.names[k] - (a.names[k] || 0)) / frames;
				if (v > 0) {
					names[k] = +v.toFixed(2);
				}
				calls += v;
				if (/^(vertexAttribI?Pointer|vertexAttribDivisor|enableVertexAttribArray|disableVertexAttribArray)$/.test(k)) {
					setup += v;
				}
				if (/^draw(Arrays|Elements)Instanced$/.test(k)) {
					draws += v;
				}
			}
			const label = `${kind} ${still ? 'still' : 'changing'} n=${n}`;
			console.log(`COUNT ${label}: per frame ${calls.toFixed(1)} GL calls, ${setup.toFixed(1)} attribute set-up calls, ${draws.toFixed(1)} instanced draws (${frames} frames) ${JSON.stringify(names)}`);
			check(draws >= n, `${label}: ${draws.toFixed(1)} instanced draws, at least one each`);
			check(setup < 0.5, `${label}: ${setup.toFixed(1)} attribute set-up calls a frame, none expected`);
		}
	}
}

if (!flag('counts-only')) {
	const shots = arg('shots');
	const compare = arg('compare');
	if (shots) {
		mkdirSync(shots, { recursive: true });
	}
	for (const name of ['colors', 'plain', 'custom', 'flat', 'mesh', 'runs', 'particles', 'lifetime', 'reverse', 'depth']) {
		const pictures = [];
		const vaos = [];
		for (const churn of [0, 1]) {
			const page = await open(`mode=shot&case=${name}&churn=${churn}`);
			vaos.push(await page.evaluate(() => window.__gl.vaos));
			const png = await page.screenshot();
			await page.close();
			if (shots) {
				writeFileSync(`${shots}/${name}${churn ? '_churn' : ''}.png`, png);
			}
			pictures.push(decodePng(png));
		}
		const d = diff(pictures[0], pictures[1]);
		check(d.drawn > 0.02 && d.off < 0.0005, `${name}: reallocated scene matches the fresh one (${percent(d.off)} of pixels differ, worst ${d.worst}, ${percent(d.drawn)} drawn)`);
		check(vaos[1] === vaos[0], `${name}: ${vaos[1]} vertex arrays alive after reallocating, ${vaos[0]} when built fresh`);
		if (compare) {
			const c = diff(pictures[0], decodePng(readFileSync(`${compare}/${name}.png`)));
			check(c.off < 0.0005, `${name}: same picture as ${compare} (${percent(c.off)} of pixels differ, worst ${c.worst})`);
		}
	}
}
check(errors.length === 0, `no GL or engine errors${errors.length ? `: ${errors.slice(0, 5).join(' | ')}` : ''}`);

await browser.close();
server.close();
console.log(failed ? `gl_instance_arrays: ${failed} FAILED` : 'gl_instance_arrays: passed');
process.exit(failed ? 1 : 0);
