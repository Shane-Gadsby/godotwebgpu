/**************************************************************************/
/*  audio_reflections.cpp                                                 */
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

#include "audio_reflections.h"

#include "servers/audio/audio_occlusion.h"

#include <cmath>

namespace AudioReflections {

bool Taps::is_silent() const {
	for (int i = 0; i < MAX_TAPS; i++) {
		for (int c = 0; c < CHANNEL_PAIRS; c++) {
			if (volume[i][c].left != 0.0f || volume[i][c].right != 0.0f) {
				return false;
			}
		}
	}
	return true;
}

bool Taps::operator==(const Taps &p_other) const {
	for (int i = 0; i < MAX_TAPS; i++) {
		if (delay[i] != p_other.delay[i]) {
			return false;
		}
		for (int c = 0; c < CHANNEL_PAIRS; c++) {
			if (volume[i][c].left != p_other.volume[i][c].left || volume[i][c].right != p_other.volume[i][c].right) {
				return false;
			}
		}
	}
	return true;
}

} // namespace AudioReflections

using namespace AudioReflections;

void AudioReflectionDelayLine::init(int p_mix_rate) {
	rate = p_mix_rate;
	// The longest delay, a mix block and the two samples a fractional read takes.
	ring.resize((uint32_t)Math::ceil(MAX_DELAY * p_mix_rate) + AudioOcclusion::RAMP_BLOCK_FRAMES + 4);
	for (float &sample : ring) {
		sample = 0.0f;
	}
	write_position = 0;
}

bool AudioReflectionDelayLine::is_sounding() const {
	for (int i = 0; i < MAX_TAPS; i++) {
		if (sounding[i]) {
			return true;
		}
	}
	return false;
}

void AudioReflectionDelayLine::process(const AudioFrame *p_input, int p_frames, const Taps &p_target, int p_channel_count, AudioFrame *const *p_output) {
	const int size = (int)ring.size();
	ERR_FAIL_COND(size <= p_frames);
	for (int i = 0; i < p_frames; i++) {
		ring[(write_position + i) % size] = 0.5f * (p_input[i].left + p_input[i].right);
	}
	const float alpha = 1.0f - std::exp(-1.0f / AudioOcclusion::RAMP_TIME_CONSTANT_FRAMES);
	const double delay_alpha = 1.0 - std::exp(-1.0 / ((double)DELAY_TIME_CONSTANT * rate));
	const int channels = MIN(p_channel_count, CHANNEL_PAIRS);

	for (int tap = 0; tap < MAX_TAPS; tap++) {
		bool wanted = false;
		for (int c = 0; c < channels; c++) {
			wanted |= p_target.volume[tap][c].left != 0.0f || p_target.volume[tap][c].right != 0.0f;
		}
		if (!wanted && !sounding[tap]) {
			continue;
		}
		const double target_delay = CLAMP((double)p_target.delay[tap], 0.0, (double)MAX_DELAY) * rate;
		if (!sounding[tap]) {
			// Silent until now: it starts at its delay and fades in.
			delay_frames[tap] = target_delay;
			for (int c = 0; c < CHANNEL_PAIRS; c++) {
				volume[tap][c] = AudioFrame(0, 0);
			}
		}
		// A tap that is being let go keeps its delay while it fades.
		const double goal = wanted ? target_delay : delay_frames[tap];
		for (int i = 0; i < p_frames; i++) {
			const double read = write_position + i - delay_frames[tap] + size;
			const int index = (int)read;
			const float fraction = (float)(read - index);
			const float sample = ring[index % size] * (1.0f - fraction) + ring[(index + 1) % size] * fraction;
			for (int c = 0; c < channels; c++) {
				p_output[c][i].left += sample * volume[tap][c].left;
				p_output[c][i].right += sample * volume[tap][c].right;
				volume[tap][c].left += (p_target.volume[tap][c].left - volume[tap][c].left) * alpha;
				volume[tap][c].right += (p_target.volume[tap][c].right - volume[tap][c].right) * alpha;
			}
			delay_frames[tap] += (goal - delay_frames[tap]) * delay_alpha;
		}
		float loudest = 0.0f;
		for (int c = 0; c < channels; c++) {
			loudest = MAX(loudest, MAX(Math::abs(volume[tap][c].left), Math::abs(volume[tap][c].right)));
		}
		sounding[tap] = wanted || loudest > 1e-5f;
	}
	write_position = (write_position + p_frames) % size;
}
