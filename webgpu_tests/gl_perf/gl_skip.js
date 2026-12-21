// Init script for experiments: turns the WebGL 2 methods named in window.__glSkip into no-ops, to see which call a page's
// frame time hangs on (the picture is wrong). frame.mjs / ab.mjs --skip bufferSubData,beginTransformFeedback
(() => {
	const P = WebGL2RenderingContext.prototype;
	for (const k of (window.__glSkip || '').split(',').filter(Boolean)) P[k] = function () {};
})();
