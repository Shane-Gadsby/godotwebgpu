// The cases of project/main.gd (tasks 1023, 1030) in a WebGL 2 export, in headed system Chrome with ANGLE on OpenGL, so
// the card's own GLSL compiler builds the shaders (ANGLE on Vulkan, which the other tiers use, never lost the writes).
//
//   __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1 xvfb-run -a -s "-screen 0 1280x720x24" \
//       node webgpu_tests/gl_matrix_store/run_web.mjs --template <godot.web.template_release...webgl.zip> [--angle vulkan]
import { execFileSync } from 'node:child_process';
import { mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { serve, arg } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const template = arg('template') || join(here, '../../bin/godot.web.template_release.wasm32.nothreads.webgl.zip');
const work = mkdtempSync(join(tmpdir(), 'gl_matrix_store-'));
execFileSync(join(here, '../gl_perf/export.sh'), [template, work, ...(arg('editor') ? [arg('editor')] : [])], {
	env: { ...process.env, PROJECT_DIR: join(here, 'project') },
	stdio: 'inherit',
});

const { server, url } = await serve(join(work, 'site'));
// `--angle vulkan` is the other back end, which never lost the writes.
const browser = await launchChrome({ mode: 'real', headless: false, args: [`--use-angle=${arg('angle') || 'gl'}`, '--disable-gpu-shader-disk-cache'] });
const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
const lines = [];
const done = new Promise((resolve) => {
	page.on('console', (m) => {
		const text = m.text();
		if (/^MATRIX|SHADER ERROR/.test(text)) {
			console.log(text);
			lines.push(text);
		}
		if (text.startsWith('MATRIX done')) {
			resolve(true);
		}
	});
	page.on('pageerror', (e) => console.log(`page error: ${e.message}`));
	setTimeout(() => resolve(false), 120000);
});
await page.goto(url);
console.log('WebGL on: ' + await page.evaluate(() => {
	const gl = document.createElement('canvas').getContext('webgl2');
	return gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL);
}));
const finished = await done;
await browser.close();
server.close();
const ok = finished && !lines.some((l) => /^MATRIX FAIL|SHADER ERROR/.test(l));
console.log(`gl_matrix_store web: ${ok ? 'passed' : finished ? 'FAILED' : 'did not finish'}`);
process.exit(ok ? 0 : 1);
