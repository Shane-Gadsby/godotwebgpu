/**
 * Serves ./export and opens it in a headed Chrome whose getUserMedia is replaced by a full-scale signal: a constant
 * +1.0 and a square wave (band-limited, so it overshoots 1.0). The page (project/main.gd) reads the capture path
 * back and prints "MICTEST frames=.. max=.. min=.. wrapped=..". A sample that wraps to -1.0 fails.
 * Usage (from run.sh): node run.mjs
 */
import { createServer } from 'http';
import { existsSync, readFileSync, statSync } from 'fs';
import { dirname, extname, join } from 'path';
import { fileURLToPath } from 'url';
import { launchChrome } from '../lib/launch.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const dir = join(here, 'export');
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };

function serve() {
	return new Promise((resolve) => {
		const server = createServer((req, res) => {
			const path = join(dir, decodeURIComponent(new URL(req.url, 'http://x').pathname));
			if (!existsSync(path) || !statSync(path).isFile()) {
				res.writeHead(404);
				res.end();
				return;
			}
			res.writeHead(200, { 'Content-Type': MIME[extname(path)] ?? 'application/octet-stream' });
			res.end(readFileSync(path));
		});
		server.listen(0, '127.0.0.1', () => resolve(server));
	});
}

// The stand-in microphone: ?mic=dc is a constant +1.0, ?mic=square a 220 Hz square wave.
function installFakeMic(mode) {
	const original = navigator.mediaDevices.getUserMedia.bind(navigator.mediaDevices);
	navigator.mediaDevices.getUserMedia = async (constraints) => {
		if (!constraints || !constraints.audio) {
			return original(constraints);
		}
		const ctx = new AudioContext();
		const dest = ctx.createMediaStreamDestination();
		const src = mode === 'dc' ? ctx.createConstantSource() : ctx.createOscillator();
		if (mode === 'dc') {
			src.offset.value = 1.0;
		} else {
			src.type = 'square';
			src.frequency.value = 220;
		}
		src.connect(dest);
		src.start();
		window.fakeMicStarted = true;
		return dest.stream;
	};
}

const server = await serve();
let failed = 0;
for (const mode of (process.env.MODES ?? 'dc,square').split(',')) {
	// A fresh browser each time: a second page in the first one's Chrome did not start its engine.
	const browser = await launchChrome({ mode: 'real', headless: false, args: ['--autoplay-policy=no-user-gesture-required'] });
	const page = await browser.newPage();
	const lines = [];
	page.on('console', (msg) => lines.push(msg.text()));
	await page.addInitScript(installFakeMic, mode);
	await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
	await page.waitForSelector('#canvas');
	await page.waitForTimeout(2000);
	await page.click('#canvas').catch(() => {});
	const deadline = Date.now() + 90000;
	while (Date.now() < deadline && !lines.some((l) => l.includes('MICTEST'))) {
		await page.waitForTimeout(250);
	}
	const line = lines.find((l) => l.includes('MICTEST'));
	const m = line?.match(/frames=(\d+) max=(\S+) min=(\S+) wrapped=(\d+)/);
	// Only the constant has a known sign (it must never read below zero; the first frames before the stream starts are silence); the square wave only has to reach both ends.
	const pass = !!m && Number(m[1]) > 0 && (mode === 'dc' ? Number(m[2]) > 0.9 && Number(m[4]) === 0 : Number(m[2]) > 0.9 && Number(m[3]) < -0.9);
	console.log(`${pass ? 'PASS' : 'FAIL'}  mic=${mode}: ${line ?? '(no MICTEST line)'}`);
	if (!line) {
		console.log(lines.slice(-10).join('\n'));
	}
	failed += pass ? 0 : 1;
	await page.close();
	await browser.close();
}
server.close();
process.exit(failed ? 1 : 0);
