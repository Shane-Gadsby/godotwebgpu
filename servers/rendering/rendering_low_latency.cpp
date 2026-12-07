/**************************************************************************/
/*  rendering_low_latency.cpp                                             */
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


#include "rendering_low_latency.h"

#include "core/config/engine.h"
#include "core/os/os.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_device.h"

RenderingLowLatency *RenderingLowLatency::singleton = nullptr;

RenderingLowLatency::RenderingLowLatency() {
	singleton = this;
	mode.set(RSE::LOW_LATENCY_DISABLED);
}

RenderingLowLatency::~RenderingLowLatency() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

RSE::LowLatencyBackend RenderingLowLatency::_resolve_backend() const {
#ifdef RD_ENABLED
	RenderingDevice *rd = RenderingDevice::get_singleton();
	if (rd == nullptr) {
		return RSE::LOW_LATENCY_BACKEND_NONE;
	}
	if (use_vendor_path && rd->screen_low_latency_is_supported()) {
		return RSE::LOW_LATENCY_BACKEND_NVIDIA_REFLEX;
	}
	return RSE::LOW_LATENCY_BACKEND_LIMITER;
#else
	return RSE::LOW_LATENCY_BACKEND_NONE;
#endif
}

bool RenderingLowLatency::is_supported() const {
	return _resolve_backend() != RSE::LOW_LATENCY_BACKEND_NONE;
}

bool RenderingLowLatency::is_reflex_supported() const {
#ifdef RD_ENABLED
	RenderingDevice *rd = RenderingDevice::get_singleton();
	return rd != nullptr && rd->screen_low_latency_is_supported();
#else
	return false;
#endif
}

void RenderingLowLatency::_apply_mode() {
	backend = _resolve_backend();
	delay_usec = 0.0;
	window_blocked_usec = 0.0;
	window_frames = 0;
	probe_step_usec = 0.0;
	cooldown_windows = 0;
	failed_probes = 0;
#ifdef RD_ENABLED
	RenderingDevice *rd = RenderingDevice::get_singleton();
	if (rd != nullptr) {
		const int m = mode.get();
		// The driver only hears about the mode when it is the one doing the work.
		int driver_mode = backend == RSE::LOW_LATENCY_BACKEND_NVIDIA_REFLEX ? m : 0;
		uint32_t minimum_interval = 0;
		const int max_fps = Engine::get_singleton()->get_max_fps();
		if (driver_mode > 0 && max_fps > 0) {
			minimum_interval = 1000000u / uint32_t(max_fps);
		}
		rd->screen_low_latency_set_mode(DisplayServerEnums::MAIN_WINDOW_ID, driver_mode, minimum_interval);
		// Start counting blocked time from now, not from before the switch.
		rd->take_blocked_usec();
	}
#endif
}

void RenderingLowLatency::set_mode(RSE::LowLatencyMode p_mode) {
	ERR_FAIL_INDEX(p_mode, RSE::LOW_LATENCY_MAX);
	if (mode.get() == int(p_mode)) {
		return;
	}
	mode.set(p_mode);
	_apply_mode();
	if (p_mode != RSE::LOW_LATENCY_DISABLED && backend == RSE::LOW_LATENCY_BACKEND_NONE) {
		WARN_PRINT_ONCE("Low latency mode needs a rendering device (Vulkan, Direct3D 12 or Metal); it does nothing with this renderer. RenderingServer.is_low_latency_supported() tells you in advance.");
	}
}

void RenderingLowLatency::set_use_vendor_path(bool p_use) {
	if (use_vendor_path == p_use) {
		return;
	}
	use_vendor_path = p_use;
	if (mode.get() != RSE::LOW_LATENCY_DISABLED) {
		// Hand the driver back (or take it over) before the other backend starts.
		const int m = mode.get();
		mode.set(RSE::LOW_LATENCY_DISABLED);
		_apply_mode();
		mode.set(m);
	}
	_apply_mode();
}

void RenderingLowLatency::frame_begin() {
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (last_frame_begin_usec != 0) {
		current.interval_ms = float(now - last_frame_begin_usec) / 1000.0f;
	}
	last_frame_begin_usec = now;
	frame_begin_usec = now;
	current_has_present = false;
#ifdef RD_ENABLED
	if (mode.get() != RSE::LOW_LATENCY_DISABLED && backend == RSE::LOW_LATENCY_BACKEND_NVIDIA_REFLEX) {
		RenderingDevice *rd = RenderingDevice::get_singleton();
		rd->screen_low_latency_marker(DisplayServerEnums::MAIN_WINDOW_ID, RDD::LATENCY_MARKER_INPUT_SAMPLE);
		rd->screen_low_latency_marker(DisplayServerEnums::MAIN_WINDOW_ID, RDD::LATENCY_MARKER_SIMULATION_START);
	}
#endif
}

void RenderingLowLatency::simulation_end() {
#ifdef RD_ENABLED
	if (mode.get() != RSE::LOW_LATENCY_DISABLED && backend == RSE::LOW_LATENCY_BACKEND_NVIDIA_REFLEX) {
		RenderingDevice::get_singleton()->screen_low_latency_marker(DisplayServerEnums::MAIN_WINDOW_ID, RDD::LATENCY_MARKER_SIMULATION_END);
	}
#endif
}

void RenderingLowLatency::render_submit_begin() {
#ifdef RD_ENABLED
	if (mode.get() != RSE::LOW_LATENCY_DISABLED && backend == RSE::LOW_LATENCY_BACKEND_NVIDIA_REFLEX) {
		RenderingDevice::get_singleton()->screen_low_latency_marker(DisplayServerEnums::MAIN_WINDOW_ID, RDD::LATENCY_MARKER_RENDER_SUBMIT_START);
	}
#endif
}

void RenderingLowLatency::render_submit_end() {
	current.poll_to_present_ms = float(OS::get_singleton()->get_ticks_usec() - frame_begin_usec) / 1000.0f;
	current_has_present = true;
#ifdef RD_ENABLED
	if (mode.get() != RSE::LOW_LATENCY_DISABLED && backend == RSE::LOW_LATENCY_BACKEND_NVIDIA_REFLEX) {
		RenderingDevice::get_singleton()->screen_low_latency_marker(DisplayServerEnums::MAIN_WINDOW_ID, RDD::LATENCY_MARKER_RENDER_SUBMIT_END);
	}
#endif
}

void RenderingLowLatency::work_end() {
	work_end_usec = OS::get_singleton()->get_ticks_usec();
}

void RenderingLowLatency::_limiter_wait(uint64_t p_blocked_usec) {
	const bool boost = mode.get() == RSE::LOW_LATENCY_ON_BOOST;

	// What the CPU spent on this frame that was not waiting, and how much that varies: the margin keeps the frame
	// from arriving late when one costs more than the last.
	const double cpu = MAX(0.0, double(work_end_usec - frame_begin_usec) - double(p_blocked_usec));
	if (cpu_ema_usec == 0.0) {
		cpu_ema_usec = cpu;
	}
	cpu_dev_usec = cpu_dev_usec * 0.9 + Math::abs(cpu - cpu_ema_usec) * 0.1;
	cpu_ema_usec = cpu_ema_usec * 0.9 + cpu * 0.1;
	const double margin = (boost ? 250.0 : 600.0) + 3.0 * cpu_dev_usec;

	const double blocked = double(p_blocked_usec);
	if (blocked < margin && delay_usec > 0.0) {
		// The GPU or the display had no slack left: the frame was nearly late. Back off at once, a late frame costs more than a queued one.
		delay_usec -= margin - blocked;
		probe_step_usec = 0.0;
		window_blocked_usec = 0.0;
		window_frames = 0;
	} else {
		window_blocked_usec += blocked;
		window_frames++;
		if (window_frames >= PROBE_FRAMES) {
			const double average = window_blocked_usec / window_frames;
			window_blocked_usec = 0.0;
			window_frames = 0;
			static const bool log_control = OS::get_singleton()->get_environment("GODOT_LOW_LATENCY_LOG") == "1";
			if (log_control) {
				print_line(vformat("[low latency] window avg blocked %.2f ms (before probe %.2f), probe step %.2f, delay %.2f, margin %.2f, cooldown %d", average / 1000.0, window_before_usec / 1000.0, probe_step_usec / 1000.0, delay_usec / 1000.0, margin / 1000.0, cooldown_windows));
			}
			if (probe_step_usec > 0.0) {
				// Did the wait shrink by (most of) what was added to the delay?
				if (window_before_usec - average < probe_step_usec * 0.4) {
					delay_usec -= probe_step_usec;
					failed_probes = MIN(failed_probes + 1, 6);
					cooldown_windows = 8 << failed_probes;
				} else {
					failed_probes = 0;
				}
				probe_step_usec = 0.0;
			} else if (cooldown_windows > 0) {
				cooldown_windows--;
			} else if (average > margin + 300.0) {
				probe_step_usec = MIN((average - margin) * 0.5, 1500.0);
				window_before_usec = average;
				delay_usec += probe_step_usec;
			}
		}
	}
	delay_usec = CLAMP(delay_usec, 0.0, 50000.0);
	// Debugging: GODOT_LOW_LATENCY_FIXED_DELAY_US=<n> sleeps exactly that long and turns the controller off, which shows how
	// the wait responds to a delay (webgpu_notes/TASKS.md section 2.81).
	static const int64_t fixed_delay = OS::get_singleton()->has_environment("GODOT_LOW_LATENCY_FIXED_DELAY_US") ? OS::get_singleton()->get_environment("GODOT_LOW_LATENCY_FIXED_DELAY_US").to_int() : -1;
	if (fixed_delay >= 0) {
		delay_usec = double(fixed_delay);
	}

	current.cpu_ms = float(cpu / 1000.0);
	current.blocked_ms = float(blocked / 1000.0);
	current.delay_ms = float(delay_usec / 1000.0);

	if (delay_usec < 100.0 || !DisplayServer::get_singleton()->window_can_draw()) {
		return;
	}
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	const uint64_t target = start + uint64_t(delay_usec);
	if (boost) {
		// Sleep most of it, then spin: a late wake-up is latency this mode is meant to remove.
		if (delay_usec > 400.0) {
			OS::get_singleton()->delay_usec(uint32_t(delay_usec - 300.0));
		}
		while (OS::get_singleton()->get_ticks_usec() < target) {
		}
	} else {
		OS::get_singleton()->delay_usec(uint32_t(delay_usec));
	}
}

void RenderingLowLatency::frame_wait() {
#ifdef RD_ENABLED
	RenderingDevice *rd = RenderingDevice::get_singleton();
	const uint64_t blocked = rd != nullptr ? rd->take_blocked_usec() : 0;
	if (mode.get() != RSE::LOW_LATENCY_DISABLED && rd != nullptr) {
		if (backend == RSE::LOW_LATENCY_BACKEND_NVIDIA_REFLEX) {
			const uint64_t before = OS::get_singleton()->get_ticks_usec();
			if (DisplayServer::get_singleton()->window_can_draw()) {
				rd->screen_low_latency_sleep(DisplayServerEnums::MAIN_WINDOW_ID);
			}
			current.delay_ms = float(OS::get_singleton()->get_ticks_usec() - before) / 1000.0f;
			current.blocked_ms = float(blocked) / 1000.0f;
			current.cpu_ms = float(MAX(0.0, double(work_end_usec - frame_begin_usec) - double(blocked)) / 1000.0);
		} else if (backend == RSE::LOW_LATENCY_BACKEND_LIMITER) {
			_limiter_wait(blocked);
		}
	} else {
		current.delay_ms = 0.0f;
		current.blocked_ms = float(blocked) / 1000.0f;
		current.cpu_ms = float(MAX(0.0, double(work_end_usec - frame_begin_usec) - double(blocked)) / 1000.0);
	}
#endif
	stats[stat_pos] = current;
	stat_pos = (stat_pos + 1) % STAT_FRAMES;
	stat_count = MIN(stat_count + 1, STAT_FRAMES);
}

Dictionary RenderingLowLatency::get_statistics() const {
	Dictionary d;
	d["mode"] = mode.get();
	d["backend"] = int(backend);
	const int n = stat_count;
	if (n > 1) {
		double interval = 0, cpu = 0, blocked = 0, delay = 0, poll = 0, interval_sq = 0, interval_max = 0;
		for (int i = 0; i < n; i++) {
			const FrameStat &s = stats[(stat_pos + STAT_FRAMES - 1 - i) % STAT_FRAMES];
			interval += s.interval_ms;
			interval_sq += double(s.interval_ms) * s.interval_ms;
			interval_max = MAX(interval_max, double(s.interval_ms));
			cpu += s.cpu_ms;
			blocked += s.blocked_ms;
			delay += s.delay_ms;
			poll += s.poll_to_present_ms;
		}
		const double mean = interval / n;
		d["frames"] = n;
		d["frame_interval_ms"] = mean;
		d["frame_interval_stddev_ms"] = Math::sqrt(MAX(0.0, interval_sq / n - mean * mean));
		d["frame_interval_max_ms"] = interval_max;
		d["cpu_ms"] = cpu / n;
		d["blocked_ms"] = blocked / n;
		d["delay_ms"] = delay / n;
		d["poll_to_present_ms"] = poll / n;
	}
#ifdef RD_ENABLED
	if (backend == RSE::LOW_LATENCY_BACKEND_NVIDIA_REFLEX && mode.get() != RSE::LOW_LATENCY_DISABLED) {
		RenderingDevice *rd = RenderingDevice::get_singleton();
		RDD::LatencyTimings timings[64];
		const uint32_t count = rd->screen_low_latency_get_timings(DisplayServerEnums::MAIN_WINDOW_ID, timings, 64);
		if (count > 0) {
			if (OS::get_singleton()->get_environment("GODOT_LOW_LATENCY_LOG") == "1") {
				for (uint32_t i = count > 6 ? count - 6 : 0; i < count; i++) {
					const RDD::LatencyTimings &t = timings[i];
					const int64_t base = int64_t(t.input_sample_usec);
					print_line(vformat("[low latency] frame %d input 0 simS %d simE %d subS %d subE %d presS %d presE %d drvS %d drvE %d gpuS %d gpuE %d (usec after input)", (int64_t)t.frame_id, int64_t(t.sim_start_usec) - base, int64_t(t.sim_end_usec) - base, int64_t(t.render_submit_start_usec) - base, int64_t(t.render_submit_end_usec) - base, int64_t(t.present_start_usec) - base, int64_t(t.present_end_usec) - base, int64_t(t.driver_start_usec) - base, int64_t(t.driver_end_usec) - base, int64_t(t.gpu_start_usec) - base, int64_t(t.gpu_end_usec) - base));
				}
			}
			double sim = 0, submit = 0, present = 0, gpu = 0, input_to_gpu = 0, input_to_present = 0, sim_to_gpu = 0;
			uint32_t used = 0;
			for (uint32_t i = 0; i < count; i++) {
				const RDD::LatencyTimings &t = timings[i];
				const uint64_t start = t.input_sample_usec != 0 ? t.input_sample_usec : t.sim_start_usec;
				if (t.gpu_end_usec < start || t.gpu_end_usec < t.gpu_start_usec) {
					continue;
				}
				used++;
				sim += double(t.sim_end_usec - t.sim_start_usec);
				submit += double(t.render_submit_end_usec - t.render_submit_start_usec);
				present += double(t.present_end_usec - t.present_start_usec);
				gpu += double(t.gpu_end_usec - t.gpu_start_usec);
				input_to_gpu += double(t.gpu_end_usec - start);
				input_to_present += double(t.present_end_usec - start);
				sim_to_gpu += double(t.gpu_end_usec - t.sim_start_usec);
			}
			if (used > 0) {
				d["reflex_frames"] = used;
				d["reflex_sim_ms"] = sim / used / 1000.0;
				d["reflex_render_submit_ms"] = submit / used / 1000.0;
				d["reflex_present_ms"] = present / used / 1000.0;
				d["reflex_gpu_ms"] = gpu / used / 1000.0;
				d["reflex_input_to_present_ms"] = input_to_present / used / 1000.0;
				d["reflex_input_to_gpu_end_ms"] = input_to_gpu / used / 1000.0;
				d["reflex_sim_start_to_gpu_end_ms"] = sim_to_gpu / used / 1000.0;
			}
		}
	}
#endif
	return d;
}
