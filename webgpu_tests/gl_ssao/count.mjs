// Counts the screen-space passes ambient occlusion costs a WebGL 2 export in a steady frame (task 870):
//   node count.mjs --dir <export of any project that takes ?mode=> --modes ssao,high,msaa
// A pass is a screen triangle drawn by an SSAO program (or, before task 870, by the post pass with SSAO in it); its texels
// are the viewport's. Also the depth blits, the scene draws that sample the SSAO texture, the binds of their programs and
// the writes of their two ssao_*_affect uniforms (which follow the binds, never the draws).
import { open, arg, sleep } from '../gl_perf/gl_lib.mjs';

const init = () => {
	const P = WebGL2RenderingContext.prototype;
	const sources = new Map();
	const tags = new Map();
	let current = null;
	let viewport = [0, 0];
	const c = window.__ssao = {};
	const add = (key, texels) => {
		c[key] = c[key] || { draws: 0, texels: 0 };
		c[key].draws++;
		c[key].texels += texels;
	};
	const wrap = (name, after) => {
		const real = P[name];
		P[name] = function (...a) {
			after(...a);
			return real.apply(this, a);
		};
	};
	wrap('shaderSource', (s, text) => sources.set(s, text));
	wrap('attachShader', (p, s) => {
		const t = sources.get(s);
		let tag = null;
		if (/ROTATIONS\[16\]|MODE_BLUR/.test(t) && /ssao_pack_depth/.test(t)) {
			tag = /^#define MODE_BLUR/m.test(t) ? 'ssao blur' : 'ssao';
		} else if (/^#define USE_SSAO_(ABYSS|LOW|MED|HIGH|MEGA)\b/m.test(t)) {
			tag = 'post with ssao';
		} else if (/^#define USE_SSAO\b/m.test(t)) {
			tag = 'scene sampling ssao';
		}
		if (tag) {
			tags.set(p, tag);
		}
	});
	wrap('useProgram', (p) => {
		current = tags.get(p) || null;
		if (current === 'scene sampling ssao') {
			add('ssao program binds', 0);
		}
	});
	const affects = new WeakSet();
	const getLocation = P.getUniformLocation;
	P.getUniformLocation = function (p, name) {
		const location = getLocation.call(this, p, name);
		if (location && /^ssao_(light|ao_channel)_affect$/.test(name)) {
			affects.add(location);
		}
		return location;
	};
	wrap('uniform1f', (location) => location && affects.has(location) && add('ssao affect writes', 0));
	wrap('viewport', (x, y, w, h) => { viewport = [w, h]; });
	for (const name of ['drawArrays', 'drawElements', 'drawArraysInstanced', 'drawElementsInstanced']) {
		wrap(name, () => current && add(current, viewport[0] * viewport[1]));
	}
	wrap('blitFramebuffer', (...a) => (a[8] & 0x100) && add('depth blit', a[6] * a[7]));
};

for (const mode of arg('modes', 'ssao,high,msaa').split(',')) {
	const b = await open(arg('dir'), `mode=${mode}`, { init, uncapped: false });
	await b.page.waitForFunction(() => window.glState === 'ready', null, { timeout: 180000 });
	await sleep(1500);
	const a = await b.page.evaluate(() => ({ c: JSON.parse(JSON.stringify(window.__ssao)), f: window.__frames }));
	await sleep(2000);
	const z = await b.page.evaluate(() => ({ c: JSON.parse(JSON.stringify(window.__ssao)), f: window.__frames }));
	const frames = z.f - a.f;
	const per = {};
	for (const [k, v] of Object.entries(z.c)) {
		per[k] = { draws: +((v.draws - (a.c[k]?.draws || 0)) / frames).toFixed(2), texels: Math.round((v.texels - (a.c[k]?.texels || 0)) / frames) };
	}
	console.log(`${mode}: ${JSON.stringify(per)}`);
	const errors = b.logs.filter((l) => /PAGEERROR|ERROR|GL_INVALID/.test(l));
	if (errors.length) {
		console.log('  console:', errors.slice(0, 5).join(' | '));
	}
	await b.close();
}
