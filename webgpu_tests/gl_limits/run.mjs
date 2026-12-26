// Loads the gl_limits export in real-GPU Chrome once unrestricted and once per restriction (and once where programs link in parallel): the page hides the extensions a weak
// device lacks (so WebGL itself refuses what they allow) or reports the texture units such a device has. Every draw is followed by
// getError(), so a draw WebGL rejects is counted. project/main.gd checks each picture; this also compares it with the unrestricted one.
// node run.mjs --dir <site> [--only <restriction>] [--shots <dir>] [--canvas-only 1]
// --canvas-only: the export runs only the 2D cases (the instance-texture prototype), so the float texture cases are not in it.
import { mkdirSync, writeFileSync } from 'fs';
import { join } from 'path';
import { open, arg, sleep } from '../gl_perf/gl_lib.mjs';

const RESTRICTIONS = {
	none: {},
	'no-float-linear': { hide: ['OES_texture_float_linear'] },
	'no-float-colour-buffer': { hide: ['EXT_color_buffer_float', 'EXT_color_buffer_half_float'] },
	'units-16': { units: 16 },
	// ANGLE's OpenGL backend links programs in parallel (KHR_parallel_shader_compile), which its Vulkan one does not.
	'parallel-compile': { args: ['--use-angle=gl'] },
};

const init = (r) => {
	const P = WebGL2RenderingContext.prototype;
	const hide = new Set(r.hide || []);
	const supported = P.getSupportedExtensions;
	const extension = P.getExtension;
	P.getSupportedExtensions = function () { return supported.call(this).filter((e) => !hide.has(e)); };
	P.getExtension = function (name) { return hide.has(name) ? null : extension.call(this, name); };
	window.__glErrors = {};
	window.__parallelCompile = !!r.args;
	// A program deleted before its link is done: Chrome goes on asking it, and prints an error each time.
	window.__earlyDeletes = 0;
	window.__programDeletes = 0;
	const remove = P.deleteProgram;
	const parameterOf = P.getProgramParameter;
	P.deleteProgram = function (program) {
		if (program && this.getExtension('KHR_parallel_shader_compile')) {
			window.__programDeletes++;
			if (!parameterOf.call(this, program, 0x91B1)) window.__earlyDeletes++;
		}
		remove.call(this, program);
	};
	if (r.units) {
		const parameter = P.getParameter;
		P.getParameter = function (p) {
			const v = parameter.call(this, p);
			if (p === this.MAX_COMBINED_TEXTURE_IMAGE_UNITS) return Math.min(v, 2 * r.units);
			return p === this.MAX_TEXTURE_IMAGE_UNITS || p === this.MAX_VERTEX_TEXTURE_IMAGE_UNITS ? Math.min(v, r.units) : v;
		};
		// The card links programs a 16 unit device would refuse, so count their samplers here. (An unsigned one is the
		// canvas's instance data, which only the vertex stage reads: its limit is its own.)
		const link = P.linkProgram;
		const status = P.getProgramParameter;
		P.linkProgram = function (program) {
			link.call(this, program);
			const samplers = [this.SAMPLER_2D, this.SAMPLER_3D, this.SAMPLER_CUBE, this.SAMPLER_2D_SHADOW, this.SAMPLER_2D_ARRAY, this.SAMPLER_2D_ARRAY_SHADOW, this.SAMPLER_CUBE_SHADOW];
			let count = 0;
			for (let i = 0; status.call(this, program, this.LINK_STATUS) && i < status.call(this, program, this.ACTIVE_UNIFORMS); i++) {
				const u = this.getActiveUniform(program, i);
				if (samplers.includes(u.type)) count += u.size;
			}
			window.__maxSamplers = Math.max(window.__maxSamplers || 0, count);
			if (count > r.units) window.__glErrors[`a program samples ${count} textures`] = (window.__glErrors[`a program samples ${count} textures`] || 0) + 1;
		};
	}
	for (const name of ['drawArrays', 'drawElements', 'drawArraysInstanced', 'drawElementsInstanced', 'drawRangeElements']) {
		const draw = P[name];
		P[name] = function (...a) {
			draw.apply(this, a);
			const e = this.getError();
			if (e) window.__glErrors[`${name} 0x${e.toString(16)}`] = (window.__glErrors[`${name} 0x${e.toString(16)}`] || 0) + 1;
		};
	}
};

process.env.__NV_PRIME_RENDER_OFFLOAD = '1';
process.env.__GLX_VENDOR_LIBRARY_NAME = 'nvidia';
let failed = false;
const check = (ok, what) => { failed ||= !ok; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };

async function run(name) {
	const b = await open(arg('dir'), '', { uncapped: false, size: '640x360', extraArgs: RESTRICTIONS[name].args || [] });
	try {
		await b.page.close();
		const page = await b.browser.newPage({ viewport: { width: 640, height: 360 } });
		await page.addInitScript(init, RESTRICTIONS[name]);
		const logs = [];
		page.on('console', (m) => logs.push(m.text()));
		page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
		await page.goto(b.page.url());
		const t0 = Date.now();
		while (!logs.some((l) => l.startsWith('LIM done')) && Date.now() - t0 < 240000) await sleep(250);
		const errors = await page.evaluate(() => window.__glErrors);
		const deletes = await page.evaluate(() => [window.__earlyDeletes, window.__programDeletes]);
		const most = await page.evaluate(() => window.__maxSamplers);
		if (most) console.log(`     ${name}: the largest program samples ${most} textures`);
		const adapter = await page.evaluate(() => {
			const gl = document.createElement('canvas').getContext('webgl2');
			return gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL);
		});
		if (arg('shots', '')) {
			mkdirSync(arg('shots'), { recursive: true });
			writeFileSync(join(arg('shots'), name + '.log'), logs.join('\n'));
		}
		return { logs, errors, deletes, adapter, done: logs.some((l) => l.startsWith('LIM done')) };
	} finally { await b.close(); }
}

const samples = (logs) => Object.fromEntries(logs.filter((l) => l.startsWith('LIM ') && !l.startsWith('LIM done'))
	.map((l) => l.split(' ')).map(([, c, ...v]) => [c, v.join(' ').split(/[ ,]/).map(Number)]));

let reference = null;
for (const name of Object.keys(RESTRICTIONS)) {
	if (name !== 'none' && arg('only', '') && arg('only') !== name) continue;
	const r = await run(name);
	console.log(`--- ${name} (${r.adapter})`);
	check(!/llvmpipe|swiftshader/i.test(r.adapter), `${name}: WebGL on the card`);
	check(r.done, `${name}: the run finished`);
	for (const l of r.logs.filter((l) => l.startsWith('LIMFAIL'))) check(false, `${name}: ${l.slice(8)}`);
	const bad = r.logs.filter((l) => /PAGEERROR|SCRIPT ERROR|^ERROR|SHADER ERROR|link failed|compilation failed/i.test(l));
	check(bad.length === 0, `${name}: no errors${bad.length ? ': ' + bad.slice(0, 4).join(' | ') : ''}`);
	const [early, deletes] = r.deletes;
	if (name === 'parallel-compile') check(deletes > 0, `${name}: programs deleted (${deletes}), so the next check means something`);
	check(early === 0, `${name}: no program deleted while linking (${early} of ${deletes})`);
	check(Object.keys(r.errors).length === 0, `${name}: no draw rejected by WebGL ${JSON.stringify(r.errors)}`);
	// A format the device cannot take as it is gets converted, which is said once for each format, not once for each upload.
	const converted = r.logs.filter((l) => l.includes('not supported by hardware, converting'));
	check(new Set(converted).size === converted.length, `${name}: each format conversion is warned once (${converted.length} warnings, ${new Set(converted).size} different)`);
	const floats = converted.filter((l) => /format (RFloat|RGFloat|RGBFloat|RGBAFloat) /.test(l));
	if (!arg('canvas-only', '')) check(floats.length === (name === 'no-float-linear' ? 4 : 0), `${name}: ${floats.length} 32-bit float formats converted`);
	const got = samples(r.logs);
	if (name === 'none') {
		reference = got;
		continue;
	}
	for (const [c, v] of Object.entries(reference)) {
		// 15 textures and the sun's map leave a 16 unit stage (given 15) no room for the lamp's: it has a pass of its own, which adds
		// in sRGB in this renderer. The case still has to draw, and pass main.gd's check.
		if (name === 'units-16' && c === 'shadows_15') continue;
		const w = got[c] || [];
		const worst = Math.max(...v.map((x, i) => Math.abs(x - (w[i] ?? 9))));
		if (worst > 0.06) check(false, `${name}: ${c} differs from the unrestricted picture by ${worst.toFixed(3)}: ${w.join(',')} against ${v.join(',')}`);
	}
}
process.exit(failed ? 1 : 0);
