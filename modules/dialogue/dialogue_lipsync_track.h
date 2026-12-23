/**************************************************************************/
/*  dialogue_lipsync_track.h                                              */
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

#include "core/io/resource.h"
#include "core/variant/typed_array.h"
#include "scene/resources/audio/audio_stream.h"

// What the mouth does while a line is spoken (task 764): a list of mouth shapes with the time each starts. The shapes are Rhubarb Lip Sync's
// (https://github.com/DanielSWolf/rhubarb-lip-sync): A closed (P, B, M), B slightly open (most consonants, EE), C open (EH, AE), D wide
// open (AA), E rounded (AO, ER), F puckered (UW, OW, W), G upper teeth on the lip (F, V), H tongue raised (L), X rest.
//
// A track comes from a file Rhubarb wrote (`parse()` reads its TSV, JSON and XML), is made by hand, or is made from the loudness of the
// recording itself (`from_stream()`, which a line with no Rhubarb file falls back to).
class DialogueLipSyncTrack : public Resource {
	GDCLASS(DialogueLipSyncTrack, Resource);

public:
	struct Cue {
		double start = 0.0;
		double end = 0.0;
		char32_t shape = 'X';
		float open = 0.0f; // 0 closed to 1 wide open
	};

private:
	Vector<Cue> cues;
	bool loudness = false;
	String error_message;
	String source_path;

protected:
	static void _bind_methods();

public:
	// The shapes in the order of a sprite sheet: A to H, then X.
	static PackedStringArray get_shape_names();
	// How open the mouth is in a shape (0 to 1): the loudness fallback and a single "jaw" blend shape use it.
	static float get_shape_open(const String &p_shape);

	// Reads Rhubarb's output: TSV (`0.37<tab>C` a line, a shape lasting until the next line), JSON (`mouthCues` with `start`, `end`, `value`) or
	// XML (`<mouthCue start="0.37" end="0.55">C</mouthCue>`). The format is found from the text. A mistake gives ERR_PARSE_ERROR and
	// get_error_message() says where, and the track keeps what it had.
	Error parse(const String &p_text);
	static Ref<DialogueLipSyncTrack> load_file(const String &p_path);
	// The loudness of a recording as mouth shapes, one every `window` seconds: quiet is X, then B, C and D as it gets louder (the loudest
	// part of the line is D). Returns null for a stream that cannot be read (and says so).
	static Ref<DialogueLipSyncTrack> from_stream(const Ref<AudioStream> &p_stream, double p_window = 0.04);

	String get_shape_at(double p_time) const;
	float get_open_at(double p_time) const;
	double get_length() const;
	int get_cue_count() const { return cues.size(); }
	bool is_loudness_based() const { return loudness; }
	String get_error_message() const { return error_message; }
	String get_source_path() const { return source_path; }
	Array get_cue_list() const;
	void set_cue_list(const Array &p_cues);
	void add_cue(double p_start, const String &p_shape, double p_end = -1.0);
	void clear();
	void set_loudness_based(bool p_on) { loudness = p_on; }
};
