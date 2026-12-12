/**************************************************************************/
/*  audio_time_stretch.h                                                  */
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

#include "core/templates/local_vector.h"
#include "servers/audio/audio_frame.h"

// A time stretch: plays a signal faster or slower without changing its pitch (WSOLA, waveform similarity overlap-add).
//
// The input is cut into overlapping, Hann-windowed segments, the segments are laid down at a steady output hop, and each
// one is taken from where the input has the best match with what the previous segment would have continued with, within a
// small search around where it nominally belongs. So the output is a sequence of pieces of the input, joined where their
// waveforms agree, which is why speech and music keep their pitch. One call to process() makes `p_frames` of output and pulls
// about `p_frames * rate` of input from the source it is given.
//
// Used by VideoStreamPlayer (preserve_pitch) after the player's ring buffer resampler. Runs on the audio thread, and
// holds no Object, Ref or RID.

class AudioTimeStretch {
public:
	// Fills `r_dest` with up to `p_frames` frames of input and returns how many it wrote; fewer (or 0) when it has no more yet.
	typedef int (*SourceFunc)(void *p_userdata, AudioFrame *r_dest, int p_frames);

	// The slowest and the fastest rate the stretch is meant for (Chrome mutes a video outside the same range). A caller
	// should not stretch outside it.
	static constexpr double MIN_RATE = 0.25;
	static constexpr double MAX_RATE = 4.0;

private:
	static constexpr int DECIMATION = 4; // the coarse search runs on a mono signal at a quarter of the rate

	int mix_rate = 0;
	int hop = 0; // output frames per segment; a segment is twice as long
	int window = 0;
	int tolerance = 0; // the search is this far either way of the nominal start
	LocalVector<float> hann;

	double rate = 1.0;

	// The input that has been pulled and is still needed. in[0] is input frame `in_start`.
	LocalVector<AudioFrame> in;
	int64_t in_start = 0;
	int64_t in_end = 0;

	LocalVector<AudioFrame> tail; // the windowed second half of the last segment, waiting for the next one's first half
	LocalVector<AudioFrame> out;
	int out_count = 0;

	bool started = false;
	double nominal = 0.0; // where the next segment would start in the input if it were not moved to match
	int64_t last_start = 0; // where the last segment actually started

	LocalVector<float> coarse_ref;
	LocalVector<float> coarse_cand;
	LocalVector<float> coarse_energy;
	LocalVector<float> fine_ref;

	bool _fill(int64_t p_until, SourceFunc p_source, void *p_userdata);
	bool _make_hop(SourceFunc p_source, void *p_userdata);
	int64_t _find_start(int64_t p_low, int64_t p_high, int64_t p_nominal);

public:
	// Sets the sample rate (the segment length follows it) and clears the state. Call before process().
	void setup(int p_mix_rate);
	bool is_setup() const { return hop > 0; }
	void reset();

	void set_rate(double p_rate) { rate = CLAMP(p_rate, MIN_RATE, MAX_RATE); }
	double get_rate() const { return rate; }

	// The frames the stretch itself holds back: the output is this late against the input.
	int get_latency_frames() const { return window; }

	// Makes `p_frames` of output, taking input from `p_source` as it needs it. Whatever the source could not supply in time
	// is silence at the end (the stretch keeps its place and carries on when more arrives).
	void process(AudioFrame *r_dest, int p_frames, SourceFunc p_source, void *p_userdata);
};
