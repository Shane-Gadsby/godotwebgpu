// Loads every export under <exports dir> in headed system Chrome (Vulkan flags, as every real-GPU tier: TASKS §3
// trap 43), waits for main.gd's AUDIO_RAYS_DONE and appends its AUDIO_RAYS lines to <out.jsonl>. run.sh drives it.
// Usage: node run_web.mjs <exports dir> <out.jsonl> [--chrome <path>]
import { createServer } from 'http';
import { appendFileSync, existsSync, readFileSync, readdirSync, statSync, writeFileSync } from 'fs';
import { extname, join } from 'path';
import { chromium } from 'playwright';

const [exportsDir, outPath] = process.argv.slice(2);
const ci = process.argv.indexOf('--chrome');
const chromePath = ci > 0 ? process.argv[ci + 1] : '/usr/bin/google-chrome-stable';
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };

// A threaded export needs cross-origin isolation (SharedArrayBuffer).
function serve(dir, isolated) {
	return new Promise((resolve) => {
		const server = createServer((req, res) => {
			const path = join(dir, decodeURIComponent(new URL(req.url, 'http://x').pathname));
			if (!existsSync(path) || !statSync(path).isFile()) {
				res.writeHead(404);
				res.end();
				return;
			}
			const headers = { 'Content-Type': MIME[extname(path)] ?? 'application/octet-stream' };
			if (isolated) {
				headers['Cross-Origin-Opener-Policy'] = 'same-origin';
				headers['Cross-Origin-Embedder-Policy'] = 'require-corp';
			}
			res.writeHead(200, headers);
			res.end(readFileSync(path));
		});
		server.listen(0, '127.0.0.1', () => resolve(server));
	});
}

writeFileSync(outPath, '');
const browser = await chromium.launch({
	headless: !!process.env.CI,
	executablePath: existsSync(chromePath) ? chromePath : undefined,
	ignoreDefaultArgs: ['--enable-unsafe-swiftshader'],
	args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan', '--use-vulkan', '--ignore-gpu-blocklist'],
});
let failed = 0;
for (const name of readdirSync(exportsDir).sort()) {
	const server = await serve(join(exportsDir, name), name.endsWith('-Web-Threads'));
	const page = await browser.newPage();
	const lines = [];
	page.on('console', (msg) => lines.push(msg.text()));
	page.on('pageerror', (e) => lines.push(`pageerror: ${e.message}`));
	await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
	const deadline = Date.now() + 300000;
	while (Date.now() < deadline && !lines.some((l) => l.includes('AUDIO_RAYS_DONE'))) {
		await page.waitForTimeout(500);
	}
	const rays = lines.filter((l) => l.startsWith('AUDIO_RAYS {')).map((l) => l.slice('AUDIO_RAYS '.length));
	console.log(`web: ${name}: ${rays.length} result(s)`);
	if (!lines.some((l) => l.includes('AUDIO_RAYS_DONE'))) {
		failed++;
		console.log(lines.slice(-15).join('\n'));
	}
	for (const r of rays) {
		appendFileSync(outPath, `${r}\n`);
	}
	await page.close();
	server.close();
}
await browser.close();
process.exit(failed ? 1 : 0);
