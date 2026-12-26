/**************************************************************************/
/*  gdscript_safe_guard.cpp                                               */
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

#include "gdscript_safe_guard.h"

#include "gdscript.h"

#include "core/config/engine.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant_internal.h"

void GDScriptSafeGuard::setup(const String &p_name, const Limits &p_limits) {
	name = p_name;
	limits = p_limits;
}

void GDScriptSafeGuard::disable(const String &p_reason) {
	MutexLock lock(mutex);
	if (is_disabled()) {
		return;
	}
	disabled_reason = p_reason;
	disabled.set();
	ERR_PRINT(vformat("Safe mode: the scripts of \"%s\" are disabled: %s", name, p_reason));
}

void GDScriptSafeGuard::add_script(const GDScript *p_script) {
	MutexLock lock(mutex);
	scripts.push_back(p_script->get_instance_id());
}

void GDScriptSafeGuard::_enter_frame() {
	const uint64_t now = Engine::get_singleton()->get_process_frames();
	if (now != frame) {
		frame = now;
		frame_used_usec = 0;
		frame_struck = false;
	}
}

bool GDScriptSafeGuard::check_time(uint64_t p_usec) {
	MutexLock lock(mutex);
	_enter_frame();
	if (frame_used_usec + p_usec > limits.spike_usec) {
		disable(vformat("they used more than %d ms in one frame.", int64_t(limits.spike_usec / 1000)));
		return false;
	}
	return !is_disabled();
}

void GDScriptSafeGuard::end_entry(uint64_t p_usec, int64_t p_allocated) {
	MutexLock lock(mutex);
	if (is_disabled() || !check_time(p_usec)) {
		return;
	}
	frame_used_usec += p_usec;
	if (!frame_struck && frame_used_usec > limits.frame_budget_usec) {
		frame_struck = true;
		uint32_t kept = 0;
		for (uint32_t i = 0; i < strikes.size(); i++) {
			if (frame - strikes[i] < uint64_t(limits.strike_window)) {
				strikes[kept++] = strikes[i];
			}
		}
		strikes.resize(kept);
		strikes.push_back(frame);
		if (int(strikes.size()) >= limits.strike_limit) {
			disable(vformat("they used more than %s ms in %d of the last %d frames.", String::num(limits.frame_budget_usec / 1000.0), limits.strike_limit, limits.strike_window));
			return;
		}
	}

	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	// Once a second, and sooner when much has been asked for: the walk costs as much as there is to walk.
	allocated_since_check += p_allocated;
	if (!Thread::is_main_thread()) {
		return;
	}
	if (now - last_memory_check_usec >= 1000000 || last_memory_check_usec == 0 || allocated_since_check > limits.memory_bytes / 8) {
		last_memory_check_usec = now;
		allocated_since_check = 0;
		if (measure_memory() > limits.memory_bytes) {
			disable(vformat("their variables hold more than %s.", String::humanize_size(limits.memory_bytes)));
		}
	}
}

bool GDScriptSafeGuard::note_log(int64_t p_characters) {
	MutexLock lock(mutex);
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (now - log_window_start >= 1000000) {
		log_window_start = now;
		log_window_lines = 0;
		log_window_bytes = 0;
	}
	log_window_lines++;
	log_window_bytes += p_characters;
	if (log_window_lines > limits.log_lines || log_window_bytes > limits.log_bytes) {
		disable(vformat("they printed more than %d lines or %s in one second.", limits.log_lines, String::humanize_size(limits.log_bytes)));
		return false;
	}
	return true;
}

void GDScriptSafeGuard::note_refusal() {
	MutexLock lock(mutex);
	if (++refusals >= limits.max_refusals) {
		disable(vformat("%d operations were refused.", refusals));
	}
}

/**** Memory ****/

namespace {

struct Measure {
	static constexpr int MAX_DEPTH = 64;
	static constexpr int64_t MAX_VISITS = 1'000'000;

	int64_t bytes = 0;
	int64_t visits = 0;
	int64_t cap = 0;
	HashSet<const void *> seen;

	bool full() const { return bytes > cap; }

	void value(const Variant &p_value, int p_depth) {
		if (full()) {
			return;
		}
		if (++visits > MAX_VISITS) {
			bytes = cap + 1; // Too much to measure is too much.
			return;
		}
		bytes += sizeof(Variant);
		switch (p_value.get_type()) {
			case Variant::STRING:
				bytes += int64_t(String(p_value).length()) * sizeof(char32_t);
				break;
			case Variant::ARRAY: {
				const Array array = p_value;
				if (p_depth < MAX_DEPTH && !seen.has(array.id())) {
					seen.insert(array.id());
					for (const Variant &element : array) {
						value(element, p_depth + 1);
					}
				}
			} break;
			case Variant::DICTIONARY: {
				const Dictionary dictionary = p_value;
				if (p_depth < MAX_DEPTH && !seen.has(dictionary.id())) {
					seen.insert(dictionary.id());
					for (const KeyValue<Variant, Variant> &E : dictionary) {
						value(E.key, p_depth + 1);
						value(E.value, p_depth + 1);
					}
				}
			} break;
			case Variant::PACKED_BYTE_ARRAY:
				bytes += PackedByteArray(p_value).size();
				break;
			case Variant::PACKED_INT32_ARRAY:
				bytes += int64_t(PackedInt32Array(p_value).size()) * 4;
				break;
			case Variant::PACKED_INT64_ARRAY:
				bytes += int64_t(PackedInt64Array(p_value).size()) * 8;
				break;
			case Variant::PACKED_FLOAT32_ARRAY:
				bytes += int64_t(PackedFloat32Array(p_value).size()) * 4;
				break;
			case Variant::PACKED_FLOAT64_ARRAY:
				bytes += int64_t(PackedFloat64Array(p_value).size()) * 8;
				break;
			case Variant::PACKED_STRING_ARRAY:
				for (const String &s : PackedStringArray(p_value)) {
					bytes += sizeof(String) + int64_t(s.length()) * sizeof(char32_t);
				}
				break;
			case Variant::PACKED_VECTOR2_ARRAY:
				bytes += int64_t(PackedVector2Array(p_value).size()) * sizeof(Vector2);
				break;
			case Variant::PACKED_VECTOR3_ARRAY:
				bytes += int64_t(PackedVector3Array(p_value).size()) * sizeof(Vector3);
				break;
			case Variant::PACKED_VECTOR4_ARRAY:
				bytes += int64_t(PackedVector4Array(p_value).size()) * sizeof(Vector4);
				break;
			case Variant::PACKED_COLOR_ARRAY:
				bytes += int64_t(PackedColorArray(p_value).size()) * sizeof(Color);
				break;
			default:
				break;
		}
	}
};

int64_t _element_count(const Variant &p_value) {
	// Read in place: this runs on every `+` of two strings, and a copy of one is a reference taken and dropped.
	switch (p_value.get_type()) {
		case Variant::STRING:
			return VariantInternal::get_string(&p_value)->length();
		case Variant::STRING_NAME:
			return String(p_value).length();
		case Variant::ARRAY:
			return VariantInternal::get_array(&p_value)->size();
		case Variant::DICTIONARY:
			return VariantInternal::get_dictionary(&p_value)->size();
		default:
			break;
	}
	if (p_value.get_type() >= Variant::PACKED_BYTE_ARRAY && p_value.get_type() < Variant::VARIANT_MAX) {
		return p_value.get_indexed_size();
	}
	return 0;
}

int64_t _shallow_bytes(const Variant &p_value) {
	const int64_t each = p_value.get_type() == Variant::STRING ? int64_t(sizeof(char32_t)) : int64_t(sizeof(Variant));
	return int64_t(sizeof(Variant)) + _element_count(p_value) * each;
}

int64_t _string_of(int64_t p_length) {
	return p_length > GDScriptSafeGuard::MAX_STRING_LENGTH || p_length < 0 ? -1 : p_length * int64_t(sizeof(char32_t));
}

int64_t _elements_of(int64_t p_count) {
	return p_count > GDScriptSafeGuard::MAX_ELEMENTS ? -1 : MAX(int64_t(0), p_count) * int64_t(sizeof(Variant));
}

int64_t _int_arg(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT ? int64_t(p_value) : 0;
}

// Every place the placeholder stands may take the longest value.
int64_t _estimate_format(const Variant &p_base, const Variant *const *p_args, int p_argcount) {
	const String text = p_base;
	const String placeholder = p_argcount > 1 && p_args[1]->is_string() ? String(*p_args[1]) : String("{_}");
	const String opening = placeholder.get_slicec('_', 0);
	const int64_t places = opening.is_empty() ? text.length() : text.count(opening);
	int64_t longest = 32; // A number, a vector.
	const auto measure = [&](const Variant &p_value) {
		longest = MAX(longest, p_value.is_string() ? _element_count(p_value) : _element_count(p_value) * 32);
	};
	if (p_args[0]->get_type() == Variant::DICTIONARY) {
		for (const KeyValue<Variant, Variant> &E : Dictionary(*p_args[0])) {
			measure(E.value);
		}
	} else if (p_args[0]->get_type() == Variant::ARRAY) {
		for (const Variant &element : Array(*p_args[0])) {
			// `[["key", "value"]]` as well as `["value"]`.
			if (element.get_type() == Variant::ARRAY && Array(element).size() == 2) {
				measure(Array(element)[1]);
			} else {
				measure(element);
			}
		}
	} else {
		measure(*p_args[0]);
	}
	const int64_t length = text.length();
	if (places > 0 && longest > (GDScriptSafeGuard::MAX_STRING_LENGTH - MIN(length, GDScriptSafeGuard::MAX_STRING_LENGTH)) / places) {
		return -1;
	}
	return _string_of(length + places * longest);
}

} // namespace

int64_t GDScriptSafeGuard::measure_memory() const {
	MutexLock lock(mutex);
	Measure measure;
	measure.cap = limits.memory_bytes;
	for (const ObjectID &id : scripts) {
		const GDScript *script = ObjectDB::get_instance<GDScript>(id);
		if (script) {
			LocalVector<const Variant *> values;
			script->safe_mode_collect_values(values);
			for (const Variant *value : values) {
				measure.value(*value, 0);
			}
		}
	}
	return measure.bytes;
}

int64_t GDScriptSafeGuard::estimate_call(const Variant &p_base, const StringName &p_method, const Variant *const *p_args, int p_argcount) {
	const Variant::Type type = p_base.get_type();
	if (type == Variant::STRING || type == Variant::STRING_NAME) {
		if (p_method == SNAME("repeat") && p_argcount == 1) {
			const int64_t count = _int_arg(*p_args[0]);
			const int64_t length = _element_count(p_base);
			return count > 0 && length > 0 ? (count > MAX_STRING_LENGTH / length ? -1 : _string_of(length * count)) : 0;
		}
		if ((p_method == SNAME("rpad") || p_method == SNAME("lpad")) && p_argcount >= 1) {
			return _string_of(MAX(int64_t(0), _int_arg(*p_args[0])));
		}
		if ((p_method == SNAME("pad_zeros") || p_method == SNAME("pad_decimals")) && p_argcount == 1) {
			return _string_of(MAX(int64_t(0), _int_arg(*p_args[0])) + _element_count(p_base));
		}
		if (p_method == SNAME("insert") && p_argcount == 2) {
			return _string_of(_element_count(p_base) + _element_count(*p_args[1]));
		}
		if (p_method == SNAME("indent") && p_argcount == 1) {
			// The prefix goes before every line.
			const String text = p_base;
			return _string_of(text.length() + int64_t(text.count("\n") + 1) * _element_count(*p_args[0]));
		}
		if (p_method == SNAME("format") && p_argcount >= 1) {
			return _estimate_format(p_base, p_args, p_argcount);
		}
		if (p_method == SNAME("replace") || p_method == SNAME("replacen")) {
			if (p_argcount == 2 && p_args[0]->is_string() && p_args[1]->is_string()) {
				const int64_t what = MAX(int64_t(1), _element_count(*p_args[0]));
				const int64_t length = _element_count(p_base);
				return _string_of(length + (length / what) * _element_count(*p_args[1]));
			}
		}
		if (p_method == SNAME("join") && p_argcount == 1) {
			int64_t length = 0;
			const PackedStringArray parts = *p_args[0];
			for (const String &part : parts) {
				length += part.length() + _element_count(p_base);
			}
			return _string_of(length);
		}
		return 0;
	}
	const bool packed = type >= Variant::PACKED_BYTE_ARRAY && type < Variant::VARIANT_MAX;
	if (type != Variant::ARRAY && type != Variant::DICTIONARY && !packed) {
		return 0;
	}
	if (type == Variant::PACKED_BYTE_ARRAY && (p_method == SNAME("decompress") || p_method == SNAME("decompress_dynamic")) && p_argcount >= 1) {
		// The size asked for is allocated, whatever the data holds. A negative one means no limit.
		const int64_t size = _int_arg(*p_args[0]);
		return size < 0 || size > MAX_DECOMPRESSED_BYTES ? -1 : size;
	}
	if (p_method == SNAME("resize") && p_argcount == 1) {
		return _elements_of(_int_arg(*p_args[0]));
	}
	if ((p_method == SNAME("append") || p_method == SNAME("push_back") || p_method == SNAME("push_front") || p_method == SNAME("insert")) && p_argcount >= 1) {
		if (_element_count(p_base) >= MAX_ELEMENTS) {
			return -1;
		}
		return _shallow_bytes(*p_args[p_argcount - 1]);
	}
	if ((p_method == SNAME("append_array") || p_method == SNAME("merge")) && p_argcount >= 1) {
		if (_element_count(p_base) + _element_count(*p_args[0]) > MAX_ELEMENTS) {
			return -1;
		}
		return _shallow_bytes(*p_args[0]);
	}
	if (p_method == SNAME("duplicate") || p_method == SNAME("duplicate_deep")) {
		return _shallow_bytes(p_base);
	}
	return 0;
}

int64_t GDScriptSafeGuard::estimate_range(const Variant *const *p_args, int p_argcount) {
	if (p_argcount < 1 || p_argcount > 3) {
		return 0;
	}
	const int64_t from = p_argcount > 1 ? _int_arg(*p_args[0]) : 0;
	const int64_t to = _int_arg(*p_args[p_argcount > 1 ? 1 : 0]);
	const int64_t step = p_argcount > 2 ? _int_arg(*p_args[2]) : 1;
	if (step == 0) {
		return 0;
	}
	const double count = (double(to) - double(from)) / double(step);
	return count > double(MAX_ELEMENTS) ? -1 : _elements_of(int64_t(count));
}

int64_t GDScriptSafeGuard::estimate_operator(int p_operator, const Variant &p_left, const Variant &p_right) {
	if (p_operator == Variant::OP_ADD) {
		// What is added on the right is what grows: charging the whole result would refuse `s += "x"` in a long loop.
		const Variant::Type type = p_left.get_type();
		const bool packed = type >= Variant::PACKED_BYTE_ARRAY && type < Variant::VARIANT_MAX;
		if (type == Variant::STRING) {
			const int64_t total = _element_count(p_left) + _element_count(p_right);
			return total > MAX_STRING_LENGTH ? -1 : _element_count(p_right) * int64_t(sizeof(char32_t));
		}
		if (type == Variant::ARRAY || packed) {
			const int64_t total = _element_count(p_left) + _element_count(p_right);
			return total > MAX_ELEMENTS ? -1 : _shallow_bytes(p_right);
		}
		return 0;
	}
	if (p_operator == Variant::OP_MODULE && p_left.get_type() == Variant::STRING) {
		// `"%999999999s" % ""` and `"%*d" % [1 << 30, 1]` pad to any width.
		const String format = p_left;
		int64_t widest = 0;
		int64_t number = 0;
		bool star = false;
		for (int i = 0; i < format.length(); i++) {
			const char32_t c = format[i];
			if (c >= '0' && c <= '9') {
				number = MIN(number * 10 + int64_t(c - '0'), int64_t(1) << 40);
				widest = MAX(widest, number);
			} else {
				number = 0;
				star = star || c == '*';
			}
		}
		if (star) {
			if (p_right.get_type() == Variant::ARRAY) {
				for (const Variant &argument : Array(p_right)) {
					widest = MAX(widest, _int_arg(argument));
				}
			} else {
				widest = MAX(widest, _int_arg(p_right));
			}
		}
		return _string_of(widest);
	}
	return 0;
}
