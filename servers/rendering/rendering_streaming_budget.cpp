/**************************************************************************/
/*  rendering_streaming_budget.cpp                                        */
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

#include "rendering_streaming_budget.h"

#include "core/os/os.h"

RenderingStreamingBudget *RenderingStreamingBudget::singleton = nullptr;

RenderingStreamingBudget::RenderingStreamingBudget() {
	singleton = this;
	quality.set(RSE::STREAMING_QUALITY_OFF);
}

RenderingStreamingBudget::~RenderingStreamingBudget() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

void RenderingStreamingBudget::set_quality(RSE::StreamingQuality p_quality) {
	ERR_FAIL_INDEX(p_quality, RSE::STREAMING_QUALITY_MAX);
	quality.set(p_quality);
	switch (p_quality) {
		case RSE::STREAMING_QUALITY_OFF: {
			upload_budget_bytes.set(0);
			free_budget_usec.set(0);
			attach_budget_usec.set(2000); // A SectionStreamer someone created is still paced.
		} break;
		case RSE::STREAMING_QUALITY_RELAXED: {
			upload_budget_bytes.set(32ull * 1024 * 1024);
			free_budget_usec.set(2000);
			attach_budget_usec.set(2000);
		} break;
		case RSE::STREAMING_QUALITY_BALANCED: {
			upload_budget_bytes.set(12ull * 1024 * 1024);
			free_budget_usec.set(1000);
			attach_budget_usec.set(1000);
		} break;
		case RSE::STREAMING_QUALITY_STRICT: {
			upload_budget_bytes.set(4ull * 1024 * 1024);
			free_budget_usec.set(500);
			attach_budget_usec.set(500);
		} break;
		case RSE::STREAMING_QUALITY_CUSTOM:
		case RSE::STREAMING_QUALITY_MAX: {
		} break;
	}
}

void RenderingStreamingBudget::set_upload_budget_mb(float p_mb) {
	quality.set(RSE::STREAMING_QUALITY_CUSTOM);
	upload_budget_bytes.set(p_mb <= 0.0f ? 0 : uint64_t(double(p_mb) * 1024.0 * 1024.0));
}

float RenderingStreamingBudget::get_upload_budget_mb() const {
	return float(double(upload_budget_bytes.get()) / (1024.0 * 1024.0));
}

void RenderingStreamingBudget::set_free_budget_ms(float p_ms) {
	quality.set(RSE::STREAMING_QUALITY_CUSTOM);
	free_budget_usec.set(p_ms <= 0.0f ? 0 : uint64_t(double(p_ms) * 1000.0));
}

float RenderingStreamingBudget::get_free_budget_ms() const {
	return float(double(free_budget_usec.get()) / 1000.0);
}

void RenderingStreamingBudget::set_attach_budget_ms(float p_ms) {
	quality.set(RSE::STREAMING_QUALITY_CUSTOM);
	attach_budget_usec.set(p_ms <= 0.0f ? 0 : uint64_t(double(p_ms) * 1000.0));
}

float RenderingStreamingBudget::get_attach_budget_ms() const {
	return float(double(attach_budget_usec.get()) / 1000.0);
}

void RenderingStreamingBudget::wait_for_upload(uint64_t p_bytes) {
	const uint64_t budget = upload_budget_bytes.get();
	if (budget == 0 || !supported.is_set()) {
		return;
	}

	const uint64_t begin = OS::get_singleton()->get_ticks_usec();
	bool waited = false;
	while (true) {
		{
			MutexLock lock(mutex);
			if (frame_upload_bytes == 0 || frame_upload_bytes + p_bytes <= budget) {
				frame_upload_bytes += p_bytes;
				stat_max_frame_upload_bytes.exchange_if_greater(frame_upload_bytes);
				break;
			}
		}
		if (OS::get_singleton()->get_ticks_usec() - begin > MAX_WAIT_USEC) {
			MutexLock lock(mutex);
			frame_upload_bytes += p_bytes;
			stat_timeouts.increment();
			break;
		}
		waited = true;
		OS::get_singleton()->delay_usec(250);
	}

	stat_uploads_paced.increment();
	stat_upload_bytes.add(p_bytes);
	if (waited) {
		const uint64_t waited_usec = OS::get_singleton()->get_ticks_usec() - begin;
		stat_wait_usec.add(waited_usec);
		stat_max_wait_usec.exchange_if_greater(waited_usec);
	}
}

bool RenderingStreamingBudget::try_consume_upload(uint64_t p_bytes) {
	const uint64_t budget = upload_budget_bytes.get();
	stat_page_uploads.increment();
	stat_page_bytes.add(p_bytes);
	if (budget == 0 || !supported.is_set()) {
		return true;
	}
	MutexLock lock(mutex);
	if (frame_upload_bytes == 0 || frame_upload_bytes + p_bytes <= budget) {
		frame_upload_bytes += p_bytes;
		stat_max_frame_upload_bytes.exchange_if_greater(frame_upload_bytes);
		return true;
	}
	return false;
}

void RenderingStreamingBudget::begin_frame() {
	{
		MutexLock lock(mutex);
		frame_upload_bytes = 0;
	}
	stat_frames.increment();
}

Dictionary RenderingStreamingBudget::get_stats() const {
	Dictionary d;
	d["frames"] = (int64_t)stat_frames.get();
	d["uploads_paced"] = (int64_t)stat_uploads_paced.get();
	d["upload_bytes_paced"] = (int64_t)stat_upload_bytes.get();
	d["loader_wait_ms"] = double(stat_wait_usec.get()) / 1000.0;
	d["loader_max_wait_ms"] = double(stat_max_wait_usec.get()) / 1000.0;
	d["wait_timeouts"] = (int64_t)stat_timeouts.get();
	d["max_frame_upload_bytes"] = (int64_t)stat_max_frame_upload_bytes.get();
	d["frees_deferred"] = (int64_t)stat_frees_deferred.get();
	d["page_uploads"] = (int64_t)stat_page_uploads.get();
	d["page_upload_bytes"] = (int64_t)stat_page_bytes.get();
	return d;
}
