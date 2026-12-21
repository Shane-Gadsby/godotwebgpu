// Init script for experiments: drops every WebGL 2 call that sets state the context already has, in the page, so the
// frame time of an export with it against the same export without it is the most a state cache in the engine could win
// (a bound for the browser side; the engine's own work to compute the calls stays). Used by frame.mjs / ab.mjs --filter <list>.
(() => {
	const P = WebGL2RenderingContext.prototype;
	const only = (window.__glFilterOnly || '').split(',').filter(Boolean);
	const on = (k) => only.length === 0 || only.includes(k);
	const st = { unit: 0, bind: {}, prog: null, vao: null, fbo: {}, buf: {}, args: {}, uni: new Map() };
	const orig = {};
	const hook = (name, f) => { if (!on(name)) return; orig[name] = P[name]; P[name] = f(orig[name]); };
	hook('activeTexture', (o) => function (u) { if (st.unit === u) return; st.unit = u; return o.call(this, u); });
	hook('bindTexture', (o) => function (t, tex) { const k = st.unit + ':' + t; if (st.bind[k] === tex) return; st.bind[k] = tex; return o.call(this, t, tex); });
	hook('deleteTexture', (o) => function (tex) { for (const k in st.bind) if (st.bind[k] === tex) st.bind[k] = undefined; return o.call(this, tex); });
	hook('useProgram', (o) => function (p) { if (st.prog === p) return; st.prog = p; return o.call(this, p); });
	hook('bindVertexArray', (o) => function (v) { if (st.vao === v) return; st.vao = v; st.buf['34963'] = undefined; return o.call(this, v); });
	hook('bindBuffer', (o) => function (t, b) { if (t === 34963) { /* element buffer is VAO state */ return o.call(this, t, b); } if (st.buf[t] === b) return; st.buf[t] = b; return o.call(this, t, b); });
	hook('bindBufferBase', (o) => function (t, i, b) { const k = 'b' + t + ':' + i; if (st.buf[k] === b) return; st.buf[k] = b; st.buf[t] = undefined; return o.call(this, t, i, b); });
	hook('bindFramebuffer', (o) => function (t, f) { if (st.fbo[t] === f) return; st.fbo[t] = f; if (t === 36160) { st.fbo[36008] = f; st.fbo[36009] = f; } else st.fbo[36160] = undefined; return o.call(this, t, f); });
	for (const k of ['enable', 'disable', 'depthFunc', 'depthMask', 'colorMask', 'blendFunc', 'blendFuncSeparate', 'blendEquation', 'blendEquationSeparate', 'cullFace', 'frontFace', 'viewport', 'scissor', 'stencilFunc', 'stencilOp', 'stencilMask', 'clearColor', 'clearDepth', 'polygonOffset', 'lineWidth']) {
		hook(k, (o) => function (...a) { const key = k === 'enable' || k === 'disable' ? 'e' + a[0] : k; const v = k === 'enable' ? 1 : k === 'disable' ? 0 : a.join(','); const cur = st.args[key]; const val = k === 'enable' || k === 'disable' ? v : v; if (cur === val) return; st.args[key] = val; if (k === 'enable' || k === 'disable') st.args['e' + a[0]] = v; return o.call(this, ...a); });
	}
	// uniforms: per program/location, small values
	const ids = new WeakMap(); let n = 1; const idOf = (x) => { if (!x) return 0; let i = ids.get(x); if (!i) { i = n++; ids.set(x, i); } return i; };
	for (const k of Object.getOwnPropertyNames(P)) {
		if (!k.startsWith('uniform') || k.startsWith('uniformBlock')) continue;
		hook(k, (o) => function (loc, ...a) {
			if (st.prog && loc && a.every((x) => x === undefined || typeof x !== 'object' || x.length <= 64)) {
				const key = idOf(st.prog) + ':' + idOf(loc); const v = a.map((x) => (typeof x === 'object' && x ? Array.from(x).join(',') : x)).join('|');
				if (st.uni.get(key) === v) return; st.uni.set(key, v);
			}
			return o.call(this, loc, ...a);
		});
	}
	hook('linkProgram', (o) => function (p) { st.uni.clear(); return o.call(this, p); });
})();
