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
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "editor/export/editor_export_platform.h"
#include "editor/export/editor_export_preset.h"

static const char *const LICENCE_FILE_NAME = "NVIDIA-DLSS-LICENSE.txt";

// The runtime libraries, in the order they are looked for: the "rel" ones in GODOT_DLSS_PATH/rel and in dlss/rel beside
// the editor (the SDK's release build, no on-screen indicator, no watermark on generated frames), then whatever sits
// beside the editor itself (the "dev" build the editor runs with, which draws NVIDIA's debugging aids). The names say
// which platform a library is for, so a Linux editor keeps both and exports either.
Vector<String> DLSSExportPlugin::_find_libraries(const String &p_os_name, bool &r_release, bool p_ray_reconstruction) {
	Vector<String> folders;
	const String env_path = OS::get_singleton()->get_environment("GODOT_DLSS_PATH");
	if (!env_path.is_empty()) {
		folders.push_back(env_path.path_join("rel"));
		folders.push_back(env_path);
	}
	const String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
	folders.push_back(exe_dir.path_join("dlss").path_join("rel"));
	folders.push_back(exe_dir);

	const bool windows = p_os_name == "Windows";
	for (const String &folder : folders) {
		Ref<DirAccess> dir = DirAccess::open(folder);
		if (dir.is_null()) {
			continue;
		}
		Vector<String> found;
		for (const String &file : dir->get_files()) {
			const bool is_library = windows ? (file.begins_with("nvngx_dlss") && file.ends_with(".dll")) : (file.begins_with("libnvidia-ngx-dlss") && file.contains(".so."));
			const bool is_ray_reconstruction = file.begins_with(windows ? "nvngx_dlssd" : "libnvidia-ngx-dlssd");
			if (is_library && (p_ray_reconstruction || !is_ray_reconstruction)) {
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

// NVIDIA's licence text goes out with its libraries: it sits with them, one folder up (GODOT_DLSS_PATH beside its rel/)
// or where the editor's build puts it (dlss/ beside the editor).
String DLSSExportPlugin::_find_licence(const Vector<String> &p_libraries) {
	Vector<String> folders;
	if (!p_libraries.is_empty()) {
		folders.push_back(p_libraries[0].get_base_dir());
		folders.push_back(p_libraries[0].get_base_dir().get_base_dir());
	}
	folders.push_back(OS::get_singleton()->get_executable_path().get_base_dir().path_join("dlss"));
	for (const String &folder : folders) {
		const String path = folder.path_join(LICENCE_FILE_NAME);
		if (FileAccess::exists(path)) {
			return path;
		}
	}
	return String();
}

bool DLSSExportPlugin::_project_uses_dlss() {
	const ProjectSettings *ps = ProjectSettings::get_singleton();
	return int(ps->get_setting("rendering/scaling_3d/mode", 0)) == 6 || int(ps->get_setting("rendering/scaling_3d/dlss_frame_generation", 0)) != 0;
}

bool DLSSExportPlugin::supports_platform(const Ref<EditorExportPlatform> &p_export_platform) const {
	return p_export_platform.is_valid() && (p_export_platform->get_os_name() == "Linux" || p_export_platform->get_os_name() == "Windows");
}

String DLSSExportPlugin::_get_library_error(const Ref<EditorExportPreset> &p_preset, bool p_debug, const String &p_os_name) {
	bool release = false;
	const bool ray_reconstruction = bool(p_preset->get_project_setting("rendering/scaling_3d/dlss_ray_reconstruction"));
	const Vector<String> libraries = _find_libraries(p_os_name, release, ray_reconstruction);
	if (libraries.is_empty()) {
		const String library = p_os_name == "Windows" ? "nvngx_dlss.dll" : "libnvidia-ngx-dlss.so";
		return vformat(TTR("DLSS is on for this preset (dlss/enabled), but NVIDIA's runtime libraries (%s) were not found beside the editor or in GODOT_DLSS_PATH."), library);
	}
	// The "dev" libraries draw an indicator and "do not distribute" over the picture, so they never go into a release.
	if (!release && !p_debug) {
		return TTR("Only the \"dev\" DLSS libraries were found, which must not be shipped. Put NVIDIA's \"rel\" libraries in a dlss/rel folder beside the editor (or in GODOT_DLSS_PATH/rel).");
	}
	if (_find_licence(libraries).is_empty()) {
		return vformat(TTR("NVIDIA's licence text, which goes out with its libraries, is missing. Copy LICENSE.txt of the DLSS SDK to dlss/%s beside the editor (or to GODOT_DLSS_PATH)."), LICENCE_FILE_NAME);
	}
	return String();
}

String DLSSExportPlugin::get_preset_error(const Ref<EditorExportPreset> &p_preset, bool p_debug, const String &p_os_name, const String &p_template_file_name, bool p_has_template) {
	const String arch = p_preset->get("binary_format/architecture");
	if (arch != "x86_64") {
		return vformat(TTR("DLSS runs on x86_64 %s only. Turn off \"dlss/enabled\" to export for \"%s\"."), p_os_name, arch);
	}

	PackedStringArray errors;
	if (!p_has_template) {
		const String build = p_os_name == "Windows" ? "`build-linux.sh --dlss-windows-templates` (on Linux) or `build-windows.ps1 -DlssTemplates` (on Windows)" : "`build-linux.sh --dlss-templates`";
		errors.push_back(vformat(TTR("DLSS is on for this preset (dlss/enabled), but the DLSS export template \"%s\" is not installed. Build and install it with %s, or turn \"dlss/enabled\" off."), p_template_file_name, build));
	}
	const String library_error = _get_library_error(p_preset, p_debug, p_os_name);
	if (!library_error.is_empty()) {
		errors.push_back(library_error);
	}
	return String("\n").join(errors);
}

bool DLSSExportPlugin::template_needs_shim(const String &p_template_path) {
	Ref<FileAccess> file = FileAccess::open(p_template_path, FileAccess::READ);
	if (file.is_null()) {
		return false;
	}
	// The name is in the executable's import table. Read in pieces that overlap by the name's length.
	const CharString name = get_shim_file_name().utf8();
	const int name_length = name.length();
	Vector<uint8_t> buffer;
	buffer.resize((1 << 20) + name_length);
	uint8_t *data = buffer.ptrw();
	int kept = 0;
	while (true) {
		const uint64_t read = file->get_buffer(data + kept, buffer.size() - kept);
		const int length = kept + int(read);
		for (int i = 0; i + name_length <= length; i++) {
			if (data[i] == uint8_t(name[0]) && memcmp(data + i, name.get_data(), name_length) == 0) {
				return true;
			}
		}
		if (read == 0) {
			return false;
		}
		kept = MIN(length, name_length - 1);
		memmove(data, data + length - kept, kept);
	}
}

bool DLSSExportPlugin::is_nvidia_file(const String &p_file_name) {
	return p_file_name.begins_with("nvngx_") || p_file_name == LICENCE_FILE_NAME;
}

void DLSSExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	if (!bool(get_option("dlss/enabled"))) {
		if (_project_uses_dlss()) {
			get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_INFO, TTR("DLSS"), TTR("This project uses DLSS, but \"dlss/enabled\" is off in this preset: no NVIDIA file is exported, and the game falls back to FSR 2 with frame generation off."));
		}
		return;
	}

	const String os_name = get_export_platform()->get_os_name();
	bool release = false;
	// Ray Reconstruction's own model library goes along only for a project that turns it on.
	const Vector<String> libraries = _find_libraries(os_name, release, bool(get_export_preset()->get_project_setting("rendering/scaling_3d/dlss_ray_reconstruction")));
	// The platform has already refused the export when there are none.
	if (libraries.is_empty()) {
		return;
	}
	for (const String &library : libraries) {
		add_shared_object(library, Vector<String>());
	}
	const String licence = _find_licence(libraries);
	if (!licence.is_empty()) {
		add_shared_object(licence, Vector<String>());
	}
	if (!release) {
		get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("DLSS"), TTR("Only the \"dev\" DLSS libraries were found, so this debug export has those. Do not hand it out."));
	}
	if (os_name == "Windows" && String(get_export_preset()->get_project_setting("rendering/rendering_device/driver.windows")) == "d3d12") {
		get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("DLSS"), TTR("DLSS runs on the Vulkan driver only, and this project asks for Direct3D 12 on Windows: set \"rendering/rendering_device/driver.windows\" to \"vulkan\"."));
	}
	get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_INFO, TTR("DLSS"), vformat(TTR("Exported NVIDIA's DLSS runtime libraries (%d)."), libraries.size()));
	get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_INFO, TTR("DLSS"), TTR("Before a commercial release that uses DLSS, tell NVIDIA (https://developer.nvidia.com/sw-notification), put NVIDIA's terms in your end user licence agreement and show the NVIDIA attribution: see \"Shipping DLSS in your own game\" in the manual."));
}
