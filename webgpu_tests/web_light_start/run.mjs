// What a web export's start costs (board task 837): WebGL contexts created, script downloaded before the first frame,
// and the WebGL 1 code in the WebGL glue. See run.sh.
import { createReadStream, existsSync, readFileSync, statSync } from 'node:fs';
import { createServer } from 'node:http';
import { extname, join, normalize, resolve } from 'node:path';
import { gzipSync } from 'node:zlib';
import { launchChrome } from '../lib/launch.mjs';

const args = process.argv.slice(2);
const DIR = resolve(args[args.indexOf('--dir') + 1]);
const COUNTS_ONLY = args.includes('--counts-only');
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.png': 'image/png' };

const server = createServer((req, res) => {
	const file = join(DIR, normalize(decodeURIComponent(req.url.split('?')[0])));
	if (!file.startsWith(DIR) || !existsSync(file) || !statSync(file).isFile()) {
		res.writeHead(404).end();
		return;
	}
	res.writeHead(200, { 'content-type': MIME[extname(file)] || 'application/octet-stream', 'content-length': statSync(file).size });
	createReadStream(file).pipe(res);
});
await new Promise((ok) => server.listen(0, '127.0.0.1', ok));

// Every WebGL context the page makes, and every program it links.
const RECORD = () => {
	window.__contexts = [];
	window.__links = 0;
	for (const proto of [HTMLCanvasElement.prototype, OffscreenCanvas.prototype]) {
		const original = proto.getContext;
		proto.getContext = function (type, ...rest) {
			const context = original.call(this, type, ...rest);
			if (String(type).startsWith('webgl') && context && !window.__contexts.some((c) => c.context === context)) {
				window.__contexts.push({ context, engine: this.id === 'canvas' });
			}
			return context;
		};
	}
	const link = WebGL2RenderingContext.prototype.linkProgram;
	WebGL2RenderingContext.prototype.linkProgram = function (program) {
		window.__links++;
		return link.call(this, program);
	};
};
const NO_WEBGPU = () => Object.defineProperty(Navigator.prototype, 'gpu', { get: () => undefined });

const SCENARIOS = [
	{ id: 'webgl', export: 'webgl', driver: 'opengl3' },
	{ id: 'fallback-no-webgpu', export: 'fallback', driver: 'opengl3', init: NO_WEBGPU, fallback: true },
	{ id: 'fallback-forced-webgl', export: 'fallback', driver: 'opengl3', query: '?godot_renderer=webgl', fallback: true },
	{ id: 'fallback-webgpu', export: 'fallback', driver: 'webgpu', fallback: true },
	{ id: 'webgpu', export: 'webgpu', driver: 'webgpu' },
];

// What only a WebGL 1 context needs: the pooled small arrays of its uniform uploads ("count<=288"), in an unminified
// glue. One context version test stays in a WebGL 2 only glue, and a dlink glue keeps the pool's unused declaration.
const WEBGL1 = /count\s*<=\s*288\b/;
const DEFINES_GLUE = /\bvar Godot\s*=/;

let failed = 0;
for (const scenario of SCENARIOS) {
	const browser = await launchChrome({ mode: 'real', webglOnGpu: true });
	const notes = [];
	const check = (ok, message) => {
		if (!ok && !COUNTS_ONLY) {
			notes.push(`FAIL ${message}`);
		}
	};
	try {
		const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
		if (scenario.init) {
			await page.addInitScript(scenario.init);
		}
		await page.addInitScript(RECORD);
		const logs = [];
		const scripts = [];
		let firstFrame = false;
		page.on('console', (message) => {
			logs.push(message.text());
			firstFrame = firstFrame || message.text().includes('RENDERER-REPORT');
		});
		page.on('pageerror', (error) => logs.push(`PAGEERROR ${error.message}`));
		page.on('request', (request) => {
			const name = request.url().split('?')[0].split('/').pop();
			if (!firstFrame && name.endsWith('.js') && !name.endsWith('.worklet.js')) {
				scripts.push(name);
			}
		});
		await page.goto(`http://127.0.0.1:${server.address().port}/${scenario.export}/index.html${scenario.query || ''}`);
		const deadline = Date.now() + 120000;
		while (Date.now() < deadline && !logs.some((line) => line.includes('FRAMES-REPORT') || line.startsWith('PAGEERROR'))) {
			await page.waitForTimeout(250);
		}
		const report = logs.find((line) => line.includes('RENDERER-REPORT')) || '';
		const running = report.includes(`driver=${scenario.driver}`) && logs.some((line) => line.includes('FRAMES-REPORT'));
		if (!running) {
			notes.push(`FAIL did not run ${scenario.driver}: ${logs.slice(-8).join(' | ')}`);
		}
		const counts = await page.evaluate(() => ({
			engine: window.__contexts.filter((c) => c.engine).length,
			throwaway: window.__contexts.filter((c) => !c.engine).length,
			leaked: window.__contexts.filter((c) => !c.engine && !c.context.isContextLost()).length,
			links: window.__links,
		}));
		const files = scripts.map((name) => {
			const body = readFileSync(join(DIR, scenario.export, name));
			return { name, raw: body.length, gz: gzipSync(body, { level: 9 }).length, text: body.toString('utf8') };
		});
		const raw = files.reduce((sum, f) => sum + f.raw, 0);
		const gz = files.reduce((sum, f) => sum + f.gz, 0);
		const glues = files.filter((f) => DEFINES_GLUE.test(f.text));
		console.log(`${scenario.id}: contexts engine ${counts.engine}, throwaway ${counts.throwaway} (not released ${counts.leaked}); programs linked ${counts.links}`);
		console.log(`     scripts before the first frame: ${raw} bytes (${gz} gzipped): ${files.map((f) => `${f.name} ${f.raw}`).join(', ')}`);
		console.log(`     glues ${glues.length}: ${glues.map((f) => `${f.name}${WEBGL1.test(f.text) ? ' (WebGL 1 paths)' : ''}`).join(', ')}`);

		check(glues.length === 1, `${glues.length} Emscripten glues downloaded, wanted 1`);
		if (scenario.driver === 'opengl3') {
			check(counts.engine === 1, `the engine made ${counts.engine} contexts`);
			check(counts.throwaway <= 1, `${counts.throwaway} throwaway contexts, wanted 1 or none`);
			check(counts.leaked === 0, `${counts.leaked} throwaway contexts not released`);
			check(glues.every((f) => !WEBGL1.test(f.text)), 'the WebGL glue keeps WebGL 1 paths');
		}
		if (scenario.fallback && scenario.driver === 'opengl3') {
			check(glues.every((f) => f.name === 'index.webgl.js'), 'a fallback start on WebGL 2 downloaded another glue');
		}
		if (scenario.fallback && scenario.driver === 'webgpu') {
			check(glues.every((f) => f.name === 'index.webgpu.js'), 'a fallback start on WebGPU did not load index.webgpu.js');
		}
		if (scenario.id === 'webgpu') {
			check(!existsSync(join(DIR, 'webgpu', 'index.webgpu.js')), 'a WebGPU-only export got a separate glue');
		}
	} catch (error) {
		notes.push(`FAIL ${error.message}`);
	} finally {
		await browser.close();
	}
	failed += notes.length ? 1 : 0;
	for (const note of notes) {
		console.log(`     ${note}`);
	}
	console.log(`${notes.length ? 'FAIL' : 'PASS'} ${scenario.id}`);
}
server.close();
process.exit(failed ? 1 : 0);
