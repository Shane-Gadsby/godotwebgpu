/**************************************************************************/
/*  audio_server_enums.h                                                  */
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

namespace AudioServerEnums {

//re-expose this here, as AudioDriver is not exposed to script
enum SpeakerMode {
	SPEAKER_MODE_STEREO,
	SPEAKER_SURROUND_31,
	SPEAKER_SURROUND_51,
	SPEAKER_SURROUND_71,
};

enum PlaybackType {
	PLAYBACK_TYPE_DEFAULT,
	PLAYBACK_TYPE_STREAM,
	PLAYBACK_TYPE_SAMPLE,
	PLAYBACK_TYPE_MAX
};

// How much work HRTF panning does for each 3D voice: the filter length and whether the filters of the nearby
// directions are blended.
enum HRTFQuality {
	HRTF_QUALITY_LOW,
	HRTF_QUALITY_MEDIUM,
	HRTF_QUALITY_HIGH,
	HRTF_QUALITY_MAX
};

// How much work dynamic occlusion does: how many rays each 3D sound traces and how often.
enum OcclusionQuality {
	OCCLUSION_QUALITY_LOW,
	OCCLUSION_QUALITY_MEDIUM,
	OCCLUSION_QUALITY_HIGH,
	OCCLUSION_QUALITY_MAX
};

// How much work the path-traced reverb does: how many paths the tracer follows from the listener, how far, and how
// often it looks again.
enum ReverbQuality {
	REVERB_QUALITY_LOW,
	REVERB_QUALITY_MEDIUM,
	REVERB_QUALITY_HIGH,
	REVERB_QUALITY_MAX
};

#ifndef DISABLE_DEPRECATED
// Graveyard.
#endif

} // namespace AudioServerEnums

// Alias to make it easier to use.
#define AuSE AudioServerEnums
