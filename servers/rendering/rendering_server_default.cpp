/**************************************************************************/
/*  rendering_server_default.cpp                                          */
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

#include "rendering_server_default.h"
#ifdef RD_ENABLED
#include "servers/rendering/renderer_rd/effects/fsr3_frame_generation.h"
#endif
#if defined(RD_ENABLED) && defined(DLSS_ENABLED)
#include "servers/rendering/renderer_rd/effects/dlss_frame_generation.h"
#endif

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/profiling/profiling.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rd_hitch_stats.h"
#include "servers/rendering/renderer_canvas_cull.h"
#include "servers/rendering/renderer_scene_cull.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/rendering/rendering_streaming_budget.h"

#ifndef XR_DISABLED
#include "servers/xr/xr_server.h"
#endif

// careful, these may run in different threads than the rendering server

int RenderingServerDefault::changes = 0;

/* FREE */

void RenderingServerDefault::_free(RID p_rid) {
	if (unlikely(p_rid.is_null())) {
		return;
	}
	if (RSG::utilities->free(p_rid)) {
		return;
	}
	if (RSG::canvas->free(p_rid)) {
		return;
	}
	if (RSG::viewport->free(p_rid)) {
		return;
	}
	if (RSG::scene->free(p_rid)) {
		return;
	}
}

/* STREAMING */

void RenderingServerDefault::_pace_queued_upload(uint64_t p_bytes) {
	// Small resources are not worth a wait, as in RenderingDevice's own pacing. The main thread never waits: nothing
	// would advance the frame while it did.
	if (p_bytes < 16384 || Thread::is_main_thread()) {
		return;
	}
	RenderingStreamingBudget *budget = RenderingStreamingBudget::get_singleton();
	if (budget && budget->is_upload_pacing_active()) {
		budget->wait_for_upload(p_bytes);
	}
}

uint64_t RenderingServerDefault::_images_size(const Vector<Ref<Image>> &p_images) {
	uint64_t bytes = 0;
	for (const Ref<Image> &image : p_images) {
		if (image.is_valid()) {
			bytes += image->get_data_size();
		}
	}
	return bytes;
}

uint64_t RenderingServerDefault::_surface_size(const RenderingServerTypes::SurfaceData &p_surface) {
	uint64_t bytes = p_surface.vertex_data.size() + p_surface.attribute_data.size() + p_surface.skin_data.size() + p_surface.index_data.size() + p_surface.blend_shape_data.size();
	for (const RenderingServerTypes::SurfaceData::LOD &lod : p_surface.lods) {
		bytes += lod.index_data.size();
	}
	return bytes;
}

/* EVENT QUEUING */

void RenderingServerDefault::request_frame_drawn_callback(const Callable &p_callable) {
	frame_drawn_callbacks.push_back(p_callable);
}

void RenderingServerDefault::_draw(bool p_swap_buffers, double frame_step) {
	GodotProfileZoneGroupedFirst(_profile_zone, "rasterizer->begin_frame");
	{
		RD_HITCH_SCOPE(SLOT_RS_BEGIN_FRAME);
		RSG::rasterizer->begin_frame(frame_step);
	}

	TIMESTAMP_BEGIN()

	uint64_t time_usec = OS::get_singleton()->get_ticks_usec();

	RENDER_TIMESTAMP("Prepare Render Frame");

#ifndef XR_DISABLED
	GodotProfileZoneGrouped(_profile_zone, "xr_server->pre_render");
	XRServer *xr_server = XRServer::get_singleton();
	if (xr_server != nullptr) {
		// Let XR server know we're about to render a frame.
		xr_server->pre_render();
	}
#endif // XR_DISABLED

	GodotProfileZoneGrouped(_profile_zone, "scene->update");
	{
		RD_HITCH_SCOPE(SLOT_RS_SCENE_UPDATE);
		RSG::scene->update(); //update scenes stuff before updating instances
	}
	GodotProfileZoneGrouped(_profile_zone, "canvas->update");
	RSG::canvas->update();

	frame_setup_time = double(OS::get_singleton()->get_ticks_usec() - time_usec) / 1000.0;

	GodotProfileZoneGrouped(_profile_zone, "particles_storage->update_particles");
	RSG::particles_storage->update_particles(); //need to be done after instances are updated (colliders and particle transforms), and colliders are rendered

	GodotProfileZoneGrouped(_profile_zone, "scene->render_probes");
	RSG::scene->render_probes();

	GodotProfileZoneGrouped(_profile_zone, "viewport->draw_viewports");
	{
		RD_HITCH_SCOPE(SLOT_RS_VIEWPORTS);
		RSG::viewport->draw_viewports(p_swap_buffers);
	}

	// After the viewports, so a readback requested during this frame sees what this frame drew.
	GodotProfileZoneGrouped(_profile_zone, "texture_storage->texture_2d_get_async");
	_process_texture_readbacks();

	GodotProfileZoneGrouped(_profile_zone, "canvas_render->update");
	RSG::canvas_render->update();

	GodotProfileZoneGrouped(_profile_zone, "rasterizer->end_frame");
	{
		RD_HITCH_SCOPE(SLOT_RS_END_FRAME);
		RSG::rasterizer->end_frame(p_swap_buffers);
	}

#ifndef XR_DISABLED
	if (xr_server != nullptr) {
		GodotProfileZone("xr_server->end_frame");
		// let our XR server know we're done so we can get our frame timing
		xr_server->end_frame();
	}
#endif // XR_DISABLED

	GodotProfileZoneGrouped(_profile_zone, "update_visibility_notifiers");
	RSG::canvas->update_visibility_notifiers();
	RSG::scene->update_visibility_notifiers();

	GodotProfileZoneGrouped(_profile_zone, "post_draw_steps");
	if (create_thread) {
		callable_mp(this, &RenderingServerDefault::_run_post_draw_steps).call_deferred();
	} else {
		_run_post_draw_steps();
	}

	if (RSG::utilities->get_captured_timestamps_count()) {
		GodotProfileZoneGrouped(_profile_zone, "frame_profile");
		Vector<RenderingServerTypes::FrameProfileArea> new_profile;
		if (RSG::utilities->capturing_timestamps) {
			new_profile.resize(RSG::utilities->get_captured_timestamps_count());
		}

		uint64_t base_cpu = RSG::utilities->get_captured_timestamp_cpu_time(0);
		uint64_t base_gpu = RSG::utilities->get_captured_timestamp_gpu_time(0);
		for (uint32_t i = 0; i < RSG::utilities->get_captured_timestamps_count(); i++) {
			uint64_t time_cpu = RSG::utilities->get_captured_timestamp_cpu_time(i);
			uint64_t time_gpu = RSG::utilities->get_captured_timestamp_gpu_time(i);

			String name = RSG::utilities->get_captured_timestamp_name(i);

			if (name.begins_with("vp_")) {
				RSG::viewport->handle_timestamp(name, time_cpu, time_gpu);
			}

			if (RSG::utilities->capturing_timestamps) {
				new_profile.write[i].gpu_msec = double((time_gpu - base_gpu) / 1000) / 1000.0;
				new_profile.write[i].cpu_msec = double(time_cpu - base_cpu) / 1000.0;
				new_profile.write[i].name = RSG::utilities->get_captured_timestamp_name(i);
			}
		}

		frame_profile = new_profile;
	}

	frame_profile_frame = RSG::utilities->get_captured_timestamps_frame();

	if (print_gpu_profile) {
		GodotProfileZoneGrouped(_profile_zone, "gpu_profile");
		if (print_frame_profile_ticks_from == 0) {
			print_frame_profile_ticks_from = OS::get_singleton()->get_ticks_usec();
		}
		double total_time = 0.0;

		for (int i = 0; i < frame_profile.size() - 1; i++) {
			String name = frame_profile[i].name;
			if (name[0] == '<' || name[0] == '>') {
				continue;
			}

			double time = frame_profile[i + 1].gpu_msec - frame_profile[i].gpu_msec;

			if (print_gpu_profile_task_time.has(name)) {
				print_gpu_profile_task_time[name] += time;
			} else {
				print_gpu_profile_task_time[name] = time;
			}
		}

		if (frame_profile.size()) {
			total_time = frame_profile[frame_profile.size() - 1].gpu_msec;
		}

		uint64_t ticks_elapsed = OS::get_singleton()->get_ticks_usec() - print_frame_profile_ticks_from;
		print_frame_profile_frame_count++;
		if (ticks_elapsed > 1000000) {
			print_line("GPU PROFILE (total " + rtos(total_time) + "ms): ");

			float print_threshold = 0.01;
			for (const KeyValue<String, float> &E : print_gpu_profile_task_time) {
				double time = E.value / double(print_frame_profile_frame_count);
				if (time > print_threshold) {
					print_line("\t-" + E.key + ": " + rtos(time) + "ms");
				}
			}
			print_gpu_profile_task_time.clear();
			print_frame_profile_ticks_from = OS::get_singleton()->get_ticks_usec();
			print_frame_profile_frame_count = 0;
		}
	}

	GodotProfileZoneGrouped(_profile_zone, "memory_info");
	RSG::utilities->update_memory_info();
	if (external_render_thread_draw_done != nullptr) {
		external_draws_done.fetch_add(1);
		external_render_thread_draw_done();
	}
}

void RenderingServerDefault::_texture_2d_get_async(RID p_texture, const Callable &p_callback) {
	ERR_FAIL_COND_MSG(!p_callback.is_valid(), "texture_2d_get_async() needs a valid callback.");
	texture_readbacks.push_back({ p_texture, p_callback });
	texture_readbacks_queued.increment();
	if (RSG::texture_storage->texture_2d_get_async_requested(p_texture)) {
		redraw_request();
	}
}

void RenderingServerDefault::_process_texture_readbacks() {
	// Polled first: a read issued now cannot have finished.
	RSG::texture_storage->texture_readbacks_poll();
	for (const TextureReadback &readback : texture_readbacks) {
		RSG::texture_storage->texture_2d_get_async(readback.texture, readback.callback);
	}
	texture_readbacks_queued.sub(texture_readbacks.size());
	texture_readbacks.clear();
}

void RenderingServerDefault::_run_post_draw_steps() {
	while (frame_drawn_callbacks.front()) {
		Callable c = frame_drawn_callbacks.front()->get();
		Variant result;
		Callable::CallError ce;
		c.callp(nullptr, 0, result, ce);
		if (ce.error != Callable::CallError::CALL_OK) {
			String err = Variant::get_callable_error_text(c, nullptr, 0, ce);
			ERR_PRINT("Error calling frame drawn function: " + err);
		}

		frame_drawn_callbacks.pop_front();
	}

	emit_signal(SNAME("frame_post_draw"));
}

double RenderingServerDefault::get_frame_setup_time_cpu() const {
	return frame_setup_time;
}

bool RenderingServerDefault::has_changed() const {
	// A read that is still to come back needs frames to be collected in (Compatibility on the web).
	return changes > 0 || RSG::texture_storage->texture_readbacks_pending();
}

void RenderingServerDefault::_init() {
	RSG::threaded = create_thread;

	RSG::canvas = memnew(RendererCanvasCull);
	RSG::viewport = memnew(RendererViewport);
	RendererSceneCull *sr = memnew(RendererSceneCull);
	RSG::camera_attributes = memnew(RendererCameraAttributes);
	RSG::scene = sr;
	RSG::rasterizer = RendererCompositor::create();
	RSG::utilities = RSG::rasterizer->get_utilities();
	RSG::rasterizer->initialize();
	RSG::light_storage = RSG::rasterizer->get_light_storage();
	RSG::material_storage = RSG::rasterizer->get_material_storage();
	RSG::mesh_storage = RSG::rasterizer->get_mesh_storage();
	RSG::particles_storage = RSG::rasterizer->get_particles_storage();
	RSG::texture_storage = RSG::rasterizer->get_texture_storage();
	RSG::gi = RSG::rasterizer->get_gi();
	RSG::fog = RSG::rasterizer->get_fog();
	RSG::canvas_render = RSG::rasterizer->get_canvas();
	sr->set_scene_render(RSG::rasterizer->get_scene());
}

void RenderingServerDefault::_finish() {
	if (test_cube.is_valid()) {
		free_rid(test_cube);
	}

	RSG::canvas->finalize();
	memdelete(RSG::canvas);
	RSG::rasterizer->finalize();
	memdelete(RSG::viewport);
	memdelete(RSG::rasterizer);
	memdelete(RSG::scene);
	memdelete(RSG::camera_attributes);
}

void RenderingServerDefault::init() {
	if (create_thread && external_render_thread_start) {
		print_verbose("RenderingServerWrapMT: Starting platform render thread");
		// No pump task: the platform's thread flushes the queue itself (external_render_thread_pump()).
		command_queue.push(this, &RenderingServerDefault::_assign_mt_ids, WorkerThreadPool::INVALID_TASK_ID);
		external_render_thread_start(this);
		command_queue.push_and_sync(this, &RenderingServerDefault::_init);
	} else if (create_thread) {
		print_verbose("RenderingServerWrapMT: Starting render thread");
		DisplayServer::get_singleton()->release_rendering_thread();
		WorkerThreadPool::TaskID tid = WorkerThreadPool::get_singleton()->add_task(callable_mp(this, &RenderingServerDefault::_thread_loop), true, "Rendering Server pump task", true);
		command_queue.set_pump_task_id(tid);
		command_queue.push(this, &RenderingServerDefault::_assign_mt_ids, tid);
		command_queue.push_and_sync(this, &RenderingServerDefault::_init);
		DEV_ASSERT(server_task_id == tid);
	} else {
		server_thread = Thread::MAIN_ID;
		_init();
	}
}

void RenderingServerDefault::finish() {
	if (create_thread && server_task_id == WorkerThreadPool::INVALID_TASK_ID && external_render_thread_start) {
		// Platform render thread: there is no task to wait for, so wait for the commands instead.
		command_queue.push(this, &RenderingServerDefault::_finish);
		command_queue.push_and_sync(this, &RenderingServerDefault::_thread_exit);
		server_thread = Thread::MAIN_ID;
		_return_rendering_device_to_main_thread();
	} else if (create_thread) {
		command_queue.push(this, &RenderingServerDefault::_finish);
		command_queue.push(this, &RenderingServerDefault::_thread_exit);
		if (server_task_id != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(server_task_id);
			server_task_id = WorkerThreadPool::INVALID_TASK_ID;
		}
		server_thread = Thread::MAIN_ID;
		_return_rendering_device_to_main_thread();
	} else {
		_finish();
	}
}

/* STATUS INFORMATION */

uint64_t RenderingServerDefault::get_rendering_info(RSE::RenderingInfo p_info) {
	if (p_info == RSE::RENDERING_INFO_TOTAL_OBJECTS_IN_FRAME) {
		return RSG::viewport->get_total_objects_drawn();
	} else if (p_info == RSE::RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME) {
		return RSG::viewport->get_total_primitives_drawn();
	} else if (p_info == RSE::RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME) {
		return RSG::viewport->get_total_draw_calls_used();
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_CANVAS) {
		return RSG::canvas_render->get_pipeline_compilations(RSE::PIPELINE_SOURCE_CANVAS);
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_MESH) {
		return RSG::canvas_render->get_pipeline_compilations(RSE::PIPELINE_SOURCE_MESH) + RSG::scene->get_pipeline_compilations(RSE::PIPELINE_SOURCE_MESH);
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_SURFACE) {
		return RSG::scene->get_pipeline_compilations(RSE::PIPELINE_SOURCE_SURFACE);
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW) {
		return RSG::canvas_render->get_pipeline_compilations(RSE::PIPELINE_SOURCE_DRAW) + RSG::scene->get_pipeline_compilations(RSE::PIPELINE_SOURCE_DRAW);
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_SPECIALIZATION) {
		return RSG::canvas_render->get_pipeline_compilations(RSE::PIPELINE_SOURCE_SPECIALIZATION) + RSG::scene->get_pipeline_compilations(RSE::PIPELINE_SOURCE_SPECIALIZATION);
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_PENDING) {
		return RSG::scene->get_pipeline_compilations_pending();
	} else if (p_info == RSE::RENDERING_INFO_CANVAS_LIGHTS_DROPPED_IN_FRAME) {
		return RSG::viewport->get_total_canvas_lights_dropped();
	}
	return RSG::utilities->get_rendering_info(p_info);
}

RenderingDeviceEnums::DeviceType RenderingServerDefault::get_video_adapter_type() const {
	return RSG::utilities->get_video_adapter_type();
}

void RenderingServerDefault::set_frame_profiling_enabled(bool p_enable) {
	RSG::utilities->capturing_timestamps = p_enable;
}

uint64_t RenderingServerDefault::get_frame_profile_frame() {
	return frame_profile_frame;
}

Vector<RenderingServerTypes::FrameProfileArea> RenderingServerDefault::get_frame_profile() {
	return frame_profile;
}

/* TESTING */

Color RenderingServerDefault::get_default_clear_color() {
	return RSG::texture_storage->get_default_clear_color();
}

void RenderingServerDefault::set_default_clear_color(const Color &p_color) {
	RSG::texture_storage->set_default_clear_color(p_color);
}

#ifndef DISABLE_DEPRECATED
bool RenderingServerDefault::has_feature(RSE::Features p_feature) const {
	return false;
}
#endif

void RenderingServerDefault::sdfgi_set_debug_probe_select(const Vector3 &p_position, const Vector3 &p_dir) {
	RSG::scene->sdfgi_set_debug_probe_select(p_position, p_dir);
}

void RenderingServerDefault::set_print_gpu_profile(bool p_enable) {
	RSG::utilities->capturing_timestamps = p_enable;
	print_gpu_profile = p_enable;
}

RID RenderingServerDefault::get_test_cube() {
	if (!test_cube.is_valid()) {
		test_cube = _make_test_cube();
	}
	return test_cube;
}

bool RenderingServerDefault::has_os_feature(const String &p_feature) const {
	if (RSG::utilities) {
		return RSG::utilities->has_os_feature(p_feature);
	} else {
		return false;
	}
}

void RenderingServerDefault::set_debug_generate_wireframes(bool p_generate) {
	RSG::utilities->set_debug_generate_wireframes(p_generate);
}

bool RenderingServerDefault::is_low_end() const {
	return RendererCompositor::is_low_end();
}

bool RenderingServerDefault::is_pipeline_precompile_supported() const {
	return RSG::scene->is_pipeline_precompile_supported();
}

bool RenderingServerDefault::is_dlss_supported() const {
	// The renderer's Utilities answers; "dlss" is a feature tag beside "s3tc", "bptc" and the other texture formats.
	return has_os_feature("dlss");
}

bool RenderingServerDefault::is_fsr3_supported() const {
	return has_os_feature("fsr3");
}

bool RenderingServerDefault::is_dlss_frame_generation_supported() const {
	return has_os_feature("dlss_frame_generation");
}

bool RenderingServerDefault::is_dlss_ray_reconstruction_supported() const {
	return has_os_feature("dlss_ray_reconstruction");
}

Dictionary RenderingServerDefault::get_dlss_frame_generation_statistics() const {
	Dictionary stats;
#if defined(RD_ENABLED) && defined(DLSS_ENABLED)
	float presented = 0.0f;
	float real = 0.0f;
	float latency = 0.0f;
	if (RendererRD::DLSSFrameGeneration::get_statistics(presented, real, latency)) {
		stats["presented_fps"] = presented;
		stats["real_fps"] = real;
		stats["latency_ms"] = latency;
	}
#endif
	return stats;
}

bool RenderingServerDefault::is_fsr3_frame_generation_supported() const {
	return has_os_feature("fsr3_frame_generation");
}

Dictionary RenderingServerDefault::get_fsr3_frame_generation_statistics() const {
	Dictionary stats;
#ifdef RD_ENABLED
	float presented = 0.0f;
	float real = 0.0f;
	float latency = 0.0f;
	if (RendererRD::FSR3FrameGeneration::get_statistics(presented, real, latency)) {
		stats["presented_fps"] = presented;
		stats["real_fps"] = real;
		stats["latency_ms"] = latency;
	}
#endif
	return stats;
}

bool RenderingServerDefault::is_volumetric_clouds_supported() const {
	return RSG::scene != nullptr && RSG::scene->volumetric_clouds_is_supported();
}

bool RenderingServerDefault::is_atmosphere_supported() const {
	return RSG::scene != nullptr && RSG::scene->atmosphere_is_supported();
}

bool RenderingServerDefault::is_particle_lights_supported() const {
	return RSG::scene != nullptr && RSG::scene->particle_lights_is_supported();
}

bool RenderingServerDefault::is_raytracing_supported() const {
	return RSG::scene != nullptr && RSG::scene->raytracing_is_supported();
}

bool RenderingServerDefault::is_shadow_clipmap_supported() const {
	return RSG::scene != nullptr && RSG::scene->shadow_clipmap_is_supported();
}

Size2i RenderingServerDefault::get_maximum_viewport_size() const {
	if (RSG::utilities) {
		return RSG::utilities->get_maximum_viewport_size();
	} else {
		return Size2i();
	}
}

void RenderingServerDefault::_assign_mt_ids(WorkerThreadPool::TaskID p_pump_task_id) {
	server_thread = Thread::get_caller_id();
	server_task_id = p_pump_task_id;

#ifdef RD_ENABLED
	RenderingDevice *rd = RenderingDevice::get_singleton();
	if (rd) {
		// This is needed because the main RD is created on the main thread.
		rd->make_current();
	}
#endif // RD_ENABLED
}

void RenderingServerDefault::_return_rendering_device_to_main_thread() {
#ifdef RD_ENABLED
	// _assign_mt_ids() made the main RenderingDevice current on the render thread, which has stopped by now. The display
	// server destroys the device on the calling (main) thread, where finalize() would fail its render thread guard
	// (the abort on every quit under the Separate thread model).
	RenderingDevice *rd = RenderingDevice::get_singleton();
	if (rd) {
		rd->make_current();
	}
#endif // RD_ENABLED
}

void RenderingServerDefault::_thread_exit() {
	exit = true;
}

bool RenderingServerDefault::external_render_thread_pump() {
	command_queue.flush_all();
	return !exit;
}

void RenderingServerDefault::_thread_loop() {
	DisplayServer::get_singleton()->gl_window_make_current(DisplayServerEnums::MAIN_WINDOW_ID); // Move GL to this thread.

	while (!exit) {
		WorkerThreadPool::get_singleton()->yield();
		command_queue.flush_all();
	}

	DisplayServer::get_singleton()->release_rendering_thread();
}

/* INTERPOLATION */

void RenderingServerDefault::set_physics_interpolation_enabled(bool p_enabled) {
	physics_interpolation_enabled = p_enabled;
	RSG::canvas->set_physics_interpolation_enabled(p_enabled);
	RSG::scene->set_physics_interpolation_enabled(p_enabled);
}

/* EVENT QUEUING */

void RenderingServerDefault::sync() {
	if (create_thread) {
		command_queue.sync();
	} else {
		command_queue.flush_all(); // Flush all pending from other threads.
	}
}

void RenderingServerDefault::sync_previous_draw() {
	if (create_thread && external_render_thread_start) {
		// Called after process(), so game logic has run while the render thread drew the previous
		// frame. Wait only if it is still drawing (a counter comparison, no round trip otherwise).
		// On the web's main thread the wait spins, but only while rendering is the bottleneck.
		if (external_render_thread_draw_pending()) {
			command_queue.sync();
		}
		return;
	}
	sync();
}

void RenderingServerDefault::draw(bool p_present, double frame_step) {
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "Manually triggering the draw function from the RenderingServer can only be done on the main thread. Call this function from the main thread or use call_deferred().");
	// Needs to be done before changes is reset to 0, to not force the editor to redraw.
	RS::get_singleton()->emit_signal(SNAME("frame_pre_draw"));
	_push_draw(p_present, frame_step);
}

bool RenderingServerDefault::_must_draw() const {
	// Interpolated transforms differ on every frame between two physics ticks, without any call to the server.
	if (changes > 0 || physics_interpolation_enabled || RSG::viewport->has_accumulating_viewports()) {
		return true;
	}
	// Someone is waiting for a frame to be drawn (`await RenderingServer.frame_post_draw`, a screenshot).
	if (!frame_drawn_callbacks.is_empty() || RS::get_singleton()->has_connections(SNAME("frame_post_draw"))) {
		return true;
	}
#ifndef XR_DISABLED
	// A headset is rendered every frame.
	if (XRServer::get_singleton() && XRServer::get_singleton()->get_primary_interface().is_valid()) {
		return true;
	}
#endif // XR_DISABLED
	return false;
}

bool RenderingServerDefault::draw_if_changed(bool p_present, double p_frame_step) {
	ERR_FAIL_COND_V(!Thread::is_main_thread(), false);
	// First, so that what a listener changes (an AnimatedTexture's next frame) is seen below.
	RS::get_singleton()->emit_signal(SNAME("frame_pre_draw"));
	if (_must_draw()) {
		settle_frames = SETTLE_FRAMES;
	} else if (settle_frames > 0) {
		settle_frames--;
	} else {
		// TIME in shaders keeps counting while nothing is drawn.
		if (create_thread) {
			command_queue.push(this, &RenderingServerDefault::_advance_time, p_frame_step);
		} else {
			_advance_time(p_frame_step);
		}
		return false;
	}
	_push_draw(p_present, p_frame_step);
	return true;
}

void RenderingServerDefault::_advance_time(double p_frame_step) {
	RSG::rasterizer->advance_time(p_frame_step);
	// Nothing changed, so the render targets already hold what a read asks for: issue and collect without drawing.
	_process_texture_readbacks();
}

void RenderingServerDefault::collect_readbacks() {
	ERR_FAIL_COND(!Thread::is_main_thread());
	bool pending = texture_readbacks_queued.get() != 0 || RSG::texture_storage->texture_readbacks_pending();
#ifdef RD_ENABLED
	pending = pending || (RD::get_singleton() && RD::get_singleton()->has_pending_readbacks());
#endif // RD_ENABLED
	if (!pending) {
		return;
	}
	if (create_thread) {
		command_queue.push(this, &RenderingServerDefault::_collect_readbacks);
	} else {
		_collect_readbacks();
	}
}

void RenderingServerDefault::_collect_readbacks() {
	// Nothing was drawn, so the textures already hold what a queued texture_2d_get_async() asks for.
	_process_texture_readbacks();
#ifdef RD_ENABLED
	// An empty frame: recorded copies are submitted and finished ones delivered. No viewport is drawn or presented.
	if (RD::get_singleton() && RD::get_singleton()->has_pending_readbacks()) {
		RD::get_singleton()->swap_buffers(false);
	}
#endif // RD_ENABLED
}

void RenderingServerDefault::_push_draw(bool p_present, double frame_step) {
	changes = 0;
	if (p_present && RSG::rasterizer->is_opengl()) {
		// Compatibility places a viewport's screen rectangle from the window's height. Asked here, on the main thread: the render
		// thread asking the DisplayServer can deadlock.
		for (const DisplayServerEnums::WindowID window : DisplayServer::get_singleton()->get_window_list()) {
			const int height = DisplayServer::get_singleton()->window_get_size(window).y;
			if (create_thread) {
				command_queue.push(RSG::viewport, &RendererViewport::set_window_height, window, height);
			} else {
				RSG::viewport->set_window_height(window, height);
			}
		}
	}
	if (create_thread) {
		if (external_render_thread_start) {
			external_draws_pushed.fetch_add(1);
		}
		command_queue.push(this, &RenderingServerDefault::_draw, p_present, frame_step);
	} else {
		_draw(p_present, frame_step);
	}
}

void RenderingServerDefault::tick() {
	if (Thread::get_caller_id() != server_thread) {
		command_queue.push(this, &RenderingServerDefault::_tick);
	} else {
		_tick();
	}
}

void RenderingServerDefault::_tick() {
	RSG::canvas->tick();
	RSG::scene->tick();
}

void RenderingServerDefault::pre_draw(bool p_will_draw) {
	if (Thread::get_caller_id() != server_thread) {
		command_queue.push(this, &RenderingServerDefault::_pre_draw, p_will_draw);
	} else {
		_pre_draw(p_will_draw);
	}
}

void RenderingServerDefault::_pre_draw(bool p_will_draw) {
	RSG::scene->pre_draw(p_will_draw);
}

void RenderingServerDefault::_call_on_render_thread(const Callable &p_callable) {
	p_callable.call();
}

RenderingServerDefault::RenderingServerDefault(bool p_create_thread) {
	RenderingServer::init();

	create_thread = p_create_thread;
}

RenderingServerDefault::~RenderingServerDefault() {
}
