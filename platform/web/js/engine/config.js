/**
 * An object used to configure the Engine instance based on godot export options, and to override those in custom HTML
 * templates if needed.
 *
 * @header Engine configuration
 * @summary The Engine configuration object. This is just a typedef, create it like a regular object, e.g.:
 *
 * ``const MyConfig = { executable: 'godot', unloadAfterInit: false }``
 *
 * @typedef {!Object} EngineConfig
 */
const EngineConfig = {}; // eslint-disable-line no-unused-vars

/**
 * @struct
 * @constructor
 * @param {?EngineConfig} initConfig
 * @ignore
 */
const InternalConfig = function (initConfig) { // eslint-disable-line no-unused-vars
	const cfg = /** @lends {InternalConfig.prototype} */ {
		/**
		 * Whether to unload the engine automatically after the instance is initialized.
		 *
		 * @export
		 * @memberof EngineConfig
		 * @default
		 * @type {boolean}
		 */
		unloadAfterInit: true,
		/**
		 * The HTML DOM Canvas object to use.
		 *
		 * By default, the first canvas element in the document will be used is none is specified.
		 *
		 * @export
		 * @memberof EngineConfig
		 * @default
		 * @type {?HTMLCanvasElement}
		 */
		canvas: null,
		/**
		 * The name of the WASM file without the extension. (Set by Godot Editor export process).
		 *
		 * @export
		 * @memberof EngineConfig
		 * @default
		 * @type {string}
		 */
		executable: '',
		/**
		 * An alternative name for the game pck to load. The executable name is used otherwise.
		 *
		 * @export
		 * @memberof EngineConfig
		 * @default
		 * @type {?string}
		 */
		mainPack: null,
		/**
		 * A pack of baked shaders exported next to the main pack (``<name>.shaders.pck``), preloaded
		 * with it. The engine mounts it by itself; this only has to be fetched before start.
		 *
		 * @memberof EngineConfig
		 * @default
		 * @type {?string}
		 */
		shaderPack: null,
		/**
		 * Baked shaders the export deferred out of the startup set (``<name>.shaders_extra.bin``):
		 * shader groups nothing in the project was found to use. Never fetched at start: the engine
		 * asks for the file (at low priority) the first time a shader in it is needed, so a game that
		 * never draws one does not download it. A 3D view that needs Forward+'s advanced group waits
		 * for the file (undrawn, at most 30 seconds); other shaders asked for before it arrives compile
		 * from source as in an unbaked export. Later ones are read from it.
		 *
		 * @memberof EngineConfig
		 * @default
		 * @type {?string}
		 */
		shaderExtras: null,
		/**
		 * The export's per-family texture packs, ``{bc: '<name>.textures_bc.pck', etc2_astc: '...',
		 * bytes: {s3tc: 1, bptc: 1, etc2: 1, astc: 1, astc_hdr: 1}}``, when it shipped each VRAM compression family
		 * on its own. Only one is fetched (see :js:meth:`Engine.pickTexturePack`), and written as
		 * ``<main pack>.textures.pck``, which the engine mounts.
		 *
		 * @memberof EngineConfig
		 * @default
		 * @type {?Object}
		 */
		texturePacks: null,
		/**
		 * Specify a language code to select the proper localization for the game.
		 *
		 * The browser locale will be used if none is specified. See complete list of
		 * :ref:`supported locales <doc_locales>`.
		 *
		 * @export
		 * @memberof EngineConfig
		 * @type {?string}
		 * @default
		 */
		locale: null,
		/**
		 * The canvas resize policy determines how the canvas should be resized by Godot.
		 *
		 * ``0`` means Godot won't do any resizing. This is useful if you want to control the canvas size from
		 * JavaScript code in your template.
		 *
		 * ``1`` means Godot will resize the canvas on start, and when changing window size via engine functions.
		 *
		 * ``2`` means Godot will adapt the canvas size to match the whole browser window.
		 *
		 * @export
		 * @memberof EngineConfig
		 * @type {number}
		 * @default
		 */
		canvasResizePolicy: 2,
		/**
		 * The most canvas pixels per CSS pixel while the canvas follows the window (:js:attr:`canvasResizePolicy` ``2``,
		 * or fullscreen). ``0`` means no limit, ``-1`` the renderer's default: ``2`` with WebGL 2, no limit with WebGPU.
		 *
		 * @memberof EngineConfig
		 * @type {number}
		 * @default
		 */
		canvasMaxPixelRatio: 0,
		/**
		 * The most pixels in a canvas that follows the window. ``0`` means no limit, ``-1`` the renderer's default:
		 * ``2073600`` (1920x1080) with WebGL 2, no limit with WebGPU.
		 *
		 * @memberof EngineConfig
		 * @type {number}
		 * @default
		 */
		canvasMaxPixels: 0,
		/**
		 * The arguments to be passed as command line arguments on startup.
		 *
		 * See :ref:`command line tutorial <doc_command_line_tutorial>`.
		 *
		 * **Note**: :js:meth:`startGame <Engine.prototype.startGame>` will always add the ``--main-pack`` argument.
		 *
		 * @export
		 * @memberof EngineConfig
		 * @type {!Array<string>}
		 * @default
		 */
		args: [],
		/**
		 * When enabled, the game canvas will automatically grab the focus when the engine starts.
		 *
		 * @export
		 * @memberof EngineConfig
		 * @type {boolean}
		 * @default
		 */
		focusCanvas: true,
		/**
		 * When enabled, the first tap on the canvas puts it in fullscreen on devices whose primary pointer is a
		 * touchscreen (phones, tablets), from the end of the touch so the browser accepts the request. The
		 * screen orientation lock (``display/window/handheld/orientation``) only applies in fullscreen.
		 * Desktops are unaffected.
		 *
		 * @memberof EngineConfig
		 * @type {boolean}
		 * @default
		 */
		fullscreenOnFirstTap: false,
		/**
		 * Fullscreen driven by the page that iframes the game, from the export preset's
		 * ``html/embed_fullscreen/*`` options: ``{ enabled, allowedOrigins }``. When ``enabled`` and
		 * the game runs in an iframe, the engine listens for ``{type: 'godot:fullscreen', on}``
		 * messages from its parent window (from ``allowedOrigins`` only, unless that list is empty)
		 * and treats the window as fullscreen while the parent holds the iframe in fullscreen. It
		 * posts ``{type: 'godot:ready'}`` once it listens, and asks the parent with
		 * ``{type: 'godot:exit-fullscreen'}`` / ``{type: 'godot:request-fullscreen'}`` when the game
		 * leaves or enters fullscreen. ``null`` or ``enabled: false`` adds no listener.
		 *
		 * @memberof EngineConfig
		 * @type {?{enabled: boolean, allowedOrigins: !Array<string>}}
		 * @default
		 */
		embedFullscreen: null,
		/**
		 * The start screen, from the export preset's ``html/start_button/*`` options. When
		 * ``enabled``, the default shell opens on the splash with a Start button and runs
		 * nothing of the engine (no compile of the engine, no GPU device, no audio) until
		 * it is pressed; the press counts as a user gesture inside the page. The engine
		 * itself does not read this; it is for the HTML shell, default or custom.
		 *
		 * ``preload`` (boolean): download the game while the button waits, with
		 * :js:meth:`prefetch <Engine.prototype.prefetch>` (the default shell skips it in the
		 * browser's Save-Data mode). ``preloadProgress`` (boolean): show that download's
		 * progress under the button. Both are ``false`` unless ``enabled`` is.
		 *
		 * ``preloadText`` (object): that progress line's messages, color and font, from
		 * ``html/start_button/preload_text/*``. ``downloading`` is shown before the download's
		 * size is known (default ``"Downloading..."``), ``progress`` while it runs (default
		 * ``"Downloading {percent}%"``; every ``{percent}`` is replaced by the whole percentage,
		 * and a text without it is shown as it is), ``ready`` once every file has arrived
		 * (default ``"Ready"``). An empty string is a message switched off: the line stays
		 * empty in that state. ``color`` is a CSS hex color (default ``#c4c4c4``), drawn at full
		 * opacity. ``fontFamily`` is a CSS ``font-family`` list (default the shell's own,
		 * ``'Noto Sans', 'Droid Sans', Arial, sans-serif``) and ``fontSize`` a size in CSS
		 * pixels (default ``14.4``, the shell's 0.9rem). The default shell inserts the messages
		 * as text, never as HTML, and uses the defaults for any key that is missing.
		 *
		 * Keys: ``enabled`` (boolean), ``text``, ``backgroundColor``, ``hoverColor``,
		 * ``pressedColor``, ``textColor``, ``borderColor`` (CSS hex colors, ``#rrggbbaa``
		 * with transparency), ``borderWidth``, ``borderRadius``, ``fontSize``,
		 * ``paddingHorizontal``, ``paddingVertical`` (CSS pixels) and ``fontFamily`` (a CSS
		 * ``font-family`` list). ``hoverColor`` and ``pressedColor`` are the background color
		 * darkened unless the preset sets its own.
		 *
		 * @memberof EngineConfig
		 * @type {?Object}
		 * @default
		 */
		startButton: null,
		/**
		 * When enabled, this will turn on experimental virtual keyboard support on mobile.
		 *
		 * @export
		 * @memberof EngineConfig
		 * @type {boolean}
		 * @default
		 */
		experimentalVK: false,
		/**
		 * The progressive web app service worker to install.
		 *
		 * @export
		 * @memberof EngineConfig
		 * @default
		 * @type {string}
		 */
		serviceWorker: '',
		/**
		 * @ignore
		 * @export
		 * @type {!Array<string>}
		 */
		persistentPaths: ['/userfs'],
		/**
		 * @ignore
		 * @export
		 * @type {!Array<string>}
		 */
		gdextensionLibs: [],
		/**
		 * The rendering driver to use. Set by Godot export based on project settings.
		 *
		 * ``'webgpu'`` will automatically request a WebGPU device before engine init.
		 *
		 * ``'opengl3'`` (or empty) uses WebGL 2.0.
		 *
		 * With :js:attr:`webglFallback` set, ``'webgpu'`` is the preferred driver and the engine
		 * switches this to ``'opengl3'`` itself when the browser cannot run WebGPU; read the outcome
		 * with :js:meth:`getRenderingDriver <Engine.prototype.getRenderingDriver>`.
		 *
		 * @memberof EngineConfig
		 * @default
		 * @type {string}
		 */
		renderingDriver: '',
		/**
		 * The WebGL 2 build of an export made with the preset's "WebGPU with WebGL 2 fallback"
		 * renderer, ``{executable: '<name>.webgl', glue: '<name>.webgl.js', args: [...], webgpuGlue: '<name>.webgpu.js'}``: its engine
		 * is ``<executable>.wasm`` (and ``<executable>.side.wasm`` with extensions), its JavaScript
		 * glue is loaded from ``glue`` when it is chosen, and ``args`` are the command line that makes
		 * it run the Compatibility renderer. The main pack is shared by both builds. ``webgpuGlue`` is the
		 * WebGPU build's glue, which ``<executable>.js`` then does not contain: the engine loads the
		 * glue of the build it runs.
		 *
		 * @memberof EngineConfig
		 * @default
		 * @type {?Object}
		 */
		webglFallback: null,
		/**
		 * The engine to download and start, when it is not :js:attr:`executable` (the WebGL 2
		 * build of a fallback export). Set by the engine.
		 * @ignore
		 * @type {?string}
		 */
		loadExecutable: null,
		/**
		 * The JavaScript glue to load before the engine starts (the WebGL 2 build of a fallback
		 * export). Set by the engine.
		 * @ignore
		 * @type {?string}
		 */
		glueScript: null,
		/**
		 * Why WebGPU was chosen, until the engine has said so (once its device exists). Set by the engine.
		 * @ignore
		 * @type {string}
		 */
		rendererReason: '',
		/**
		 * Whether the renderer has been chosen (fallback exports). Set by the engine.
		 * @ignore
		 * @type {boolean}
		 */
		rendererChosen: false,
		/**
		 * A pre-initialized WebGPU device to pass to the Emscripten module.
		 * Required for WebGPU rendering. Must be set before engine init.
		 * If not provided and ``renderingDriver`` is ``'webgpu'``, one will be
		 * requested automatically.
		 *
		 * @memberof EngineConfig
		 * @default
		 * @type {?GPUDevice}
		 */
		preinitializedWebGPUDevice: null,
		/**
		 * Set by the engine at start (Engine.probeWebGPUWorker): a worker can render with WebGPU.
		 * @ignore
		 * @type {boolean}
		 */
		webgpuWorkerCapable: false,
		/**
		 * Set by the engine at start (Engine.probeWebGL2): WebGL 2 is drawn on the CPU here.
		 * @ignore
		 * @type {boolean}
		 */
		softwareWebGL: false,
		/**
		 * Which GPU to ask the browser for, under both WebGPU and WebGL 2, on a machine with two:
		 * ``'high-performance'``, ``'low-power'`` or ``'default'`` (the browser picks). A hint the
		 * browser may ignore. Set by Godot export (``html/power_preference``).
		 *
		 * @memberof EngineConfig
		 * @default
		 * @type {string}
		 */
		powerPreference: 'high-performance',
		/**
		 * Asked by a fallback export when WebGPU could run here, so a project can still send a
		 * machine to WebGL 2. It is given ``{vendor, architecture, device, description, features,
		 * limits}`` of the adapter; returning ``'webgl'`` (or a Promise of it) picks the WebGL 2
		 * build, anything else keeps WebGPU. Not asked when ``?godot_renderer=`` forces a renderer.
		 *
		 * @callback EngineConfig.onChooseRenderer
		 * @param {Object} adapter The WebGPU adapter's description.
		 */
		/**
		 * @ignore
		 * @type {?function(!Object)}
		 */
		onChooseRenderer: null,
		/**
		 * @ignore
		 * @export
		 * @type {!Object<string, number>}
		 */
		fileSizes: {},
		/**
		 * @ignore
		 * @export
		 * @type {number}
		 */
		emscriptenPoolSize: 8,
		/**
		 * @ignore
		 * @export
		 * @type {number}
		 */
		godotPoolSize: 4,
		/**
		 * A MessagePort used to send debug messages when using protocol messageport://
		 * @export
		 * @memberof EngineConfig
		 * @default
		 * @type {?MessagePort}
		 */
		debugPort: null,
		/**
		 * The Process ID assigned to this instance (useful for debugging).
		 * @memberof EngineConfig
		 * @export
		 * @default
		 * @type {number}
		 */
		pid: 0,
		/**
		 * A callback function for handling Godot's ``OS.execute`` calls.
		 *
		 * This is for example used in the Web Editor template to switch between Project Manager and editor, and for running the game.
		 *
		 * @callback EngineConfig.onExecute
		 * @param {string} path The path that Godot's wants executed.
		 * @param {!Array<string>} args The arguments of the "command" to execute.
		 */
		/**
		 * @ignore
		 * @export
		 * @type {?function(string, !Array<string>):?number}
		 */
		onExecute: null,
		/**
		 * A callback function for handling Godot's ``OS.kill`` calls.
		 *
		 * This is for example used in the Web Editor template to forcefully terminate a running game instance.
		 *
		 * @callback EngineConfig.onTerminatePID
		 * @param {number} pid The Process ID to terminate.
		 */
		/**
		 * @ignore
		 * @export
		 * @type {?function(number)}
		 */
		onTerminatePID: null,
		/**
		 * A callback function for being notified when the Godot instance quits.
		 *
		 * **Note**: This function will not be called if the engine crashes or become unresponsive.
		 *
		 * @callback EngineConfig.onExit
		 * @param {number} status_code The status code returned by Godot on exit.
		 */
		/**
		 * @ignore
		 * @export
		 * @type {?function(number)}
		 */
		onExit: null,
		/**
		 * A callback function for displaying download progress.
		 *
		 * The function is called once per frame while downloading files, so the usage of ``requestAnimationFrame()``
		 * is not necessary.
		 *
		 * If the callback function receives a total amount of bytes as 0, this means that it is impossible to calculate.
		 * Possible reasons include:
		 *
		 * -  Files are delivered with server-side chunked compression
		 * -  Files are delivered with server-side compression on Chromium
		 * -  Not all file downloads have started yet (usually on servers without multi-threading)
		 *
		 * @callback EngineConfig.onProgress
		 * @param {number} current The current amount of downloaded bytes so far.
		 * @param {number} total The total amount of bytes to be downloaded.
		 */
		/**
		 * @ignore
		 * @export
		 * @type {?function(number, number)}
		 */
		onProgress: null,
		/**
		 * A callback function for reporting the engine's own startup progress, after all
		 * downloads have finished.
		 *
		 * Downloading is only the first part of a Web load: the engine then has to
		 * initialize its servers, register types, and load the main scene, which on a large
		 * project takes longer than the download did. This callback is invoked once per
		 * completed startup phase so a loading bar can keep moving through that, instead of
		 * reaching 100% when the download ends and then appearing to freeze.
		 *
		 * Phase names are the engine's own internal ones (``"Servers:Rendering"``,
		 * ``"Startup:Load Game"``, ...) and are **not** a stable API -- treat an unknown
		 * name as "some progress was made" rather than failing on it. The terminal phase is
		 * ``"Startup:First Frame"``.
		 *
		 * @callback EngineConfig.onStartupProgress
		 * @param {string} name The name of the startup phase that just completed.
		 * @param {number} durationMs How long that phase took, in milliseconds.
		 */
		/**
		 * @ignore
		 * @type {?function(string, number)}
		 */
		onStartupProgress: null,
		/**
		 * A callback function for handling the standard output stream. This method should usually only be used in debug pages.
		 *
		 * By default, ``console.log()`` is used.
		 *
		 * @callback EngineConfig.onPrint
		 * @param {...*} [var_args] A variadic number of arguments to be printed.
		 */
		/**
		 * @ignore
		 * @export
		 * @type {?function(...*)}
		 */
		onPrint: function () {
			console.log.apply(console, Array.from(arguments)); // eslint-disable-line no-console
		},
		/**
		 * A callback function for handling the standard error stream. This method should usually only be used in debug pages.
		 *
		 * By default, ``console.error()`` is used.
		 *
		 * @callback EngineConfig.onPrintError
		 * @param {...*} [var_args] A variadic number of arguments to be printed as errors.
		*/
		/**
		 * @ignore
		 * @export
		 * @type {?function(...*)}
		 */
		onPrintError: function (var_args) {
			console.error.apply(console, Array.from(arguments)); // eslint-disable-line no-console
		},
		/**
		 * A callback function for handling engine warnings (``WARN_PRINT`` and friends).
		 *
		 * Warnings do not go through the standard error stream on this platform, because
		 * everything written there is logged as an error by the browser. By default,
		 * ``console.warn()`` is used.
		 *
		 * @callback EngineConfig.onPrintWarning
		 * @param {string} warning The warning text, already formatted as the engine prints it.
		 */
		/**
		 * @ignore
		 * @type {?function(string)}
		 */
		onPrintWarning: null,
		/**
		 * A callback function for being notified when the WebGPU device is lost (e.g. a GPU crash/reset,
		 * or the browser reclaiming the device). Only relevant when ``renderingDriver`` is ``"webgpu"``.
		 *
		 * The engine cannot recover a lost device in place. The loss is logged to the console and, in an
		 * export with a WebGL 2 fallback, the page then reloads once into its WebGL 2 build. Return
		 * ``false`` from this callback to stop that reload, for example to show your own recovery UI. A
		 * loss with the reason ``"destroyed"`` (the page's own shutdown) never reloads.
		 *
		 * @callback EngineConfig.onWebGPUDeviceLost
		 * @param {string} reason The reason the device was lost (e.g. ``"destroyed"`` or ``"unknown"``).
		 * @param {string} message A human-readable message with additional detail, if any.
		 * @return {boolean|undefined} ``false`` to stop the reload into WebGL 2.
		 */
		/**
		 * @ignore
		 * @type {?function(string, string):(boolean|undefined)}
		 */
		onWebGPUDeviceLost: null,
		/**
		 * A callback function for being notified when the WebGL 2 context is lost (a GPU reset, or a phone taking the GPU from a
		 * background tab). The engine stops drawing, the game keeps running, and the page reloads once when the browser restores
		 * the context, so unsaved state is lost. It does not reload by itself a second time within a minute.
		 *
		 * The argument is ``true`` when the page will reload once restored, and ``false`` when it will not (so offer a reload
		 * button). Return ``false`` to keep the page. A game can do the same by cancelling the cancelable
		 * ``godot-webgl-context-lost`` event on ``window``, which is also the moment to save.
		 *
		 * @callback EngineConfig.onWebGLContextLost
		 * @param {boolean} willReload Whether the page reloads when the context is restored.
		 */
		/**
		 * @ignore
		 * @type {?function(boolean)}
		 */
		onWebGLContextLost: null,
	};

	/**
	 * @ignore
	 * @constructor
	 * @struct
	 * @param {?EngineConfig} opts
	 */
	function Config(opts) {
		this.update(opts);
	}

	Config.prototype = cfg;

	/**
	 * @ignore
	 * @param {?EngineConfig} opts
	 */
	Config.prototype.update = function (opts) {
		const config = opts || {};
		// NOTE: We must explicitly pass the default, accessing it via
		// the key will fail due to closure compiler renames.
		function parse(key, def) {
			if (typeof (config[key]) === 'undefined') {
				return def;
			}
			return config[key];
		}
		// Module config
		this.unloadAfterInit = parse('unloadAfterInit', this.unloadAfterInit);
		this.onPrintError = parse('onPrintError', this.onPrintError);
		this.onPrintWarning = parse('onPrintWarning', this.onPrintWarning);
		this.onPrint = parse('onPrint', this.onPrint);
		this.onProgress = parse('onProgress', this.onProgress);
		this.onStartupProgress = parse('onStartupProgress', this.onStartupProgress);

		// Godot config
		this.canvas = parse('canvas', this.canvas);
		this.executable = parse('executable', this.executable);
		this.mainPack = parse('mainPack', this.mainPack);
		this.shaderPack = parse('shaderPack', this.shaderPack);
		this.shaderExtras = parse('shaderExtras', this.shaderExtras);
		this.texturePacks = parse('texturePacks', this.texturePacks);
		this.locale = parse('locale', this.locale);
		this.canvasResizePolicy = parse('canvasResizePolicy', this.canvasResizePolicy);
		this.canvasMaxPixelRatio = parse('canvasMaxPixelRatio', this.canvasMaxPixelRatio);
		this.canvasMaxPixels = parse('canvasMaxPixels', this.canvasMaxPixels);
		this.persistentPaths = parse('persistentPaths', this.persistentPaths);
		this.experimentalVK = parse('experimentalVK', this.experimentalVK);
		this.focusCanvas = parse('focusCanvas', this.focusCanvas);
		this.fullscreenOnFirstTap = parse('fullscreenOnFirstTap', this.fullscreenOnFirstTap);
		this.embedFullscreen = parse('embedFullscreen', this.embedFullscreen);
		this.startButton = parse('startButton', this.startButton);
		this.serviceWorker = parse('serviceWorker', this.serviceWorker);
		this.gdextensionLibs = parse('gdextensionLibs', this.gdextensionLibs);
		this.renderingDriver = parse('renderingDriver', this.renderingDriver);
		this.webglFallback = parse('webglFallback', this.webglFallback);
		this.preinitializedWebGPUDevice = parse('preinitializedWebGPUDevice', this.preinitializedWebGPUDevice);
		this.webgpuWorkerCapable = parse('webgpuWorkerCapable', this.webgpuWorkerCapable);
		this.powerPreference = parse('powerPreference', this.powerPreference);
		this.onChooseRenderer = parse('onChooseRenderer', this.onChooseRenderer);
		this.fileSizes = parse('fileSizes', this.fileSizes);
		this.emscriptenPoolSize = parse('emscriptenPoolSize', this.emscriptenPoolSize);
		this.godotPoolSize = parse('godotPoolSize', this.godotPoolSize);
		this.pid = parse('pid', this.pid);
		this.args = parse('args', this.args);
		this.debugPort = parse('debugPort', this.debugPort);
		this.onExecute = parse('onExecute', this.onExecute);
		this.onTerminatePID = parse('onTerminatePID', this.onTerminatePID);
		this.onExit = parse('onExit', this.onExit);
		this.onWebGPUDeviceLost = parse('onWebGPUDeviceLost', this.onWebGPUDeviceLost);
		this.onWebGLContextLost = parse('onWebGLContextLost', this.onWebGLContextLost);
	};

	/**
	 * @ignore
	 * @param {string} loadPath
	 * @param {!Response} response
	 * @return {!Object}
	 */
	Config.prototype.getModuleConfig = function (loadPath, response) {
		let r = response;
		const gdext = this.gdextensionLibs;
		// The WebGL 2 build of a fallback export has no audio worklet of its own: it shares the main build's.
		const fallback = this.webglFallback;
		const workletBase = (fallback && fallback['executable'] === loadPath) ? this.executable : loadPath;
		return {
			'print': this.onPrint,
			'printErr': this.onPrintError,
			'thisProgram': this.executable,
			'noExitRuntime': false,
			'dynamicLibraries': [`${loadPath}.side.wasm`].concat(this.gdextensionLibs),
			'emscriptenPoolSize': this.emscriptenPoolSize,
			// WebGPU: pass pre-initialized device if provided (for emscripten_webgpu_get_device()).
			...(this.preinitializedWebGPUDevice ? { 'preinitializedWebGPUDevice': this.preinitializedWebGPUDevice } : {}),
			'webgpuWorkerCapable': this.webgpuWorkerCapable,
			// Read by the glue: the WebGL context's attributes and the "web_software_gl" feature tag.
			'godotPowerPreference': this.powerPreference,
			'godotSoftwareWebGL': this.softwareWebGL,
			'instantiateWasm': function (imports, onSuccess) {
				function done(result) {
					onSuccess(result['instance'], result['module']);
				}
				if (typeof (WebAssembly.instantiateStreaming) !== 'undefined') {
					WebAssembly.instantiateStreaming(Promise.resolve(r), imports).then(done);
				} else {
					r.arrayBuffer().then(function (buffer) {
						WebAssembly.instantiate(buffer, imports).then(done);
					});
				}
				r = null;
				return {};
			},
			'locateFile': function (path) {
				if (!path.startsWith('godot.')) {
					return path;
				} else if (path.endsWith('.audio.worklet.js')) {
					// Shared by every build of an export: the WebGL 2 build of a fallback export ships none.
					return `${workletBase}.audio.worklet.js`;
				} else if (path.endsWith('.js')) {
					return `${loadPath}.js`;
				} else if (path in gdext) {
					return path;
				} else if (path.endsWith('.side.wasm')) {
					return `${loadPath}.side.wasm`;
				} else if (path.endsWith('.wasm')) {
					return `${loadPath}.wasm`;
				}
				return path;
			},
		};
	};

	/**
	 * @ignore
	 * @param {function()} cleanup
	 * @return {!Object}
	 */
	Config.prototype.getGodotConfig = function (cleanup) {
		// Try to find a canvas
		if (!(this.canvas instanceof HTMLCanvasElement)) {
			const nodes = document.getElementsByTagName('canvas');
			if (nodes.length && nodes[0] instanceof HTMLCanvasElement) {
				const first = nodes[0];
				this.canvas = /** @type {!HTMLCanvasElement} */ (first);
			}
			if (!this.canvas) {
				throw new Error('No canvas found in page');
			}
		}
		// Canvas can grab focus on click, or key events won't work.
		if (this.canvas.tabIndex < 0) {
			this.canvas.tabIndex = 0;
		}

		// Browser locale, or custom one if defined.
		let locale = this.locale;
		if (!locale) {
			locale = navigator.languages ? navigator.languages[0] : navigator.language;
			locale = locale.split('.')[0];
		}
		locale = locale.replace('-', '_');
		const onExit = this.onExit;

		// Godot configuration.
		return {
			'pid': this.pid,
			'canvas': this.canvas,
			'canvasResizePolicy': this.canvasResizePolicy,
			'canvasMaxPixelRatio': this.canvasMaxPixelRatio,
			'canvasMaxPixels': this.canvasMaxPixels,
			'locale': locale,
			'virtualKeyboard': this.experimentalVK,
			'godotPoolSize': this.godotPoolSize,
			'focusCanvas': this.focusCanvas,
			'fullscreenOnFirstTap': this.fullscreenOnFirstTap,
			'embedFullscreen': this.embedFullscreen,
			'debugPort': this.debugPort,
			'onExecute': this.onExecute,
			'onTerminatePID': this.onTerminatePID,
			'onExit': function (p_code) {
				cleanup(); // We always need to call the cleanup callback to free memory.
				if (typeof (onExit) === 'function') {
					onExit(p_code);
				}
			},
			'onStartupProgress': this.onStartupProgress,
			'onPrintWarning': this.onPrintWarning,
			'onWebGLContextLost': this.onWebGLContextLost,
		};
	};
	return new Config(initConfig);
};
