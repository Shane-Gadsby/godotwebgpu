// Draws the export with a mesh per instance and with shared meshes; see run.sh.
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

async function render(name, query) {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
	const logs = [];
	page.on('console', (m) => m.location().url.endsWith('/favicon.ico') || logs.push(`${m.type()}: ${m.text()}`));
	page.on('pageerror', (e) => logs.push(`pageerror: ${e.message}`));
	await page.addInitScript(() => {
		const gl = WebGL2RenderingContext.prototype;
		const counts = (window.__counts = { uniform: 0, draws: 0 });
		for (const fn of Object.getOwnPropertyNames(gl)) {
			const kind = /^uniform(Matrix)?[1-4]/.test(fn) ? 'uniform' : /^draw(Arrays|Elements)/.test(fn) ? 'draws' : null;
			if (kind) {
				const real = gl[fn];
				gl[fn] = function (...a) { counts[kind]++; return real.apply(this, a); };
			}
		}
	});
	await page.goto(url + query);
	await page.waitForFunction(() => window.GL_OBJECT_DATA_DONE, null, { timeout: 120000 });
	const perFrame = await page.evaluate(() => new Promise((done) => {
		requestAnimationFrame(() => {
			for (const k in window.__counts) window.__counts[k] = 0;
			let n = 0;
			const tick = () => { if (++n < 20) requestAnimationFrame(tick); else done(Object.fromEntries(Object.entries(window.__counts).map(([k, v]) => [k, v / 20]))); };
			requestAnimationFrame(tick);
		});
	}));
	const png = await page.screenshot();
	if (arg('out')) {
		writeFileSync(`${arg('out')}/${name}.png`, png);
	}
	const errors = logs.filter((l) => /^(error|pageerror)|GL_INVALID|WebGL: INVALID|shader failed/i.test(l));
	check(errors.length === 0, `${name}: no errors${errors.length ? ': ' + errors.slice(0, 4).join(' | ') : ''}`);
	console.log(`      ${name}: per frame ${JSON.stringify(perFrame)}`);
	await page.close();
	return { perFrame, png };
}

// Share of pixels that differ by more than 2 in a channel.
async function difference(a, b) {
	const page = await browser.newPage();
	const share = await page.evaluate(async (images) => {
		const [x, y] = await Promise.all(images.map(async (data) => {
			const bitmap = await createImageBitmap(await (await fetch(data)).blob());
			const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
			const ctx = canvas.getContext('2d');
			ctx.drawImage(bitmap, 0, 0);
			return ctx.getImageData(0, 0, bitmap.width, bitmap.height).data;
		}));
		let differing = 0;
		for (let i = 0; i < x.length; i += 4) {
			if (Math.abs(x[i] - y[i]) > 2 || Math.abs(x[i + 1] - y[i + 1]) > 2 || Math.abs(x[i + 2] - y[i + 2]) > 2) differing++;
		}
		return differing / (x.length / 4);
	}, [a, b].map((png) => `data:image/png;base64,${png.toString('base64')}`));
	await page.close();
	return share;
}

const copy = await render('copy', '?mode=copy');
const shared = await render('shared', '?mode=shared');
// A draw with its own mesh needs one call for its data and, under a new material or program, a few more.
check(copy.perFrame.uniform <= copy.perFrame.draws * 1.5 + 30, `one uniform call a draw (${copy.perFrame.uniform} calls, ${copy.perFrame.draws} draws)`);
check(shared.perFrame.draws < copy.perFrame.draws, `shared meshes merge into fewer draws (${shared.perFrame.draws} < ${copy.perFrame.draws})`);
const share = await difference(copy.png, shared.png);
check(share < 0.001, `single draws and instanced runs give the same picture (${(share * 100).toFixed(3)} % of pixels differ)`);

await browser.close();
server.close();
console.log(failures ? `${failures} FAILED` : 'all passed');
process.exit(failures ? 1 : 0);
