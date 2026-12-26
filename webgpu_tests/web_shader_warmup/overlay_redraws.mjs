// The loading screen must not redraw the page every frame while shaders compile (board task 981): each redraw holds up the
// browser's compiler, which shares its thread with the drawing, and 139 programs took about three times as long for it.
// Plays one warm-up export of export.sh in Chrome, counts the frames the browser's compositor drew during the warm-up
// (from a trace) and checks that the screen still shows progress.
//
// Usage: xvfb-run -a -s "-screen 0 1920x1080x24" node overlay_redraws.mjs --dir <exports folder> [--variant on_extra]
// Fails (exit 1) when the compositor drew more than 20 frames a second (about 50 with a spinner and a count redrawn every
// frame, at most 10 with both redrawn every 200 ms), when the count was not written at the start and the end, or waited
// over 250 ms longer than the longest frame, or when the spinner was not shown turning.
import { createReadStream, existsSync, statSync } from 'node:fs';
import { createServer } from 'node:http';
import { extname, join, normalize, resolve } from 'node:path';
import { launchChrome } from '../lib/launch.mjs';

const args = process.argv.slice(2);
const arg = (name, fallback) => {
	const i = args.indexOf(`--${name}`);
	return i >= 0 ? args[i + 1] : fallback;
};
const DIR = join(resolve(arg('dir', '')), arg('variant', 'on_extra'));
const MAX_DRAWS_PER_S = 20;
const MAX_LABEL_WAIT_MS = 250;
if (existsSync('/proc/driver/nvidia')) {
	// ANGLE's OpenGL backend on Xvfb is llvmpipe unless GLX is sent to the NVIDIA card.
	process.env.__GLX_VENDOR_LIBRARY_NAME = 'nvidia';
	process.env.__NV_PRIME_RENDER_OFFLOAD = '1';
}

const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.png': 'image/png' };
const server = createServer((req, res) => {
	const path = normalize(join(DIR, decodeURIComponent(req.url.split('?')[0])));
	if (!path.startsWith(DIR) || !existsSync(path) || statSync(path).isDirectory()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, { 'Content-Type': TYPES[extname(path)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
	createReadStream(path).pipe(res);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));

const browser = await launchChrome({ mode: 'real', headless: false, args: ['--window-position=0,0', '--window-size=1000,700'] });
const page = await browser.newPage({ viewport: { width: 960, height: 540 } });
await page.addInitScript(() => {
	const seen = { writes: [], frames: [], spinner: null };
	window.__overlay = seen;
	const frame = () => {
		seen.frames.push(performance.now());
		requestAnimationFrame(frame);
	};
	requestAnimationFrame(frame);
	document.addEventListener('DOMContentLoaded', () => {
		const label = document.getElementById('status-label');
		new MutationObserver(() => {
			const count = label.textContent.match(/\((\d+)\/(\d+)\)/);
			if (!count) {
				return;
			}
			seen.writes.push({ time: performance.now(), done: +count[1], total: +count[2] });
			// The two marks the trace is cut at.
			if (seen.writes.length === 1 || count[1] === count[2]) {
				performance.mark('overlay_warmup');
			}
			const style = getComputedStyle(document.getElementById('webgpu-spinner'));
			seen.spinner = { visibility: style.visibility, animation: style.animationName };
		}).observe(label, { childList: true });
	});
});
const lines = [];
page.on('console', (msg) => lines.push(msg.text()));
await browser.startTracing(page, { categories: ['viz', 'blink.user_timing'] });
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`, { waitUntil: 'commit' });
const deadline = Date.now() + 120000;
while (Date.now() < deadline && !lines.some((l) => l.startsWith('FIRSTFRAME'))) {
	await new Promise((r) => setTimeout(r, 100));
}
const seen = await page.evaluate(() => window.__overlay);
const events = JSON.parse((await browser.stopTracing()).toString()).traceEvents;
await browser.close();
server.close();

let failed = false;
const check = (ok, text) => {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${text}`);
	failed ||= !ok;
};
const marks = events.filter((e) => e.name === 'overlay_warmup').map((e) => e.ts).sort((a, b) => a - b);
const writes = seen.writes;
if (marks.length < 2 || writes.length < 2) {
	check(false, `a warm-up ran with its count on the loading screen (${writes.length} counts seen)`);
} else {
	const [from, to] = [marks[0], marks[marks.length - 1]];
	const seconds = (to - from) / 1e6;
	const draws = events.filter((e) => e.name === 'Display::DrawAndSwap' && (e.ph === 'X' || e.ph === 'B') && e.ts >= from && e.ts <= to).length;
	const last = writes[writes.length - 1];
	const longest = (times) => times.slice(1).reduce((max, t, i) => Math.max(max, t - times[i]), 0);
	const frameGap = longest(seen.frames.filter((t) => t >= writes[0].time && t <= last.time));
	const writeGap = longest(writes.map((w) => w.time));
	check(draws > 0 && draws / seconds <= MAX_DRAWS_PER_S, `${draws} frames drawn in the ${seconds.toFixed(2)} s warm-up, ${(draws / seconds).toFixed(1)} a second (at most ${MAX_DRAWS_PER_S})`);
	check(writes[0].done === 0 && last.done === last.total, `the count runs from 0 to ${last.total} (first ${writes[0].done}, last ${last.done}, ${writes.length} writes)`);
	check(writeGap <= MAX_LABEL_WAIT_MS + frameGap, `longest wait for a new count ${writeGap.toFixed(0)} ms (longest frame ${frameGap.toFixed(0)} ms)`);
	check(seen.spinner?.visibility === 'visible' && seen.spinner?.animation === 'webgpu-spin', `the spinner is shown turning (${JSON.stringify(seen.spinner)})`);
}
process.exitCode = failed ? 1 : 0;
