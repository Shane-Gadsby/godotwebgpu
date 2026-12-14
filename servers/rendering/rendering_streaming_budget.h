/**************************************************************************/
/*  rendering_streaming_budget.h                                          */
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

#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/dictionary.h"
#include "servers/rendering/rendering_server_enums.h"

// Per-frame budgets for the work that makes a streamed world hitch: how many bytes of GPU uploads a loader thread may
// finish in one rendered frame, how long the main thread may spend freeing GPU resources in one frame, and how long
// SectionStreamer may spend attaching nodes. One instance for the engine, so RenderingDevice, SectionStreamer and
// anything that pages data in later (virtual geometry pages, webgpu_notes/TASKS.md section 2.72 phase 3) draw on
// the same allowance. Everything here is thread safe; the setters can be called from any thread at any time.
class RenderingStreamingBudget {
	static RenderingStreamingBudget *singleton;

	SafeNumeric<uint64_t> upload_budget_bytes; // 0 = unlimited.
	SafeNumeric<uint64_t> free_budget_usec; // 0 = unlimited.
	SafeNumeric<uint64_t> attach_budget_usec; // 0 = unlimited.
	SafeNumeric<int> quality;
	SafeFlag supported;

	Mutex mutex;
	uint64_t frame_upload_bytes = 0; // Bytes already let through in the current frame, guarded by the mutex.

	// Counters for streaming_get_stats(), not for decisions.
	SafeNumeric<uint64_t> stat_frames;
	SafeNumeric<uint64_t> stat_uploads_paced;
	SafeNumeric<uint64_t> stat_upload_bytes;
	SafeNumeric<uint64_t> stat_wait_usec;
	SafeNumeric<uint64_t> stat_max_wait_usec;
	SafeNumeric<uint64_t> stat_timeouts;
	SafeNumeric<uint64_t> stat_frees_deferred;
	SafeNumeric<uint64_t> stat_max_frame_upload_bytes;
	SafeNumeric<uint64_t> stat_page_uploads;
	SafeNumeric<uint64_t> stat_page_bytes;

public:
	// A loader that has waited this long for an allowance goes ahead, so a main thread blocking on it
	// (ResourceLoader.load_threaded_get) cannot deadlock: frames do not advance while it blocks.
	static constexpr uint64_t MAX_WAIT_USEC = 30000;

	static RenderingStreamingBudget *get_singleton() { return singleton; }

	RenderingStreamingBudget();
	~RenderingStreamingBudget();

	// Set by RenderingServer once the rendering device exists: true where RenderingDevice paces loader threads, and on
	// WebGPU in a build with threads, where RenderingServerDefault paces them as they queue resources for the server thread.
	void set_supported(bool p_supported) { supported.set_to(p_supported); }
	bool is_supported() const { return supported.is_set(); }

	void set_quality(RSE::StreamingQuality p_quality);
	RSE::StreamingQuality get_quality() const { return RSE::StreamingQuality(quality.get()); }
	void set_upload_budget_mb(float p_mb);
	float get_upload_budget_mb() const;
	void set_free_budget_ms(float p_ms);
	float get_free_budget_ms() const;
	void set_attach_budget_ms(float p_ms);
	float get_attach_budget_ms() const;

	_FORCE_INLINE_ bool is_upload_pacing_active() const { return supported.is_set() && upload_budget_bytes.get() != 0; }
	_FORCE_INLINE_ uint64_t get_free_budget_usec() const { return supported.is_set() ? free_budget_usec.get() : 0; }
	_FORCE_INLINE_ uint64_t get_attach_budget_usec() const { return attach_budget_usec.get(); }

	// Called from the loader thread before it records an upload of p_bytes: blocks until the current frame has room
	// (or MAX_WAIT_USEC passed) and charges the bytes. A resource over the whole budget still passes, once a frame.
	void wait_for_upload(uint64_t p_bytes);
	// For page-in work that does not go through RenderingDevice's loader path (virtual geometry pages): same charge,
	// never blocks, returns false when the frame's allowance is spent so the caller can try again next frame.
	bool try_consume_upload(uint64_t p_bytes);
	// RenderingDevice calls this once per presented frame.
	void begin_frame();
	void note_free_deferred() { stat_frees_deferred.increment(); }

	Dictionary get_stats() const;
};
