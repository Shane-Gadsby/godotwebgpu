/**************************************************************************/
/*  library_godot_os.js                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

const IDHandler = {
	$IDHandler: {
		_last_id: 0,
		_references: {},

		get: function (p_id) {
			return IDHandler._references[p_id];
		},

		add: function (p_data) {
			const id = ++IDHandler._last_id;
			IDHandler._references[id] = p_data;
			return id;
		},

		remove: function (p_id) {
			delete IDHandler._references[p_id];
		},
	},
};

autoAddDeps(IDHandler, '$IDHandler');
mergeInto(LibraryManager.library, IDHandler);

const GodotConfig = {
	$GodotConfig__postset: 'Module["initConfig"] = GodotConfig.init_config;',
	$GodotConfig__deps: ['$GodotRuntime'],
	$GodotConfig: {
		canvas: null,
		locale: 'en',
		canvas_resize_policy: 2, // Adaptive
		canvas_max_pixel_ratio: 0, // html/canvas_max_pixel_ratio and canvas_max_pixels: 0 none, -1 the renderer's default.
		canvas_max_pixels: 0,
		virtual_keyboard: false,
		fullscreen_on_first_tap: false,
		embed_fullscreen: null, // { enabled, allowedOrigins }, html/embed_fullscreen/*.
		godot_pool_size: 4,
		debug_port: null,
		on_execute: null,
		on_terminate_pid: null,
		on_exit: null,
		on_startup_progress: null,
		on_print_warning: null,
		on_shader_extras_request: null,
		on_webgl_context_lost: null,
		pid: 0,

		init_config: function (p_opts) {
			GodotConfig.canvas_resize_policy = p_opts['canvasResizePolicy'];
			GodotConfig.canvas_max_pixel_ratio = p_opts['canvasMaxPixelRatio'] || 0;
			GodotConfig.canvas_max_pixels = p_opts['canvasMaxPixels'] || 0;
			GodotConfig.canvas = p_opts['canvas'];
			GodotConfig.locale = p_opts['locale'] || GodotConfig.locale;
			GodotConfig.virtual_keyboard = p_opts['virtualKeyboard'];
			GodotConfig.fullscreen_on_first_tap = !!p_opts['fullscreenOnFirstTap'];
			GodotConfig.embed_fullscreen = p_opts['embedFullscreen'] || null;
			GodotConfig.godot_pool_size = p_opts['godotPoolSize'];
			GodotConfig.debug_port = p_opts['debugPort'];
			GodotConfig.pid = p_opts['pid'];
			GodotConfig.on_execute = p_opts['onExecute'];
			GodotConfig.on_terminate_pid = p_opts['onTerminatePID'];
			GodotConfig.on_exit = p_opts['onExit'];
			GodotConfig.on_startup_progress = p_opts['onStartupProgress'];
			GodotConfig.on_print_warning = p_opts['onPrintWarning'];
			GodotConfig.on_shader_extras_request = p_opts['onShaderExtrasRequest'];
			GodotConfig.on_webgl_context_lost = p_opts['onWebGLContextLost'];
			if (p_opts['focusCanvas']) {
				GodotConfig.canvas.focus();
			}
		},

		locate_file: function (file) {
			return Module['locateFile'](file);
		},

		clear: function () {
			GodotConfig.canvas = null;
			GodotConfig.locale = 'en';
			GodotConfig.canvas_resize_policy = 2;
			GodotConfig.canvas_max_pixel_ratio = 0;
			GodotConfig.canvas_max_pixels = 0;
			GodotConfig.virtual_keyboard = false;
			GodotConfig.fullscreen_on_first_tap = false;
			GodotConfig.embed_fullscreen = null;
			GodotConfig.debug_port = null;
			GodotConfig.on_execute = null;
			GodotConfig.on_exit = null;
			GodotConfig.on_startup_progress = null;
			GodotConfig.on_print_warning = null;
			GodotConfig.on_shader_extras_request = null;
			GodotConfig.on_webgl_context_lost = null;
		},
	},

	godot_js_config_pid_get__proxy: 'sync',
	godot_js_config_pid_get__sig: 'i',
	godot_js_config_pid_get: function () {
		return GodotConfig.pid;
	},

	godot_js_config_canvas_id_get__proxy: 'sync',
	godot_js_config_canvas_id_get__sig: 'vii',
	godot_js_config_canvas_id_get: function (p_ptr, p_ptr_max) {
		GodotRuntime.stringToHeap(`#${GodotConfig.canvas.id}`, p_ptr, p_ptr_max);
	},

	godot_js_config_locale_get__proxy: 'sync',
	godot_js_config_locale_get__sig: 'vii',
	godot_js_config_locale_get: function (p_ptr, p_ptr_max) {
		GodotRuntime.stringToHeap(GodotConfig.locale, p_ptr, p_ptr_max);
	},
};

autoAddDeps(GodotConfig, '$GodotConfig');
mergeInto(LibraryManager.library, GodotConfig);

const GodotFS = {
	$GodotFS__deps: ['$FS', '$IDBFS', '$MEMFS', '$GodotRuntime'],
	$GodotFS__postset: [
		'Module["initFS"] = GodotFS.init;',
		'Module["copyToFS"] = GodotFS.copy_to_fs;',
	].join(''),
	$GodotFS: {
		// ERRNO_CODES works every odd version of emscripten, but this will break too eventually.
		ENOENT: 44,
		_idbfs: false,
		_syncing: false,
		_mount_points: [],
		// Address of an int32 in the heap that the engine's `res://` miss cache watches (see FileAccessMissCache).
		_change_counter: 0,

		note_change: function () {
			if (GodotFS._change_counter) {
				GodotRuntime.setHeapValue(GodotFS._change_counter, GodotRuntime.getHeapValue(GodotFS._change_counter, 'i32') + 1, 'i32');
			}
		},

		is_persistent: function () {
			return GodotFS._idbfs ? 1 : 0;
		},

		// Initialize godot file system, setting up persistent paths.
		// Returns a promise that resolves when the FS is ready.
		// We keep track of mount_points, so that we can properly close the IDBFS
		// since emscripten is not doing it by itself. (emscripten GH#12516).
		init: function (persistentPaths) {
			GodotFS._idbfs = false;
			if (!Array.isArray(persistentPaths)) {
				return Promise.reject(new Error('Persistent paths must be an array'));
			}
			if (!persistentPaths.length) {
				return Promise.resolve();
			}
			GodotFS._mount_points = persistentPaths.slice();

			function createRecursive(dir) {
				try {
					FS.stat(dir);
				} catch (e) {
					if (e.errno !== GodotFS.ENOENT) {
						// Let mkdirTree throw in case, we cannot trust the above check.
						GodotRuntime.error(e);
					}
					FS.mkdirTree(dir);
				}
			}

			GodotFS._mount_points.forEach(function (path) {
				createRecursive(path);
				FS.mount(IDBFS, {}, path);
			});
			return new Promise(function (resolve, reject) {
				FS.syncfs(true, function (err) {
					if (err) {
						GodotFS._mount_points = [];
						GodotFS._idbfs = false;
						GodotRuntime.print(`IndexedDB not available: ${err.message}`);
					} else {
						GodotFS._idbfs = true;
					}
					resolve(err);
				});
			});
		},

		// Deinit godot file system, making sure to unmount file systems, and close IDBFS(s).
		deinit: function () {
			GodotFS._mount_points.forEach(function (path) {
				try {
					FS.unmount(path);
				} catch (e) {
					GodotRuntime.print('Already unmounted', e);
				}
				if (GodotFS._idbfs && IDBFS.dbs[path]) {
					IDBFS.dbs[path].close();
					delete IDBFS.dbs[path];
				}
			});
			GodotFS._mount_points = [];
			GodotFS._idbfs = false;
			GodotFS._syncing = false;
			if (GodotFS._writer) {
				GodotFS._writer.terminate();
				GodotFS._writer = null;
			}
		},

		sync: function () {
			if (GodotFS._syncing) {
				GodotRuntime.error('Already syncing!');
				return Promise.resolve();
			}
			GodotFS._syncing = true;
			return GodotFS._mount_points.reduce(function (chain, path) {
				return chain.then(function (previous) {
					return GodotFS._persist(path).then(function (error) {
						return previous || error;
					});
				});
			}, Promise.resolve(null)).then(function (error) {
				if (error) {
					GodotRuntime.error(`Failed to save IDB file system: ${error.message || error}`);
				}
				GodotFS._syncing = false;
				return error;
			});
		},

		// Saving. IDBFS puts every changed file into IndexedDB from one task, and the structured clone each `put()` makes
		// there holds the main thread for about a millisecond per MiB. So a large save is copied out of MEMFS in pieces,
		// one a task, and the copy is transferred to a small worker which writes it. It is still one transaction, so
		// IndexedDB holds the whole old state or the whole new one. Small saves, and any browser that refuses the worker,
		// take IDBFS's own path.
		_WORKER_BYTES: 1024 * 1024, // Changed bytes from which the worker is used.
		_COPY_BYTES: 2 * 1024 * 1024, // Copied per task.
		_writer: null, // The worker, once it has answered.
		_writer_failed: false,

		// Runs in the worker. Only quoted names cross the boundary (Closure).
		_WRITER_SOURCE: [
			'onmessage = function (event) {',
			'  const job = event.data;',
			'  const fail = function (error) { postMessage({ "error": String((error && error.message) || error) }); };',
			'  try {',
			'    const open = indexedDB.open(job["db"], job["version"]);',
			'    open.onerror = function () { fail(open.error); };',
			'    open.onsuccess = function () {',
			'      const db = open.result;',
			'      try {',
			'        const transaction = db.transaction([job["store"]], "readwrite");',
			'        const store = transaction.objectStore(job["store"]);',
			'        transaction.oncomplete = function () { db.close(); postMessage({}); };',
			'        transaction.onabort = function () { db.close(); fail(transaction.error); };',
			'        job["puts"].forEach(function (put) { store.put(put["entry"], put["path"]); });',
			'        job["deletes"].forEach(function (path) { store.delete(path); });',
			'      } catch (error) {',
			'        db.close();',
			'        fail(error);',
			'      }',
			'    };',
			'  } catch (error) {',
			'    fail(error);',
			'  }',
			'};',
			'postMessage({});',
		].join('\n'),

		_get_writer: function () {
			if (GodotFS._writer) {
				return Promise.resolve(GodotFS._writer);
			}
			if (GodotFS._writer_failed || typeof Worker === 'undefined') {
				return Promise.resolve(null);
			}
			return new Promise(function (resolve) {
				const failed = function () {
					GodotFS._writer_failed = true;
					resolve(null);
				};
				try {
					const url = URL.createObjectURL(new Blob([GodotFS._WRITER_SOURCE], { type: 'text/javascript' }));
					const worker = new Worker(url);
					worker.onerror = function (event) {
						event.preventDefault();
						worker.terminate();
						URL.revokeObjectURL(url);
						failed();
					};
					worker.onmessage = function () {
						URL.revokeObjectURL(url);
						GodotFS._writer = worker;
						resolve(worker);
					};
				} catch (e) {
					failed(); // A content security policy without `blob:` workers, for one.
				}
			});
		},

		// What IDBFS.reconcile() would write and remove.
		_diff: function (local, remote) {
			const create = Object.keys(local.entries).filter(function (path) {
				const other = remote.entries[path];
				return !other || other['timestamp'].getTime() !== local.entries[path]['timestamp'].getTime();
			});
			const remove = Object.keys(remote.entries).filter(function (path) {
				return !local.entries[path];
			});
			return { create: create, remove: remove };
		},

		// Takes a consistent copy of everything the save has to write, then calls `done(job)` (null when there is too little
		// to bother the worker with). `limit` is the bytes copied per task; Infinity copies it all before returning.
		_snapshot: function (mount, remote, limit, attempt, done) {
			const started = Date.now();
			let local = null;
			IDBFS.getLocalSet(mount, function (err, set) {
				local = set;
			});
			if (!local) {
				done(null);
				return;
			}
			const diff = GodotFS._diff(local, remote);
			const puts = [];
			const files = [];
			const buffers = [];
			let total = 0;
			try {
				diff.create.forEach(function (path) {
					const stat = FS.lstat(path);
					const entry = { 'timestamp': stat.mtime, 'mode': stat.mode };
					if (FS.isLink(stat.mode)) {
						entry['link'] = FS.readlink(path);
					} else if (FS.isFile(stat.mode)) {
						const node = FS.lookupPath(path).node;
						const copy = new Uint8Array(stat.size);
						entry['contents'] = copy;
						buffers.push(copy.buffer);
						files.push({ path: path, node: node, copy: copy, offset: 0 });
						total += stat.size;
					}
					puts.push({ 'path': path, 'entry': entry });
				});
			} catch (e) {
				done(null);
				return;
			}
			if (total < GodotFS._WORKER_BYTES) {
				done(null);
				return;
			}

			// Whether the file system still is what the copy was started from. A file written since has a new mtime.
			const unchanged = function () {
				let now = null;
				IDBFS.getLocalSet(mount, function (err, set) {
					now = set;
				});
				return !!now && Object.keys(now.entries).length === Object.keys(local.entries).length
					&& Object.keys(now.entries).every(function (path) {
						return !!local.entries[path] && local.entries[path]['timestamp'].getTime() === now.entries[path]['timestamp'].getTime();
					})
					&& files.every(function (file) {
						const mtime = now.entries[file.path]['timestamp'].getTime();
						return mtime < started && FS.lstat(file.path).size === file.copy.length && FS.lookupPath(file.path).node === file.node;
					});
			};

			let index = 0;
			let yielded = false;
			const step = function () {
				let budget = limit;
				while (index < files.length && budget > 0) {
					const file = files[index];
					const length = Math.min(budget, file.copy.length - file.offset);
					const data = MEMFS.getFileDataAsTypedArray(file.node);
					file.copy.set(data.subarray(file.offset, file.offset + length), file.offset);
					file.offset += length;
					budget -= length;
					if (file.offset >= file.copy.length) {
						index++;
					}
				}
				if (index < files.length) {
					yielded = true;
					GodotFS._yield(step);
				} else if (yielded && !unchanged()) {
					// The game wrote while the copy was being made. Try again, and after a few goes copy it all at once.
					GodotFS._snapshot(mount, remote, attempt < 2 ? limit : Infinity, attempt + 1, done);
				} else {
					done({ puts: puts, deletes: diff.remove, buffers: buffers });
				}
			};
			step();
		},

		// A new task. Unlike setTimeout() it is not slowed down in a background tab.
		_yield: function (func) {
			const channel = new MessageChannel();
			channel.port1.onmessage = function () {
				channel.port1.close();
				func();
			};
			channel.port2.postMessage(0);
		},

		// Writes one mount point to IndexedDB, resolving with the error if there was one.
		_persist: function (mountpoint) {
			return new Promise(function (resolve) {
				let mount;
				try {
					mount = FS.lookupPath(mountpoint, { follow_mount: true }).node.mount;
				} catch (e) {
					resolve(e);
					return;
				}
				IDBFS.getRemoteSet(mount, function (err, remote) {
					if (err) {
						resolve(err);
						return;
					}
					let finished = false;
					let unwatch = function () {};
					const finish = function (error) {
						if (!finished) {
							finished = true;
							unwatch();
							resolve(error);
						}
					};
					// IDBFS's own way: everything from this task.
					const direct = function () {
						IDBFS.getLocalSet(mount, function (error, local) {
							if (error) {
								finish(error);
								return;
							}
							IDBFS.reconcile(local, remote, finish);
						});
					};
					let size = 0;
					let local = null;
					IDBFS.getLocalSet(mount, function (error, set) {
						local = set;
					});
					if (local) {
						GodotFS._diff(local, remote).create.forEach(function (path) {
							const stat = FS.lstat(path);
							size += FS.isFile(stat.mode) ? stat.size : 0;
						});
					}
					if (size < GodotFS._WORKER_BYTES) {
						direct();
						return;
					}
					// A page being closed or put away may not get another task: copy and put it all from this one, and commit
					// now, because the success events IndexedDB would otherwise wait for may never be delivered.
					const urgent = function () {
						if (finished) {
							return;
						}
						GodotFS._snapshot(mount, remote, Infinity, 0, function (job) {
							if (!job) {
								direct();
								return;
							}
							try {
								const transaction = remote.db.transaction([IDBFS.DB_STORE_NAME], 'readwrite');
								const store = transaction.objectStore(IDBFS.DB_STORE_NAME);
								transaction.oncomplete = function () {
									finish(null);
								};
								transaction.onabort = function () {
									finish(transaction.error);
								};
								job.puts.forEach(function (put) {
									store.put(put['entry'], put['path']);
								});
								job.deletes.forEach(function (path) {
									store.delete(path);
								});
								if (transaction.commit) {
									transaction.commit();
								}
							} catch (e) {
								finish(e);
							}
						});
					};
					const hidden = function () {
						if (document.visibilityState === 'hidden') {
							urgent();
						}
					};
					if (typeof window !== 'undefined' && typeof document !== 'undefined') {
						window.addEventListener('pagehide', urgent);
						document.addEventListener('visibilitychange', hidden);
						unwatch = function () {
							window.removeEventListener('pagehide', urgent);
							document.removeEventListener('visibilitychange', hidden);
						};
					}
					GodotFS._get_writer().then(function (writer) {
						if (finished) {
							return;
						}
						if (!writer || (typeof document !== 'undefined' && document.visibilityState === 'hidden')) {
							direct();
							return;
						}
						GodotFS._snapshot(mount, remote, GodotFS._COPY_BYTES, 0, function (job) {
							if (finished) {
								return;
							}
							if (!job) {
								direct();
								return;
							}
							const give_up = function () {
								GodotFS._writer_failed = true;
								GodotFS._writer = null;
								writer.terminate();
								direct();
							};
							writer.onmessage = function (event) {
								if (event.data['error']) {
									give_up();
								} else {
									finish(null);
								}
							};
							writer.onerror = function (event) {
								event.preventDefault();
								give_up();
							};
							try {
								writer.postMessage({
									'db': mount.mountpoint,
									'version': IDBFS.DB_VERSION,
									'store': IDBFS.DB_STORE_NAME,
									'puts': job.puts,
									'deletes': job.deletes,
								}, job.buffers);
							} catch (e) {
								give_up();
							}
						});
					});
				});
			});
		},

		// Copies a buffer to the internal file system. Creating directories recursively.
		copy_to_fs: function (path, buffer) {
			const idx = path.lastIndexOf('/');
			let dir = '/';
			if (idx > 0) {
				dir = path.slice(0, idx);
			}
			try {
				FS.stat(dir);
			} catch (e) {
				if (e.errno !== GodotFS.ENOENT) {
					// Let mkdirTree throw in case, we cannot trust the above check.
					GodotRuntime.error(e);
				}
				FS.mkdirTree(dir);
			}
			FS.writeFile(path, new Uint8Array(buffer));
			GodotFS.note_change();
		},
	},
};
mergeInto(LibraryManager.library, GodotFS);

const GodotOS = {
	$GodotOS__deps: ['$GodotRuntime', '$GodotConfig', '$GodotFS'],
	$GodotOS__postset: [
		'Module["request_quit"] = function() { GodotOS.request_quit() };',
		'Module["force_quit"] = function(code) { _emscripten_force_exit(code ?? 1) };',
		'Module["onExit"] = GodotOS.cleanup;',
		'GodotOS._fs_sync_promise = Promise.resolve();',
	].join(''),
	$GodotOS: {
		request_quit: function () {},
		_async_cbs: [],
		_fs_sync_promise: null,

		atexit: function (p_promise_cb) {
			GodotOS._async_cbs.push(p_promise_cb);
		},

		cleanup: function (exit_code) {
			const cb = GodotConfig.on_exit;
			GodotFS.deinit();
			GodotConfig.clear();
			if (cb) {
				cb(exit_code);
			}
		},

		finish_async: function (callback) {
			GodotOS._fs_sync_promise.then(function (err) {
				const promises = [];
				GodotOS._async_cbs.forEach(function (cb) {
					promises.push(new Promise(cb));
				});
				return Promise.all(promises);
			}).then(function () {
				return GodotFS.sync(); // Final FS sync.
			}).then(function (err) {
				// Always deferred.
				setTimeout(function () {
					callback();
				}, 0);
			});
		},
	},

	godot_js_os_finish_async__proxy: 'sync',
	godot_js_os_finish_async__sig: 'vi',
	godot_js_os_finish_async: function (p_callback) {
		const func = GodotRuntime.get_func(p_callback);
		GodotOS.finish_async(func);
	},

	godot_js_os_startup_progress__proxy: 'sync',
	godot_js_os_startup_progress__sig: 'vid',
	godot_js_os_startup_progress: function (p_name, p_duration_ms) {
		if (GodotConfig.on_startup_progress == null) {
			return;
		}
		GodotConfig.on_startup_progress(GodotRuntime.parseString(p_name), p_duration_ms);
	},

	// Appends a completed phase to `window.godotStartupMarks`, which the startup profiler reads.
	godot_js_os_startup_mark__proxy: 'sync',
	godot_js_os_startup_mark__sig: 'vid',
	godot_js_os_startup_mark: function (p_name, p_duration_ms) {
		let marks = window['godotStartupMarks'];
		if (!marks) {
			marks = [];
			window['godotStartupMarks'] = marks;
		}
		const end_ms = performance.now();
		marks.push({ 'name': GodotRuntime.parseString(p_name), 'durationMs': p_duration_ms, 'endMs': end_ms, 'startMs': end_ms - p_duration_ms });
	},

	// Warnings are the one thing the engine writes that is not a fault, so they go to
	// their own channel instead of stderr -- Emscripten routes stderr through `printErr`,
	// which every shell logs with `console.error()`. Not proxied to the main thread: a
	// warning can be raised from the render thread while the main thread is blocked
	// inside `callMain()`, and `console.warn()` is available on a worker anyway.
	godot_js_os_print_warning__sig: 'vp',
	godot_js_os_print_warning: function (p_text) {
		const text = GodotRuntime.parseString(p_text);
		if (GodotConfig.on_print_warning) {
			GodotConfig.on_print_warning(text);
		} else {
			console.warn(text); // eslint-disable-line no-console
		}
	},

	// A shader in the export's deferred extras was asked for: have the shell fetch them (once, in the
	// background; the engine keeps compiling from source meanwhile). See ShaderRD::_open_from_extras().
	godot_js_shader_extras_request__proxy: 'async',
	godot_js_shader_extras_request__sig: 'v',
	godot_js_shader_extras_request: function () {
		if (GodotConfig.on_shader_extras_request) {
			GodotConfig.on_shader_extras_request();
		}
	},

	godot_js_os_request_quit_cb__proxy: 'sync',
	godot_js_os_request_quit_cb__sig: 'vi',
	godot_js_os_request_quit_cb: function (p_callback) {
		GodotOS.request_quit = GodotRuntime.get_func(p_callback);
	},

	godot_js_os_fs_is_persistent__proxy: 'sync',
	godot_js_os_fs_is_persistent__sig: 'i',
	godot_js_os_fs_is_persistent: function () {
		return GodotFS.is_persistent();
	},

	godot_js_os_fs_set_change_counter__proxy: 'sync',
	godot_js_os_fs_set_change_counter__sig: 'vi',
	godot_js_os_fs_set_change_counter: function (p_counter) {
		GodotFS._change_counter = p_counter;
	},

	godot_js_os_fs_sync__proxy: 'sync',
	godot_js_os_fs_sync__sig: 'vi',
	godot_js_os_fs_sync: function (callback) {
		const func = GodotRuntime.get_func(callback);
		GodotOS._fs_sync_promise = GodotFS.sync();
		GodotOS._fs_sync_promise.then(function (err) {
			func();
		});
	},

	godot_js_os_has_feature__proxy: 'sync',
	godot_js_os_has_feature__sig: 'ii',
	godot_js_os_has_feature: function (p_ftr) {
		const ftr = GodotRuntime.parseString(p_ftr);
		const ua = navigator.userAgent;
		if (ftr === 'web_macos') {
			return (ua.indexOf('Mac') !== -1) ? 1 : 0;
		}
		if (ftr === 'web_windows') {
			return (ua.indexOf('Windows') !== -1) ? 1 : 0;
		}
		if (ftr === 'web_android') {
			return (ua.indexOf('Android') !== -1) ? 1 : 0;
		}
		if (ftr === 'web_ios') {
			return ((ua.indexOf('iPhone') !== -1) || (ua.indexOf('iPad') !== -1) || (ua.indexOf('iPod') !== -1)) ? 1 : 0;
		}
		if (ftr === 'web_linuxbsd') {
			return ((ua.indexOf('CrOS') !== -1) || (ua.indexOf('BSD') !== -1) || (ua.indexOf('Linux') !== -1) || (ua.indexOf('X11') !== -1)) ? 1 : 0;
		}
		if (ftr === 'web_software_gl') {
			// engine.js found that WebGL 2 is drawn on the CPU (Engine.probeWebGL2).
			return Module['godotSoftwareWebGL'] ? 1 : 0;
		}
		if (ftr === 'webgpu_render_thread') {
			// engine.js found WebGPU usable from a worker (Engine.probeWebGPUWorker), so the
			// "Separate" rendering thread model can render from one (DisplayServerWeb).
			return Module['webgpuWorkerCapable'] ? 1 : 0;
		}
		return 0;
	},

	godot_js_os_execute__proxy: 'sync',
	godot_js_os_execute__sig: 'ipp',
	godot_js_os_execute: function (p_path, p_args) {
		const path = GodotRuntime.parseString(p_path);
		const json_args = GodotRuntime.parseString(p_args);
		const args = JSON.parse(json_args);
		if (GodotConfig.on_execute) {
			return GodotConfig.on_execute(path, args) ?? 0;
		}
		return -1;
	},

	godot_js_os_kill__proxy: 'sync',
	godot_js_os_kill__sig: 'ii',
	godot_js_os_kill: function (p_pid) {
		if (!GodotConfig.on_terminate_pid) {
			return -1;
		}
		GodotConfig.on_terminate_pid(p_pid);
		return 0;
	},

	godot_js_os_shell_open__proxy: 'sync',
	godot_js_os_shell_open__sig: 'vi',
	godot_js_os_shell_open: function (p_uri) {
		window.open(GodotRuntime.parseString(p_uri), '_blank');
	},

	godot_js_os_hw_concurrency_get__proxy: 'sync',
	godot_js_os_hw_concurrency_get__sig: 'i',
	godot_js_os_hw_concurrency_get: function () {
		// TODO Godot core needs fixing to avoid spawning too many threads (> 24).
		const concurrency = navigator.hardwareConcurrency || 1;
		return concurrency < 2 ? concurrency : 2;
	},

	godot_js_os_thread_pool_size_get__proxy: 'sync',
	godot_js_os_thread_pool_size_get__sig: 'i',
	godot_js_os_thread_pool_size_get: function () {
		if (typeof PThread === 'undefined') {
			// Threads aren't supported, so default to `1`.
			return 1;
		}

		return GodotConfig.godot_pool_size;
	},

	godot_js_os_download_buffer__proxy: 'sync',
	godot_js_os_download_buffer__sig: 'viiii',
	godot_js_os_download_buffer: function (p_ptr, p_size, p_name, p_mime) {
		const buf = GodotRuntime.heapSlice(HEAP8, p_ptr, p_size);
		const name = GodotRuntime.parseString(p_name);
		const mime = GodotRuntime.parseString(p_mime);
		const blob = new Blob([buf], { type: mime });
		const url = window.URL.createObjectURL(blob);
		const a = document.createElement('a');
		a.href = url;
		a.download = name;
		a.style.display = 'none';
		document.body.appendChild(a);
		a.click();
		a.remove();
		window.URL.revokeObjectURL(url);
	},
};

autoAddDeps(GodotOS, '$GodotOS');
mergeInto(LibraryManager.library, GodotOS);

/*
 * Godot event listeners.
 * Keeps track of registered event listeners so it can remove them on shutdown.
 */
const GodotEventListeners = {
	$GodotEventListeners__deps: ['$GodotOS'],
	$GodotEventListeners__postset: 'GodotOS.atexit(function(resolve, reject) { GodotEventListeners.clear(); resolve(); });',
	$GodotEventListeners: {
		handlers: [],

		has: function (target, event, method, capture) {
			return GodotEventListeners.handlers.findIndex(function (e) {
				return e.target === target && e.event === event && e.method === method && e.capture === capture;
			}) !== -1;
		},

		add: function (target, event, method, capture) {
			if (GodotEventListeners.has(target, event, method, capture)) {
				return;
			}
			function Handler(p_target, p_event, p_method, p_capture) {
				this.target = p_target;
				this.event = p_event;
				this.method = p_method;
				this.capture = p_capture;
			}
			GodotEventListeners.handlers.push(new Handler(target, event, method, capture));
			target.addEventListener(event, method, capture);
		},

		clear: function () {
			GodotEventListeners.handlers.forEach(function (h) {
				h.target.removeEventListener(h.event, h.method, h.capture);
			});
			GodotEventListeners.handlers.length = 0;
		},
	},
};
mergeInto(LibraryManager.library, GodotEventListeners);

const GodotPWA = {

	$GodotPWA__deps: ['$GodotRuntime', '$GodotEventListeners'],
	$GodotPWA: {
		hasUpdate: false,

		updateState: function (cb, reg) {
			if (!reg) {
				return;
			}
			if (!reg.active) {
				return;
			}
			if (reg.waiting) {
				GodotPWA.hasUpdate = true;
				cb();
			}
			GodotEventListeners.add(reg, 'updatefound', function () {
				const installing = reg.installing;
				GodotEventListeners.add(installing, 'statechange', function () {
					if (installing.state === 'installed') {
						GodotPWA.hasUpdate = true;
						cb();
					}
				});
			});
		},
	},

	godot_js_pwa_cb__proxy: 'sync',
	godot_js_pwa_cb__sig: 'vi',
	godot_js_pwa_cb: function (p_update_cb) {
		if ('serviceWorker' in navigator) {
			try {
				const cb = GodotRuntime.get_func(p_update_cb);
				navigator.serviceWorker.getRegistration().then(GodotPWA.updateState.bind(null, cb));
			} catch (e) {
				GodotRuntime.error('Failed to assign PWA callback', e);
			}
		}
	},

	godot_js_pwa_update__proxy: 'sync',
	godot_js_pwa_update__sig: 'i',
	godot_js_pwa_update: function () {
		if ('serviceWorker' in navigator && GodotPWA.hasUpdate) {
			try {
				navigator.serviceWorker.getRegistration().then(function (reg) {
					if (!reg || !reg.waiting) {
						return;
					}
					reg.waiting.postMessage('update');
				});
			} catch (e) {
				GodotRuntime.error(e);
				return 1;
			}
			return 0;
		}
		return 1;
	},
};

autoAddDeps(GodotPWA, '$GodotPWA');
mergeInto(LibraryManager.library, GodotPWA);
