/**************************************************************************/
/*  export_plugin.h                                                       */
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

#include "editor_http_server.h"
#include "web_renderer.h"

#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/export/editor_export_platform.h"
#include "main/splash.gen.h"
#include "servers/display/display_server_enums.h"

class ImageTexture;

class EditorExportPlatformWeb : public EditorExportPlatform {
	GDCLASS(EditorExportPlatformWeb, EditorExportPlatform);

	enum RemoteDebugState {
		REMOTE_DEBUG_STATE_UNAVAILABLE,
		REMOTE_DEBUG_STATE_AVAILABLE,
		REMOTE_DEBUG_STATE_SERVING,
	};

	Ref<ImageTexture> logo;
	Ref<ImageTexture> run_icon;
	Ref<ImageTexture> stop_icon;
	Ref<ImageTexture> restart_icon;
	RemoteDebugState remote_debug_state = REMOTE_DEBUG_STATE_UNAVAILABLE;

	Ref<EditorHTTPServer> server;

	String _get_template_name(bool p_extension, bool p_thread_support, bool p_debug, bool p_webgl = false) const {
		return WebRenderer::get_template_name(p_extension, p_thread_support, p_debug, p_webgl);
	}

	// What the preset's renderer (variant/renderer) makes this export ship.
	WebRenderer::Plan _get_renderer_plan(const Ref<EditorExportPreset> &p_preset) const {
		return WebRenderer::get_plan(p_preset->get("variant/renderer"));
	}

	Ref<Image> _get_project_icon(const Ref<EditorExportPreset> &p_preset) const {
		Error err = OK;
		Ref<Image> icon;
		icon.instantiate();
		const String icon_path = String(get_project_setting(p_preset, "application/config/icon")).strip_edges();
		if (!icon_path.is_empty()) {
			icon = _load_icon_or_splash_image(icon_path, &err);
		}
		if (icon_path.is_empty() || err != OK || icon.is_null() || icon->is_empty()) {
			return EditorNode::get_singleton()->get_editor_theme()->get_icon(SNAME("DefaultProjectIcon"), EditorStringName(EditorIcons))->get_image();
		}
		return icon;
	}

	Ref<Image> _get_project_splash(const Ref<EditorExportPreset> &p_preset) const {
		Error err = OK;
		Ref<Image> splash;
		splash.instantiate();
		const String splash_path = String(get_project_setting(p_preset, "application/boot_splash/image")).strip_edges();
		if (!splash_path.is_empty()) {
			splash = _load_icon_or_splash_image(splash_path, &err);
		}
		if (splash_path.is_empty() || err != OK || splash.is_null() || splash->is_empty()) {
			return Ref<Image>(memnew(Image(boot_splash_png, sizeof(boot_splash_png))));
		}
		return splash;
	}

	// p_webgl_half extracts only the WebGL 2 build of a fallback export (its glue, engine and side module, renamed
	// <name>.webgl.*); a WebGL 2 template extracted whole leaves its glue out, the page's own godot.js being enough.
	Error _extract_template(const String &p_template, const String &p_dir, const String &p_name, bool pwa, bool p_webgl_half = false, bool p_keep_glue = false);
	Error _split_webgpu_glue(const String &p_dir, const String &p_name);
	void _replace_strings(const HashMap<String, String> &p_replaces, Vector<uint8_t> &r_template);
	void _fix_html(Vector<uint8_t> &p_html, const Ref<EditorExportPreset> &p_preset, const String &p_name, bool p_debug, BitField<EditorExportPlatform::DebugFlags> p_flags, const Vector<SharedObject> p_shared_objects, const Dictionary &p_file_sizes, const Dictionary &p_texture_packs);
	Error _add_manifest_icon(const Ref<EditorExportPreset> &p_preset, const String &p_path, const String &p_icon, int p_size, Array &r_arr);
	Error _build_pwa(const Ref<EditorExportPreset> &p_preset, const String p_path, const Vector<SharedObject> &p_shared_objects);
	Error _write_or_error(const uint8_t *p_content, int p_len, String p_path);
	// Writes the baked shader cache the shader baker set aside for this export
	// (shader_baker/separate_pack) to p_path. r_written says whether a pack was
	// produced; none is when the preset keeps shaders in the main pack or the
	// bake produced nothing.
	// p_extras is what _take_shader_extras() returned: its listing goes into the pack as the shader cache's
	// extras_index.bin, so the engine knows which shaders the extras hold without fetching them.
	typedef Vector<Pair<String, Vector<uint8_t>>> ShaderExtrasEntries;
	Error _save_shader_pack(const Ref<EditorExportPreset> &p_preset, const String &p_path, const ShaderExtrasEntries &p_extras, bool &r_written);
	// The shader groups the baker deferred, keyed by path in the shader cache and sorted. Takes them from the
	// baker, so call it once per export, before _save_shader_pack().
	ShaderExtrasEntries _take_shader_extras();
	Error _save_shader_extras(const String &p_path, const ShaderExtrasEntries &p_extras, bool &r_written);
	// vram_texture_compression/separate_packs: the main pack's save function
	// diverts imported textures of each compression family here, and
	// _save_texture_packs() writes one pack per family.
	static Error _save_pack_file_split_textures(const Ref<EditorExportPreset> &p_preset, void *p_userdata, const SaveFileInfo &p_info, const Vector<uint8_t> &p_data);
	Error _save_texture_packs(const String &p_base_path, Dictionary &r_texture_packs);
	bool _uses_texture_packs(const Ref<EditorExportPreset> &p_preset) const;
	DisplayServerEnums::ScreenOrientation _get_orientation(const Ref<EditorExportPreset> &p_preset, bool *r_overrides_project = nullptr) const;

	Error _export_project(const Ref<EditorExportPreset> &p_preset, int p_debug_flags);
	// WebGPU fork: why this editor would bake no shaders (no wgsl_convert_cli, or no RenderingDevice renderer as with
	// --headless), or an empty string.
	static String _get_unbaked_problem();
	// WebGPU fork: why this preset's export is refused for baking nothing (_get_unbaked_problem() and
	// shader_baker/allow_unbaked off), or an empty string. _refuse_unbaked_export() also adds it as an export error.
	String _get_unbaked_export_error(const Ref<EditorExportPreset> &p_preset) const;
	bool _refuse_unbaked_export(const Ref<EditorExportPreset> &p_preset);
	// WebGPU fork: warns about each native-only renderer feature the project uses (webgpu_notes/TASKS.md §4.121).
	void _warn_native_only_features(const Ref<EditorExportPreset> &p_preset);

	Error _launch_browser(const String &p_bind_host, uint16_t p_bind_port, bool p_use_tls);
	Error _start_server(const String &p_bind_host, uint16_t p_bind_port, bool p_use_tls);
	Error _stop_server();

public:
	// WebGPU fork: the text that says the shader baker cannot find wgsl_convert_cli in p_search_dir (the folder of the editor
	// executable, the only place it looks), or an empty string when it can, or when this editor has no baker at all (it
	// was built without webgpu=yes). The export dialog and the export log both show it, one item a line.
	static String get_wgsl_converter_problem(const String &p_search_dir);
	// The same for the running editor.
	static String get_wgsl_converter_problem();

	virtual Error export_pack(const Ref<EditorExportPreset> &p_preset, bool p_debug, const String &p_path, BitField<EditorExportPlatform::DebugFlags> p_flags = 0) override;
	virtual Error export_zip(const Ref<EditorExportPreset> &p_preset, bool p_debug, const String &p_path, BitField<EditorExportPlatform::DebugFlags> p_flags = 0) override;
	virtual Error export_pack_patch(const Ref<EditorExportPreset> &p_preset, bool p_debug, const String &p_path, const Vector<String> &p_patches = Vector<String>(), BitField<EditorExportPlatform::DebugFlags> p_flags = 0) override;
	virtual Error export_zip_patch(const Ref<EditorExportPreset> &p_preset, bool p_debug, const String &p_path, const Vector<String> &p_patches = Vector<String>(), BitField<EditorExportPlatform::DebugFlags> p_flags = 0) override;
	virtual String get_export_option_warning(const EditorExportPreset *p_preset, const StringName &p_name) const override;
	virtual void get_preset_features(const Ref<EditorExportPreset> &p_preset, List<String> *r_features) const override;

	virtual void get_export_options(List<ExportOption> *r_options) const override;
	virtual bool get_export_option_visibility(const EditorExportPreset *p_preset, const String &p_option) const override;
	virtual HashMap<String, Variant> get_custom_project_settings(const Ref<EditorExportPreset> &p_preset) const override;

	virtual String get_name() const override;
	virtual String get_os_name() const override;
	virtual Ref<Texture2D> get_logo() const override;

	virtual bool has_valid_export_configuration(const Ref<EditorExportPreset> &p_preset, String &r_error, bool &r_missing_templates, bool p_debug = false) const override;
	virtual bool has_valid_project_configuration(const Ref<EditorExportPreset> &p_preset, String &r_error) const override;
	virtual List<String> get_binary_extensions(const Ref<EditorExportPreset> &p_preset) const override;
	virtual Error export_project(const Ref<EditorExportPreset> &p_preset, bool p_debug, const String &p_path, BitField<EditorExportPlatform::DebugFlags> p_flags = 0, bool p_notify = true) override;

	virtual bool poll_export() override;
	virtual int get_options_count() const override;
	virtual String get_option_label(int p_index) const override;
	virtual String get_option_tooltip(int p_index) const override;
	virtual Ref<Texture2D> get_option_icon(int p_index) const override;
	virtual Error run(const Ref<EditorExportPreset> &p_preset, int p_option, BitField<EditorExportPlatform::DebugFlags> p_debug_flags) override;
	virtual Ref<Texture2D> get_run_icon() const override;

	virtual void get_platform_features(List<String> *r_features) const override {
		r_features->push_back("web");
		r_features->push_back(get_os_name().to_lower());
	}

	virtual void resolve_platform_feature_priorities(const Ref<EditorExportPreset> &p_preset, HashSet<String> &p_features) override {
	}

	virtual String get_debug_protocol() const override;

	virtual void initialize() override;
	~EditorExportPlatformWeb();
};
