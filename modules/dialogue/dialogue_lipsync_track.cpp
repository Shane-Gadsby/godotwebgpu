/**************************************************************************/
/*  dialogue_lipsync_track.cpp                                            */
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

#include "dialogue_lipsync_track.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_server.h"

static const char *SHAPE_NAMES = "ABCDEFGHX";
// How open each shape is: the loudness fallback and a single "jaw" blend shape read it.
static const float SHAPE_OPEN[] = { 0.0f, 0.3f, 0.6f, 1.0f, 0.55f, 0.35f, 0.3f, 0.7f, 0.0f };

static int _shape_index(char32_t p_shape) {
	for (int i = 0; SHAPE_NAMES[i]; i++) {
		if (SHAPE_NAMES[i] == (char)p_shape) {
			return i;
		}
	}
	return -1;
}

PackedStringArray DialogueLipSyncTrack::get_shape_names() {
	PackedStringArray out;
	for (int i = 0; SHAPE_NAMES[i]; i++) {
		out.push_back(String::chr(SHAPE_NAMES[i]));
	}
	return out;
}

float DialogueLipSyncTrack::get_shape_open(const String &p_shape) {
	const int i = p_shape.length() == 1 ? _shape_index(p_shape.to_upper()[0]) : -1;
	return i < 0 ? 0.0f : SHAPE_OPEN[i];
}

String DialogueLipSyncTrack::get_shape_at(double p_time) const {
	if (cues.is_empty() || p_time < cues[0].start) {
		return "X";
	}
	// The last cue that has started: a shape lasts until the next one, and the last one until its own end.
	int lo = 0;
	int hi = cues.size() - 1;
	while (lo < hi) {
		const int mid = (lo + hi + 1) / 2;
		if (cues[mid].start <= p_time) {
			lo = mid;
		} else {
			hi = mid - 1;
		}
	}
	const Cue &c = cues[lo];
	if (lo == cues.size() - 1 && c.end > c.start && p_time >= c.end) {
		return "X";
	}
	return String::chr(c.shape);
}

float DialogueLipSyncTrack::get_open_at(double p_time) const {
	if (cues.is_empty() || p_time < cues[0].start) {
		return 0.0f;
	}
	int lo = 0;
	int hi = cues.size() - 1;
	while (lo < hi) {
		const int mid = (lo + hi + 1) / 2;
		if (cues[mid].start <= p_time) {
			lo = mid;
		} else {
			hi = mid - 1;
		}
	}
	const Cue &c = cues[lo];
	if (lo == cues.size() - 1 && c.end > c.start && p_time >= c.end) {
		return 0.0f;
	}
	return c.open;
}

double DialogueLipSyncTrack::get_length() const {
	if (cues.is_empty()) {
		return 0.0;
	}
	const Cue &last = cues[cues.size() - 1];
	return MAX(last.end, last.start);
}

void DialogueLipSyncTrack::clear() {
	cues.clear();
	loudness = false;
	error_message = String();
	emit_changed();
}

void DialogueLipSyncTrack::add_cue(double p_start, const String &p_shape, double p_end) {
	ERR_FAIL_COND_MSG(p_shape.length() != 1 || _shape_index(p_shape.to_upper()[0]) < 0, vformat("A mouth shape is one of A to H or X, not `%s`.", p_shape));
	Cue c;
	c.start = p_start;
	c.shape = p_shape.to_upper()[0];
	c.open = SHAPE_OPEN[_shape_index(c.shape)];
	if (!cues.is_empty()) {
		Cue &prev = cues.write[cues.size() - 1];
		if (prev.end <= prev.start || prev.end > p_start) {
			prev.end = p_start;
		}
	}
	c.end = p_end >= 0.0 ? p_end : p_start;
	cues.push_back(c);
	emit_changed();
}

Array DialogueLipSyncTrack::get_cue_list() const {
	Array out;
	for (const Cue &c : cues) {
		Dictionary d;
		d["start"] = c.start;
		d["end"] = c.end;
		d["shape"] = String::chr(c.shape);
		d["open"] = c.open;
		out.push_back(d);
	}
	return out;
}

void DialogueLipSyncTrack::set_cue_list(const Array &p_cues) {
	cues.clear();
	for (int i = 0; i < p_cues.size(); i++) {
		if (p_cues[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary d = p_cues[i];
		const String shape = String(d.get("shape", "X")).to_upper();
		if (shape.length() != 1 || _shape_index(shape[0]) < 0) {
			continue;
		}
		Cue c;
		c.start = d.get("start", 0.0);
		c.end = d.get("end", c.start);
		c.shape = shape[0];
		c.open = d.has("open") ? float(d["open"]) : SHAPE_OPEN[_shape_index(c.shape)];
		cues.push_back(c);
	}
	emit_changed();
}

// A number from a Rhubarb file: digits, one dot, optional sign and exponent. Anything else is a mistake rather than a zero.
static bool _read_time(const String &p_text, double &r_value) {
	const String t = p_text.strip_edges();
	if (t.is_empty() || !t.is_valid_float()) {
		return false;
	}
	r_value = t.to_float();
	return r_value >= 0.0;
}

Error DialogueLipSyncTrack::parse(const String &p_text) {
	Vector<Cue> parsed;
	String err;
	const String text = p_text.strip_edges();
	auto fail = [&](const String &p_message) {
		error_message = p_message;
		return ERR_PARSE_ERROR;
	};
	auto push = [&](double p_start, double p_end, const String &p_shape, const String &p_where) -> String {
		if (p_shape.length() != 1 || _shape_index(p_shape.to_upper()[0]) < 0) {
			return vformat("%s: `%s` is not a mouth shape (A to H, or X).", p_where, p_shape);
		}
		if (!parsed.is_empty() && p_start < parsed[parsed.size() - 1].start) {
			return vformat("%s: the time %s is before the one above it.", p_where, rtos(p_start));
		}
		Cue c;
		c.start = p_start;
		c.end = p_end;
		c.shape = p_shape.to_upper()[0];
		c.open = SHAPE_OPEN[_shape_index(c.shape)];
		parsed.push_back(c);
		return String();
	};
	if (text.begins_with("{")) {
		// JSON
		Ref<JSON> json;
		json.instantiate();
		if (json->parse(text) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
			return fail(vformat("JSON, line %d: %s", json->get_error_line(), json->get_error_message()));
		}
		const Dictionary root = json->get_data();
		if (!root.has("mouthCues") || root["mouthCues"].get_type() != Variant::ARRAY) {
			return fail("JSON: there is no `mouthCues` list (is this Rhubarb's output?).");
		}
		const Array list = root["mouthCues"];
		for (int i = 0; i < list.size(); i++) {
			if (list[i].get_type() != Variant::DICTIONARY) {
				return fail(vformat("JSON: mouthCues[%d] is not an object.", i));
			}
			const Dictionary d = list[i];
			if (!d.has("start") || !d.has("value") || !d.get("start", Variant()).is_num()) {
				return fail(vformat("JSON: mouthCues[%d] needs `start` (a number) and `value` (a shape).", i));
			}
			const double start = d["start"];
			const double end = d.has("end") && Variant(d["end"]).is_num() ? double(d["end"]) : start;
			err = push(start, end, String(d["value"]), vformat("JSON: mouthCues[%d]", i));
			if (!err.is_empty()) {
				return fail(err);
			}
		}
	} else if (text.begins_with("<")) {
		// XML: <mouthCue start="0.37" end="0.55">C</mouthCue>
		int at = 0;
		while (true) {
			const int open = text.find("<mouthCue ", at);
			if (open < 0) {
				break;
			}
			const int tag_end = text.find(">", open);
			const int close = text.find("</mouthCue>", open);
			if (tag_end < 0 || close < 0 || tag_end > close) {
				return fail(vformat("XML: a mouthCue near character %d is not closed.", open));
			}
			const String tag = text.substr(open, tag_end - open);
			auto attribute = [&](const String &p_name) {
				const int a = tag.find(p_name + "=\"");
				if (a < 0) {
					return String();
				}
				const int from = a + p_name.length() + 2;
				return tag.substr(from, tag.find("\"", from) - from);
			};
			double start = 0.0;
			double end = 0.0;
			if (!_read_time(attribute("start"), start)) {
				return fail(vformat("XML: a mouthCue near character %d has no valid `start`.", open));
			}
			if (!_read_time(attribute("end"), end)) {
				end = start;
			}
			err = push(start, end, text.substr(tag_end + 1, close - tag_end - 1).strip_edges(), vformat("XML: mouthCue near character %d", open));
			if (!err.is_empty()) {
				return fail(err);
			}
			at = close + 1;
		}
	} else {
		// TSV: time, white space, shape. A shape lasts until the next line's time; the last line is Rhubarb's closing X.
		const Vector<String> lines = text.split("\n");
		int line_no = 0;
		for (const String &raw : lines) {
			line_no++;
			const String line = raw.strip_edges();
			if (line.is_empty() || line.begins_with("#")) {
				continue;
			}
			const Vector<String> parts = line.split_spaces();
			double start = 0.0;
			if (parts.size() != 2 || !_read_time(parts[0], start)) {
				return fail(vformat("TSV, line %d: expected a time and a shape (`0.37<tab>C`), found `%s`.", line_no, line));
			}
			err = push(start, start, parts[1], vformat("TSV, line %d", line_no));
			if (!err.is_empty()) {
				return fail(err);
			}
		}
	}
	if (parsed.is_empty()) {
		return fail("There are no mouth cues in this text.");
	}
	// A cue with no end of its own ends where the next one begins.
	for (int i = 0; i < parsed.size(); i++) {
		Cue &c = parsed.write[i];
		if (i + 1 < parsed.size() && (c.end <= c.start || c.end > parsed[i + 1].start)) {
			c.end = parsed[i + 1].start;
		}
	}
	cues = parsed;
	loudness = false;
	error_message = String();
	emit_changed();
	return OK;
}

Ref<DialogueLipSyncTrack> DialogueLipSyncTrack::load_file(const String &p_path) {
	Ref<DialogueLipSyncTrack> track;
	track.instantiate();
	Error err = OK;
	const String text = FileAccess::get_file_as_string(p_path, &err);
	if (err != OK || text.is_empty()) {
		track->error_message = vformat("%s could not be read.", p_path);
		ERR_FAIL_V_MSG(Ref<DialogueLipSyncTrack>(), track->error_message);
	}
	if (track->parse(text) != OK) {
		ERR_FAIL_V_MSG(Ref<DialogueLipSyncTrack>(), vformat("%s: %s", p_path, track->error_message));
	}
	track->source_path = p_path;
	return track;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Loudness

// The loudness of every `window` seconds of a recording, as the root of the mean square of the samples (0 to 1).
static bool _measure(const Ref<AudioStream> &p_stream, double p_window, Vector<float> &r_levels) {
	const Ref<AudioStreamWAV> wav = p_stream;
	if (wav.is_valid() && (wav->get_format() == AudioStreamWAV::FORMAT_16_BITS || wav->get_format() == AudioStreamWAV::FORMAT_8_BITS)) {
		// Read the samples as they are: no audio server is needed, and the answer is the same on every platform.
		const PackedByteArray data = wav->get_data();
		const bool sixteen = wav->get_format() == AudioStreamWAV::FORMAT_16_BITS;
		const int channels = wav->is_stereo() ? 2 : 1;
		const int rate = MAX(wav->get_mix_rate(), 1);
		const int frame_bytes = (sixteen ? 2 : 1) * channels;
		const int frames = data.size() / frame_bytes;
		const int per_window = MAX(int(rate * p_window), 1);
		const uint8_t *p = data.ptr();
		for (int start = 0; start < frames; start += per_window) {
			const int end = MIN(start + per_window, frames);
			double sum = 0.0;
			for (int f = start; f < end; f++) {
				for (int ch = 0; ch < channels; ch++) {
					float v = 0.0f;
					if (sixteen) {
						const int idx = (f * channels + ch) * 2;
						v = int16_t(uint16_t(p[idx]) | (uint16_t(p[idx + 1]) << 8)) / 32768.0f;
					} else {
						v = (int(p[f * channels + ch]) - 128) / 128.0f; // 8-bit WAV data in Godot is signed
					}
					sum += v * v;
				}
			}
			r_levels.push_back(float(Math::sqrt(sum / double((end - start) * channels))));
		}
		return true;
	}
	if (p_stream.is_null() || !AudioServer::get_singleton()) {
		return false;
	}
	// Anything else (Ogg, MP3, ADPCM): play it into a buffer, faster than real time, with a playback of its own.
	Ref<AudioStreamPlayback> pb = p_stream->instantiate_playback();
	if (pb.is_null()) {
		return false;
	}
	const double rate = AudioServer::get_singleton()->get_mix_rate();
	const int per_window = MAX(int(rate * p_window), 1);
	const double max_seconds = 120.0;
	Vector<AudioFrame> buffer;
	buffer.resize(per_window);
	pb->start(0.0);
	double elapsed = 0.0;
	while (elapsed < max_seconds) {
		const int got = pb->mix(buffer.ptrw(), 1.0, per_window);
		if (got <= 0) {
			break;
		}
		double sum = 0.0;
		for (int i = 0; i < got; i++) {
			sum += double(buffer[i].left) * buffer[i].left + double(buffer[i].right) * buffer[i].right;
		}
		r_levels.push_back(float(Math::sqrt(sum / double(got * 2))));
		elapsed += p_window;
		if (got < per_window || !pb->is_playing()) {
			break;
		}
	}
	pb->stop();
	return !r_levels.is_empty();
}

Ref<DialogueLipSyncTrack> DialogueLipSyncTrack::from_stream(const Ref<AudioStream> &p_stream, double p_window) {
	ERR_FAIL_COND_V(p_window < 0.005 || p_window > 0.5, Ref<DialogueLipSyncTrack>());
	Vector<float> levels;
	if (!_measure(p_stream, p_window, levels) || levels.is_empty()) {
		return Ref<DialogueLipSyncTrack>();
	}
	float peak = 0.0f;
	for (const float l : levels) {
		peak = MAX(peak, l);
	}
	Ref<DialogueLipSyncTrack> track;
	track.instantiate();
	track->loudness = true;
	// Silence is quiet in itself (under about -50 dB) or next to the loudest part of the line (under 8% of it).
	const float gate = MAX(0.003f, peak * 0.08f);
	for (int i = 0; i < levels.size(); i++) {
		Cue c;
		c.start = i * p_window;
		c.end = (i + 1) * p_window;
		const float l = levels[i];
		if (l < gate || peak <= 0.0f) {
			c.shape = 'X';
			c.open = 0.0f;
		} else {
			const float n = CLAMP((l - gate) / MAX(peak - gate, 1e-6f), 0.0f, 1.0f);
			c.open = Math::sqrt(n); // the ear is closer to a square root of the level than to the level
			c.shape = c.open < 0.4f ? 'B' : (c.open < 0.75f ? 'C' : 'D');
		}
		track->cues.push_back(c);
	}
	return track;
}

void DialogueLipSyncTrack::_bind_methods() {
	ClassDB::bind_static_method("DialogueLipSyncTrack", D_METHOD("get_shape_names"), &DialogueLipSyncTrack::get_shape_names);
	ClassDB::bind_static_method("DialogueLipSyncTrack", D_METHOD("get_shape_open", "shape"), &DialogueLipSyncTrack::get_shape_open);
	ClassDB::bind_static_method("DialogueLipSyncTrack", D_METHOD("load_file", "path"), &DialogueLipSyncTrack::load_file);
	ClassDB::bind_static_method("DialogueLipSyncTrack", D_METHOD("from_stream", "stream", "window"), &DialogueLipSyncTrack::from_stream, DEFVAL(0.04));
	ClassDB::bind_method(D_METHOD("parse", "text"), &DialogueLipSyncTrack::parse);
	ClassDB::bind_method(D_METHOD("get_shape_at", "time"), &DialogueLipSyncTrack::get_shape_at);
	ClassDB::bind_method(D_METHOD("get_open_at", "time"), &DialogueLipSyncTrack::get_open_at);
	ClassDB::bind_method(D_METHOD("get_length"), &DialogueLipSyncTrack::get_length);
	ClassDB::bind_method(D_METHOD("get_cue_count"), &DialogueLipSyncTrack::get_cue_count);
	ClassDB::bind_method(D_METHOD("is_loudness_based"), &DialogueLipSyncTrack::is_loudness_based);
	ClassDB::bind_method(D_METHOD("get_error_message"), &DialogueLipSyncTrack::get_error_message);
	ClassDB::bind_method(D_METHOD("get_source_path"), &DialogueLipSyncTrack::get_source_path);
	ClassDB::bind_method(D_METHOD("get_cue_list"), &DialogueLipSyncTrack::get_cue_list);
	ClassDB::bind_method(D_METHOD("set_cue_list", "cues"), &DialogueLipSyncTrack::set_cue_list);
	ClassDB::bind_method(D_METHOD("add_cue", "start", "shape", "end"), &DialogueLipSyncTrack::add_cue, DEFVAL(-1.0));
	ClassDB::bind_method(D_METHOD("clear"), &DialogueLipSyncTrack::clear);
	ClassDB::bind_method(D_METHOD("set_loudness_based", "enabled"), &DialogueLipSyncTrack::set_loudness_based);

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "cues"), "set_cue_list", "get_cue_list");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loudness_based"), "set_loudness_based", "is_loudness_based");
}
