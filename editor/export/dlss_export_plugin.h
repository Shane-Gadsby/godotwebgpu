/**************************************************************************/
/*  dlss_export_plugin.h                                                  */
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

#include "editor/export/editor_export_plugin.h"

// Ships NVIDIA's DLSS runtime libraries (libnvidia-ngx-dlss.so on Linux, nvngx_dlss.dll on Windows, and the Frame
// Generation and Ray Reconstruction ones) and its licence text beside a Linux or Windows export whose preset has
// `dlss/enabled` on, the "rel" builds that carry no overlay or watermark, and says in the export log what NVIDIA's
// licence asks of a commercial release. The libraries are never part of the engine: they are copied from
// GODOT_DLSS_PATH or from beside the editor, whatever the editor itself runs on (see webgpu_notes/TASKS.md 2.70). It
// holds nothing of NVIDIA's, so it is in every editor: one without it would export a preset that asks for DLSS without
// saying anything.
class DLSSExportPlugin : public EditorExportPlugin {
	GDSOFTCLASS(DLSSExportPlugin, EditorExportPlugin);

	static Vector<String> _find_libraries(const String &p_os_name, bool &r_release, bool p_ray_reconstruction);
	static String _find_licence(const Vector<String> &p_libraries);
	static String _get_library_error(const Ref<EditorExportPreset> &p_preset, bool p_debug, const String &p_os_name);
	static bool _project_uses_dlss();

protected:
	String get_name() const override { return "DLSS"; }

	bool supports_platform(const Ref<EditorExportPlatform> &p_export_platform) const override;
	void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override;

public:
	// What the Linux and Windows export platforms ask before exporting a preset with `dlss/enabled` on. Empty when it
	// can be exported, else every reason it cannot, one a line: the platforms fail on it, so that a game never quietly
	// ends up without DLSS. `p_template_file_name` is the DLSS template the preset needs.
	static String get_preset_error(const Ref<EditorExportPreset> &p_preset, bool p_debug, const String &p_os_name, const String &p_template_file_name, bool p_has_template);
	// A Windows template built with MinGW loads NVIDIA's static library from a DLL, which then has to ship beside it
	// (platform/windows/SCsub). MSVC templates link the library in.
	static bool template_needs_shim(const String &p_template_path);
	static String get_shim_file_name() { return "godot_dlss_ngx.dll"; }
	// NVIDIA's own files must reach the player as they are: signing one again would replace NVIDIA's signature.
	static bool is_nvidia_file(const String &p_file_name);
};
