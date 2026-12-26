// Counts the texture fetches and copies camera noise reduction and sharpening cost a WebGL 2 export (task 897):
//   node count.mjs --dir <export of ./web> [--modes nr1,sharp2,...]
// Every textureLod() of the camera finish shader is counted by the shader itself: the page's shaderSource() is rewritten
// so that each pass writes its count instead of a color (so the picture is not the game's), which is then read back.
// Per mode: the passes of one frame with the fetches each makes per pixel, their sum, and the full-screen color copies
// the frame makes beyond those without the effects. Exits 1 when a mode is above LIMITS.
import { open, arg, sleep } from '../gl_perf/gl_lib.mjs';

// The most fetches per pixel and copies a frame, at any height from 1080 up.
const LIMITS = {
	nr1: [19, 1], nr4: [19, 1], sharp05: [20, 1], sharp1: [27, 1], sharp2: [27, 1], both: [46, 0], all: [47, 0], zebras: [1, 1],
};

const init = () => {
	const P = WebGL2RenderingContext.prototype;
	const sources = new Map();
	const modes = new Map();
	let current = null;
	const c = window.__finish = { passes: [], copies: 0 };
	const real = {};
	for (const name of ['shaderSource', 'attachShader', 'useProgram', 'drawArrays', 'blitFramebuffer']) {
		real[name] = P[name];
	}
	P.shaderSource = function (shader, text) {
		if (text.includes('vec3 cf_fetch(') && text.includes('frag_color')) {
			const mode = (text.match(/^#define MODE_(NOISE_REDUCTION\w*|SHARPEN\w*|OVERLAY)/m) || [])[1];
			sources.set(shader, mode);
			const end = text.lastIndexOf('}');
			text = text.slice(0, end).replace('const vec3 CF_LUMA_709', 'int cf_count = 0;\n#define textureLod(t, u, l) (cf_count++, textureLod(t, u, l))\nconst vec3 CF_LUMA_709')
				+ '\tfrag_color = vec4(float(cf_count) / 255.0, 0.0, 0.0, 1.0);\n}\n';
		}
		return real.shaderSource.call(this, shader, text);
	};
	P.attachShader = function (program, shader) {
		if (sources.has(shader)) {
			modes.set(program, sources.get(shader));
		}
		return real.attachShader.call(this, program, shader);
	};
	P.useProgram = function (program) {
		current = modes.get(program) || null;
		return real.useProgram.call(this, program);
	};
	P.drawArrays = function (...a) {
		real.drawArrays.apply(this, a);
		if (current) {
			const pixel = new Uint8Array(4);
			this.readPixels(this.drawingBufferWidth >> 1, this.drawingBufferHeight >> 1, 1, 1, this.RGBA, this.UNSIGNED_BYTE, pixel);
			c.passes.push([current, pixel[0]]);
		}
	};
	P.blitFramebuffer = function (...a) {
		if (a[8] & this.COLOR_BUFFER_BIT && a[6] >= this.drawingBufferWidth && a[7] >= this.drawingBufferHeight) {
			c.copies++;
		}
		return real.blitFramebuffer.apply(this, a);
	};
};

// One steady frame's passes and color copies, averaged over about a second.
async function frame(mode) {
	const b = await open(arg('dir'), `mode=${mode}`, { init, uncapped: false });
	await b.page.waitForFunction(() => window.glState === 'ready', null, { timeout: 180000 });
	await sleep(1500);
	const sample = () => b.page.evaluate(() => {
		const c = window.__finish;
		const s = { passes: c.passes, copies: c.copies, frames: window.__frames };
		c.passes = [];
		return s;
	});
	const a = await sample();
	await sleep(1000);
	const z = await sample();
	const frames = z.frames - a.frames;
	const errors = b.logs.filter((l) => /PAGEERROR|ERROR|GL_INVALID|Feedback/i.test(l));
	await b.close();
	const passes = z.passes.length / frames;
	const one = z.passes.slice(0, Math.round(passes));
	return { passes: one, fetches: one.reduce((s, p) => s + p[1], 0), copies: (z.copies - a.copies) / frames, errors };
}

const off = await frame('off');
let failed = 0;
for (const mode of arg('modes', Object.keys(LIMITS).join(',')).split(',')) {
	const r = await frame(mode);
	const copies = Math.round(r.copies - off.copies);
	const limit = LIMITS[mode];
	const ok = !limit || (r.passes.length > 0 && r.fetches <= limit[0] && copies <= limit[1] && !r.errors.length);
	failed += ok ? 0 : 1;
	console.log(`${ok ? 'ok  ' : 'FAIL'} ${mode}: ${r.fetches} fetches, ${copies} copies, passes ${r.passes.map((p) => `${p[0]} ${p[1]}`).join(' + ')}`);
	if (r.errors.length) {
		console.log('  console:', r.errors.slice(0, 5).join(' | '));
	}
}
console.log(`gl_camera_finish count: ${failed ? `FAIL (${failed})` : 'PASS'}`);
process.exit(failed ? 1 : 0);
