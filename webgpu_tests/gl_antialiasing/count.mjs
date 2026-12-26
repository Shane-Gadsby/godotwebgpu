// Counts what FXAA and debanding cost a WebGL 2 export (task 895):
//   xvfb-run -a node count.mjs --dir <export of ./web> [--modes off,fxaa,...] [--shots <dir>]
// Per mode, for one steady frame: all draw calls, the post pass's draws, depth and color blits, and the texture fetches
// the post pass makes per pixel (mean and most). Every texture() and textureLod() of the post shader is counted by the
// shader itself: the page's shaderSource() is rewritten so that the pass writes its count instead of a color, which is
// read back right after the draw (so the picture is not the game's). --shots takes the pictures without the rewrite.
// An export from a template without the change draws the settings the same as off.
import { open, arg, sleep } from '../gl_perf/gl_lib.mjs';

const init = () => {
	const P = WebGL2RenderingContext.prototype;
	const counted = new Set();
	const programs = new Set();
	let current = false;
	const c = window.__aa = { draws: 0, post: 0, blits: 0, sum: 0, pixels: 0, max: 0, read: false };
	const real = {};
	for (const name of ['shaderSource', 'attachShader', 'useProgram', 'blitFramebuffer']) {
		real[name] = P[name];
	}
	P.shaderSource = function (shader, text) {
		if (text.includes('uniform float luminance_multiplier;') && text.includes('glow_color') && text.includes('out vec4 frag_color;')) {
			counted.add(shader);
			const main = text.indexOf('uniform float view;');
			const end = text.lastIndexOf('}');
			text = text.slice(0, main) + 'int aa_count = 0;\n#define textureLod(t, u, l) (aa_count++, textureLod(t, u, l))\n#define texture(t, u) (aa_count++, texture(t, u))\n' +
				text.slice(main, end) + '\tfrag_color = vec4(float(aa_count) / 255.0, 0.0, 0.0, 1.0);\n}\n';
		}
		return real.shaderSource.call(this, shader, text);
	};
	P.attachShader = function (program, shader) {
		if (counted.has(shader)) {
			programs.add(program);
		}
		return real.attachShader.call(this, program, shader);
	};
	P.useProgram = function (program) {
		current = programs.has(program);
		return real.useProgram.call(this, program);
	};
	for (const name of ['drawArrays', 'drawElements', 'drawArraysInstanced', 'drawElementsInstanced']) {
		const draw = P[name];
		P[name] = function (...a) {
			draw.apply(this, a);
			c.draws++;
			if (!current) {
				return;
			}
			c.post++;
			if (c.read) {
				c.read = false;
				const viewport = this.getParameter(this.VIEWPORT);
				const pixels = new Uint8Array(viewport[2] * viewport[3] * 4);
				this.readPixels(0, 0, viewport[2], viewport[3], this.RGBA, this.UNSIGNED_BYTE, pixels);
				for (let i = 0; i < pixels.length; i += 4) {
					c.sum += pixels[i];
					c.max = Math.max(c.max, pixels[i]);
				}
				c.pixels += viewport[2] * viewport[3];
			}
		};
	}
	P.blitFramebuffer = function (...a) {
		c.blits++;
		return real.blitFramebuffer.apply(this, a);
	};
};

for (const mode of arg('modes', 'off,fxaa,deband,both,post_off,post_fxaa,post_both').split(',')) {
	const shots = arg('shots', '');
	const b = await open(arg('dir'), `mode=${mode}`, { init: shots ? null : init, uncapped: false });
	await b.page.waitForFunction(() => window.glState === 'ready', null, { timeout: 180000 });
	await sleep(1500);
	const errors = () => b.logs.filter((l) => /PAGEERROR|ERROR|GL_INVALID|Feedback/i.test(l));
	if (shots) {
		const data = await b.page.evaluate(() => new Promise((r) => requestAnimationFrame(() => r(document.querySelector('canvas').toDataURL()))));
		(await import('node:fs')).writeFileSync(`${shots}/${mode}.png`, Buffer.from(data.split(',')[1], 'base64'));
		console.log(`${mode}: shot${errors().length ? ' | ' + errors().slice(0, 3).join(' | ') : ''}`);
		await b.close();
		continue;
	}
	const sample = () => b.page.evaluate(() => ({ ...window.__aa, frames: window.__frames }));
	const a = await sample();
	await sleep(2000);
	const z = await sample();
	const frames = z.frames - a.frames;
	const per = (k) => +((z[k] - a[k]) / frames).toFixed(2);
	await b.page.evaluate(() => { window.__aa.read = true; });
	await sleep(1000);
	const r = await sample();
	const fetches = r.pixels ? `${(r.sum / r.pixels).toFixed(2)} fetches a pixel (most ${r.max}) over ${r.pixels} pixels` : 'no post pass';
	console.log(`${mode}: ${per('draws')} draws, ${per('post')} post, ${per('blits')} blits a frame; ${fetches}`);
	if (errors().length) {
		console.log('  console:', errors().slice(0, 5).join(' | '));
	}
	await b.close();
}
