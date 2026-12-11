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

#ifdef DLSS_ENABLED

#include "dlss_export_plugin.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/os/os.h"
#include "editor/export/editor_export_platform.h"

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

void DLSSExportPlugin::_get_export_options(const Ref<EditorExportPlatform> &p_export_platform, List<EditorExportPlatform::ExportOption> *r_options) const {
	// The editor gathers every plugin's options for every platform, supported or not.
	if (!supports_platform(p_export_platform)) {
		return;
	}
	r_options->push_back(EditorExportPlatform::ExportOption(PropertyInfo(Variant::INT, "dlss/runtime_libraries", PROPERTY_HINT_ENUM, "Automatic,Always,Never"), MODE_AUTOMATIC));
}

void DLSSExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	const int mode = get_option("dlss/runtime_libraries");
	const bool uses_dlss = _project_uses_dlss();
	if (mode == MODE_NEVER || (mode == MODE_AUTOMATIC && !uses_dlss)) {
		return;
	}
	const String arch = get_export_preset()->get("binary_format/architecture");
	if (!arch.is_empty() && arch != "x86_64") {
		get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("DLSS"), vformat(TTR("DLSS runs on x86_64 Linux only; the runtime libraries are not shipped for \"%s\"."), arch));
		return;
	}

	bool release = false;
	// Ray Reconstruction's own model library goes along only for a project that turns it on.
	const Vector<String> libraries = _find_libraries(release, bool(ProjectSettings::get_singleton()->get_setting("rendering/scaling_3d/dlss_ray_reconstruction", false)));
	if (libraries.is_empty()) {
		get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("DLSS"), TTR("This project uses DLSS, but NVIDIA's runtime libraries (libnvidia-ngx-dlss.so) were not found beside the editor or in GODOT_DLSS_PATH, so none were exported. Without them the game falls back to FSR 2 and frame generation is off."));
		return;
	}

	for (const String &library : libraries) {
		add_shared_object(library, Vector<String>());
	}
	if (!release) {
		get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("DLSS"), TTR("Only the \"dev\" DLSS libraries were found, so those were exported. They draw an indicator on screen and a watermark on generated frames. Put NVIDIA's \"rel\" libraries in a dlss/rel folder beside the editor (or in GODOT_DLSS_PATH/rel) before you ship."));
	}
	get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_INFO, TTR("DLSS"), vformat(TTR("Exported NVIDIA's DLSS runtime libraries (%d). The export template must be built with dlss=yes, or the game never loads them."), libraries.size()));
	get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_INFO, TTR("DLSS"), TTR("Before a commercial release that uses DLSS, tell NVIDIA (https://developer.nvidia.com/sw-notification) and put NVIDIA's terms in your end user licence agreement: the libraries are under the NVIDIA RTX SDKs licence, which allows them only inside an application that does more than the SDK does."));
}

#endif // DLSS_ENABLED
