/**************************************************************************/
/*  hyphenation.cpp                                                       */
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

#include "hyphenation.h"

#include "hyphenation_data.gen.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/vector.h"

namespace HtmlUI {

namespace {

// Minikin's limits, which CSS may only make stricter.
constexpr int MIN_PREFIX = 2;
constexpr int MIN_SUFFIX = 3;
constexpr int DEFAULT_MIN_WORD = 5;
constexpr int DEFAULT_CSS_PREFIX = 2;
constexpr int DEFAULT_CSS_SUFFIX = 2;

struct PatternDictionary {
	HashMap<String, Vector<uint8_t>> patterns; // letters (and `.`) -> the digit between each pair of them, one more than there are letters
	HashMap<String, Vector<int>> exceptions; // a whole word (lower case) -> the offsets it may break at, and nowhere else (Chrome's `.hyp.txt`)
	HashSet<char32_t> alphabet;
	int max_length = 0;
	bool english = false; // a capitalised word is left alone

	void add(const String &p_pattern) {
		String letters;
		Vector<uint8_t> digits;
		uint8_t pending = 0;
		for (int i = 0; i < p_pattern.length(); i++) {
			const char32_t c = p_pattern[i];
			if (c >= '0' && c <= '9') {
				pending = (uint8_t)(c - '0');
				continue;
			}
			digits.push_back(pending);
			pending = 0;
			letters += String::chr(c);
			if (c != '.') {
				alphabet.insert(c);
			}
		}
		digits.push_back(pending);
		if (letters.is_empty()) {
			return;
		}
		patterns[letters] = digits;
		max_length = MAX(max_length, letters.length());
	}

	// "ta-ble": the word with the places it hyphenates at, which the patterns do not get to change.
	void add_exception(const String &p_hyphenated) {
		String word;
		Vector<int> at;
		for (int i = 0; i < p_hyphenated.length(); i++) {
			const char32_t c = p_hyphenated[i];
			if (c == '-') {
				if (!word.is_empty() && (at.is_empty() || at[at.size() - 1] != word.length())) {
					at.push_back(word.length());
				}
			} else {
				word += String::chr(c);
			}
		}
		if (!word.is_empty()) {
			exceptions[word.to_lower()] = at;
		}
	}

	void parse(const String &p_text) {
		bool in_exceptions = false;
		for (const String &line : p_text.split("\n", false)) {
			const String t = line.strip_edges();
			if (t == "!exceptions") {
				in_exceptions = true;
				continue;
			}
			if (in_exceptions) {
				if (!t.is_empty() && !t.begins_with("%")) {
					add_exception(t);
				}
				continue;
			}
			if (t.is_empty() || t.begins_with("%") || t.begins_with("#")) {
				continue;
			}
			// libhyphen dictionaries have a header (a charset and LEFTHYPHENMIN-like settings) and patterns with `/` and `=`, which are
			// not Liang patterns: those lines are skipped.
			if (t.contains_char('/') || t.contains_char('=') || t.contains_char(' ') || t.begins_with("UTF") || t.begins_with("ISO") || t.begins_with("LEFT") || t.begins_with("RIGHT")) {
				continue;
			}
			add(t);
		}
	}

	// Liang's algorithm: the offsets before which the word may be hyphenated, ascending, before the limits.
	void points(const String &p_word, LocalVector<int> &r_points) const {
		const int n = p_word.length();
		const Vector<int> *exception = exceptions.getptr(p_word);
		if (exception) {
			for (int k : *exception) {
				if (k >= 1 && k < n) {
					r_points.push_back(k);
				}
			}
			return;
		}
		const String w = "." + p_word + ".";
		LocalVector<uint8_t> values;
		values.resize(n + 3);
		for (int i = 0; i < n + 3; i++) {
			values[i] = 0;
		}
		for (int i = 0; i < n + 2; i++) {
			for (int len = 1; len <= max_length && i + len <= n + 2; len++) {
				const Vector<uint8_t> *d = patterns.getptr(w.substr(i, len));
				if (!d) {
					continue;
				}
				for (int k = 0; k <= len; k++) {
					values[i + k] = MAX(values[i + k], (*d)[k]);
				}
			}
		}
		// values[m] sits between w[m - 1] and w[m]; w[k + 1] is p_word[k], so the break before p_word[k] is values[k + 1].
		for (int k = 1; k < n; k++) {
			if (values[k + 1] & 1) {
				r_points.push_back(k);
			}
		}
	}
};

HashMap<String, PatternDictionary> registered;
HashMap<String, PatternDictionary> builtin;
bool builtin_loaded = false;
bool settings_loaded = false;

String normalise(const String &p_language) {
	return p_language.strip_edges().to_lower().replace("_", "-");
}

void load_builtin() {
	if (builtin_loaded) {
		return;
	}
	builtin_loaded = true;
	for (const HyphenationBuiltin &b : hyphenation_builtins) {
		PatternDictionary d;
		d.parse(String::utf8(b.patterns));
		d.english = String(b.language).begins_with("en");
		builtin[b.language] = d;
	}
}

void load_settings() {
	if (settings_loaded) {
		return;
	}
	settings_loaded = true;
	if (!ProjectSettings::get_singleton() || !ProjectSettings::get_singleton()->has_setting("html_ui/text/hyphenation_dictionaries")) {
		return;
	}
	const Dictionary dictionaries = GLOBAL_GET("html_ui/text/hyphenation_dictionaries");
	for (const Variant &k : dictionaries.get_key_list()) {
		const String path = dictionaries[k];
		if (path.is_empty() || !FileAccess::exists(path)) {
			WARN_PRINT(vformat("html_ui/text/hyphenation_dictionaries: no file '%s' for '%s'.", path, String(k)));
			continue;
		}
		Hyphenation::register_patterns(String(k), FileAccess::get_file_as_string(path));
	}
}

// The dictionary for a language: its own or the nearest parent tag (`fr-ca` -> `fr`), registered ones first; English locales as Blink
// maps them (`en` and the American ones to en-us, the others to en-gb).
const PatternDictionary *find(const String &p_language) {
	load_settings();
	load_builtin();
	String tag = normalise(p_language);
	if (tag.is_empty()) {
		return nullptr;
	}
	auto lookup = [&](const String &p_tag) -> const PatternDictionary * {
		if (const PatternDictionary *d = registered.getptr(p_tag)) {
			return d;
		}
		return builtin.getptr(p_tag);
	};
	String t = tag;
	while (true) {
		if (const PatternDictionary *d = lookup(t)) {
			return d;
		}
		const int dash = t.rfind_char('-');
		if (dash <= 0) {
			break;
		}
		t = t.substr(0, dash);
	}
	if (tag == "en") {
		return lookup("en-us");
	}
	if (tag.begins_with("en-")) {
		static const char *us[] = { "en-as", "en-gu", "en-mh", "en-mp", "en-pr", "en-um", "en-vi" };
		for (const char *c : us) {
			if (tag == c || tag.begins_with(String(c) + "-")) {
				return lookup("en-us");
			}
		}
		return lookup("en-gb");
	}
	return nullptr;
}

bool is_skip_leading(char32_t p_c) {
	if (p_c <= 0x20 || p_c == 0xA0 || p_c == 0x3000) {
		return true;
	}
	// Opening punctuation and quotes (the line breaking classes OP and QU).
	switch (p_c) {
		case '(':
		case '[':
		case '{':
		case '"':
		case '\'':
		case 0xA1:
		case 0xAB:
		case 0xBB:
		case 0xBF:
		case 0x2018:
		case 0x2019:
		case 0x201A:
		case 0x201B:
		case 0x201C:
		case 0x201D:
		case 0x201E:
		case 0x201F:
		case 0x2039:
		case 0x203A:
		case 0x2045:
		case 0x207D:
		case 0x208D:
		case 0x3008:
		case 0x300A:
		case 0x300C:
		case 0x300E:
		case 0x3010:
			return true;
		default:
			return false;
	}
}

bool is_skip_trailing(char32_t p_c) {
	// Spaces, punctuation and controls.
	if (p_c <= 0x20 || (p_c >= 0x7F && p_c <= 0xA0) || p_c == 0x3000) {
		return true;
	}
	if ((p_c >= 0x21 && p_c <= 0x2F) || (p_c >= 0x3A && p_c <= 0x40) || (p_c >= 0x5B && p_c <= 0x60) || (p_c >= 0x7B && p_c <= 0x7E)) {
		return true;
	}
	return p_c == 0xA1 || p_c == 0xA7 || p_c == 0xAB || p_c == 0xB6 || p_c == 0xB7 || p_c == 0xBB || p_c == 0xBF || (p_c >= 0x2010 && p_c <= 0x2027) || (p_c >= 0x2030 && p_c <= 0x205E) || (p_c >= 0x3001 && p_c <= 0x3003) || (p_c >= 0x3008 && p_c <= 0x3011);
}

bool is_upper(char32_t p_c) {
	return String::chr(p_c).to_lower() != String::chr(p_c);
}

} // namespace

void Hyphenation::register_patterns(const String &p_language, const String &p_patterns) {
	const String tag = normalise(p_language);
	ERR_FAIL_COND_MSG(tag.is_empty(), "Hyphenation: a dictionary needs a language.");
	PatternDictionary d;
	d.parse(p_patterns);
	d.english = tag.begins_with("en");
	registered[tag] = d;
}

void Hyphenation::clear_registered() {
	registered.clear();
	settings_loaded = false;
}

bool Hyphenation::has_dictionary(const String &p_language) {
	return find(p_language) != nullptr;
}

void Hyphenation::hyphenate_word(const String &p_language, const String &p_word, LocalVector<int> &r_points) {
	const PatternDictionary *d = find(p_language);
	ERR_FAIL_NULL(d);
	d->points(p_word.to_lower(), r_points);
}

void Hyphenation::hyphenate_run(const String &p_language, const String &p_text, int p_begin, int p_end, const HyphenationLimits &p_limits, LocalVector<int> &r_points) {
	const PatternDictionary *d = find(p_language);
	if (!d) {
		return;
	}
	// The run less its spaces at the end, then the word of it: no leading spaces and opening punctuation, no trailing punctuation.
	int begin = p_begin, end = p_end;
	while (begin < end && is_skip_leading(p_text[begin])) {
		begin++;
	}
	while (end > begin && is_skip_trailing(p_text[end - 1])) {
		end--;
	}
	const int length = end - begin;
	// CSS limits (hyphenate-limit-chars): given a before without an after, the after is the same.
	int before = DEFAULT_CSS_PREFIX, after = DEFAULT_CSS_SUFFIX;
	if (p_limits.before > 0) {
		before = p_limits.before;
		after = p_limits.after > 0 ? p_limits.after : p_limits.before;
	} else if (p_limits.after > 0) {
		after = p_limits.after;
	}
	const int min_word = MAX(p_limits.word > 0 ? p_limits.word : DEFAULT_MIN_WORD, before + after);
	if (length < min_word) {
		return;
	}
	if (d->english && is_upper(p_text[begin])) {
		return;
	}
	String word = p_text.substr(begin, length).to_lower();
	if (word.length() != length) {
		return; // case mapping changed the length: leave it
	}
	for (int i = 0; i < length; i++) {
		if (!d->alphabet.has(word[i])) {
			return; // a digit, an apostrophe, a soft hyphen: not a word the dictionary can speak for
		}
	}
	LocalVector<int> points;
	d->points(word, points);
	const int lo = MAX(MIN_PREFIX, before), hi = length - MAX(MIN_SUFFIX, after);
	for (int p : points) {
		if (p >= lo && p <= hi) {
			r_points.push_back(begin + p);
		}
	}
}

} // namespace HtmlUI
