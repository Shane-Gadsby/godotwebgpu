// Runs the export with and without WEBGL_multi_draw and without shadows; see run.sh.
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

async function render(name, { noExtension = false, query = '' } = {}) {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
	const logs = [];
	page.on('console', (m) => m.location().url.endsWith('/favicon.ico') || logs.push(`${m.type()}: ${m.text()}`));
	page.on('pageerror', (e) => logs.push(`pageerror: ${e.message}`));
	await page.addInitScript((hide) => {
		const gl = WebGL2RenderingContext.prototype;
		const counts = (window.__counts = { drawElements: 0, drawElementsInstanced: 0, multiDraw: 0, multiDrawDraws: 0 });
		for (const fn of ['drawElements', 'drawElementsInstanced']) {
			const real = gl[fn];
			gl[fn] = function (...a) { counts[fn]++; return real.apply(this, a); };
		}
		const get = gl.getExtension, supported = gl.getSupportedExtensions;
		gl.getExtension = function (n) {
			if (n.includes('multi_draw') && hide) {
				return null;
			}
			const ext = get.call(this, n);
			if (n === 'WEBGL_multi_draw' && ext && !ext.__counted) {
				const real = ext.multiDrawElementsWEBGL.bind(ext);
				ext.multiDrawElementsWEBGL = (...a) => { counts.multiDraw++; counts.multiDrawDraws += a[6]; return real(...a); };
				ext.__counted = true;
			}
			return ext;
		};
		if (hide) {
			gl.getSupportedExtensions = function () { return supported.call(this).filter((n) => !n.includes('multi_draw')); };
		}
	}, noExtension);
	await page.goto(url + query);
	await page.waitForFunction(() => window.GL_MULTI_DRAW_DONE, null, { timeout: 120000 });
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

const multi = await render('multi_draw');
const plain = await render('no_extension', { noExtension: true });
const unlit = await render('no_shadows', { query: '?noshadow' });

check(multi.perFrame.multiDraw >= 1 && multi.perFrame.multiDrawDraws >= 40, 'with the extension, shadow casters go through multiDrawElementsWEBGL');
check(multi.perFrame.drawElements + 40 <= plain.perFrame.drawElements, 'and leave drawElements');
check(multi.perFrame.drawElementsInstanced >= 1 && multi.perFrame.drawElementsInstanced === plain.perFrame.drawElementsInstanced, 'the run of one mesh is still an instanced draw');
check(plain.perFrame.multiDraw === 0, 'without the extension there is no multi draw');
const shadowShare = await difference(plain.png, unlit.png);
check(shadowShare > 0.02, `the shadows cover enough of the picture to judge them (${(shadowShare * 100).toFixed(2)}% differ without)`);
const share = await difference(multi.png, plain.png);
check(share <= 0.0005, `both paths draw the same picture (${(share * 100).toFixed(3)}% of pixels differ)`);

await browser.close();
server.close();
console.log(failures ? `${failures} FAILED` : 'all passed');
process.exit(failures ? 1 : 0);
