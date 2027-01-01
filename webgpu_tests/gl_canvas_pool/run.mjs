// Checks the "POOL" lines of ./project (task 903), from a native log (--log <file>) or from a web export loaded in real-GPU
// Chrome (--dir <site>), where allocations of 64 KiB or more are counted too. --counts-only prints without checking.
import { readFileSync } from 'node:fs';
import { serve, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';

const lines = [];
let platform = 'native';
if (arg('log')) {
	lines.push(...readFileSync(arg('log'), 'utf8').split('\n').filter((l) => /^POOL |ERROR/.test(l)));
} else {
	platform = 'web';
	const { server, url } = await serve(arg('dir'));
	const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });
	const page = await browser.newPage();
	await page.addInitScript(() => {
		const P = WebGL2RenderingContext.prototype;
		const real = P.bufferData;
		P.bufferData = function (...a) {
			// The WebGL 2 form with a source offset and length (what Emscripten calls) passes the whole heap as the data.
			const size = typeof a[1] === 'number' ? a[1] : (a[4] ? a[4] * a[1].BYTES_PER_ELEMENT : (a[1] ? a[1].byteLength : 0));
			if (size >= 65536) {
				console.log(`ALLOC ${size}`);
			}
			return real.apply(this, a);
		};
	});
	page.on('console', (m) => {
		if (/^(POOL|ALLOC) /.test(m.text()) || m.type() === 'error') {
			lines.push(m.type() === 'error' ? `ERROR ${m.text()}` : m.text());
		}
	});
	await page.goto(url);
	for (let i = 0; i < 2400 && !lines.includes('POOL done'); i++) {
		await sleep(100);
	}
	await browser.close();
	server.close();
}

const bytes = {};
const pictures = {};
const allocations = {}; // Big buffer allocations since the line before, by the phase that ends.
let pending = 0;
for (const line of lines) {
	let m;
	if (line.startsWith('ALLOC ')) {
		pending++;
	} else if ((m = line.match(/^POOL (\w+) bytes=(\d+)/))) {
		bytes[m[1]] = Number(m[2]);
		allocations[m[1]] = pending;
		pending = 0;
	} else if ((m = line.match(/^POOL (\w+)_picture first=(\d+) settled=(\d+)/))) {
		pictures[m[1]] = [m[2], m[3]];
	}
}
for (const [phase, value] of Object.entries(bytes)) {
	console.log(`${platform} ${phase}: ${value} buffer bytes` + (platform === 'web' ? `, ${allocations[phase]} allocations of 64 KiB or more` : ''));
}

let fail = 0;
const check = (ok, what) => {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${platform}: ${what}`);
	fail += ok ? 0 : 1;
};
if (!flag('counts-only')) {
	check(lines.includes('POOL done'), 'the run finished');
	// A browser's own request for a favicon the export does not have is not the engine's.
	const errors = lines.filter((l) => l.includes('ERROR') && !l.includes('status of 404'));
	check(errors.length === 0, `no errors${errors.length ? `: ${errors[0]}` : ''}`);
	const KIB = 1024;
	check(bytes.start < 2048 * KIB, `at start under 2 MiB of buffers (${bytes.start})`);
	check(bytes.layers - bytes.start < 64 * KIB, `six more canvases add nothing (${bytes.layers - bytes.start})`);
	check(bytes.viewports - bytes.start < 1024 * KIB, `eight viewports add under 1 MiB (${bytes.viewports - bytes.start})`);
	// Three frames in flight of three 2 MiB buffers, and what was there.
	check(bytes.busy - bytes.start <= 18 * 1024 * KIB, `40000 rects take at most 18 MiB more (${bytes.busy - bytes.start})`);
	check(bytes.idle - bytes.start < 64 * KIB, `given back after an idle (${bytes.idle - bytes.start})`);
	for (const phase of ['busy_layers', 'busy']) {
		const p = pictures[phase];
		check(!!p && p[0] === p[1], `${phase}: the frame the pool grows in draws the same picture`);
	}
	if (platform === 'web') {
		check(allocations.layers === 0, `no allocation for six more canvases (${allocations.layers})`);
	}
}
process.exit(fail ? 1 : 0);
