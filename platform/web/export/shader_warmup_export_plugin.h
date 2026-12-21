/**************************************************************************/
/*  shader_warmup_export_plugin.h                                         */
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

// The Web export's "Compile shaders while loading" (shader_warmup/compile_shaders_while_loading, board task 382): a WebGL 2
// build compiles the shader programs a game uses before its first frame, from a list the export puts in the pack
// (ShaderWarmupGLES3, drivers/gles3). The list comes from
// - a recording of the project's scenes, materials and environments: the editor starts itself once more with the
//   Compatibility renderer in a small window of its own, plays each for a few frames with its scripts removed, and the run
//   writes down every program the renderer compiled (shader_warmup/record_scenes), and
// - lists recorded by playing the game (`--gl-shader-record <file>`), for what only code makes appear (shader_warmup/extra_lists).
class WebShaderWarmupExportPlugin : public EditorExportPlugin {
	GDCLASS(WebShaderWarmupExportPlugin, EditorExportPlugin);

public:
	// The most programs a list may hold before the export warns: every one stays in the GPU's memory once compiled.
	static constexpr int PROGRAM_WARNING_COUNT = 1500;
	static constexpr int RECORDING_TIMEOUT_SECONDS = 900;

	String get_name() const override { return "WebShaderWarmup"; }

	// The GDScript the recording child runs (see walker above in the source), for tests.
	static String get_recorder_script();

protected:
	void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override;

private:
	bool _record_scenes(Vector<PackedByteArray> &r_lists);
};
