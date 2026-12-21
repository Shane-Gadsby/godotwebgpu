// Experiment: answer getParameter(SCISSOR_TEST) from a tracked value instead of asking the GPU process (Chrome answers it with a
// round trip that waits for every queued command), which is what Emscripten's per-frame blit does.
(() => {
	const P = WebGL2RenderingContext.prototype; const en = P.enable, dis = P.disable, gp = P.getParameter;
	const st = new WeakMap();
	P.enable = function (c) { if (c === 0xC11) st.set(this, true); return en.call(this, c); };
	P.disable = function (c) { if (c === 0xC11) st.set(this, false); return dis.call(this, c); };
	P.getParameter = function (p) { if (p === 0xC11) return !!st.get(this); return gp.call(this, p); };
})();
