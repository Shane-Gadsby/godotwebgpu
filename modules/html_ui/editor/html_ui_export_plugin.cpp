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
#include "../view/html_devtools_pairing.h"
#include "../view/html_view.h"
#include "../view/html_view_3d.h"
#include "../view/html_view_transition.h"
#include "cdp/html_ui_cdp.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "editor/file_system/editor_file_system.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/shader_compile_cache.h"

void HtmlUIExportPlugin::get_bakeable_shader_codes(Vector<Pair<String, String>> &r_canvas, Vector<Pair<String, String>> &r_spatial) {
	HtmlUI::CanvasPainter::get_shader_codes(r_canvas);
	HtmlUI::ViewTransitions::get_shader_codes(r_canvas);
	HtmlUI::html_ui_effect_shader_codes(r_canvas); // the -godot-effect shaders (task 661)
	HtmlView::get_color_vision_shader_codes(r_canvas);
	HtmlView3D::get_shader_codes(r_spatial);
}

// The effects of -godot-effect (paint/css_effects.h) a text may ask for: their shaders are a few tens of KB of download each, so only those
// a file that mentions the property names are baked. A name in such a file is taken as used (over-baking costs bytes, under-baking a
// compile the first time the effect is drawn).
void HtmlUIExportPlugin::find_effect_references(const String &p_text, HashSet<String> &r_effects) {
	if (!p_text.contains("godot-effect") && !p_text.contains("godotEffect") && !p_text.contains("godot_effect") && !p_text.contains("html-effect:")) {
		return;
	}
	Vector<Pair<String, String>> effects;
	HtmlUI::html_ui_effect_shader_codes(effects);
	for (const Pair<String, String> &effect : effects) {
		const String name = effect.first.trim_prefix("html_ui_effect_");
		if (p_text.contains(name)) {
			r_effects.insert(name);
		}
	}
}

// Walks the project's files: `canvas` as soon as one shows the module in use, `spatial` when something names HtmlView3D, `effects` the
// -godot-effect names (every file is read for those).
static void scan_directory(EditorFileSystemDirectory *p_dir, bool &r_canvas, bool &r_spatial, HashSet<String> *r_effects, Vector<String> *r_shaders) {
	const bool read_all = r_effects || r_shaders;
	if (!p_dir || (!read_all && r_canvas && r_spatial)) {
		return;
	}
	for (int i = 0; i < p_dir->get_file_count() && (read_all || !(r_canvas && r_spatial)); i++) {
		const String path = p_dir->get_file_path(i);
		const String ext = path.get_extension().to_lower();
		const bool document = ext == "html" || ext == "htm" || ext == "css";
		if (document) {
			r_canvas = true;
			if (!read_all) {
				continue;
			}
		} else if (ext != "gd" && ext != "gdb" && ext != "cs" && ext != "tscn" && ext != "tres") {
			continue;
		}
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
		if (f.is_null() || f->get_length() > (4 << 20)) {
			continue;
		}
		const String text = f->get_as_text();
		if (r_effects) {
			HtmlUIExportPlugin::find_effect_references(text, *r_effects);
		}
		// A stylesheet's .gdshader (task 1208). A script or scene names one for a page only beside the property or function.
		if (r_shaders && (document || text.contains("godot-material") || text.contains("godot_material") || text.contains("godotMaterial") || text.contains("shader(url"))) {
			HtmlUIExportPlugin::find_file_references(text, path.get_base_dir(), "gdshader", *r_shaders);
		}
		if (document) {
			continue;
		}
		if (text.contains("HtmlView3D")) {
			r_canvas = true;
			r_spatial = true;
		} else if (text.contains("Html") || text.contains("StyleBoxCss") || text.contains("ThemeStylesheet")) {
			r_canvas = true;
		}
	}
	for (int i = 0; i < p_dir->get_subdir_count() && (read_all || !(r_canvas && r_spatial)); i++) {
		scan_directory(p_dir->get_subdir(i), r_canvas, r_spatial, r_effects, r_shaders);
	}
}

void HtmlUIExportPlugin::find_module_use(bool &r_canvas, bool &r_spatial, HashSet<String> *r_effects, Vector<String> *r_shaders) {
	r_canvas = false;
	r_spatial = false;
	if (EditorFileSystem::get_singleton()) {
		scan_directory(EditorFileSystem::get_singleton()->get_filesystem(), r_canvas, r_spatial, r_effects, r_shaders);
	}
}

void HtmlUIExportPlugin::_get_export_options(const Ref<EditorExportPlatform> &p_export_platform, List<EditorExportPlatform::ExportOption> *r_options) const {
	r_options->push_back(EditorExportPlatform::ExportOption(PropertyInfo(Variant::BOOL, DEVTOOLS_OPTION), true));
	// A release export only on its own say (board task 655), and the address of the editor it then connects out to.
	r_options->push_back(EditorExportPlatform::ExportOption(PropertyInfo(Variant::BOOL, DEVTOOLS_RELEASE_OPTION), false));
	r_options->push_back(EditorExportPlatform::ExportOption(PropertyInfo(Variant::STRING, DEVTOOLS_ADDRESS_OPTION), "127.0.0.1:9334"));
}

String HtmlUIExportPlugin::_get_export_option_warning(const Ref<EditorExportPlatform> &p_export_platform, const String &p_option_name) const {
	if (p_option_name == DEVTOOLS_RELEASE_OPTION && bool(get_option(DEVTOOLS_RELEASE_OPTION))) {
		return TTR("A RELEASE export with DevTools carries a token and the address below, and connects to the editor at that address as soon as it starts (and keeps trying). The editor of this project, when its device link is on (editor setting Network > Html UI Devtools > Device Link Enable), can then read the game, run expressions in it and have the project's HTML and CSS files changed. Never ship such an export to players: turn this off for the build you release. It affects this preset's release exports only (a debug export uses DevTools on the device above). The connection is not encrypted: use a cable (adb reverse tcp:9334 tcp:9334, with 127.0.0.1) or a network you trust. It needs a release template built with html_ui_release_devtools=yes (off by default) and the WebSocket module; without it this option does nothing.");
	}
	if (p_option_name != DEVTOOLS_OPTION || !bool(get_option(DEVTOOLS_OPTION))) {
		return String();
	}
	return TTR("DevTools on the device lets the editor of this project open Chrome's DevTools on the game: read its pages, run expressions in it, and change the project's HTML and CSS files from what is edited there. The game connects to the editor's remote debugger, which has no login and no encryption, so use USB (adb reverse) or a network you trust, and keep the editor's Remote Host on a loopback address unless the device must reach it over the network. It is on by default for a debug export; a release export carries none unless its own option below is on. The token in the export opens DevTools to this project's editor and no other.");
}

void HtmlUIExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	added.clear();
	{
		// DevTools on the device: a token in a debug export, remembered by this editor; in a release export only with its own option.
		String token, message;
		// A release export has a token only with its own option, and the address of the editor its device link connects to (view/html_devtools_link.h).
		const String config = HtmlUI::DevToolsPairing::export_config(bool(get_option(DEVTOOLS_OPTION)), bool(get_option(DEVTOOLS_RELEASE_OPTION)), p_debug, token, message, String(get_option(DEVTOOLS_ADDRESS_OPTION)).strip_edges());
		if (!config.is_empty()) {
			add_file(HtmlUI::DevToolsPairing::PACK_FILE, config.to_utf8_buffer(), false);
			HtmlUICdp::remember_device_token(token);
		}
		if (!message.is_empty()) {
			get_export_platform()->add_message(config.is_empty() ? EditorExportPlatform::EXPORT_MESSAGE_WARNING : EditorExportPlatform::EXPORT_MESSAGE_INFO, TTR("HtmlUI DevTools"), message);
		}
	}
	mode = GLOBAL_GET("html_ui/export/svg_files");

	// The shaders for the bake (see the header). `shader_baker` is the feature the baker itself is active on, and the web the one
	// platform whose bake sweeps every version of every shader it has met (the others bake what the project's resources reach).
	const int bake = GLOBAL_GET("html_ui/export/bake_shaders");
	RenderingServer *rs = RenderingServer::get_singleton();
	if (bake == 2 || !rs || !p_features.has("shader_baker") || !p_features.has("web")) {
		return;
	}
	bool canvas = true, spatial = true;
	HashSet<String> effects;
	Vector<String> shader_files;
	if (bake == 0) {
		find_module_use(canvas, spatial, &effects, &shader_files);
	} else {
		bool in_canvas = false, in_spatial = false;
		find_module_use(in_canvas, in_spatial, nullptr, &shader_files);
	}
	Vector<Pair<String, String>> canvas_codes, spatial_codes;
	get_bakeable_shader_codes(canvas_codes, spatial_codes);
	if (bake == 0) {
		for (int i = canvas_codes.size() - 1; i >= 0; i--) {
			const String &name = canvas_codes[i].first;
			if (name.begins_with("html_ui_effect_") && !effects.has(name.trim_prefix("html_ui_effect_"))) {
				canvas_codes.remove_at(i);
			}
		}
	}
	// The canvas shaders' compile results go into the pack too, so the export's first paint does not compile them (task 522).
	ShaderCompileCache::begin_recording();
	if (canvas) {
		for (const Pair<String, String> &code : canvas_codes) {
			const RID shader = rs->shader_create_from_code(code.second, code.first);
			baked_canvas_shaders.push_back(shader);
		}
	}
	// The .gdshader files a stylesheet draws an element with: no material holds them, so the baker's walk passes them by.
	if (canvas) {
		for (const String &file : shader_files) {
			const Ref<Shader> shader = ResourceLoader::load(file, "Shader");
			if (shader.is_valid() && shader->get_mode() == Shader::MODE_CANVAS_ITEM) {
				shader->get_rid();
				baked_spatial_shaders.push_back(shader);
			}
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
	find_file_references(p_text, p_base_dir, "svg", r_paths);
}

void HtmlUIExportPlugin::find_file_references(const String &p_text, const String &p_base_dir, const String &p_extension, Vector<String> &r_paths) {
	const String suffix = "." + p_extension;
	const String lower = p_text.to_lower();
	int from = 0;
	while (true) {
		int at = lower.find(suffix, from);
		if (at < 0) {
			break;
		}
		from = at + suffix.length();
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
