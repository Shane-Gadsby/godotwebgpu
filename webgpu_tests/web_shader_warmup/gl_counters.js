// Counts what building shader programs costs in calls, injected into the page before the game by run_browser.mjs
// `--count-gl` (board task 857). Read with `window.__glCounts()`.
(() => {
	const c = {
		createShader: 0, deleteShader: 0, detachShader: 0, compileShader: 0, linkProgram: 0, sourceBytes: 0, commentLines: 0,
		shaderStatus: 0, linkStatus: 0, completionStatus: 0, getUniformLocation: 0, getUniformBlockIndex: 0,
		duplicatePrograms: 0, linkedSourceBytes: 0,
		// Programs linked after the game's first frame, and after the fixture showed its first stage (board task 855).
		linkedInPlay: 0, linkedInStages: 0,
	};
	const sources = new WeakMap(); // shader -> source
	const attached = new WeakMap(); // program -> sources
	const seen = new Set();
	// Which programs a draw ever used (board task 852): everything linked, the current one, and those drawn with.
	const linked = new Map(); // program -> label
	const current = new WeakMap(); // context -> program
	const drawn = new Set();
	const label = (list) => {
		// The `#define`s that pick the shader, the variant and the specialisation.
		const names = new Set();
		for (const source of list) {
			for (const m of source.matchAll(/^#define (MODE_\w+|USE_\w+|DISABLE_\w+|BASE_PASS|APPLY_\w+|ADDITIVE_\w+|RENDER_\w+|SHADOW_\w+|LIGHT_USE_\w+|CUBE_TO_\w+)/gm)) {
				names.add(m[1]);
			}
		}
		const blocks = (list.join('').match(/uniform (\w+Data|FrameData|SceneDataBlock)\b/g) || []).slice(0, 2).map((m) => m.slice(8));
		return `${blocks.join('+')} ${[...names].sort().join(',')}`;
	};
	const wrap = (proto, name, before) => {
		const real = proto[name];
		proto[name] = function (...args) {
			before(...args);
			return real.apply(this, args);
		};
	};
	const p = WebGL2RenderingContext.prototype;
	// Waits on a compile (board task 853): a link status asked while the browser says the program is not done. Frames are
	// counted from the game's first one (its `FIRSTFRAME` line), which is drawn behind the loading screen.
	let frame = 0;
	let firstFrame = -1;
	let staged = false;
	const tick = () => {
		frame++;
		requestAnimationFrame(tick);
	};
	requestAnimationFrame(tick);
	const log = console.log;
	console.log = function (...args) {
		if (firstFrame < 0 && String(args[0]).startsWith('FIRSTFRAME')) {
			firstFrame = frame;
		}
		if (args[0] === 'STAGES') {
			staged = true;
		}
		return log.apply(this, args);
	};
	const parallel = new WeakSet(); // contexts whose KHR_parallel_shader_compile the game enabled
	const feedback = new WeakSet(); // programs with transform feedback: simulation, which cannot be left out
	const waits = []; // { name, frame }: frames after the first
	const getExtension = p.getExtension;
	p.getExtension = function (name) {
		const extension = getExtension.call(this, name);
		if (extension && name === 'KHR_parallel_shader_compile') {
			parallel.add(this);
		}
		return extension;
	};
	const getProgramParameter = p.getProgramParameter;
	p.getProgramParameter = function (program, name) {
		if (name === 0x8B82 && parallel.has(this) && getProgramParameter.call(this, program, 0x91B1) === false) {
			if (firstFrame >= 0 && frame > firstFrame + 1 && !feedback.has(program)) {
				waits.push({ name: linked.get(program), frame: frame - firstFrame });
			}
		}
		return getProgramParameter.call(this, program, name);
	};
	window.__glWaits = () => ({ parallel: firstFrame >= 0, waits });
	// The programs of the fixture's LATE_SHADER material: the frame each was linked and first drawn with.
	const late = new Map(); // program -> { linked, drawn }
	window.__glLate = () => [...late].map(([program, entry]) => ({ ...entry, name: linked.get(program) }));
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
	wrap(p, 'transformFeedbackVaryings', (program) => feedback.add(program));
	wrap(p, 'linkProgram', (program) => {
		c.linkProgram++;
		c.linkedInPlay += firstFrame >= 0 && frame > firstFrame + 1 ? 1 : 0;
		c.linkedInStages += staged ? 1 : 0;
		linked.set(program, label(attached.get(program) || []));
		if ((attached.get(program) || []).some((source) => source.includes('late_shader_mark'))) {
			late.set(program, { name: linked.get(program), linked: frame, drawn: -1 });
		}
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
	const use = p.useProgram;
	p.useProgram = function (program) {
		current.set(this, program);
		return use.call(this, program);
	};
	for (const name of ['drawArrays', 'drawElements', 'drawArraysInstanced', 'drawElementsInstanced', 'drawRangeElements']) {
		const real = p[name];
		p[name] = function (...args) {
			const program = current.get(this);
			if (program) {
				drawn.add(program);
				const entry = late.get(program);
				if (entry && entry.drawn < 0) {
					entry.drawn = frame;
				}
			}
			return real.apply(this, args);
		};
	}
	// Multi-draw calls are on the extension object, not the context (board task 839).
	const getAnyExtension = p.getExtension;
	p.getExtension = function (name) {
		const extension = getAnyExtension.call(this, name);
		if (name === 'WEBGL_multi_draw' && extension && !extension.__counted) {
			const gl = this;
			const real = extension.multiDrawElementsWEBGL;
			extension.multiDrawElementsWEBGL = function (...args) {
				const program = current.get(gl);
				if (program) {
					drawn.add(program);
				}
				return real.apply(this, args);
			};
			extension.__counted = true;
		}
		return extension;
	};
	window.__glLinked = () => [...linked.values()];
	window.__glNeverDrawn = () => [...linked].filter(([program]) => !drawn.has(program)).map(([, name]) => name);
	window.__glCounts = () => ({ ...c, liveShaders: c.createShader - c.deleteShader });
})();
