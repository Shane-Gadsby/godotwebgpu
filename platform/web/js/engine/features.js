// Features.probeWebGL2()'s answers, by power preference.
const webglProbes = {};

const Features = {
	/**
	 * Check whether WebGL is available. Optionally, specify a particular version of WebGL to check for.
	 *
	 * @param {number=} [majorVersion=1] The major WebGL version to check for.
	 * @returns {boolean} If the given major version of WebGL is available.
	 * @function Engine.isWebGLAvailable
	 */
	isWebGLAvailable: function (majorVersion = 1) {
		if (majorVersion === 2) {
			return Object.keys(webglProbes).length > 0 || Features.probeWebGL2()['available'];
		}
		try {
			const canvas = /** @type {!HTMLCanvasElement} */ (document.createElement('canvas'));
			return !!canvas.getContext(['webgl', 'webgl2'][majorVersion - 1]);
		} catch (e) { /* Not available */ }
		return false;
	},

	/**
	 * Whether there is WebGL 2 here and what it is: asked once per page and power preference, on a context that is
	 * then released, so a start makes one context besides the engine's own.
	 * ``software`` is true when the browser would draw it on the CPU: it refuses a context that
	 * asks for no major performance caveat, or the renderer it names is a software rasteriser.
	 *
	 * @ignore
	 * @param {string=} powerPreference See :js:attr:`powerPreference`.
	 * @return {!Object} ``{available, software, renderer, bc, mobile, s3tc, bptc, etc2, astc, astc_hdr}``, all boolean but renderer.
	 */
	probeWebGL2: function (powerPreference) {
		const preference = powerPreference || 'high-performance';
		if (webglProbes[preference]) {
			return webglProbes[preference];
		}
		const result = { 'available': false, 'software': false, 'renderer': '', 'bc': false, 'mobile': false };
		if (typeof document === 'undefined') {
			return result;
		}
		const create = function (strict) {
			const canvas = /** @type {!HTMLCanvasElement} */ (document.createElement('canvas'));
			return /** @type {?WebGL2RenderingContext} */ (canvas.getContext('webgl2', {
				'powerPreference': preference,
				'failIfMajorPerformanceCaveat': strict,
			}));
		};
		try {
			let gl = create(true);
			let caveat = false;
			if (!gl) {
				gl = create(false);
				caveat = !!gl;
			}
			if (!gl) {
				return result;
			}
			result['available'] = true;
			// Firefox names the rasteriser in RENDERER; Chrome only in the debug extension.
			let renderer = String(gl.getParameter(gl.RENDERER) || '');
			if (renderer === 'WebKit WebGL') {
				const debug = gl.getExtension('WEBGL_debug_renderer_info');
				if (debug) {
					renderer = String(gl.getParameter(debug.UNMASKED_RENDERER_WEBGL) || renderer);
				}
			}
			result['renderer'] = renderer;
			result['software'] = caveat || /swiftshader|llvmpipe|softpipe|swrast|software|basic render/i.test(renderer);
			result['bc'] = !!gl.getExtension('WEBGL_compressed_texture_s3tc');
			result['mobile'] = !!(gl.getExtension('WEBGL_compressed_texture_etc') || gl.getExtension('WEBGL_compressed_texture_astc'));
			// The families the engine will find on its own context (drivers/gles3 config.cpp).
			result['s3tc'] = result['bc'];
			result['bptc'] = !!gl.getExtension('EXT_texture_compression_bptc');
			result['etc2'] = !!gl.getExtension('WEBGL_compressed_texture_etc');
			const astc = /** @type {?Object} */ (gl.getExtension('WEBGL_compressed_texture_astc'));
			result['astc'] = !!astc;
			result['astc_hdr'] = !!(astc && astc['getSupportedProfiles'] && astc['getSupportedProfiles']().includes('hdr'));
			const lose = /** @type {?WEBGL_lose_context} */ (gl.getExtension('WEBGL_lose_context'));
			if (lose) {
				lose.loseContext();
			}
			webglProbes[preference] = result;
		} catch (e) {
			// No answer: not software, BC textures.
		}
		return result;
	},

	/**
	 * Check whether the Fetch API available and supports streaming responses.
	 *
	 * @returns {boolean} If the Fetch API is available and supports streaming responses.
	 * @function Engine.isFetchAvailable
	 */
	isFetchAvailable: function () {
		return 'fetch' in window && 'Response' in window && 'body' in window.Response.prototype;
	},

	/**
	 * Check whether the engine is running in a Secure Context.
	 *
	 * @returns {boolean} If the engine is running in a Secure Context.
	 * @function Engine.isSecureContext
	 */
	isSecureContext: function () {
		return window['isSecureContext'] === true;
	},

	/**
	 * Check whether the engine is cross origin isolated.
	 * This value is dependent on Cross-Origin-Opener-Policy and Cross-Origin-Embedder-Policy headers sent by the server.
	 *
	 * @returns {boolean} If the engine is running in a Secure Context.
	 * @function Engine.isCrossOriginIsolated
	 */
	isCrossOriginIsolated: function () {
		return window['crossOriginIsolated'] === true;
	},

	/**
	 * Check whether SharedBufferArray is available.
	 *
	 * Most browsers require the page to be running in a secure context, and the
	 * the server to provide specific CORS headers for SharedArrayBuffer to be available.
	 *
	 * @returns {boolean} If SharedArrayBuffer is available.
	 * @function Engine.isSharedArrayBufferAvailable
	 */
	isSharedArrayBufferAvailable: function () {
		return 'SharedArrayBuffer' in window;
	},

	/**
	 * Check whether the AudioContext supports AudioWorkletNodes.
	 *
	 * @returns {boolean} If AudioWorkletNode is available.
	 * @function Engine.isAudioWorkletAvailable
	 */
	isAudioWorkletAvailable: function () {
		return 'AudioContext' in window && 'audioWorklet' in AudioContext.prototype;
	},

	/**
	 * Return an array of missing required features (as string).
	 *
	 * @returns {!Array<string>} A list of human-readable missing features.
	 * @function Engine.getMissingFeatures
	 * @param {{threads: (boolean|undefined), webgl: (boolean|undefined), powerPreference: (string|undefined)}=} supportedFeatures
	 */
	getMissingFeatures: function (supportedFeatures = {}) {
		const {
			// Quotes are needed for the Closure compiler.
			'threads': supportsThreads = true,
			// A WebGPU-only page does not need WebGL2, and probing for it creates a throwaway
			// WebGL context (~110 ms on the critical path, before the first byte is fetched).
			'webgl': requiresWebGL = true,
			// The export's html/power_preference, so that the engine's own questions reuse this probe.
			powerPreference = undefined,
		} = supportedFeatures;

		const missing = [];
		if (requiresWebGL && !Features.probeWebGL2(powerPreference)['available']) {
			missing.push('WebGL2 - Check web browser configuration and hardware support');
		}
		if (!Features.isFetchAvailable()) {
			missing.push('Fetch - Check web browser version');
		}

		if (supportsThreads) {
			if (!Features.isSecureContext()) {
				missing.push('Secure Context - Check web server configuration (use HTTPS)');
			}
			if (!Features.isCrossOriginIsolated()) {
				missing.push('Cross-Origin Isolation - Check that the web server configuration sends the correct headers.');
			}
			if (!Features.isSharedArrayBufferAvailable()) {
				missing.push('SharedArrayBuffer - Check that the web server configuration sends the correct headers.');
			}
		}

		// Audio is normally optional since we have a dummy fallback.
		return missing;
	},
};
