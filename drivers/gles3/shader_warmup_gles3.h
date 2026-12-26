/**************************************************************************/
/*  shader_warmup_gles3.h                                                 */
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

#ifdef GLES3_ENABLED

#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/dictionary.h"
#include "drivers/gles3/shader_gles3.h"

// Which shader programs a project's game uses, recorded so the next run can compile them before the game starts.
//
// WebGL cannot take a precompiled shader binary, and the browser compiles each program the first time something is
// drawn with it, which is a stall of tens of milliseconds a program. A list of the programs a game used lets the web
// build issue all of them while its loading screen is up, spread over frames, with the browser compiling in parallel
// (KHR_parallel_shader_compile) where it can. webgpu_notes/TASKS.md names the design (board task 382).
//
// A program is identified by the shader it belongs to (the name of its ShaderGLES3), the key of the code its version
// was built from (`ShaderGLES3::_version_get_key()`), the variant and the specialization bits. The list also holds
// that code, so a program of a user shader can be compiled before the game has loaded the shader: a hidden version
// holds it, and the real version of the same code shares its programs (`version_set()`) rather than compiling them again.
class ShaderWarmupGLES3 {
public:
	// Recording: every program the run binds (draws with), written by `save_record()`.
	static bool is_recording() { return recording; }
	static void set_recording(bool p_enable) {
		recording = p_enable;
		ShaderGLES3::record_binds = p_enable;
	}
	static void record_bind(ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version, uint32_t p_variant, uint64_t p_specialization);
	// The recorded list as the bytes of a file (see `merge_lists()`). Empty when nothing was recorded.
	static PackedByteArray get_record();
	static Error save_record(const String &p_path);

	// Lists. A file is a magic, a format version, the size and a Zstandard-compressed Variant; `merge_lists()` joins
	// several (the union of their programs, in order), and `count_programs()` says how many programs a list holds
	// (0 for bytes that are not a list).
	static PackedByteArray merge_lists(const Vector<PackedByteArray> &p_lists);
	// A list from its parts, for tests: an Array of Dictionaries with "shader" (the ShaderGLES3's name), "key", "payload" (a
	// Dictionary of the version's code) and "programs" (a PackedInt64Array of variant, specialization pairs).
	static PackedByteArray make_list(const Array &p_versions);
	// The same, read back.
	static Array read_list(const PackedByteArray &p_list);
	static int count_programs(const PackedByteArray &p_list);

	// Replaying.
	static bool is_tracking() { return tracking; }
	// Reads a list and queues its programs. False when it is not a list or holds nothing to compile.
	static bool start(const PackedByteArray &p_list);
	static bool start_from_file(const String &p_path);
	// Where the Web export puts the list in the game's pack.
	static String get_pack_path() { return "res://.godot/gl_shader_warmup.bin"; }
	// How the replay is paced: programs handed to the driver at once, and the time a frame spends on starting more
	// (`--gl-shader-warmup-inflight`, `--gl-shader-warmup-budget`, for measuring).
	// Few at once: a browser compiles what is queued on the same thread that answers the renderer, so reading a finished
	// program waits for the compiles queued before it, and the main thread waits with it. More than this compiles no
	// faster. It only matters where a program can be left compiling (a browser with KHR_parallel_shader_compile).
	static inline uint32_t max_in_flight = 3;
	static inline double frame_budget_ms = 6.0;
	// Compiles for about `p_budget_ms`, then returns whether everything is done.
	static bool step(double p_budget_ms);
	static int get_total();
	static int get_done();
	// Frees what the recording and the replay hold (at shutdown: nothing here may outlive the engine's own allocators).
	static void finalize();
	// Programs compiled before the game (not counting those already there) and the time they took.
	static void print_summary();

	// Called by ShaderGLES3.
	static void shader_registered(ShaderGLES3 *p_shader);
	static void shader_unregistered(ShaderGLES3 *p_shader);
	static void version_set(ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version);
	// A program compiled on the spot (a miss), for the statistics: `miss_begin()` returns the time to pass on.
	static uint64_t miss_begin();
	static void miss_end(ShaderGLES3 *p_shader, uint32_t p_variant, uint64_t p_specialization, uint64_t p_begin);

private:
	static inline bool recording = false;
	static inline bool tracking = false;
};

#endif // GLES3_ENABLED
