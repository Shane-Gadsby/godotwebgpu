// See web.sh.
import { serve, arg } from '../gl_perf/gl_lib.mjs';
import { launchChrome, launchFirefox } from '../lib/launch.mjs';

const firefox = arg('browser') === 'firefox';

let failed = 0;
const check = (ok, text) => {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${text}`);
	failed += ok ? 0 : 1;
};
const errors = [];

async function open(dir) {
	const { server, url } = await serve(dir);
	const browser = firefox ? await launchFirefox({ webgpu: false, headless: false }) : await launchChrome({ mode: 'real', headless: false });
	const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
	page.on('console', (m) => {
		if (/GL_INVALID|WebGL: |INVALID_[A-Z]+|GL ERROR|SHADER ERROR|^ERROR|USER ERROR|same sampler/i.test(m.text())) {
			errors.push(m.text());
		}
	});
	page.on('pageerror', (e) => errors.push(e.message));
	const close = async () => {
		await browser.close();
		server.close();
	};
	return { page, url, close };
}

async function run(dir) {
	const { page, url, close } = await open(dir);
	await page.addInitScript(() => {
		window.__links = [];
		const link = WebGL2RenderingContext.prototype.linkProgram;
		WebGL2RenderingContext.prototype.linkProgram = function (p) {
			window.__links.push(performance.now());
			return link.call(this, p);
		};
	});
	await page.goto(url);
	const parallel = await page.evaluate(() => !!document.createElement('canvas').getContext('webgl2').getExtension('KHR_parallel_shader_compile'));
	await page.waitForFunction(() => window.benchEvent && window.benchEvent.end, null, { timeout: 120000 });
	const links = await page.evaluate(() => window.__links.filter((t) => t >= window.benchEvent.omni && t <= window.benchEvent.end).length);
	await close();
	return { parallel, links };
}

// project/'s own checks: it waits for shaders, so the view's lights pick the program.
async function scene(dir) {
	const { page, url, close } = await open(dir);
	const lines = [];
	let done;
	const finished = new Promise((resolve) => (done = resolve));
	page.on('console', (m) => {
		lines.push(m.text());
		if (m.text().startsWith('RESULT:')) {
			done(m.text());
		}
	});
	await page.goto(url);
	const result = await Promise.race([finished, new Promise((resolve) => setTimeout(() => resolve('no RESULT line'), 120000))]);
	await close();
	for (const line of lines.filter((l) => /^(ok  |FAIL|programs built)/.test(l))) {
		console.log(`  ${line}`);
	}
	return result;
}

const parallel = await run(arg('parallel'));
const waiting = await run(arg('waiting'));
if (firefox) {
	check(!parallel.parallel, 'the browser cannot compile in parallel');
	check(parallel.links === 0, `no background compiling: lights reaching objects build no program (${parallel.links}, 0)`);
} else {
	check(parallel.parallel, 'the browser compiles in parallel');
	check(parallel.links > 0, `compiling in the background: lights reaching objects build their programs (${parallel.links}, more than 0)`);
}
check(waiting.links === 0, `waiting for shaders: lights reaching objects build no program (${waiting.links}, 0)`);
const result = await scene(arg('scene'));
check(result === 'RESULT: 0 failed', `the light variant scene in the browser: ${result}`);
check(errors.length === 0, `no GL or engine errors${errors.length ? `: ${errors.slice(0, 3).join(' | ')}` : ''}`);
console.log(failed ? `gl_light_variants web: ${failed} FAILED` : 'gl_light_variants web: passed');
process.exit(failed ? 1 : 0);
