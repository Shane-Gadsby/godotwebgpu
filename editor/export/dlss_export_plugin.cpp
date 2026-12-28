/**************************************************************************/
/*  dlss_export_plugin.cpp                                                */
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

#include "dlss_export_plugin.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/os/os.h"
#include "editor/export/editor_export_platform.h"
#include "editor/export/editor_export_preset.h"

// The runtime libraries, in the order they are looked for: the "rel" ones in GODOT_DLSS_PATH/rel and in dlss/rel beside
// the editor (the SDK's release build, no on-screen indicator, no watermark on generated frames), then whatever sits
// beside the editor itself (the "dev" build the editor runs with, which draws NVIDIA's debugging aids).
Vector<String> DLSSExportPlugin::_find_libraries(bool &r_release, bool p_ray_reconstruction) {
	Vector<String> folders;
	const String env_path = OS::get_singleton()->get_environment("GODOT_DLSS_PATH");
	if (!env_path.is_empty()) {
		folders.push_back(env_path.path_join("rel"));
		folders.push_back(env_path);
	}
	const String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
	folders.push_back(exe_dir.path_join("dlss").path_join("rel"));
	folders.push_back(exe_dir);

	for (const String &folder : folders) {
		Ref<DirAccess> dir = DirAccess::open(folder);
		if (dir.is_null()) {
			continue;
		}
		Vector<String> found;
		for (const String &file : dir->get_files()) {
			if (file.begins_with("libnvidia-ngx-dlss") && file.contains(".so.") && (p_ray_reconstruction || !file.begins_with("libnvidia-ngx-dlssd"))) {
				found.push_back(folder.path_join(file));
			}
		}
		if (!found.is_empty()) {
			r_release = folder.ends_with("rel");
			return found;
		}
	}
	return Vector<String>();
}

bool DLSSExportPlugin::_project_uses_dlss() {
	const ProjectSettings *ps = ProjectSettings::get_singleton();
	return int(ps->get_setting("rendering/scaling_3d/mode", 0)) == 6 || int(ps->get_setting("rendering/scaling_3d/dlss_frame_generation", 0)) != 0;
}

bool DLSSExportPlugin::supports_platform(const Ref<EditorExportPlatform> &p_export_platform) const {
	return p_export_platform.is_valid() && p_export_platform->get_os_name() == "Linux";
}

String DLSSExportPlugin::get_library_error(const Ref<EditorExportPreset> &p_preset, bool p_debug) {
	bool release = false;
	const bool ray_reconstruction = bool(p_preset->get_project_setting("rendering/scaling_3d/dlss_ray_reconstruction"));
	if (_find_libraries(release, ray_reconstruction).is_empty()) {
		return TTR("DLSS is on for this preset (dlss/enabled), but NVIDIA's runtime libraries (libnvidia-ngx-dlss.so) were not found beside the editor or in GODOT_DLSS_PATH.");
	}
	// The "dev" libraries draw an indicator and "do not distribute" over the picture, so they never go into a release.
	if (!release && !p_debug) {
		return TTR("Only the \"dev\" DLSS libraries were found, which must not be shipped. Put NVIDIA's \"rel\" libraries in a dlss/rel folder beside the editor (or in GODOT_DLSS_PATH/rel).");
	}
	return String();
}

void DLSSExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	if (!bool(get_option("dlss/enabled"))) {
		if (_project_uses_dlss()) {
			get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_INFO, TTR("DLSS"), TTR("This project uses DLSS, but \"dlss/enabled\" is off in this preset: no NVIDIA file is exported, and the game falls back to FSR 2 with frame generation off."));
		}
		return;
	}

	bool release = false;
	// Ray Reconstruction's own model library goes along only for a project that turns it on.
	const Vector<String> libraries = _find_libraries(release, bool(get_export_preset()->get_project_setting("rendering/scaling_3d/dlss_ray_reconstruction")));
	// The platform has already refused the export when there are none.
	for (const String &library : libraries) {
		add_shared_object(library, Vector<String>());
	}
	if (libraries.is_empty()) {
		return;
	}
	if (!release) {
		get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("DLSS"), TTR("Only the \"dev\" DLSS libraries were found, so this debug export has those. Do not hand it out."));
	}
	get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_INFO, TTR("DLSS"), vformat(TTR("Exported NVIDIA's DLSS runtime libraries (%d)."), libraries.size()));
	get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_INFO, TTR("DLSS"), TTR("Before a commercial release that uses DLSS, tell NVIDIA (https://developer.nvidia.com/sw-notification), put NVIDIA's terms in your end user licence agreement and show the NVIDIA attribution: see \"Shipping DLSS in your own game\" in the manual."));
}
