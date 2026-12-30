/**************************************************************************/
/*  html_ui_export_plugin.h                                               */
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

#pragma once

#ifdef TOOLS_ENABLED

#include "core/templates/hash_set.h"
#include "core/templates/pair.h"
#include "editor/export/editor_export_plugin.h"
#include "scene/resources/shader.h"

// Exports the .svg files a page names, as the source text HtmlView reads (task 233).
//
// The editor imports every .svg as a texture, and an export of an imported file holds the imported texture and not the file, so a
// project that ran fine from the editor found no SVG source once exported (`<img src="icon.svg">` was 0x0 and drew nothing, with
// no filter for non-resource files set). Without it, HtmlView could only show the texture, a raster at the import's scale, and
// the vector would be gone: no sharp scaling, no inline `currentColor`, nothing under an ancestor's transform.
//
// The setting `html_ui/export/svg_files` chooses which: 0 the .svg files the exported .html and .css files name (`src`, `href`,
// `url()`; relative paths are read against the file that names them), 1 every .svg file of the project, 2 none (the filter for
// non-resource files, or nothing). A file already added by another route is not added again.
//
// It also puts the shaders HtmlView builds from code into the export's shader bake (task 203). A shader made with
// RenderingServer::shader_set_code is no resource, so the baker's scan of the project never finds it, and the first HTML frame of a web
// export compiled the painter's shaders (a stutter, and on WebGPU a synchronous pipeline compile on the GPU process's main thread).
// The baker bakes every version of every ShaderRD it has met ("all-versions sweep", for a platform with target capability overrides:
// WebGPU), so this plugin only has to make the shaders in the editor before the bake begins (_export_begin) and free them after
// (_export_end): their cache key is their code, which is the key the exported game asks for. Nothing in the baker or the templates
// changes, so a template built earlier finds them. `html_ui/export/bake_shaders` chooses: 0 when the project uses the module (an
// .html, .htm or .css file, or a script or scene that names an Html class; the 3D quad's four spatial shaders only when it names
// HtmlView3D), 1 always, 2 never. Only an export that bakes shaders (the preset's `shader_baker/enabled`) makes any.

//
// And DevTools on the device (board task 655): the export option `html_ui/devtools/enable` of a preset (on by default) makes a DEBUG export carry
// a token (res://.godot/html_ui_devtools.json) that the editor of the project remembers, so a game started on a phone, a handheld or another
// PC that connects to the editor's remote debugger can be opened in Chrome's DevTools on the desktop, and the HTML and CSS files patched from
// what is changed there. A release export carries none unless its own option html_ui/devtools/enable_in_release is on (off by default; it also carries the editor's address, html_ui/devtools/release_editor_address, which the game's device link connects out to, view/html_devtools_link.h). view/html_devtools_pairing.h has the whole shape.
class HtmlUIExportPlugin : public EditorExportPlugin {
	GDCLASS(HtmlUIExportPlugin, EditorExportPlugin);

	HashSet<String> added;
	int mode = 0;
	Vector<RID> baked_canvas_shaders; // made for the bake, freed at the export's end
	Vector<Ref<Shader>> baked_spatial_shaders; // and the .gdshader files the pages name

protected:
	virtual void _get_export_options(const Ref<EditorExportPlatform> &p_export_platform, List<EditorExportPlatform::ExportOption> *r_options) const override;
	virtual String _get_export_option_warning(const Ref<EditorExportPlatform> &p_export_platform, const String &p_option_name) const override;
	virtual void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override;
	virtual void _export_end() override;
	virtual void _export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) override;

public:
	virtual String get_name() const override { return "HtmlUI"; }

	static constexpr const char *DEVTOOLS_OPTION = "html_ui/devtools/enable";
	static constexpr const char *DEVTOOLS_RELEASE_OPTION = "html_ui/devtools/enable_in_release";
	static constexpr const char *DEVTOOLS_ADDRESS_OPTION = "html_ui/devtools/release_editor_address";

	// What the project uses of the module, for the bake: p_canvas the painter and the transitions, p_spatial HtmlView3D's quad.
	// Scans the editor's file system once: the extensions above, and the text of scripts and scenes.
	// With r_effects, every file is read and the -godot-effect names the project asks for are gathered too.
	// With r_shaders, the .gdshader files that the project names for a page to draw with (url() or shader()).
	static void find_module_use(bool &r_canvas, bool &r_spatial, HashSet<String> *r_effects = nullptr, Vector<String> *r_shaders = nullptr);
	// The -godot-effect names a text asks for (only in a text that mentions the property). Tests call it.
	static void find_effect_references(const String &p_text, HashSet<String> &r_effects);

	// The name and code of every shader the module builds from code (the painter's, the transitions', and HtmlView3D's when p_spatial).
	static void get_bakeable_shader_codes(Vector<Pair<String, String>> &r_canvas, Vector<Pair<String, String>> &r_spatial);

	// The paths of the .svg files a text names (an HTML or CSS source), resolved against p_base_dir; those that exist. Tests call it.
	static void find_svg_references(const String &p_text, const String &p_base_dir, Vector<String> &r_paths);
	// The same for another extension (without the dot). Tests call it.
	static void find_file_references(const String &p_text, const String &p_base_dir, const String &p_extension, Vector<String> &r_paths);
};

#endif // TOOLS_ENABLED
