// The auto exposure fixture in WebGL 2 (Chrome on the real card):
//   node web.mjs --dir <export of ./project, run with --fixed-fps 60> --native <OUT of run.sh> [--shots <dir>] [--variants a,b]
// Each variant is loaded once a sample time: the page settles on the bright wall, cuts to the dark one, draws that many
// frames and holds. The canvas is judged against the frame Forward+ drew at that time (run.sh's OUT/forward_plus).
// With --no-float, EXT_color_buffer_float is hidden from the page, and the pictures must be those of "off".
import { mkdirSync, writeFileSync, readFileSync } from 'node:fs';
import { open, arg, flag } from '../gl_perf/gl_lib.mjs';

const dir = arg('dir', '');
const native = arg('native', '');
const shots = arg('shots', '/tmp/gl_auto_exposure_web');
const noFloat = flag('no-float');
const variants = arg('variants', 'plain,tonemap_exposure,glow').split(',');
const phases = [1, 30, 90, 240];
const patches = [[0.25, 0.5], [0.25, 0.45], [0.72, 0.5]];
const tolerance = 5;
mkdirSync(shots, { recursive: true });

const hide = () => {
	const P = WebGL2RenderingContext.prototype;
	const get = P.getExtension;
	const list = P.getSupportedExtensions;
	P.getExtension = function (name) { return name === 'EXT_color_buffer_float' ? null : get.call(this, name); };
	P.getSupportedExtensions = function () { return list.call(this).filter((n) => n !== 'EXT_color_buffer_float'); };
};

let failures = 0;
for (const variant of variants) {
	for (const phase of phases) {
		const b = await open(dir, `variant=${variant}&phase=${phase}`, { uncapped: false, size: '960x540', init: noFloat ? hide : null });
		await b.page.waitForFunction(() => window.glState === 'ready', null, { timeout: 120000 });
		await b.page.waitForTimeout(500);
		const png = await b.page.screenshot();
		writeFileSync(`${shots}/${variant}_dark${String(phase).padStart(3, '0')}.png`, png);
		const errors = b.logs.filter((l) => /ERROR|WebGL: INVALID|GL_INVALID/.test(l));
		const reference = `${native}/forward_plus/${noFloat ? 'off' : variant}_dark${String(phase).padStart(3, '0')}.png`;
		const got = await sample(b.page, png);
		const want = await sample(b.page, readFileSync(reference));
		const worst = Math.max(...got.flatMap((c, i) => c.map((v, j) => Math.abs(v - want[i][j]))));
		const ok = worst <= tolerance && errors.length === 0;
		if (!ok) failures++;
		console.log(`${ok ? 'ok  ' : 'FAIL'} ${variant} dark${phase}: ${got.map((c) => Math.round(c[0])).join(' ')} / ${want.map((c) => Math.round(c[0])).join(' ')} (worst ${worst.toFixed(1)})${errors.length ? ' ' + errors.slice(0, 3).join(' | ') : ''}`);
		await b.close();
	}
}

/** Mean colour of each patch of a PNG, decoded by the page. */
async function sample(page, png) {
	return page.evaluate(async ([data, at]) => {
		const bitmap = await createImageBitmap(await (await fetch('data:image/png;base64,' + data)).blob(), { colorSpaceConversion: 'none' });
		const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
		const context = canvas.getContext('2d');
		context.drawImage(bitmap, 0, 0);
		return at.map(([x, y]) => {
			const pixels = context.getImageData(Math.floor(x * bitmap.width) - 6, Math.floor(y * bitmap.height) - 6, 12, 12).data;
			const sum = [0, 0, 0];
			for (let i = 0; i < pixels.length; i += 4) for (let c = 0; c < 3; c++) sum[c] += pixels[i + c];
			return sum.map((v) => v / 144);
		});
	}, [png.toString('base64'), patches]);
}

console.log(`gl_auto_exposure web: ${failures ? `FAIL (${failures})` : 'PASS'}`);
process.exit(failures ? 1 : 0);
