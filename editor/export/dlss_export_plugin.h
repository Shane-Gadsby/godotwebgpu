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

#ifdef DLSS_ENABLED

#include "editor/export/editor_export_plugin.h"

// Ships NVIDIA's DLSS runtime libraries (libnvidia-ngx-dlss.so, and libnvidia-ngx-dlssg.so for Frame Generation) beside a
// Linux export, the "rel" builds that carry no overlay or watermark, and says in the export log what NVIDIA's licence asks
// of a commercial release. The libraries are never part of the engine: they are copied from the folder this editor was
// built with (see webgpu_notes/TASKS.md 2.70).
class DLSSExportPlugin : public EditorExportPlugin {
	GDSOFTCLASS(DLSSExportPlugin, EditorExportPlugin);

	enum Mode {
		MODE_AUTOMATIC,
		MODE_ALWAYS,
		MODE_NEVER,
	};

	static Vector<String> _find_libraries(bool &r_release, bool p_ray_reconstruction);
	static bool _project_uses_dlss();

protected:
	String get_name() const override { return "DLSS"; }

	bool supports_platform(const Ref<EditorExportPlatform> &p_export_platform) const override;
	void _get_export_options(const Ref<EditorExportPlatform> &p_export_platform, List<EditorExportPlatform::ExportOption> *r_options) const override;
	void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override;
};

#endif // DLSS_ENABLED
