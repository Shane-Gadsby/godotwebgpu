/**************************************************************************/
/*  html_ui_export_plugin.cpp                                             */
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

#ifdef TOOLS_ENABLED

#include "html_ui_export_plugin.h"

#include "../paint/canvas_painter.h"
#include "../paint/css_effects.h"
#include "../view/html_view_3d.h"
#include "../view/html_view_transition.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "editor/file_system/editor_file_system.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/shader_compile_cache.h"

void HtmlUIExportPlugin::get_bakeable_shader_codes(Vector<Pair<String, String>> &r_canvas, Vector<Pair<String, String>> &r_spatial) {
	HtmlUI::CanvasPainter::get_shader_codes(r_canvas);
	HtmlUI::ViewTransitions::get_shader_codes(r_canvas);
	HtmlUI::html_ui_effect_shader_codes(r_canvas); // the -godot-effect shaders (task 661)
	HtmlView3D::get_shader_codes(r_spatial);
}

// Walks the project's files: `canvas` as soon as one shows the module in use, `spatial` when something names HtmlView3D.
static void scan_directory(EditorFileSystemDirectory *p_dir, bool &r_canvas, bool &r_spatial) {
	if (!p_dir || (r_canvas && r_spatial)) {
		return;
	}
	for (int i = 0; i < p_dir->get_file_count() && !(r_canvas && r_spatial); i++) {
		const String path = p_dir->get_file_path(i);
		const String ext = path.get_extension().to_lower();
		if (ext == "html" || ext == "htm" || ext == "css") {
			r_canvas = true;
			continue;
		}
		if (ext != "gd" && ext != "gdb" && ext != "cs" && ext != "tscn" && ext != "tres") {
			continue;
		}
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
		if (f.is_null() || f->get_length() > (4 << 20)) {
			continue;
		}
		const String text = f->get_as_text();
		if (text.contains("HtmlView3D")) {
			r_canvas = true;
			r_spatial = true;
		} else if (text.contains("Html") || text.contains("StyleBoxCss") || text.contains("ThemeStylesheet")) {
			r_canvas = true;
		}
	}
	for (int i = 0; i < p_dir->get_subdir_count() && !(r_canvas && r_spatial); i++) {
		scan_directory(p_dir->get_subdir(i), r_canvas, r_spatial);
	}
}

void HtmlUIExportPlugin::find_module_use(bool &r_canvas, bool &r_spatial) {
	r_canvas = false;
	r_spatial = false;
	if (EditorFileSystem::get_singleton()) {
		scan_directory(EditorFileSystem::get_singleton()->get_filesystem(), r_canvas, r_spatial);
	}
}

void HtmlUIExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	added.clear();
	mode = GLOBAL_GET("html_ui/export/svg_files");

	// The shaders for the bake (see the header). `shader_baker` is the feature the baker itself is active on, and the web the one
	// platform whose bake sweeps every version of every shader it has met (the others bake what the project's resources reach).
	const int bake = GLOBAL_GET("html_ui/export/bake_shaders");
	RenderingServer *rs = RenderingServer::get_singleton();
	if (bake == 2 || !rs || !p_features.has("shader_baker") || !p_features.has("web")) {
		return;
	}
	bool canvas = true, spatial = true;
	if (bake == 0) {
		find_module_use(canvas, spatial);
	}
	Vector<Pair<String, String>> canvas_codes, spatial_codes;
	get_bakeable_shader_codes(canvas_codes, spatial_codes);
	// The canvas shaders' compile results go into the pack too, so the export's first paint does not compile them (task 522).
	ShaderCompileCache::begin_recording();
	if (canvas) {
		for (const Pair<String, String> &code : canvas_codes) {
			const RID shader = rs->shader_create_from_code(code.second, code.first);
			baked_canvas_shaders.push_back(shader);
		}
	}
	if (spatial) {
		for (const Pair<String, String> &code : spatial_codes) {
			Ref<Shader> shader;
			shader.instantiate();
			shader->set_code(code.second);
			shader->get_rid(); // a Shader makes its server shader on the first ask for it
			baked_spatial_shaders.push_back(shader);
		}
	}
	rs->sync();
	const PackedByteArray compile_results = ShaderCompileCache::end_recording();
	if (canvas) {
		add_file(ShaderCompileCache::FILE_PATH, compile_results, false);
	}
	print_verbose(vformat("HtmlUI: %d canvas and %d spatial shader(s) made for the shader bake.", baked_canvas_shaders.size(), baked_spatial_shaders.size()));
}

void HtmlUIExportPlugin::_export_end() {
	RenderingServer *rs = RenderingServer::get_singleton();
	for (const RID &shader : baked_canvas_shaders) {
		if (rs && shader.is_valid()) {
			rs->free_rid(shader);
		}
	}
	baked_canvas_shaders.clear();
	baked_spatial_shaders.clear();
}

static bool is_path_delimiter(char32_t c) {
	return c == '"' || c == '\'' || c == '(' || c == ')' || c == '=' || c == ',' || c == '<' || c == '>' || c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ';' || c == '{' || c == '}';
}

void HtmlUIExportPlugin::find_svg_references(const String &p_text, const String &p_base_dir, Vector<String> &r_paths) {
	const String lower = p_text.to_lower();
	int from = 0;
	while (true) {
		int at = lower.find(".svg", from);
		if (at < 0) {
			break;
		}
		from = at + 4;
		// What follows must end the name: a quote, a parenthesis, a fragment, a query or white space, not `.svgz` or `.svgfoo`.
		if (from < lower.length() && !is_path_delimiter(lower[from]) && lower[from] != '#' && lower[from] != '?' && lower[from] != '/') {
			continue;
		}
		int start = at;
		while (start > 0 && !is_path_delimiter(p_text[start - 1])) {
			start--;
		}
		String ref = p_text.substr(start, from - start).strip_edges();
		if (ref.is_empty() || ref.begins_with("data:") || ref.begins_with("http:") || ref.begins_with("https:") || ref.begins_with("#")) {
			continue;
		}
		String path = ref;
		if (!path.contains("://")) {
			path = path.begins_with("/") ? "res://" + path.substr(1) : p_base_dir.path_join(path);
		}
		path = path.simplify_path();
		if (path.contains("://") && FileAccess::exists(path) && !r_paths.has(path)) {
			r_paths.push_back(path);
		}
	}
}

void HtmlUIExportPlugin::_export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) {
	if (mode == 2) {
		return;
	}
	Vector<String> svgs;
	if (p_path.get_extension().to_lower() == "svg") {
		if (mode == 1) {
			svgs.push_back(p_path);
		}
	} else if (mode == 0) {
		const String ext = p_path.get_extension().to_lower();
		if (ext != "html" && ext != "css") {
			return;
		}
		find_svg_references(FileAccess::get_file_as_string(p_path), p_path.get_base_dir(), svgs);
	}
	for (const String &svg : svgs) {
		if (added.has(svg)) {
			continue;
		}
		added.insert(svg);
		const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(svg);
		if (!bytes.is_empty()) {
			add_file(svg, bytes, false); // the file itself: the import's texture stays where it is, the source goes in beside it
		}
	}
}

#endif // TOOLS_ENABLED
