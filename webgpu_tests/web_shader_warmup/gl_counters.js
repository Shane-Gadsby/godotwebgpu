// Counts what building shader programs costs in calls, injected into the page before the game by run_browser.mjs
// `--count-gl` (board task 857). Read with `window.__glCounts()`.
(() => {
	const c = {
		createShader: 0, deleteShader: 0, detachShader: 0, compileShader: 0, linkProgram: 0, sourceBytes: 0, commentLines: 0,
		shaderStatus: 0, linkStatus: 0, completionStatus: 0, getUniformLocation: 0, getUniformBlockIndex: 0,
		duplicatePrograms: 0, linkedSourceBytes: 0,
	};
	const sources = new WeakMap(); // shader -> source
	const attached = new WeakMap(); // program -> sources
	const seen = new Set();
	const wrap = (proto, name, before) => {
		const real = proto[name];
		proto[name] = function (...args) {
			before(...args);
			return real.apply(this, args);
		};
	};
	const p = WebGL2RenderingContext.prototype;
	wrap(p, 'createShader', () => c.createShader++);
	wrap(p, 'deleteShader', (s) => s && c.deleteShader++);
	wrap(p, 'detachShader', () => c.detachShader++);
	wrap(p, 'compileShader', () => c.compileShader++);
	wrap(p, 'shaderSource', (s, text) => {
		sources.set(s, text);
		c.sourceBytes += text.length;
		for (const line of text.split('\n')) {
			const t = line.trimStart();
			if (t.startsWith('//') || t.startsWith('/*')) {
				c.commentLines++;
			}
		}
	});
	wrap(p, 'attachShader', (program, shader) => {
		const list = attached.get(program) || [];
		list.push(sources.get(shader) || '');
		attached.set(program, list);
	});
	wrap(p, 'linkProgram', (program) => {
		c.linkProgram++;
		// The same pair of sources linked twice is a program built twice.
		const key = (attached.get(program) || []).slice().sort().join('\u0000');
		if (seen.has(key)) {
			c.duplicatePrograms++;
			c.linkedSourceBytes += key.length;
		}
		seen.add(key);
	});
	wrap(p, 'getShaderParameter', () => c.shaderStatus++);
	wrap(p, 'getProgramParameter', (program, name) => {
		if (name === 0x8B82) {
			c.linkStatus++;
		} else if (name === 0x91B1) {
			c.completionStatus++;
		}
	});
	wrap(p, 'getUniformLocation', () => c.getUniformLocation++);
	wrap(p, 'getUniformBlockIndex', () => c.getUniformBlockIndex++);
	window.__glCounts = () => ({ ...c, liveShaders: c.createShader - c.deleteShader });
})();
