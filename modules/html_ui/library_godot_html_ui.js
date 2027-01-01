/**************************************************************************/
/*  library_godot_html_ui.js                                              */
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

/* global GodotHtmlUIFiles, GodotHtmlUIImages */

const GodotHtmlUI = {
	// The browser's own file chooser for <input type=file> (view/form_pickers.cpp). A page cannot be handed a path, so each file chosen is
	// copied into the engine's in-memory file system under /tmp/html_ui_files/<n>/<name>, and the C++ side is told those paths.
	$GodotHtmlUIFiles__deps: ['$FS', '$GodotRuntime'],
	$GodotHtmlUIFiles: {
		_next: 1,
		pick: function (p_accept, p_multiple, p_ref, p_callback) {
			const cb = GodotRuntime.get_func(p_callback);
			const input = document.createElement('input');
			input.type = 'file';
			if (p_accept) {
				input.accept = p_accept;
			}
			input.multiple = !!p_multiple;
			input.style.display = 'none';
			document.body.appendChild(input);
			let done = false;
			const finish = function (p_paths) {
				if (done) {
					return;
				}
				done = true;
				input.remove();
				const ptr = GodotRuntime.allocString(p_paths.join('\n'));
				cb(p_ref, ptr);
				GodotRuntime.free(ptr);
			};
			input.addEventListener('cancel', function () {
				finish([]);
			});
			input.addEventListener('change', async function () {
				const dir = `/tmp/html_ui_files/${GodotHtmlUIFiles._next++}`;
				const paths = [];
				try {
					FS.mkdirTree(dir);
					const files = Array.from(input.files);
					const data = await Promise.all(files.map((file) => file.arrayBuffer()));
					files.forEach(function (file, i) {
						const path = `${dir}/${file.name.replace(/[\\/]/g, '_')}`;
						FS.writeFile(path, new Uint8Array(data[i]));
						paths.push(path);
					});
				} catch (e) {
					GodotRuntime.error('HTML UI: could not read the chosen files', e);
				}
				finish(paths);
			});
			// The chooser needs the user's gesture still alive; the press that asked for it is the one being handled.
			input.click();
		},
	},

	godot_js_html_ui_pick_files__proxy: 'sync',
	godot_js_html_ui_pick_files__sig: 'viiii',
	godot_js_html_ui_pick_files: function (p_accept, p_multiple, p_ref, p_callback) {
		GodotHtmlUIFiles.pick(GodotRuntime.parseString(p_accept), p_multiple, p_ref, p_callback);
	},
	// Pictures decoded by the browser, off the main thread (paint/image_decode.cpp, a web export without thread support, task 740). The
	// bytes of a png, jpeg or webp file go to a worker that makes an ImageBitmap of them (createImageBitmap decodes on the browser's own
	// threads), lets WebGL hand its pixels back without premultiplying them (a 2D canvas would round every translucent pixel), and sends
	// the RGBA bytes back; the main thread then only copies them into the engine's memory. The pixels are the ones the engine's own
	// decoders give. Anything the worker cannot do (no worker, no WebGL 2 there, a picture larger than the card takes, one the browser
	// refuses) answers "failed", and the engine decodes that picture itself, as before.
	$GodotHtmlUIImages__deps: ['$GodotRuntime'],
	$GodotHtmlUIImages: {
		_worker: null,
		_jobs: null,
		_next: 1,
		_stats: null,
		// The worker's code, as text (it runs in its own scope, so nothing here is visible to it and nothing there to this).
		_source: [
			'let gl = null, fb = null, max = 0, running = 0;',
			'const waiting = [];',
			'function setup() {',
			'  const canvas = new OffscreenCanvas(1, 1);',
			'  gl = canvas.getContext("webgl2", { alpha: true, antialias: false, depth: false, stencil: false, premultipliedAlpha: false, powerPreference: "low-power" });',
			'  if (!gl) { return false; }',
			'  max = gl.getParameter(gl.MAX_TEXTURE_SIZE);',
			'  fb = gl.createFramebuffer();',
			'  return true;',
			'}',
			'async function decode(p_job) {',
			'  const bitmaps = [];',
			'  let tex = null;',
			'  try {',
			'    const options = { premultiplyAlpha: "none", colorSpaceConversion: "none", imageOrientation: "none" };',
			'    const sources = p_job.bufs;',
			'    for (const b of await Promise.all(sources.map(function (p_buf) { return createImageBitmap(new Blob([p_buf], { type: p_job.mime }), options); }))) {',
			'      bitmaps.push(b);',
			'    }',
			'    if (!gl && !setup()) { throw new Error("no webgl2"); }',
			'    const w = bitmaps[0].width, h = bitmaps[0].height;',
			// The streams of one picture (an imported texture and its mipmaps): level i is half the one before, as an Image's are.
			'    let total_w = w, total_h = 0, pixels = 0;',
			'    for (let i = 0; i < bitmaps.length; i++) {',
			'      if (bitmaps[i].width !== Math.max(1, w >> i) || bitmaps[i].height !== Math.max(1, h >> i)) { throw new Error("levels"); }',
			'      total_h += bitmaps[i].height;',
			'      pixels += bitmaps[i].width * bitmaps[i].height;',
			'    }',
			'    if (w < 1 || h < 1 || w > max || total_h > max || pixels > 67108864) { throw new Error("size"); }',
			'    tex = gl.createTexture();',
			'    gl.bindTexture(gl.TEXTURE_2D, tex);',
			'    gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);',
			'    gl.pixelStorei(gl.UNPACK_COLORSPACE_CONVERSION_WEBGL, gl.NONE);',
			'    gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false);',
			'    if (bitmaps.length === 1) {',
			'      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, bitmaps[0]);',
			'    } else {',
			// All the levels in one column of one texture, read back by one readPixels (each read waits for the graphics process).
			'      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, total_w, total_h, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);',
			'      let y = 0;',
			'      for (const b of bitmaps) { gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, y, gl.RGBA, gl.UNSIGNED_BYTE, b); y += b.height; }',
			'    }',
			'    gl.bindFramebuffer(gl.FRAMEBUFFER, fb);',
			'    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, tex, 0);',
			'    if (gl.getError() !== gl.NO_ERROR || gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE) { throw new Error("gl"); }',
			'    const column = new Uint8Array(total_w * total_h * 4);',
			'    gl.readPixels(0, 0, total_w, total_h, gl.RGBA, gl.UNSIGNED_BYTE, column);',
			'    if (gl.getError() !== gl.NO_ERROR) { throw new Error("read"); }',
			'    let out = column;',
			'    if (bitmaps.length > 1) {',
			// The levels one after the other, each as wide as it is (what an Image with mipmaps holds).
			'      out = new Uint8Array(pixels * 4);',
			'      let from = 0, to = 0;',
			'      for (const b of bitmaps) {',
			'        const row = b.width * 4;',
			'        for (let r = 0; r < b.height; r++) { out.set(column.subarray(from, from + row), to); from += total_w * 4; to += row; }',
			'      }',
			'    }',
			'    postMessage({ id: p_job.id, w: w, h: h, buf: out.buffer }, [out.buffer]);',
			'  } catch (e) {',
			'    postMessage({ id: p_job.id, w: 0, h: 0, buf: null });',
			'  } finally {',
			'    if (tex) { gl.deleteTexture(tex); }',
			'    for (const b of bitmaps) { b.close(); }',
			'  }',
			'}',
			// A few at a time: the browser decodes them in parallel, and what is held (the file, the bitmap, the pixels) stays small.
			'function pump() {',
			'  while (running < 3 && waiting.length) {',
			'    running++;',
			'    decode(waiting.shift()).finally(function () { running--; pump(); });',
			'  }',
			'}',
			'onmessage = function (e) { waiting.push(e.data); pump(); };',
		].join('\n'),

		_boot: function () {
			if (GodotHtmlUIImages._worker !== null) {
				return GodotHtmlUIImages._worker;
			}
			GodotHtmlUIImages._worker = false;
			GodotHtmlUIImages._jobs = new Map();
			GodotHtmlUIImages._stats = { 'started': 0, 'ready': 0, 'failed': 0, 'cancelled': 0 }; // (quoted: a test reads them from the page)
			Module['htmlUiImageStats'] = GodotHtmlUIImages._stats;
			if (typeof Worker === 'undefined' || typeof OffscreenCanvas === 'undefined' || typeof createImageBitmap === 'undefined') {
				return false;
			}
			try {
				const url = URL.createObjectURL(new Blob([GodotHtmlUIImages._source], { type: 'text/javascript' }));
				const worker = new Worker(url);
				URL.revokeObjectURL(url);
				worker.onmessage = function (e) {
					const data = e.data; // (the fields are named in quotes: the worker's code is text, which Closure does not rename)
					const job = GodotHtmlUIImages._jobs.get(data['id']);
					if (!job) {
						return; // cancelled
					}
					if (data['buf']) {
						job.state = 1;
						job.w = data['w'];
						job.h = data['h'];
						job.buf = data['buf'];
						GodotHtmlUIImages._stats['ready']++;
					} else {
						job.state = -1;
						GodotHtmlUIImages._stats['failed']++;
					}
				};
				worker.onerror = function () {
					// The worker is gone (a policy that blocks it, say): what is waiting is decoded by the engine, and nothing new is sent.
					GodotHtmlUIImages._worker = false;
					GodotHtmlUIImages._jobs.forEach(function (job) {
						if (job.state === 0) {
							job.state = -1;
							GodotHtmlUIImages._stats['failed']++;
						}
					});
				};
				GodotHtmlUIImages._worker = worker;
			} catch (e) {
				GodotHtmlUIImages._worker = false;
			}
			return GodotHtmlUIImages._worker;
		},
		// p_offsets and p_lens (int32 arrays in the heap) place p_count streams in the bytes at p_ptr: one picture, or its mipmap levels.
		start: function (p_ptr, p_offsets, p_lens, p_count, p_mime) {
			const worker = GodotHtmlUIImages._boot();
			if (!worker) {
				return 0;
			}
			const id = GodotHtmlUIImages._next++;
			const bufs = [];
			for (let i = 0; i < p_count; i++) {
				bufs.push(GodotRuntime.heapSlice(HEAPU8, p_ptr + GodotRuntime.getHeapValue(p_offsets + i * 4, 'i32'), GodotRuntime.getHeapValue(p_lens + i * 4, 'i32')).buffer);
			}
			GodotHtmlUIImages._jobs.set(id, { state: 0, w: 0, h: 0, buf: null });
			GodotHtmlUIImages._stats['started']++;
			worker.postMessage({ 'id': id, 'bufs': bufs, 'mime': p_mime }, bufs);
			return id;
		},
		// 0 while it runs, 1 when the pixels are here (their size is written at p_size: two int32), -1 when the browser could not do it.
		poll: function (p_id, p_size) {
			const job = GodotHtmlUIImages._jobs && GodotHtmlUIImages._jobs.get(p_id);
			if (!job) {
				return -1;
			}
			if (job.state === 1) {
				GodotRuntime.setHeapValue(p_size, job.w, 'i32');
				GodotRuntime.setHeapValue(p_size + 4, job.h, 'i32');
			}
			return job.state;
		},
		take: function (p_id, p_dst) {
			const job = GodotHtmlUIImages._jobs.get(p_id);
			if (job && job.buf) {
				GodotRuntime.heapCopy(HEAPU8, new Uint8Array(job.buf), p_dst);
			}
			GodotHtmlUIImages._jobs.delete(p_id);
		},
		cancel: function (p_id) {
			if (GodotHtmlUIImages._jobs && GodotHtmlUIImages._jobs.delete(p_id)) {
				GodotHtmlUIImages._stats['cancelled']++;
			}
		},
	},

	godot_js_html_ui_image_decode_start__proxy: 'sync',
	godot_js_html_ui_image_decode_start__sig: 'iiiiii',
	godot_js_html_ui_image_decode_start: function (p_bytes, p_offsets, p_lens, p_count, p_mime) {
		return GodotHtmlUIImages.start(p_bytes, p_offsets, p_lens, p_count, GodotRuntime.parseString(p_mime));
	},

	godot_js_html_ui_image_decode_poll__proxy: 'sync',
	godot_js_html_ui_image_decode_poll__sig: 'iii',
	godot_js_html_ui_image_decode_poll: function (p_id, p_size) {
		return GodotHtmlUIImages.poll(p_id, p_size);
	},

	godot_js_html_ui_image_decode_take__proxy: 'sync',
	godot_js_html_ui_image_decode_take__sig: 'vii',
	godot_js_html_ui_image_decode_take: function (p_id, p_dst) {
		GodotHtmlUIImages.take(p_id, p_dst);
	},

	godot_js_html_ui_image_decode_cancel__proxy: 'sync',
	godot_js_html_ui_image_decode_cancel__sig: 'vi',
	godot_js_html_ui_image_decode_cancel: function (p_id) {
		GodotHtmlUIImages.cancel(p_id);
	},
};

autoAddDeps(GodotHtmlUI, '$GodotHtmlUIFiles');
autoAddDeps(GodotHtmlUI, '$GodotHtmlUIImages');
mergeInto(LibraryManager.library, GodotHtmlUI);
