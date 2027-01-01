/**************************************************************************/
/*  web_main.cpp                                                          */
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

#include "display_server_web.h"
#include "godot_js.h"
#include "os_web.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/file_access_pack.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/os/main_loop.h"
#include "core/os/os.h"
#include "core/profiling/profiling.h"
#include "main/main.h"
#include "servers/rendering/rendering_server.h"

#ifdef GLES3_ENABLED
#include "drivers/gles3/shader_warmup_gles3.h"
#include "drivers/gles3/storage/config.h"
#endif

#ifdef TOOLS_ENABLED
#include "core/io/file_access.h"
#include "editor/editor_debugger_server_messageport.h"
#include "editor/editor_node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h" // SceneTree only forward declares it.
#endif

#include <emscripten/emscripten.h>

#include <cstdlib>

static OS_Web *os = nullptr;
#ifndef PROXY_TO_PTHREAD_ENABLED
static uint64_t target_ticks = 0;
#endif

static bool main_started = false;
static bool shutdown_complete = false;

void exit_callback() {
	if (!shutdown_complete) {
		return; // Still waiting.
	}
	if (main_started) {
		Main::cleanup();
		main_started = false;
	}
	int exit_code = OS_Web::get_singleton()->get_exit_code();
	delete os; // We used a normal new, so it needs a normal delete.
	os = nullptr;
	godot_cleanup_profiler();
	emscripten_force_exit(exit_code); // Exit runtime.
}

void cleanup_after_sync() {
	shutdown_complete = true;
}

#ifdef GLES3_ENABLED
static void _shader_warmup_frame() {
	if (ShaderWarmupGLES3::is_behind()) {
		ShaderWarmupGLES3::step(ShaderWarmupGLES3::frame_budget_ms);
	}
	ShaderWarmupGLES3::save_memory();
}

// What earlier runs compiled during play (board task 855). Only where the browser compiles in parallel: elsewhere each
// would have to be waited for, at the start or in a frame.
static PackedByteArray _remembered_shaders() {
	if (!bool(GLOBAL_GET("rendering/gl_compatibility/remember_shaders")) || ShaderWarmupGLES3::is_recording() || !OS::get_singleton()->is_userfs_persistent() || !GLES3::Config::get_singleton()->parallel_shader_compile_supported) {
		return PackedByteArray();
	}
	const uint64_t project = PackedData::get_singleton() ? PackedData::get_singleton()->get_content_fingerprint() : 0;
	return ShaderWarmupGLES3::remember_start(ShaderWarmupGLES3::get_memory_path(), ShaderWarmupGLES3::get_memory_key(project));
}
#endif

void main_loop_callback() {
	// With the separate render thread, the iteration runs while the render thread is still drawing the
	// previous frame, and waits for it in RenderingServer::sync_previous_draw(), after process(), as
	// on every other platform. Waiting here instead, before the iteration, ran game logic and
	// rendering one after the other (TASKS.md 2.91).
#ifndef PROXY_TO_PTHREAD_ENABLED
	uint64_t current_ticks = os->get_ticks_usec();
#endif

#ifdef GLES3_ENABLED
	// The programs left for behind the game, and the list of those compiled during play.
	if (ShaderWarmupGLES3::is_behind() || ShaderWarmupGLES3::has_unsaved_memory()) {
		RenderingServer::get_singleton()->call_on_render_thread(callable_mp_static(&_shader_warmup_frame));
	}
#endif

	bool force_draw = DisplayServerWeb::get_singleton()->check_size_force_redraw();
	if (force_draw) {
		if (!DisplayServerWeb::get_singleton()->is_context_lost()) {
			Main::force_redraw();
		}
#ifndef PROXY_TO_PTHREAD_ENABLED
	} else if (current_ticks < target_ticks) {
		return; // Skip frame.
#endif
	}

#ifndef PROXY_TO_PTHREAD_ENABLED
	int max_fps = Engine::get_singleton()->get_max_fps();
	if (max_fps > 0) {
		if (current_ticks - target_ticks > 1000000) {
			// When the window loses focus, we stop getting updates and accumulate delay.
			// For this reason, if the difference is too big, we reset target ticks to the current ticks.
			target_ticks = current_ticks;
		}
		target_ticks += (uint64_t)(1000000 / max_fps);
	}
#endif

	if (os->main_loop_iterate()) {
		emscripten_cancel_main_loop(); // Cancel current loop and set the cleanup one.
		emscripten_set_main_loop(exit_callback, -1, false);
		godot_js_os_finish_async(cleanup_after_sync);
	}
}

void print_web_header() {
	// Emscripten.
	char *emscripten_version_char = godot_js_emscripten_get_version();
	String emscripten_version = vformat("Emscripten %s", emscripten_version_char);
	// `free()` is used here because it's not memory that was allocated by Godot.
	free(emscripten_version_char);

	// Build features.
	String thread_support = OS::get_singleton()->has_feature("threads")
			? "multi-threaded"
			: "single-threaded";
	String extensions_support = OS::get_singleton()->has_feature("web_extensions")
			? "GDExtension support"
			: "no GDExtension support";

	Vector<String> build_configuration = { emscripten_version, thread_support, extensions_support };
	print_line(vformat("Build configuration: %s.", String(", ").join(build_configuration)));
}

// Startup is run as a small state machine, one step per animation frame, rather than
// as one unbroken block. Every step below used to run back-to-back inside the single
// `callMain()` call, which is exactly why no amount of JS-side progress reporting could
// ever show up during the load: the thread that would have painted it was the one
// blocked for the whole startup, and it only returned to the browser once the first
// frame was already on screen. Returning between steps gives the browser a chance to
// paint the phase progress `OS_Web::benchmark_end_measure()` reports, so the loading
// bar can move through the startup instead of stopping at "download complete".
//
// The two-phase `Main::setup()`/`Main::setup2()` split this relies on is the same one
// Android and iOS already use (`java_godot_lib_jni.cpp`, `main_ios.mm`); it is not new
// engine surgery. Granularity is bounded by the longest single phase -- `Servers:Rendering`
// is ~500 ms on its own and cannot be broken up from here -- so the bar advances in a
// handful of real increments, not smoothly. See webgpu_notes/TASKS.md Task 14.
enum StartupStep {
	STARTUP_STEP_RENDER_THREAD,
	STARTUP_STEP_SETUP2,
	STARTUP_STEP_START,
	STARTUP_STEP_SHADER_WARMUP,
	STARTUP_STEP_FIRST_FRAME,
};

static StartupStep startup_step = STARTUP_STEP_RENDER_THREAD;

// Shuts down cleanly from inside a startup step, where simply returning an exit code
// from `godot_web_main()` is no longer possible (it has already returned).
static void startup_failed() {
	emscripten_cancel_main_loop();
	emscripten_set_main_loop(exit_callback, -1, false);
	godot_js_os_finish_async(cleanup_after_sync);
}

void startup_step_callback() {
	switch (startup_step) {
		case STARTUP_STEP_RENDER_THREAD: {
			// With rendering on its own thread, that thread creates its WebGPU device before setup2
			// blocks the main thread in RenderingServer::init(): Chrome only resolves a worker's
			// device request while the page's main thread is free (TASKS.md 2.5). Wait a frame at a
			// time; render_thread_prestart() was called from godot_web_main().
#if defined(WEBGPU_ENABLED) && defined(THREADS_ENABLED)
			if (OS::get_singleton()->is_separate_thread_rendering_enabled() && DisplayServerWeb::render_thread_prestart_status() == 0) {
				return;
			}
#endif
			startup_step = STARTUP_STEP_SETUP2;
			[[fallthrough]];
		}
		case STARTUP_STEP_SETUP2: {
			if (Main::setup2() != OK) {
				// Matches what Android does with the same failure (`java_godot_lib_jni.cpp`):
				// report and exit. `Main::setup()`'s own `error:` cleanup is not reachable
				// from here, and `Main::cleanup()` is not safe to call on a setup that never
				// completed -- which is why `main_started` is still false at this point.
				ERR_PRINT("Unable to complete engine setup!");
				startup_failed();
				return;
			}

			print_web_header();

			main_started = true;

			// Ease up compatibility.
			ResourceLoader::set_abort_on_missing_resources(false);

			startup_step = STARTUP_STEP_START;
		} break;

		case STARTUP_STEP_START: {
			int ret = Main::start();
			os->set_exit_code(ret);
			os->get_main_loop()->initialize();
#ifdef TOOLS_ENABLED
			if (Engine::get_singleton()->is_project_manager_hint() && FileAccess::exists("/tmp/preload.zip")) {
				PackedStringArray ps;
				ps.push_back("/tmp/preload.zip");
				SceneTree::get_singleton()->get_root()->emit_signal(SNAME("files_dropped"), ps);
			}
#endif
			startup_step = STARTUP_STEP_FIRST_FRAME;
#ifdef GLES3_ENABLED
			// "Compile shaders while loading" (the Web export's shader_warmup/compile_while_loading): the export put a list
			// of the shader programs the game uses in its pack. They compile over the next frames, before the first one is
			// drawn, so the page keeps painting and the first frames do not stall on the browser's compiler.
			if (RenderingServer::get_singleton()->get_current_rendering_driver_name() == "opengl3") {
				const String path = ShaderWarmupGLES3::get_pack_path();
				const PackedByteArray listed = FileAccess::exists(path) ? FileAccess::get_file_as_bytes(path) : PackedByteArray();
				const PackedByteArray remembered = _remembered_shaders();
				if ((!listed.is_empty() || !remembered.is_empty()) && ShaderWarmupGLES3::start(listed, remembered)) {
					if (ShaderWarmupGLES3::get_total() > 0) {
						godot_js_os_startup_progress(vformat("ShaderWarmup:0/%d", ShaderWarmupGLES3::get_total()).utf8().get_data(), 0.0);
						startup_step = STARTUP_STEP_SHADER_WARMUP;
					} else {
						// Nothing to wait for: all of it compiles behind the game.
						ShaderWarmupGLES3::step(0.0);
						ShaderWarmupGLES3::print_summary();
					}
				}
			}
#endif
		} break;

		case STARTUP_STEP_SHADER_WARMUP: {
#ifdef GLES3_ENABLED
			// A few milliseconds of compiling a frame: the page stays responsive and the bar moves.
			const bool done = ShaderWarmupGLES3::step(ShaderWarmupGLES3::frame_budget_ms);
			godot_js_os_startup_progress(vformat("ShaderWarmup:%d/%d", ShaderWarmupGLES3::get_done(), ShaderWarmupGLES3::get_total()).utf8().get_data(), 0.0);
			if (!done) {
				return;
			}
			if (!GLES3::Config::get_singleton()->parallel_shader_compile_supported) {
				// One at a time, each of the others would stall a frame of the game: left until they are needed.
				ShaderWarmupGLES3::drop_behind();
			}
			ShaderWarmupGLES3::print_summary();
#endif
			startup_step = STARTUP_STEP_FIRST_FRAME;
			[[fallthrough]];
		}

		case STARTUP_STEP_FIRST_FRAME: {
			// Hand over to the real main loop. The first iteration is run immediately
			// rather than waiting for the next frame: we are inside an animation frame
			// already and want to draw on the newly set up canvas straight away.
			emscripten_cancel_main_loop();
			emscripten_set_main_loop(main_loop_callback, -1, false);
			main_loop_callback();

			// Nothing further is bracketed by `main.cpp`, so report the last stretch --
			// main-loop initialization and the first rendered frame -- explicitly, or the
			// loading bar would stop just short of done on every load.
			godot_js_os_startup_progress("Startup:First Frame", 0.0);
		} break;
	}
}

/// When calling main, it is assumed FS is setup and synced.
extern EMSCRIPTEN_KEEPALIVE int godot_web_main(int argc, char *argv[]) {
	godot_init_profiler();

	os = new OS_Web();

#ifdef TOOLS_ENABLED
	EditorNode::add_init_callback(&EditorDebuggerServerMessagePort::initialize);
#endif

	// We must override main when testing is enabled
	TEST_MAIN_OVERRIDE

	Error err = Main::setup(argv[0], argc - 1, &argv[1], false);

	// Proper shutdown in case of setup failure.
	if (err != OK) {
		// Will only exit after sync.
		emscripten_set_main_loop(exit_callback, -1, false);
		godot_js_os_finish_async(cleanup_after_sync);
		if (err == ERR_HELP) { // Returned by --help and --version, so success.
			return EXIT_SUCCESS;
		}
		return EXIT_FAILURE;
	}

#if defined(WEBGPU_ENABLED) && defined(THREADS_ENABLED)
	if (OS::get_singleton()->is_separate_thread_rendering_enabled()) {
		DisplayServerWeb::render_thread_prestart();
	}
#endif

	// The rest of the startup runs one step per frame from here on; see above.
	emscripten_set_main_loop(startup_step_callback, -1, false);

	return EXIT_SUCCESS;
}
