/**
 * Serves ./export (cross-origin isolated, as a threaded export needs) and a WebSocket server that sends COUNT
 * messages of SIZE bytes (project/main.gd's constants) as fast as the socket takes them, then opens the page in a
 * headed Chrome under Xvfb. The page's reader thread checks every packet; this fails on a bad one, on engine errors
 * in the console, or when the run does not finish.
 * Usage (from run.sh): node run.mjs [--runs N]
 */
import { createServer } from 'http';
import { createHash } from 'crypto';
import { existsSync, readFileSync, statSync } from 'fs';
import { dirname, extname, join } from 'path';
import { fileURLToPath } from 'url';
import { launchChrome } from '../lib/launch.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const dir = join(here, 'export');
const SIZE = 20000;
const COUNT = 3000;
const runs = Number(process.argv[process.argv.indexOf('--runs') + 1]) || 3;
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };

function frame(payload) {
	// Server to client binary frame: FIN + opcode 2, 16 or 64 bit length, no mask.
	const n = payload.length;
	const head = n < 126 ? Buffer.from([0x82, n]) : Buffer.from([0x82, 126, n >> 8, n & 0xff]);
	return Buffer.concat([head, payload]);
}

function serve() {
	return new Promise((resolve) => {
		const server = createServer((req, res) => {
			const path = join(dir, decodeURIComponent(new URL(req.url, 'http://x').pathname));
			if (!existsSync(path) || !statSync(path).isFile()) {
				res.writeHead(404);
				res.end();
				return;
			}
			res.writeHead(200, {
				'Content-Type': MIME[extname(path)] ?? 'application/octet-stream',
				'Cross-Origin-Opener-Policy': 'same-origin',
				'Cross-Origin-Embedder-Policy': 'require-corp',
			});
			res.end(readFileSync(path));
		});
		server.on('upgrade', (req, socket) => {
			const accept = createHash('sha1').update(req.headers['sec-websocket-key'] + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest('base64');
			socket.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${accept}\r\n\r\n`);
			socket.on('error', () => {});
			let seq = 0;
			const pump = () => {
				while (seq < COUNT) {
					const payload = Buffer.alloc(SIZE, seq & 0xff);
					payload.writeUInt32LE(seq, 0);
					seq++;
					if (!socket.write(frame(payload))) {
						socket.once('drain', pump);
						return;
					}
				}
			};
			setTimeout(pump, 500);
		});
		server.listen(0, '127.0.0.1', () => resolve(server));
	});
}

const server = await serve();
const browser = await launchChrome({ mode: 'real', headless: false });
let failed = 0;
for (let run = 1; run <= runs; run++) {
	const page = await browser.newPage();
	const lines = [];
	page.on('console', (msg) => lines.push(`${msg.type()}: ${msg.text()}`));
	await page.goto(`http://127.0.0.1:${server.address().port}/index.html?port=${server.address().port}`);
	const deadline = Date.now() + 120000;
	while (Date.now() < deadline && !lines.some((l) => l.includes('WSTEST done'))) {
		await page.waitForTimeout(250);
	}
	const result = lines.find((l) => /WSTEST received=/.test(l));
	const m = result?.match(/received=(\d+) bad=(\d+)/);
	const engineErrors = lines.filter((l) => /ERR_BUG|read_packet|data_left/.test(l));
	const pass = !!m && Number(m[1]) > 0 && Number(m[2]) === 0 && engineErrors.length === 0;
	console.log(`${pass ? 'PASS' : 'FAIL'}  run ${run}: ${result ?? '(no result line)'}${engineErrors.length ? `, ${engineErrors.length} engine error line(s): ${engineErrors[0].slice(0, 200)}` : ''}`);
	if (!pass && !m) {
		console.log(lines.slice(-8).join('\n'));
	}
	failed += pass ? 0 : 1;
	await page.close();
}
await browser.close();
server.close();
process.exit(failed ? 1 : 0);
