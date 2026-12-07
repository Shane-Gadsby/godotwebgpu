/**************************************************************************/
/*  rendering_low_latency.h                                               */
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

#include "core/string/ustring.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/dictionary.h"
#include "servers/rendering/rendering_server_enums.h"

// Low latency mode (webgpu_notes/TASKS.md section 2.81): keeps the CPU from getting a frame or two ahead of the GPU and the
// display, so the input the game samples is the input that is on screen as little time later as the machine allows.
//
// Two backends, one switch (RenderingServer.set_low_latency_mode()):
// - NVIDIA Reflex, through VK_NV_low_latency2 on Vulkan: the driver says when the next frame should start, and times
//   every stage of the frames it is given the markers of.
// - A vendor-neutral limiter everywhere else (and when the project turns the vendor path off): it measures how long the
//   CPU sat blocked on the GPU and the display each frame (frame fences, swap chain acquire) and sleeps that long before
//   sampling input instead, which is the same wait taken where it costs latency nothing.
// Both sleep at the end of Main::iteration(), right before the next frame's input is polled.
class RenderingLowLatency {
	static RenderingLowLatency *singleton;

	SafeNumeric<int> mode;
	bool use_vendor_path = true;
	RSE::LowLatencyBackend backend = RSE::LOW_LATENCY_BACKEND_NONE;

	// Main thread only from here on.
	uint64_t frame_begin_usec = 0;
	uint64_t work_end_usec = 0;
	uint64_t last_frame_begin_usec = 0;

	// The limiter.
	double delay_usec = 0.0; // What it sleeps before the next frame's input.
	// The wait is only slack if it shrinks when the delay grows (a V-Sync queue does; a compositor that takes ten
	// milliseconds to accept a frame does not), so the delay is raised in probes of a few frames and a probe that did
	// not shrink the wait is undone and not tried again for a while.
	static constexpr int PROBE_FRAMES = 6;
	double window_blocked_usec = 0.0;
	int window_frames = 0;
	double window_before_usec = 0.0; // The average wait of the window before the probe.
	double probe_step_usec = 0.0; // The raise being tried, zero when not probing.
	int cooldown_windows = 0;
	int failed_probes = 0;
	double cpu_ema_usec = 0.0;
	double cpu_dev_usec = 0.0;

	// What the statistics report: the last STAT_FRAMES frames.
	static constexpr int STAT_FRAMES = 240;
	struct FrameStat {
		float interval_ms = 0.0f; // Frame start to frame start.
		float cpu_ms = 0.0f; // Work, without anything the CPU blocked on.
		float blocked_ms = 0.0f;
		float delay_ms = 0.0f; // What was slept before the frame's input.
		float poll_to_present_ms = 0.0f; // Frame start until the present call returned.
	};
	FrameStat stats[STAT_FRAMES];
	int stat_pos = 0;
	int stat_count = 0;
	FrameStat current;
	bool current_has_present = false;

	RSE::LowLatencyBackend _resolve_backend() const;
	void _apply_mode();
	void _limiter_wait(uint64_t p_blocked_usec);

public:
	static RenderingLowLatency *get_singleton() { return singleton; }

	RenderingLowLatency();
	~RenderingLowLatency();

	// Whether the mode does anything on this machine: a rendering device is there, so the limiter at least works.
	bool is_supported() const;
	// Whether the driver offers NVIDIA Reflex (VK_NV_low_latency2).
	bool is_reflex_supported() const;
	void set_mode(RSE::LowLatencyMode p_mode);
	RSE::LowLatencyMode get_mode() const { return RSE::LowLatencyMode(mode.get()); }
	// What runs when the mode is not off.
	RSE::LowLatencyBackend get_backend() const { return backend; }
	// Project setting rendering/low_latency/use_vendor_path: false keeps the limiter even where Reflex exists.
	void set_use_vendor_path(bool p_use);
	bool get_use_vendor_path() const { return use_vendor_path; }

	// Called by Main::iteration(), in this order each frame.
	void frame_begin();
	void simulation_end();
	void render_submit_begin();
	void render_submit_end();
	void work_end();
	void frame_wait();

	Dictionary get_statistics() const;
};
