// See run.sh: the box must stay drawn, with no GL error, in the frames after its area light leaves.
import { serve, arg } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false });
const errors = [];
const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
const parallel = await page.evaluate(() => !!document.createElement('canvas').getContext('webgl2').getExtension('KHR_parallel_shader_compile'));
page.on('console', (m) => {
	if (/GL_INVALID|WebGL: |INVALID_[A-Z]+|GL ERROR|SHADER ERROR|^ERROR|USER ERROR|same sampler/i.test(m.text())) {
		errors.push(m.text());
	}
});
page.on('pageerror', (e) => errors.push(e.message));
await page.goto(url);
await page.waitForFunction(() => window.__ready === true, null, { timeout: 120000 });
const area = await page.evaluate(() => window.__area);
await browser.close();
server.close();

let failed = 0;
const check = (ok, text) => {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${text}`);
	failed += ok ? 0 : 1;
};
check(parallel, 'the browser compiles in parallel, so programs stand in');
check(area.lit > 40, `the box is lit (${area.lit})`);
check(area.darkest > 40, `it stays drawn after the area light leaves (darkest ${area.darkest})`);
check(errors.length === 0, `no GL or engine errors${errors.length ? `: ${errors.slice(0, 3).join(' | ')}` : ''}`);
console.log(failed ? `gl_area_standin: ${failed} FAILED` : 'gl_area_standin: passed');
process.exit(failed ? 1 : 0);
