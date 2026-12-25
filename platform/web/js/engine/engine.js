/**
 * Projects exported for the Web expose the :js:class:`Engine` class to the JavaScript environment, that allows
 * fine control over the engine's start-up process.
 *
 * This API is built in an asynchronous manner and requires basic understanding
 * of `Promises <https://developer.mozilla.org/en-US/docs/Web/JavaScript/Guide/Using_promises>`__.
 *
 * @module Engine
 * @header Web export JavaScript reference
 */
const Engine = (function () {
	const preloader = new Preloader();

	let loadPromise = null;
	let loadPath = '';
	let initPromise = null;
	let prefetchPromise = null;
	let prefetchFinished = false;
	let gluePromise = null;
	let glueUrl = '';
	let rendererChoice = null;
	// Why the previous load of this page asked for WebGL 2 (WebGPU was lost), once read.
	let lostReason = null;
	// Engine.probeWebGL2()'s answers, by power preference.
	const webglProbes = {};
	// The sessionStorage name under which a lost WebGPU device asks the next load for WebGL 2.
	const lostKey = () => `godot-webgpu-lost:${window.location.pathname}`;

	/**
	 * @classdesc The ``Engine`` class provides methods for loading and starting exported projects on the Web. For default export
	 * settings, this is already part of the exported HTML page. To understand practical use of the ``Engine`` class,
	 * see :ref:`Custom HTML page for Web export <doc_customizing_html5_shell>`.
	 *
	 * @description Create a new Engine instance with the given configuration.
	 *
	 * @global
	 * @constructor
	 * @param {?EngineConfig} initConfig The initial config for this instance.
	 */
	function Engine(initConfig) { // eslint-disable-line no-shadow
		this.config = new InternalConfig(initConfig);
		this.rtenv = null;
		this.shaderExtrasLoad = null;
	}

	/**
	 * Load the engine from the specified base path.
	 *
	 * @export
	 * @param {string} basePath Base path of the engine to load.
	 * @param {number=} [size=0] The file size if known.
	 * @return {!Promise} A Promise that resolves once the engine is loaded.
	 *
	 * @function Engine.load
	 */
	Engine.load = function (basePath, size) {
		// A different path is a different engine: the WebGL 2 build of a fallback export is loaded
		// after the WebGPU one was prefetched (or failed to start).
		if (loadPromise == null || loadPath !== basePath) {
			loadPath = basePath;
			const wasm = `${loadPath}.wasm`;
			const promise = preloader.loadPromise(wasm, size, true);
			loadPromise = promise;
			// A download that failed is forgotten, so the next load (a startGame() after a failed
			// prefetch()) fetches it again, with the usual retries.
			promise.then(function () {
				return preloader.bodyLoaded(wasm);
			}).catch(function () {
				if (loadPromise === promise) {
					loadPromise = null;
				}
			});
			preloader.animateProgress();
		}
		return loadPromise;
	};

	/**
	 * Unload the engine to free memory.
	 *
	 * This method will be called automatically depending on the configuration. See :js:attr:`unloadAfterInit`.
	 *
	 * @export
	 * @function Engine.unload
	 */
	Engine.unload = function () {
		loadPromise = null;
	};

	/**
	 * Safe Engine constructor, creates a new prototype for every new instance to avoid prototype pollution.
	 * @ignore
	 * @constructor
	 */
	function SafeEngine(initConfig) {
		const proto = /** @lends Engine.prototype */ {
			/**
			 * Initialize the engine instance. Optionally, pass the base path to the engine to load it,
			 * if it hasn't been loaded yet. See :js:meth:`Engine.load`.
			 *
			 * @export
			 * @param {string=} basePath Base path of the engine to load.
			 * @return {!Promise} A Promise that resolves once the engine is loaded and initialized.
			 */
			init: function (basePath) {
				if (initPromise) {
					return initPromise;
				}
				if (loadPromise == null || (basePath && loadPath !== basePath)) {
					if (!basePath) {
						initPromise = Promise.reject(new Error('A base path must be provided when calling `init` and the engine is not loaded.'));
						return initPromise;
					}
					Engine.load(basePath, this.config.fileSizes[`${basePath}.wasm`]);
				}
				const me = this;
				function doInit(promise) {
					// Care! Promise chaining is bogus with old emscripten versions.
					// This caused a regression with the Mono build (which uses an older emscripten version).
					// Make sure to test that when refactoring.
					return new Promise(function (resolve, reject) {
						// The WebGL 2 build of a fallback export brings its own glue, which replaces `Godot`.
						Promise.all([promise, Engine.loadGlue(me.config.glueScript)]).then(function (results) {
							const response = results[0];
							const cloned = new Response(response.clone().body, { 'headers': [['content-type', 'application/wasm']] });
							if (me.config.renderingDriver !== 'webgpu') {
								const probe = Engine.probeWebGL2(me.config.powerPreference);
								me.config.softwareWebGL = probe['software'];
								if (probe['software']) {
									// eslint-disable-next-line no-console
									console.info(`[Godot] WebGL 2 is drawn on the CPU (${probe['renderer']}): the "web_software_gl" feature tag is set.`);
								}
							}
							Godot(me.config.getModuleConfig(loadPath, cloned)).then(function (module) {
								const paths = me.config.persistentPaths;
								module['initFS'](paths).then(function (err) {
									me.rtenv = module;
									if (me.config.unloadAfterInit) {
										Engine.unload();
									}
									resolve();
								});
							});
						}, reject);
					});
				}
				preloader.setProgressFunc(this.config.onProgress);
				initPromise = doInit(loadPromise);
				return initPromise;
			},

			/**
			 * Load a file so it is available in the instance's file system once it runs. Must be called **before** starting the
			 * instance.
			 *
			 * If not provided, the ``path`` is derived from the URL of the loaded file.
			 *
			 * @param {string|!ArrayBuffer} file The file to preload.
			 *
			 * If a ``string`` the file will be loaded from that path.
			 *
			 * If an ``ArrayBuffer`` or a view on one, the buffer will used as the content of the file.
			 *
			 * @export
			 * @param {string=} path Path by which the file will be accessible. Required, if ``file`` is not a string.
			 * @return {!Promise} A Promise that resolves once the file is loaded.
			 */
			preloadFile: function (file, path) {
				const size = typeof (file) == 'string' ? this.config.fileSizes[file] : 0;
				return preloader.preload(file, path, size);
			},

			/**
			 * The rendering driver this instance runs: ``'webgpu'`` or ``'opengl3'`` (WebGL 2). With an
			 * export made with the "WebGPU with WebGL 2 fallback" renderer this is the choice the engine
			 * made, known once :js:meth:`prefetch <Engine.prototype.prefetch>` or
			 * :js:meth:`startGame <Engine.prototype.startGame>` has settled it (the ``godot-renderer``
			 * event on ``window`` announces it with the reason); before that it is the preferred driver.
			 *
			 * @export
			 * @return {string} The driver, as :js:attr:`renderingDriver`.
			 */
			getRenderingDriver: function () {
				return this.config.renderingDriver || 'opengl3';
			},

			/**
			 * Decide which build of the game to run, once. A fixed export (one renderer) has nothing to
			 * decide and only announces its renderer. A fallback export asks the browser for a WebGPU
			 * adapter, as it always did, and runs WebGPU on a hardware adapter with what the engine
			 * needs; with none (no ``navigator.gpu``, no adapter, a software "fallback" adapter, or too
			 * few limits), it switches to the WebGL 2 build. ``?godot_renderer=webgl`` or
			 * ``?godot_renderer=webgpu`` in the page's address forces either.
			 *
			 * @ignore
			 * @return {!Promise} Resolves when the renderer is chosen. Never rejects.
			 */
			chooseRenderer: function () {
				const config = this.config;
				if (config.rendererChosen) {
					return Promise.resolve();
				}
				const fallback = config.webglFallback;
				if (!fallback || config.renderingDriver !== 'webgpu') {
					config.rendererChosen = true;
					const reason = fallback ? 'this export runs WebGL 2 only' : 'this export is fixed to its renderer';
					if (config.renderingDriver === 'webgpu') {
						config.rendererReason = reason;
					} else {
						Engine.announceRenderer('opengl3', reason);
					}
					return Promise.resolve();
				}
				const forced = Engine.forcedRenderer();
				if (forced === 'webgl') {
					Engine.useWebGL(config, 'forced by ?godot_renderer=webgl');
					return Promise.resolve();
				}
				if (forced === 'webgpu') {
					config.rendererChosen = true;
					config.rendererReason = 'forced by ?godot_renderer=webgpu';
					return Promise.resolve();
				}
				// A lost device reloaded the page to get here: this one load runs WebGL 2.
				const lost = Engine.takeDeviceLoss();
				if (lost) {
					Engine.useWebGL(config, `WebGPU was lost (${lost}), so the page was reloaded once`);
					return Promise.resolve();
				}
				if (!rendererChoice) {
					rendererChoice = Engine.probeWebGPU(config.powerPreference);
				}
				return rendererChoice.then(function (probe) {
					if (config.rendererChosen) {
						return undefined;
					}
					if (!probe['ok']) {
						Engine.useWebGL(config, probe['reason']);
						return undefined;
					}
					// Said once the device exists: creating it can still fail (see startGame).
					const keep = () => {
						config.rendererChosen = true;
						config.rendererReason = probe['reason'];
					};
					if (typeof (config.onChooseRenderer) !== 'function') {
						keep();
						return undefined;
					}
					// The project may still prefer WebGL 2 for this machine.
					return new Promise(function (resolve) {
						resolve(config.onChooseRenderer(probe['adapter']));
					}).then(function (answer) {
						if (config.rendererChosen) {
							return;
						}
						if (answer === 'webgl') {
							Engine.useWebGL(config, 'onChooseRenderer chose it');
						} else {
							keep();
						}
					}, function (err) {
						console.warn(`Godot: onChooseRenderer failed (${err}); keeping WebGPU.`); // eslint-disable-line no-console
						keep();
					});
				});
			},

			/**
			 * Download the files :js:meth:`startGame <Engine.prototype.startGame>` will need, without
			 * starting anything: the engine's WebAssembly is fetched but not compiled, and no GPU device
			 * is created. A later ``startGame`` (on this or another instance) reuses every download,
			 * finished or still under way, and fetches nothing twice; its ``onProgress`` continues from
			 * what has already arrived. A file that fails here is fetched again by ``startGame``, with the
			 * usual retries.
			 *
			 * With the "WebGPU with WebGL 2 fallback" renderer the files are those of the renderer the browser
			 * can run: the WebGL 2 build of the engine instead of the WebGPU one, and no shader packs.
			 *
			 * The files are the engine (``<executable>.wasm``), the main pack, the baked shader pack
			 * (:js:attr:`shaderPack`) and
			 * the one texture pack of :js:attr:`texturePacks` this browser will load, chosen from the
			 * WebGPU adapter's features (the device the engine creates later enables every compression
			 * family its adapter has, so the choice is the same).
			 *
			 * The default HTML shell calls this while its start screen waits for the player
			 * (``html/start_button/preload``), except in the browser's Save-Data mode. It must run in
			 * the game's own page: browsers keep a separate HTTP cache for each site that embeds a page,
			 * so a parent page fetching the same files would not speed up a cross-origin iframe of the
			 * game.
			 *
			 * Calling it again returns the same promise, and replaces the progress callback (unless the
			 * prefetch has finished: the callback's last call comes before the promise resolves).
			 *
			 * @export
			 * @param {function(number, number)=} onProgress Called with the bytes downloaded so far and
			 *     the total, as :js:attr:`onProgress` is (a total of 0 means it is unknown).
			 * @return {!Promise<boolean>} Resolves once every download has finished: ``true`` when they
			 *     all arrived, ``false`` when one failed (``startGame`` then fetches it again). Never
			 *     rejects.
			 */
			prefetch: function (onProgress) {
				if (!prefetchFinished) {
					preloader.setPrefetchProgressFunc(onProgress || null);
				}
				if (prefetchPromise) {
					return prefetchPromise;
				}
				const config = this.config;
				function settle(promise, file) {
					return promise.then(function () {
						return true;
					}, function (err) {
						// eslint-disable-next-line no-console
						console.warn(`Godot: prefetching '${file}' failed (${err}); it will be downloaded again when the game starts.`);
						return false;
					});
				}
				// A fallback export decides between its WebGPU and WebGL 2 builds first: the engine, the
				// shader packs and the texture pack to fetch all depend on it.
				prefetchPromise = this.chooseRenderer().then(function () {
					const exe = config.loadExecutable || config.executable;
					const pack = config.mainPack || `${config.executable}.pck`;
					const sizes = config.fileSizes;
					const wasm = `${exe}.wasm`;
					const pending = [
						settle(Engine.load(exe, sizes[wasm]).then(function () {
							return preloader.bodyLoaded(wasm);
						}), wasm),
						settle(preloader.fetchFile(pack, sizes[pack]), pack),
					];
					if (config.glueScript) {
						pending.push(settle(Engine.loadGlue(config.glueScript), config.glueScript));
					}
					if (config.shaderPack) {
						pending.push(settle(preloader.fetchFile(config.shaderPack, sizes[config.shaderPack]), config.shaderPack));
					}
					if (config.texturePacks) {
						pending.push(Engine.chooseTexturePack(config.texturePacks, config.renderingDriver, config.powerPreference).then(function (texturePack) {
							return texturePack ? settle(preloader.fetchFile(texturePack, sizes[texturePack]), texturePack) : true;
						}));
					}
					return Promise.all(pending);
				}).then(function (results) {
					prefetchFinished = true;
					preloader.finishPrefetchProgress();
					return results.every(Boolean);
				});
				return prefetchPromise;
			},

			/**
			 * Start the engine instance using the given override configuration (if any).
			 * :js:meth:`startGame <Engine.prototype.startGame>` can be used in typical cases instead.
			 *
			 * This will initialize the instance if it is not initialized. For manual initialization, see :js:meth:`init <Engine.prototype.init>`.
			 * The engine must be loaded beforehand.
			 *
			 * Fails if a canvas cannot be found on the page, or not specified in the configuration.
			 *
			 * @export
			 * @param {?EngineConfig} override An optional configuration override.
			 * @return {!Promise} A Promise that resolves once the engine started.
			 */
			start: function (override) {
				this.config.update(override);
				const me = this;
				return me.init().then(function () {
					if (!me.rtenv) {
						return Promise.reject(new Error('The engine must be initialized before it can be started'));
					}

					// `callMain()` no longer runs the whole startup: the engine splits it
					// into steps that each return to the browser, so the page can paint the
					// loading progress between them (see platform/web/web_main.cpp). That
					// means callMain() returns long before the engine has actually started,
					// while this method's documented contract is to resolve once it *has*.
					// So resolve on the engine's terminal startup phase instead, and fall
					// back to the exit path so a failed startup rejects rather than hanging
					// forever on a promise nothing will ever settle.
					let startupSettle = null;
					const startupStarted = new Promise(function (resolve, reject) {
						startupSettle = { resolve: resolve, reject: reject };
					});

					let config = {};
					try {
						config = me.config.getGodotConfig(function () {
							me.rtenv = null;
							me.shaderExtrasLoad = null;
							if (startupSettle) {
								startupSettle.reject(new Error('The engine quit before it finished starting'));
								startupSettle = null;
							}
						});
					} catch (e) {
						return Promise.reject(e);
					}

					// The first shader that lives in the export's deferred extras starts their download.
					config['onShaderExtrasRequest'] = function () {
						if (me.config.shaderExtras && !me.shaderExtrasLoad) {
							me.loadShaderExtras(me.config.shaderExtras);
						}
					};

					const userStartupProgress = config['onStartupProgress'];
					config['onStartupProgress'] = function (name, durationMs) {
						if (typeof userStartupProgress === 'function') {
							userStartupProgress(name, durationMs);
						}
						if (name === 'Startup:First Frame' && startupSettle) {
							startupSettle.resolve();
							startupSettle = null;
						}
					};

					// Godot configuration.
					me.rtenv['initConfig'](config);

					// Preload GDExtension libraries.
					if (me.config.gdextensionLibs.length > 0 && !me.rtenv['loadDynamicLibrary']) {
						return Promise.reject(new Error('GDExtension libraries are not supported by this engine version. '
							+ 'Enable "Extensions Support" for your export preset and/or build your custom template with "dlink_enabled=yes".'));
					}
					return new Promise(function (resolve, reject) {
						for (const file of preloader.preloadedFiles) {
							me.rtenv['copyToFS'](file.path, file.buffer);
						}
						preloader.preloadedFiles.length = 0; // Clear memory
						preloader.releaseDownloads();

						function callMainAndResolve() {
							me.rtenv['callMain'](me.config.args);
							initPromise = null;
							me.installServiceWorker();
							startupStarted.then(resolve, reject);
						}

						if (me.config.renderingDriver === 'webgpu' && typeof window !== 'undefined') {
							// On WebGPU, callMain() runs the engine's first frame
							// synchronously -- including, on a cold shader cache,
							// potentially many seconds of main-thread SPIR-V -> WGSL
							// conversion for the frame's pipelines -- all
							// before this call returns control to JS. Dispatch an
							// event so a custom HTML shell can show a "please wait"
							// notice right at this point (see misc/dist/html/full-size.html
							// for the reference implementation), then yield two
							// animation frames before actually calling in: a single
							// rAF only guarantees running before the *next* paint,
							// not that a change made just now was already flushed to
							// the screen, so without this the shell's notice would be
							// queued but never actually painted until *after* the
							// long synchronous call -- defeating the point of it.
							window.dispatchEvent(new CustomEvent('godot-before-callmain'));
							requestAnimationFrame(function () {
								requestAnimationFrame(callMainAndResolve);
							});
						} else {
							callMainAndResolve();
						}
					});
				});
			},

			/**
			 * Start the game instance using the given configuration override (if any).
			 *
			 * This will initialize the instance if it is not initialized. For manual initialization, see :js:meth:`init <Engine.prototype.init>`.
			 *
			 * This will load the engine if it is not loaded, and preload the main pck.
			 *
			 * This method expects the initial config (or the override) to have both the :js:attr:`executable` and :js:attr:`mainPack`
			 * properties set (normally done by the editor during export).
			 *
			 * @export
			 * @param {?EngineConfig} override An optional configuration override.
			 * @return {!Promise} A Promise that resolves once the game started.
			 */
			startGame: function (override) {
				this.config.update(override);
				// Add main-pack argument.
				const exe = this.config.executable;
				const pack = this.config.mainPack || `${exe}.pck`;
				this.config.args = ['--main-pack', pack].concat(this.config.args);
				// Start and init with execName as loadPath if not inited.
				const me = this;

				// A fallback export settles WebGPU or WebGL 2 first (see chooseRenderer).
				return me.chooseRenderer().then(function () {
					if (me.config.webglFallback && me.config.renderingDriver !== 'webgpu' && !Features.isWebGLAvailable(2)) {
						return Promise.reject(new Error('Neither WebGPU nor WebGL 2 can run in this browser.\nTry a recent version of Chrome, Edge or Firefox, with hardware acceleration on.'));
					}
					// If WebGPU rendering is requested, pre-initialize a GPUDevice
					// before the WASM module starts (the C++ side expects it in
					// Module.preinitializedWebGPUDevice).
					// SPIR-V→WGSL conversion is handled by SPIRV-Cross, compiled directly
					// into the engine WASM — no separate translator module needed.
					let webgpuReady = Promise.resolve();
					if (me.config.renderingDriver === 'webgpu' && !me.config.preinitializedWebGPUDevice) {
						webgpuReady = Engine.requestWebGPUDevice(Engine.adapterOptions(me.config.powerPreference)).then(function (device) {
							me.config.preinitializedWebGPUDevice = device;
							// requestWebGPUDevice() already logs device loss to the
							// console unconditionally (see its own device.lost handler
							// below). The engine cannot recover a lost GPU device: the
							// embedder is told, and a fallback export then reloads into
							// its WebGL 2 build unless the callback returns false.
							device.lost.then(function (info) {
								let answer;
								if (typeof (me.config.onWebGPUDeviceLost) === 'function') {
									answer = me.config.onWebGPUDeviceLost(info.reason || 'unknown', info.message || '');
								}
								// "destroyed" is the page's own doing, at shutdown.
								if (answer !== false && info.reason !== 'destroyed') {
									Engine.reloadIntoWebGL(me.config, info.message || info.reason || 'unknown reason');
								}
							});
						}, function (err) {
							// A fallback export runs its WebGL 2 build when the device cannot be created.
							if (me.config.webglFallback) {
								Engine.useWebGL(me.config, `creating the WebGPU device failed (${err})`);
								return null;
							}
							return Promise.reject(err);
						});
					}
					// A threaded build may render from a worker (the "Separate" rendering thread
					// model), which needs WebGPU in workers; find out in parallel with the device.
					if (me.config.renderingDriver === 'webgpu' && window['crossOriginIsolated']) {
						webgpuReady = Promise.all([webgpuReady, Engine.probeWebGPUWorker(me.config.powerPreference).then(function (capable) {
							me.config.webgpuWorkerCapable = capable;
						})]);
					}

					return webgpuReady.then(function () {
						// WebGPU is what runs, now that its device exists.
						if (me.config.renderingDriver === 'webgpu' && me.config.rendererReason) {
							Engine.announceRenderer('webgpu', me.config.rendererReason);
							me.config.rendererReason = '';
						}
						// The WebGL 2 build of a fallback export is a build of its own.
						const loadExe = me.config.loadExecutable || exe;
						// The baked shader pack, when the export produced one, is fetched
						// alongside the main pack: the engine looks for
						// `<main pack>.shaders.pck` next to it at startup and mounts it.
						const pending = [me.init(loadExe), me.preloadFile(pack, pack)];
						if (me.config.shaderPack) {
							pending.push(me.preloadFile(me.config.shaderPack, me.config.shaderPack));
						}
						// Only the texture pack this device samples, under the one name the
						// engine mounts beside the main pack (ProjectSettings::_setup).
						const texturePack = Engine.pickTexturePack(me.config.texturePacks, me.config.preinitializedWebGPUDevice, me.config.powerPreference);
						if (texturePack) {
							pending.push(me.preloadFile(texturePack, `${pack.replace(/\.pck$/, '')}.textures.pck`));
						}
						return Promise.all(pending).then(function () {
							const started = me.start.apply(me);
							// The shader extras are not fetched here: the engine asks for them
							// (onShaderExtrasRequest, below) the first time a shader in them is used.
							return started;
						});
					});
				});
			},

			/**
			 * Fetch the export's shader cache extras in the background and hand them to the
			 * engine, which reads them on its next shader cache miss. The engine calls this itself
			 * (through ``onShaderExtrasRequest``) the first time a shader the export deferred to the
			 * extras is asked for, so a game that never draws one never downloads them; a shell
			 * may call it earlier to warm them up. It fetches once per instance: a second call
			 * returns the first call's promise. The engine must be initialized.
			 *
			 * @param {string} url The extras file (``<name>.shaders_extra.bin``).
			 * @return {!Promise} Resolves when the extras are in place, or could not be loaded.
			 */
			loadShaderExtras: function (url) {
				const me = this;
				if (me.shaderExtrasLoad) {
					return me.shaderExtrasLoad;
				}
				function download() {
					// Low priority where the browser supports it, so the extras never compete
					// with what the game itself is loading.
					const init = (typeof Request !== 'undefined' && 'priority' in Request.prototype) ? { priority: 'low' } : {};
					return fetch(url, init).then(function (response) {
						if (!response.ok) {
							throw new Error(`HTTP ${response.status}`);
						}
						return response.arrayBuffer();
					});
				}
				// A prefetch() may have it already, or under way; if that download fails, fetch it here.
				const prefetched = preloader.takeDownload(url);
				const buffered = prefetched ? prefetched.catch(download) : download();
				me.shaderExtrasLoad = buffered.then(function (buffer) {
					if (!me.rtenv) {
						return; // The game quit meanwhile.
					}
					// One synchronous write, so the engine never sees a partial file.
					// Must match ShaderRD::set_shader_cache_extras_path() in
					// renderer_compositor_rd.cpp.
					me.rtenv['copyToFS']('/godot_shader_cache_extras.bin', buffer);
				}).catch(function (err) {
					// eslint-disable-next-line no-console
					console.warn(`Godot: the shader extras could not be loaded (${err}); the shaders they hold will compile when first used.`);
					// An empty archive, so the engine stops waiting for them (ShaderRD::enable_group_when_available()).
					if (me.rtenv) {
						me.rtenv['copyToFS']('/godot_shader_cache_extras.bin', new Uint8Array([71, 68, 83, 88, 1, 0, 0, 0, 0, 0, 0, 0]).buffer);
					}
				});
				return me.shaderExtrasLoad;
			},

			/**
			 * Create a file at the specified ``path`` with the passed as ``buffer`` in the instance's file system.
			 *
			 * @export
			 * @param {string} path The location where the file will be created.
			 * @param {!ArrayBuffer} buffer The content of the file.
			 */
			copyToFS: function (path, buffer) {
				if (this.rtenv == null) {
					throw new Error('Engine must be inited before copying files');
				}
				this.rtenv['copyToFS'](path, buffer);
			},

			/**
			 * Request that the current instance quit.
			 *
			 * This is akin the user pressing the close button in the window manager, and will
			 * have no effect if the engine has crashed, or is stuck in a loop.
			 *
			 * @export
			 */
			requestQuit: function () {
				if (this.rtenv) {
					this.rtenv['request_quit']();
				}
			},

			/**
			 * Forcibly exit the current instance.
			 *
			 * This is akin to terminating the process on a regular OS, and *may* be able to terminate
			 * the engine and free resources even if the engine has crashed, or is stuck in a loop.
			 *
			 * @export
			 */
			forceQuit: function () {
				if (this.rtenv) {
					this.rtenv['force_quit']();
				}
			},

			/**
			 * Editor-Only.
			 *
			 * Adds a new EditorDebuggerSession connected via the given port.
			 *
			 * @export
			 * @param {!MessagePort} port The port used for the debugger session.
			 */
			addDebuggerSession: function (port) {
				if (this.rtenv) {
					this.rtenv['add_debugger_session'](port);
				}
			},

			/**
			 * Install the progressive-web app service worker.
			 *
			 * @export
			 * @return {!Promise} The service worker registration promise.
			 */
			installServiceWorker: function () {
				if (this.config.serviceWorker && 'serviceWorker' in navigator) {
					try {
						return navigator.serviceWorker.register(this.config.serviceWorker);
					} catch (e) {
						return Promise.reject(e);
					}
				}
				return Promise.resolve();
			},
		};

		Engine.prototype = proto;
		return new Engine(initConfig);
	}

	/**
	 * The renderer a page's address forces on a fallback export (``?godot_renderer=webgl`` or
	 * ``=webgpu``), or an empty string.
	 *
	 * @ignore
	 * @return {string}
	 */
	Engine.forcedRenderer = function () {
		try {
			const value = new URLSearchParams(window.location.search).get('godot_renderer');
			return (value === 'webgl' || value === 'webgpu') ? value : '';
		} catch (e) {
			return '';
		}
	};

	/**
	 * Whether this browser can run the WebGPU build of a fallback export, and why or why not.
	 * It can with a hardware adapter that has the limits the engine's driver relies on; a software
	 * "fallback" adapter is slower than WebGL 2 on the same machine and runs the Mobile renderer, so
	 * it does not count.
	 *
	 * @ignore
	 * @param {string=} powerPreference See :js:attr:`powerPreference`.
	 * @return {!Promise<!Object>} ``{ok: boolean, reason: string}``, plus ``adapter`` (what
	 *     :js:attr:`onChooseRenderer` is given) when ``ok``. Never rejects.
	 */
	Engine.probeWebGPU = function (powerPreference) {
		if (typeof navigator === 'undefined' || !navigator.gpu) {
			return Promise.resolve({ 'ok': false, 'reason': 'this browser has no WebGPU (navigator.gpu is missing)' });
		}
		return navigator.gpu.requestAdapter(Engine.adapterOptions(powerPreference)).then(function (adapter) {
			if (!adapter) {
				return { 'ok': false, 'reason': 'WebGPU found no adapter' };
			}
			const info = adapter['info'] || {};
			const name = `${info['vendor'] || 'unknown vendor'} ${info['architecture'] || info['description'] || ''}`.trim();
			if (adapter['isFallbackAdapter'] || info['isFallbackAdapter']) {
				return { 'ok': false, 'reason': `the WebGPU adapter is a software fallback (${name})` };
			}
			// What the driver cannot do without: set 3 of four bind groups carries the push constants.
			const needs = { 'maxBindGroups': 4 };
			const limits = adapter.limits || {};
			for (const key of Object.keys(needs)) {
				if (limits[key] !== undefined && limits[key] < needs[key]) {
					return { 'ok': false, 'reason': `the WebGPU adapter's ${key} is ${limits[key]}, the engine needs ${needs[key]}` };
				}
			}
			return {
				'ok': true,
				'reason': `a WebGPU hardware adapter was found (${name})`,
				'adapter': {
					'vendor': info['vendor'] || '',
					'architecture': info['architecture'] || '',
					'device': info['device'] || '',
					'description': info['description'] || '',
					'features': Array.from(adapter.features || []),
					'limits': limits,
				},
			};
		}, function (err) {
			return { 'ok': false, 'reason': `requesting a WebGPU adapter failed (${err})` };
		});
	};

	/**
	 * The ``GPURequestAdapterOptions`` for a :js:attr:`powerPreference`.
	 *
	 * @ignore
	 * @param {string=} powerPreference ``'high-performance'`` (also when missing), ``'low-power'`` or ``'default'``.
	 * @return {!GPURequestAdapterOptions}
	 */
	Engine.adapterOptions = function (powerPreference) {
		if (powerPreference === 'default') {
			return /** @type {!GPURequestAdapterOptions} */ ({});
		}
		return /** @type {!GPURequestAdapterOptions} */ ({ powerPreference: powerPreference || 'high-performance' });
	};

	/**
	 * What a WebGL 2 context here is: asked once per page on a context that is then released.
	 * ``software`` is true when the browser would draw it on the CPU: it refuses a context that
	 * asks for no major performance caveat, or the renderer it names is a software rasteriser.
	 *
	 * @ignore
	 * @param {string=} powerPreference See :js:attr:`powerPreference`.
	 * @return {!Object} ``{software: boolean, renderer: string, bc: boolean, mobile: boolean}``.
	 */
	Engine.probeWebGL2 = function (powerPreference) {
		const preference = powerPreference || 'high-performance';
		if (webglProbes[preference]) {
			return webglProbes[preference];
		}
		const result = { 'software': false, 'renderer': '', 'bc': false, 'mobile': false };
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
			// The families the engine will find on its own context (drivers/gles3 config.cpp).
			result['s3tc'] = !!gl.getExtension('WEBGL_compressed_texture_s3tc');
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
	};

	/**
	 * Reload the page once into the WebGL 2 build, after a fallback export lost its WebGPU device.
	 * The next load reads why from ``sessionStorage`` and forgets it, so a later reload tries
	 * WebGPU again; where the storage is unavailable the page is left as it is.
	 *
	 * @ignore
	 * @param {?} config The instance's configuration.
	 * @param {string} reason What the browser said.
	 */
	Engine.reloadIntoWebGL = function (config, reason) {
		if (!config.webglFallback || Engine.forcedRenderer() === 'webgpu') {
			return;
		}
		try {
			window.sessionStorage.setItem(lostKey(), reason);
		} catch (e) {
			return;
		}
		console.warn('[Godot] WebGPU was lost: reloading the page with WebGL 2.'); // eslint-disable-line no-console
		// A moment for saved files to reach IndexedDB.
		window.setTimeout(function () {
			window.location.reload();
		}, 1000);
	};

	/**
	 * Why this load must run WebGL 2 (see :js:meth:`reloadIntoWebGL`), or an empty string.
	 *
	 * @ignore
	 * @return {string}
	 */
	Engine.takeDeviceLoss = function () {
		if (lostReason === null) {
			try {
				lostReason = window.sessionStorage.getItem(lostKey()) || '';
				window.sessionStorage.removeItem(lostKey());
			} catch (e) {
				lostReason = '';
			}
		}
		return /** @type {string} */ (lostReason);
	};

	/**
	 * Run the WebGL 2 build of a fallback export: the engine, its glue and the Compatibility
	 * command line replace the WebGPU build's, and no shader pack is fetched.
	 *
	 * @ignore
	 * @param {?} config The instance's configuration.
	 * @param {string} reason Why WebGPU is not used, for the console line.
	 */
	Engine.useWebGL = function (config, reason) {
		const fallback = config.webglFallback;
		config.renderingDriver = 'opengl3';
		config.rendererChosen = true;
		config.loadExecutable = fallback['executable'];
		config.glueScript = fallback['glue'];
		config.args = config.args.concat(fallback['args'] || []);
		config.shaderPack = null;
		config.shaderExtras = null;
		config.preinitializedWebGPUDevice = null;
		config.webgpuWorkerCapable = false;
		Engine.announceRenderer('opengl3', reason);
	};

	/**
	 * Say which renderer runs: one console line, and a ``godot-renderer`` event on ``window`` for
	 * custom shells.
	 *
	 * @ignore
	 * @param {string} driver ``'webgpu'`` or ``'opengl3'``.
	 * @param {string} reason Why.
	 */
	Engine.announceRenderer = function (driver, reason) {
		const name = driver === 'webgpu' ? 'WebGPU' : 'WebGL 2 (Compatibility)';
		console.info(`[Godot] Renderer: ${name}, because ${reason}.`); // eslint-disable-line no-console
		if (typeof window !== 'undefined' && typeof CustomEvent !== 'undefined') {
			window.dispatchEvent(new CustomEvent('godot-renderer', { detail: { driver: driver, reason: reason } }));
		}
	};

	/**
	 * Load the JavaScript glue of the WebGL 2 build of a fallback export (it defines ``Godot``
	 * again, for that build), once.
	 *
	 * @ignore
	 * @param {?string} url The glue's address, or null for the build the page came with.
	 * @return {!Promise} Resolves when the script has run.
	 */
	Engine.loadGlue = function (url) {
		if (!url) {
			return Promise.resolve();
		}
		if (gluePromise && glueUrl === url) {
			return gluePromise;
		}
		glueUrl = url;
		gluePromise = new Promise(function (resolve, reject) {
			const script = /** @type {!HTMLScriptElement} */ (document.createElement('script'));
			script.src = url;
			script.onload = function () {
				resolve();
			};
			script.onerror = function () {
				gluePromise = null;
				reject(new Error(`Could not load ${url}`));
			};
			document.head.appendChild(script);
		});
		return gluePromise;
	};

	/**
	 * Choose which of an export's per-family texture packs this device should load.
	 *
	 * Mirrors the engine's own choice (ResourceFormatImporter picks the first
	 * variant the device supports, and the importer lists BC before ETC2/ASTC).
	 *
	 * The pack that leaves the engine the fewest bytes to decompress on the CPU wins, counted from
	 * ``texturePacks.bytes``, what the export says each format in the packs would take decompressed: a
	 * device with S3TC but no BPTC gets the ETC2/ASTC pack when it can sample that one and the game has
	 * enough high quality textures. BC wins a tie, and a device that samples no family at all gets BC.
	 * Without ``bytes``, BC wins unless the device has no S3TC and samples ETC2 or ASTC.
	 *
	 * Before the engine starts, pass the ``GPUAdapter`` instead: the device the engine creates
	 * enables every compression family its adapter has, so the choice is the same.
	 *
	 * @param {?Object} texturePacks ``{bc, etc2_astc, bytes}``, from the export (:js:attr:`texturePacks`).
	 * @param {?(!GPUDevice|!GPUAdapter)} device The WebGPU device or adapter, or null under WebGL.
	 * @param {string=} powerPreference See :js:attr:`powerPreference` (which GPU is asked under WebGL).
	 * @return {?string} The pack to fetch, or null when the export has none.
	 *
	 * @function Engine.pickTexturePack
	 */
	Engine.pickTexturePack = function (texturePacks, device, powerPreference) {
		if (!texturePacks) {
			return null;
		}
		const has = {};
		if (device) {
			const bc = device.features.has('texture-compression-bc');
			has['s3tc'] = bc;
			has['bptc'] = bc;
			has['etc2'] = device.features.has('texture-compression-etc2');
			has['astc'] = device.features.has('texture-compression-astc');
			// WebGPU has no HDR ASTC.
			has['astc_hdr'] = false;
		} else {
			// WebGL (Compatibility renderer): the probe's context answered.
			const probe = Engine.probeWebGL2(powerPreference);
			['s3tc', 'bptc', 'etc2', 'astc', 'astc_hdr'].forEach(function (family) {
				has[family] = probe[family];
			});
		}
		const bytes = texturePacks['bytes'];
		let mobile = !has['s3tc'] && (has['etc2'] || has['astc']);
		if (bytes && (has['s3tc'] || has['bptc'] || has['etc2'] || has['astc'])) {
			const missing = function (families) {
				return families.reduce(function (sum, family) {
					return sum + (has[family] ? 0 : (bytes[family] || 0));
				}, 0);
			};
			mobile = missing(['etc2', 'astc', 'astc_hdr']) < missing(['s3tc', 'bptc']);
		}
		if (mobile && texturePacks['etc2_astc']) {
			return texturePacks['etc2_astc'];
		}
		return texturePacks['bc'] || texturePacks['etc2_astc'] || null;
	};

	/**
	 * The texture pack this browser will load, chosen before any GPU device exists: from the WebGPU
	 * adapter (the one ``requestWebGPUDevice`` would use) under WebGPU, from a throwaway WebGL
	 * context otherwise.
	 *
	 * @ignore
	 * @param {?Object} texturePacks ``{bc, etc2_astc}`` file names, from the export.
	 * @param {string} renderingDriver ``'webgpu'`` or ``'opengl3'``.
	 * @param {string=} powerPreference See :js:attr:`powerPreference`.
	 * @return {!Promise<?string>} The pack, or null when there is none or no adapter.
	 */
	Engine.chooseTexturePack = function (texturePacks, renderingDriver, powerPreference) {
		if (!texturePacks) {
			return Promise.resolve(null);
		}
		if (renderingDriver !== 'webgpu') {
			return Promise.resolve(Engine.pickTexturePack(texturePacks, null, powerPreference));
		}
		if (typeof navigator === 'undefined' || !navigator.gpu) {
			return Promise.resolve(null);
		}
		return navigator.gpu.requestAdapter(Engine.adapterOptions(powerPreference)).then(function (adapter) {
			return adapter ? Engine.pickTexturePack(texturePacks, adapter) : null;
		}, function () {
			return null;
		});
	};

	/**
	 * Request a WebGPU device from the browser. Returns a Promise that resolves
	 * to a ``GPUDevice``, or rejects if WebGPU is not available.
	 *
	 * This is called automatically by :js:meth:`startGame <Engine.prototype.startGame>`
	 * when ``renderingDriver`` is ``'webgpu'``.
	 *
	 * @param {!GPURequestAdapterOptions=} adapterOptions Optional ``GPURequestAdapterOptions``.
	 * @param {!GPUDeviceDescriptor=} deviceDescriptor Optional ``GPUDeviceDescriptor``.
	 * @returns {!Promise<!GPUDevice>} A promise resolving to the GPU device.
	 *
	 * @function Engine.requestWebGPUDevice
	 */
	Engine.requestWebGPUDevice = function (adapterOptions, deviceDescriptor) {
		if (typeof navigator === 'undefined' || !navigator.gpu) {
			return Promise.reject(new Error(
				'WebGPU is not supported in this browser.\n'
				+ 'Try using a recent version of Chrome, Edge, or Firefox.'
			));
		}
		return navigator.gpu.requestAdapter(adapterOptions || {
			powerPreference: 'high-performance',
		}).then(function (adapter) {
			if (!adapter) {
				return Promise.reject(new Error(
					'WebGPU adapter not found. Your GPU may not support WebGPU.'
				));
			}
			const desc = /** @type {!GPUDeviceDescriptor} */ (deviceDescriptor || {
				requiredFeatures: [],
			});
			// Request timestamp-query if available.
			if (adapter.features.has('timestamp-query')) {
				desc.requiredFeatures = (desc.requiredFeatures || []).concat(['timestamp-query']);
			}
			// Request optional texture format tiers used by Godot (r16snorm, rg16snorm, etc.).
			const optionalFeatures = [
				'readonly-and-readwrite-storage-textures',
				'texture-formats-tier1',
				'texture-formats-tier2',
				'float32-filterable',
				'float32-blendable',
				'rg11b10ufloat-renderable',
				'clip-distances',
				'dual-source-blending',
				// Combined depth+stencil with a 32-bit float depth channel --
				// WebGPU requires this optional feature enabled before a texture
				// in this format can be created at all; found missing once
				// Forward+ (Clustered) got far enough to try creating one — see
				// webgpu_notes/TASKS.md Task 9.5.
				'depth32float-stencil8',
				// Forward+ (Clustered) renderer's light-culling shaders use
				// GL_KHR_shader_subgroup_* — see webgpu_notes/TASKS.md Task 9.1/9.2.
				'subgroups',
				// Texture compression families — without these, Godot's DXT5/ETC2/ASTC
				// assets get decompressed on the CPU to RGBA8, which triggers a warning
				// and wastes VRAM. The driver only reports the formats as supported
				// when the corresponding feature is actually enabled here.
				'texture-compression-bc',
				'texture-compression-etc2',
				'texture-compression-astc',
				// Single native call instead of looping per-draw for indirect draw
				// batches -- see command_render_draw_indirect()/
				// command_render_draw_indexed_indirect() in the WebGPU driver.
				'multi-draw-indirect',
				// Lets a pipeline clamp depth instead of clipping
				// (PipelineRasterizationState::enable_depth_clamp), which the
				// Forward+ cluster builder relies on for geometry crossing the
				// near or far plane.
				'depth-clip-control',
			];
			for (let i = 0; i < optionalFeatures.length; i++) {
				if (adapter.features.has(optionalFeatures[i])) {
					desc.requiredFeatures = (desc.requiredFeatures || []).concat([optionalFeatures[i]]);
				}
			}
			// Request higher limits that Godot's renderer needs.
			// The adapter may support more than the default; request what it offers.
			const adapterLimits = adapter.limits || {};
			desc.requiredLimits ||= {};
			const limitsToMax = [
				'maxStorageBuffersPerShaderStage',
				'maxStorageBufferBindingSize',
				'maxBufferSize',
				'maxUniformBufferBindingSize',
				'maxUniformBuffersPerShaderStage',
				'maxSampledTexturesPerShaderStage',
				'maxSamplersPerShaderStage',
				'maxColorAttachments',
				'maxBindGroups',
				// Found missing via a real Forward+ (Clustered) live run: the
				// screen-space effects downsample pass needs 5 storage textures
				// in one compute stage (default limit is 4), and several compute
				// shaders dispatch workgroups larger than the default 256-invocation
				// limit. See webgpu_notes/TASKS.md Task 9.5 Round 5.
				'maxStorageTexturesPerShaderStage',
				'maxComputeInvocationsPerWorkgroup',
				'maxComputeWorkgroupSizeX',
				'maxComputeWorkgroupSizeY',
				'maxComputeWorkgroupSizeZ',
				'maxComputeWorkgroupStorageSize',
				// Default (16) is only enough for the engine's own built-in interstage data on
				// Forward+/Forward Mobile (base_varying_index = 15 in
				// scene_shader_forward_clustered.cpp / scene_shader_forward_mobile.cpp) --
				// leaving effectively nothing for a material's own `varying`s. Most adapters
				// report a much higher maximum; request it.
				'maxInterStageShaderVariables',
				'maxInterStageShaderComponents',
				// Defaults of 8192 (2D) and 256 layers are below what Godot's own
				// settings can ask for: a 16384 shadow atlas, a large viewport, a
				// texture array with more layers.
				'maxTextureDimension1D',
				'maxTextureDimension2D',
				'maxTextureDimension3D',
				'maxTextureArrayLayers',
				// Forward+'s color pass writes several attachments at once.
				'maxColorAttachmentBytesPerSample',
			];
			for (let li = 0; li < limitsToMax.length; li++) {
				const key = limitsToMax[li];
				if (adapterLimits[key] !== undefined) {
					desc.requiredLimits[key] = adapterLimits[key];
				}
			}
			return adapter.requestDevice(desc).then(function (device) {
				// Monitor device loss (non-blocking — just log).
				device.lost.then(function (info) {
					const reason = info.reason || 'unknown';
					const msg = info.message || '';
					console.error(`[Godot] WebGPU device lost (reason: ${reason}): ${msg}`); // eslint-disable-line no-console
					// Flip a global flag the C++ driver polls (see
					// RenderingDeviceDriverWebGPU::_check_device_lost()) so it
					// stops issuing WebGPU calls against a dead device instead
					// of spamming a rejected-promise error every frame forever.
					window['GODOT_WEBGPU_DEVICE_LOST'] = true;
				});
				device.addEventListener('uncapturederror', function (event) {
					// Include the full error message — `event.error` alone only
					// serializes to the constructor name ("GPUValidationError"),
					// hiding the detail. `.message` contains the Dawn error text.
					const errorEvent = /** @type {!GPUUncapturedErrorEvent} */ (event);
					const err = errorEvent.error;
					const kind = (err && err.constructor && err.constructor.name) || 'UnknownError';
					const msg = (err && err.message) ? err.message : String(err);
					console.error(`[Godot] WebGPU uncaptured error: ${kind}: ${msg}`); // eslint-disable-line no-console
				});
				return device;
			});
		});
	};

	/**
	 * Whether a worker in this browser can render with WebGPU on an OffscreenCanvas, which the
	 * engine's "Separate" rendering thread model needs (it is reported to the engine as the
	 * ``webgpu_render_thread`` feature; the engine falls back to the "Safe" model without it).
	 *
	 * @ignore
	 * @param {string=} powerPreference See :js:attr:`powerPreference`.
	 * @return {!Promise<boolean>} Resolves to ``false`` wherever the question cannot be answered.
	 */
	Engine.probeWebGPUWorker = function (powerPreference) {
		if (typeof Worker === 'undefined' || typeof OffscreenCanvas === 'undefined' || !navigator.gpu) {
			return Promise.resolve(false);
		}
		return new Promise(function (resolve) {
			const source = 'self.onmessage = async function () {'
				+ ' let capable = false;'
				+ ' try {'
				+ `  capable = !!(self.navigator.gpu && await self.navigator.gpu.requestAdapter(${JSON.stringify(Engine.adapterOptions(powerPreference))}))`
				+ '   && !!new OffscreenCanvas(1, 1).getContext("webgpu");'
				+ ' } catch (e) { capable = false; }'
				+ ' self.postMessage(capable);'
				+ '};';
			let url = null;
			let worker = null;
			const done = function (capable) {
				if (worker) {
					worker.terminate();
					worker = null;
				}
				if (url) {
					URL.revokeObjectURL(url);
					url = null;
				}
				resolve(capable);
			};
			try {
				const blobUrl = URL.createObjectURL(new Blob([source], { 'type': 'text/javascript' }));
				url = blobUrl;
				worker = new Worker(blobUrl);
				worker.onmessage = function (event) {
					done(!!event.data);
				};
				worker.onerror = function () {
					done(false);
				};
				worker.postMessage(0);
				setTimeout(function () {
					done(false);
				}, 3000);
			} catch (e) {
				done(false);
			}
		});
	};

	// Closure compiler exported static methods.
	SafeEngine['load'] = Engine.load;
	SafeEngine['unload'] = Engine.unload;
	SafeEngine['requestWebGPUDevice'] = Engine.requestWebGPUDevice;
	SafeEngine['pickTexturePack'] = Engine.pickTexturePack;

	// Feature-detection utilities.
	SafeEngine['isWebGLAvailable'] = Features.isWebGLAvailable;
	SafeEngine['isFetchAvailable'] = Features.isFetchAvailable;
	SafeEngine['isSecureContext'] = Features.isSecureContext;
	SafeEngine['isCrossOriginIsolated'] = Features.isCrossOriginIsolated;
	SafeEngine['isSharedArrayBufferAvailable'] = Features.isSharedArrayBufferAvailable;
	SafeEngine['isAudioWorkletAvailable'] = Features.isAudioWorkletAvailable;
	SafeEngine['getMissingFeatures'] = Features.getMissingFeatures;

	return SafeEngine;
}());
if (typeof window !== 'undefined') {
	window['Engine'] = Engine;
}
