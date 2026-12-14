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

/* global GodotHtmlUIFiles */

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
};

autoAddDeps(GodotHtmlUI, '$GodotHtmlUIFiles');
mergeInto(LibraryManager.library, GodotHtmlUI);
