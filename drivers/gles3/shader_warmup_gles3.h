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

	// A list also says which programs the game's first frames bind: the export waits for those and compiles the rest
	// behind the game. A recording marks what it binds in its first `START_FRAMES` drawn frames (the export's recorder
	// plays the main scene first), and merging lists keeps a mark that any of them has.
	static constexpr uint64_t START_FRAMES = 4;

	// What differs between the machine a list was recorded on and the one that replays it.
	struct DeviceTraits {
		bool depth_prepass = true;
		bool float_textures = true;
		int positional_shadow_quality = 0;
		int directional_shadow_quality = 0;
	};
	// Rewrites a listed program into the one this device will draw. False when the device never draws it.
	static bool filter_program(const String &p_shader, uint32_t p_variant, uint64_t &r_specialization, const DeviceTraits &p_device);

	// Lists. A file is a magic, a format version, the size and a Zstandard-compressed Variant; `merge_lists()` joins
	// several (the union of their programs, in order), and `count_programs()` says how many programs a list holds
	// (0 for bytes that are not a list).
	// With `p_all_at_start`, every program is marked as one the game waits for.
	static PackedByteArray merge_lists(const Vector<PackedByteArray> &p_lists, bool p_all_at_start = false);
	// A list from its parts, for tests: an Array of Dictionaries with "shader" (the ShaderGLES3's name), "key", "payload" (a
	// Dictionary of the version's code), "programs" (a PackedInt64Array of variant, specialization pairs) and optionally
	// "start" (a PackedByteArray, one for each pair: 1 for a program of the first frames).
	static PackedByteArray make_list(const Array &p_versions);
	// The same, read back.
	static Array read_list(const PackedByteArray &p_list);
	static int count_programs(const PackedByteArray &p_list);
	static int count_start_programs(const PackedByteArray &p_list);

	// What was compiled during play is remembered in a file, and compiled behind the game at the next start (board task
	// 855): what the export's list missed, on this device's own variants. The file is kept for one build of the engine and
	// one content of the project's packs (`get_memory_key()`), and holds at most `MEMORY_MAX_PROGRAMS` programs in
	// `MEMORY_MAX_BYTES`, the oldest going first.
	static constexpr int MEMORY_MAX_PROGRAMS = 256;
	static constexpr int MEMORY_MAX_BYTES = 512 * 1024;
	// Where the web build keeps it.
	static String get_memory_path() { return "user://gl_shader_memory.bin"; }
	// Call once the renderer's shaders are all set up. `p_project` changes with the project's content.
	static String get_memory_key(uint64_t p_project);
	// The file's bytes for a list, and the list read back: empty when the bytes are not such a file, or are for another key.
	static PackedByteArray encode_memory(const String &p_key, const PackedByteArray &p_list);
	static PackedByteArray decode_memory(const String &p_key, const PackedByteArray &p_bytes);
	// The list with its oldest versions dropped until it is within both limits.
	static PackedByteArray cap_list(const PackedByteArray &p_list, int p_max_programs, int p_max_bytes);
	// Starts remembering, and returns what earlier runs remembered (empty when there is nothing usable): pass it to
	// `start()`.
	static PackedByteArray remember_start(const String &p_path, const String &p_key);
	static void remember_bind(ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version, uint32_t p_variant, uint64_t p_specialization);
	static bool has_unsaved_memory() { return memory_dirty; }
	// Writes the file when what was added has been quiet for a moment (or has waited long enough), or at once.
	static void save_memory(bool p_now = false);

	// Replaying.
	static bool is_tracking() { return tracking; }
	// Reads a list and queues its programs. False when it is not a list or holds nothing to compile.
	// What `p_remembered` (see `remember_start()`) holds and the list does not compiles behind the game, after the rest.
	static bool start(const PackedByteArray &p_list, const PackedByteArray &p_remembered = PackedByteArray());
	static bool start_from_file(const String &p_path);
	// Where the Web export puts the list in the game's pack.
	static String get_pack_path() { return "res://.godot/gl_shader_warmup.bin"; }
	// How the replay is paced: programs handed to the driver at once, and the time a frame spends on starting more
	// (`--gl-shader-warmup-inflight`, `--gl-shader-warmup-budget`, for measuring).
	// Few at once: a browser compiles what is queued on the same thread that answers the renderer, so reading a finished
	// program waits for the compiles queued before it, and the main thread waits with it. Six keeps the warm-up about as
	// long as more would, with much shorter holds than 16; 3 held less but took about 20% longer (the user's choice,
	// task 940). It only matters where a program can be left compiling (a browser with KHR_parallel_shader_compile).
	static inline uint32_t max_in_flight = 6;
	static inline double frame_budget_ms = 6.0;
	// Compiles for about `p_budget_ms`, then returns whether the game may start: the programs of its first frames are
	// done. Further calls compile the others, a few at a time (`MAX_BEHIND_IN_FLIGHT`), until `is_complete()`.
	static bool step(double p_budget_ms);
	static constexpr uint32_t MAX_BEHIND_IN_FLIGHT = 2;
	static bool is_behind() { return behind; }
	static bool is_complete() { return !behind && !holding; }
	// Gives up what has not been started (without a way to compile in parallel, each would stall a frame of the game, and
	// is as well compiled when something first needs it).
	static void drop_behind();
	// The programs the game waits for, and how many of them are done.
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
	static AHashMap<uint64_t, ShaderGLES3::Version::Specialization> &_programs_of(ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version, uint32_t p_variant);
	static void _start_job(uint32_t p_job);
	static bool _finish_job(uint32_t p_job);

	static inline bool recording = false;
	static inline bool memory_dirty = false;
	static inline bool tracking = false;
	static inline bool holding = false; // Programs the game waits for are left.
	static inline bool behind = false; // It has started, and programs are left.
};

#endif // GLES3_ENABLED
