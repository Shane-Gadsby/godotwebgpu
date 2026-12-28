// See web.sh.
import { serve, arg } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';

let failed = 0;
const check = (ok, text) => {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${text}`);
	failed += ok ? 0 : 1;
};
const errors = [];

async function run(dir) {
	const { server, url } = await serve(dir);
	const browser = await launchChrome({ mode: 'real', headless: false });
	const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
	page.on('console', (m) => {
		if (/GL_INVALID|WebGL: |INVALID_[A-Z]+|GL ERROR|SHADER ERROR|^ERROR|USER ERROR|same sampler/i.test(m.text())) {
			errors.push(m.text());
		}
	});
	page.on('pageerror', (e) => errors.push(e.message));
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
	await browser.close();
	server.close();
	return { parallel, links };
}

const parallel = await run(arg('parallel'));
const waiting = await run(arg('waiting'));
check(parallel.parallel, 'the browser compiles in parallel');
check(parallel.links > 0, `compiling in the background: lights reaching objects build their programs (${parallel.links}, more than 0)`);
check(waiting.links === 0, `waiting for shaders: lights reaching objects build no program (${waiting.links}, 0)`);
check(errors.length === 0, `no GL or engine errors${errors.length ? `: ${errors.slice(0, 3).join(' | ')}` : ''}`);
console.log(failed ? `gl_light_variants web: ${failed} FAILED` : 'gl_light_variants web: passed');
process.exit(failed ? 1 : 0);
