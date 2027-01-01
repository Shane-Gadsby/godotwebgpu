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

#ifndef HTML_UI_HYPHENATION_DISABLED // html_ui_hyphenation=no leaves the built-in patterns out of an export template (task 626)
#include "hyphenation_data.gen.h"
#endif

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/os/mutex.h"
#include "core/string/ucaps.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

namespace HtmlUI {

namespace {

HyphenationStats hyphenation_stats;

// Minikin's limits, which CSS may only make stricter.
constexpr int MIN_PREFIX = 2;
constexpr int MIN_SUFFIX = 3;
constexpr int DEFAULT_MIN_WORD = 5;
constexpr int DEFAULT_CSS_PREFIX = 2;
constexpr int DEFAULT_CSS_SUFFIX = 2;

// Words up to this long are stacked in the caller's frame and remembered; a longer one is worked out on the heap each time.
constexpr int MEMO_WORD_MAX = 64;
constexpr uint32_t NO_DIGITS = 0xFFFFFFFFu;

// A dictionary is a few flat arrays and nothing else: the patterns as a trie (a node's children lie side by side, ordered by letter,
// so a step down is a binary search in a few entries), the digits of every pattern in one pool, the alphabet as a sorted list of
// letters, and the exceptions as a sorted list of words in one pool of letters. Reading one makes a handful of blocks, not three
// for each of its 6,000 to 8,000 patterns, and looking a word up makes none.
struct PatternDictionary {
	struct Node {
		char32_t letter = 0;
		uint32_t first_child = 0; // index of its first child in nodes
		uint32_t child_count = 0;
		uint32_t digits = NO_DIGITS; // where its pattern's digits begin in digit_pool (one more than the pattern has letters), if it ends one
	};
	struct Exception {
		uint32_t word = 0; // where its letters begin in exception_letters
		uint32_t length = 0;
		uint32_t at = 0; // where its offsets begin in exception_at
		uint32_t count = 0;
	};

	// Tight: sized to what they hold, filled once.
	template <typename T>
	using Flat = LocalVector<T, uint32_t, false, true>;
	LocalVector<Node> nodes; // nodes[0] is the root
	Flat<uint8_t> digit_pool;
	Flat<char32_t> alphabet; // sorted, without the dot
	Flat<Exception> exceptions; // sorted by word: a whole word (lower case) with the offsets it may break at, and nowhere else (Chrome's `.hyp.txt`)
	Flat<char32_t> exception_letters;
	Flat<uint16_t> exception_at;
	uint32_t id = 0; // never reused, so what is remembered of a word cannot answer for another dictionary
	bool english = false; // a capitalised word is left alone

	bool has_letter(char32_t p_c) const {
		int lo = 0, hi = (int)alphabet.size() - 1;
		while (lo <= hi) {
			const int mid = (lo + hi) / 2;
			if (alphabet[mid] == p_c) {
				return true;
			}
			if (alphabet[mid] < p_c) {
				lo = mid + 1;
			} else {
				hi = mid - 1;
			}
		}
		return false;
	}

	// The child of a node for a letter, or 0 (the root is nobody's child).
	uint32_t child(uint32_t p_node, char32_t p_c) const {
		const Node &n = nodes[p_node];
		int lo = (int)n.first_child, hi = (int)(n.first_child + n.child_count) - 1;
		while (lo <= hi) {
			const int mid = (lo + hi) / 2;
			const char32_t c = nodes[mid].letter;
			if (c == p_c) {
				return (uint32_t)mid;
			}
			if (c < p_c) {
				lo = mid + 1;
			} else {
				hi = mid - 1;
			}
		}
		return 0;
	}

	// Reads a hyph-utf8 pattern file (and the exceptions after a line `!exceptions`). Read line by line out of the text itself.
	void parse(const String &p_text);

	// Liang's algorithm over the lower case word w[0..n): the offsets before which it may be hyphenated, ascending, before the limits.
	// r_out has room for n of them. Looks at no more than the patterns that apply, and allocates nothing for a word of MEMO_WORD_MAX letters.
	int points(const char32_t *p_word, int p_n, int *r_out) const;
};

struct BuildNode {
	char32_t letter = 0;
	uint32_t first_child = 0;
	uint32_t next_sibling = 0;
	uint32_t digits = NO_DIGITS;
};

void PatternDictionary::parse(const String &p_text) {
	// 1. A trie of linked nodes (index 0 is the root), the digits of each pattern, the alphabet.
	LocalVector<BuildNode> build;
	build.push_back(BuildNode());
	LocalVector<uint8_t> pool; // the digits of every pattern
	LocalVector<char32_t> seen_letters;
	struct Pending {
		uint32_t word;
		uint32_t length;
		uint32_t at;
		uint32_t count;
	};
	LocalVector<Pending> pending_exceptions;
	LocalVector<char32_t> pending_letters;
	LocalVector<uint16_t> pending_at;
	LocalVector<char32_t> letters; // the pattern being read
	LocalVector<uint8_t> digits;

	const char32_t *text = p_text.ptr();
	const int length = p_text.length();
	bool in_exceptions = false;
	int pos = 0;
	while (pos < length) {
		int end = pos;
		while (end < length && text[end] != '\n') {
			end++;
		}
		int a = pos, b = end;
		pos = end + 1;
		while (a < b && text[a] <= 32) {
			a++;
		}
		while (b > a && text[b - 1] <= 32) {
			b--;
		}
		if (a == b) {
			continue;
		}
		const char32_t *t = text + a;
		const int tl = b - a;
		auto begins = [&](const char *p_prefix) {
			int i = 0;
			for (; p_prefix[i]; i++) {
				if (i >= tl || t[i] != (char32_t)p_prefix[i]) {
					return false;
				}
			}
			return true;
		};
		if (tl == 11 && begins("!exceptions")) {
			in_exceptions = true;
			continue;
		}
		if (in_exceptions) {
			if (t[0] == '%') {
				continue;
			}
			// "ta-ble": the word with the places it hyphenates at, which the patterns do not get to change.
			const uint32_t word_start = pending_letters.size();
			const uint32_t at_start = pending_at.size();
			for (int i = 0; i < tl; i++) {
				const char32_t c = t[i];
				if (c == '-') {
					const uint32_t word_length = pending_letters.size() - word_start;
					if (word_length > 0 && (pending_at.size() == at_start || pending_at[pending_at.size() - 1] != word_length)) {
						pending_at.push_back((uint16_t)word_length);
					}
				} else {
					pending_letters.push_back(_find_lower(c));
				}
			}
			const uint32_t word_length = pending_letters.size() - word_start;
			if (word_length > 0) {
				Pending e;
				e.word = word_start;
				e.length = word_length;
				e.at = at_start;
				e.count = pending_at.size() - at_start;
				pending_exceptions.push_back(e);
			} else {
				pending_at.resize(at_start);
			}
			continue;
		}
		if (t[0] == '%' || t[0] == '#') {
			continue;
		}
		// libhyphen dictionaries have a header (a charset and LEFTHYPHENMIN-like settings) and patterns with `/` and `=`, which are
		// not Liang patterns: those lines are skipped.
		bool skip = begins("UTF") || begins("ISO") || begins("LEFT") || begins("RIGHT");
		for (int i = 0; i < tl && !skip; i++) {
			skip = t[i] == '/' || t[i] == '=' || t[i] == ' ';
		}
		if (skip) {
			continue;
		}
		letters.clear();
		digits.clear();
		uint8_t digit = 0;
		for (int i = 0; i < tl; i++) {
			const char32_t c = t[i];
			if (c >= '0' && c <= '9') {
				digit = (uint8_t)(c - '0');
				continue;
			}
			digits.push_back(digit);
			digit = 0;
			letters.push_back(c);
			if (c != '.') {
				seen_letters.push_back(c);
			}
		}
		digits.push_back(digit);
		if (letters.is_empty()) {
			continue;
		}
		hyphenation_stats.patterns_parsed++;
		uint32_t node = 0;
		for (uint32_t i = 0; i < letters.size(); i++) {
			uint32_t kid = build[node].first_child;
			while (kid != 0 && build[kid].letter != letters[i]) {
				kid = build[kid].next_sibling;
			}
			if (kid == 0) {
				kid = build.size();
				BuildNode n;
				n.letter = letters[i];
				n.next_sibling = build[node].first_child;
				build.push_back(n);
				build[node].first_child = kid;
			}
			node = kid;
		}
		// A pattern met again replaces the one before it.
		if (build[node].digits == NO_DIGITS) {
			build[node].digits = pool.size();
			for (uint8_t d : digits) {
				pool.push_back(d);
			}
		} else {
			for (uint32_t i = 0; i < digits.size(); i++) {
				pool[build[node].digits + i] = digits[i];
			}
		}
	}

	// 2. The trie flattened breadth first, the children of each node side by side and in order of letter.
	nodes.reserve(build.size());
	nodes.push_back(Node());
	LocalVector<uint32_t> source; // for each node made, the build node it comes from
	source.push_back(0);
	LocalVector<uint32_t> kids;
	for (uint32_t o = 0; o < nodes.size(); o++) {
		kids.clear();
		for (uint32_t k = build[source[o]].first_child; k != 0; k = build[k].next_sibling) {
			uint32_t at = kids.size();
			kids.push_back(k);
			while (at > 0 && build[kids[at - 1]].letter > build[k].letter) {
				kids[at] = kids[at - 1];
				at--;
			}
			kids[at] = k;
		}
		nodes[o].first_child = nodes.size();
		nodes[o].child_count = kids.size();
		for (uint32_t k : kids) {
			Node n;
			n.letter = build[k].letter;
			n.digits = build[k].digits;
			nodes.push_back(n);
			source.push_back(k);
		}
	}
	digit_pool.resize(pool.size());
	for (uint32_t i = 0; i < pool.size(); i++) {
		digit_pool[i] = pool[i];
	}

	// 3. The alphabet, sorted and without repeats.
	LocalVector<char32_t> alpha;
	for (char32_t c : seen_letters) {
		uint32_t at = alpha.size();
		bool have = false;
		for (uint32_t i = 0; i < alpha.size(); i++) {
			if (alpha[i] >= c) {
				at = i;
				have = alpha[i] == c;
				break;
			}
		}
		if (!have) {
			alpha.push_back(c);
			for (uint32_t i = alpha.size() - 1; i > at; i--) {
				alpha[i] = alpha[i - 1];
			}
			alpha[at] = c;
		}
	}
	alphabet.resize(alpha.size());
	for (uint32_t i = 0; i < alpha.size(); i++) {
		alphabet[i] = alpha[i];
	}

	// 4. The exceptions sorted by word (a word listed twice keeps its last line), their letters and offsets in two pools.
	struct ByWord {
		const LocalVector<char32_t> *letters;
		const LocalVector<Pending> *list;
		bool less(uint32_t p_a, uint32_t p_b) const { // by letters, then by position, so the last of a word sorts last
			const Pending &x = (*list)[p_a];
			const Pending &y = (*list)[p_b];
			const uint32_t m = MIN(x.length, y.length);
			for (uint32_t i = 0; i < m; i++) {
				const char32_t cx = (*letters)[x.word + i], cy = (*letters)[y.word + i];
				if (cx != cy) {
					return cx < cy;
				}
			}
			if (x.length != y.length) {
				return x.length < y.length;
			}
			return p_a < p_b;
		}
	};
	const ByWord order = { &pending_letters, &pending_exceptions };
	LocalVector<uint32_t> sorted;
	for (uint32_t i = 0; i < pending_exceptions.size(); i++) {
		sorted.push_back(i);
	}
	// Insertion into place by binary search keeps this a few lines; the lists are a thousand words or so, read once.
	for (uint32_t i = 1; i < sorted.size(); i++) {
		const uint32_t v = sorted[i];
		int lo = 0, hi = (int)i;
		while (lo < hi) {
			const int mid = (lo + hi) / 2;
			if (order.less(v, sorted[mid])) {
				hi = mid;
			} else {
				lo = mid + 1;
			}
		}
		for (int j = (int)i; j > lo; j--) {
			sorted[j] = sorted[j - 1];
		}
		sorted[lo] = v;
	}
	LocalVector<Exception> list;
	LocalVector<char32_t> list_letters;
	LocalVector<uint16_t> list_at;
	for (uint32_t s = 0; s < sorted.size(); s++) {
		const Pending &e = pending_exceptions[sorted[s]];
		if (s + 1 < sorted.size()) {
			const Pending &next = pending_exceptions[sorted[s + 1]];
			bool same = next.length == e.length;
			for (uint32_t i = 0; same && i < e.length; i++) {
				same = pending_letters[e.word + i] == pending_letters[next.word + i];
			}
			if (same) {
				continue; // replaced by the later line
			}
		}
		Exception x;
		x.word = list_letters.size();
		x.length = e.length;
		x.at = list_at.size();
		x.count = e.count;
		for (uint32_t i = 0; i < e.length; i++) {
			list_letters.push_back(pending_letters[e.word + i]);
		}
		for (uint32_t i = 0; i < e.count; i++) {
			list_at.push_back(pending_at[e.at + i]);
		}
		list.push_back(x);
	}
	exceptions.resize(list.size());
	for (uint32_t i = 0; i < list.size(); i++) {
		exceptions[i] = list[i];
	}
	exception_letters.resize(list_letters.size());
	for (uint32_t i = 0; i < list_letters.size(); i++) {
		exception_letters[i] = list_letters[i];
	}
	exception_at.resize(list_at.size());
	for (uint32_t i = 0; i < list_at.size(); i++) {
		exception_at[i] = list_at[i];
	}
	hyphenation_stats.dictionary_blocks += 7; // the object and its six arrays
}

int PatternDictionary::points(const char32_t *p_word, int p_n, int *r_out) const {
	int count = 0;
	// An exception is a whole word with the places it breaks at, and the patterns are not asked.
	{
		int lo = 0, hi = (int)exceptions.size() - 1;
		while (lo <= hi) {
			const int mid = (lo + hi) / 2;
			const Exception &e = exceptions[mid];
			int cmp = 0;
			const int m = MIN((int)e.length, p_n);
			for (int i = 0; i < m && cmp == 0; i++) {
				const char32_t c = exception_letters[e.word + i];
				cmp = c < p_word[i] ? -1 : (c > p_word[i] ? 1 : 0);
			}
			if (cmp == 0) {
				cmp = (int)e.length < p_n ? -1 : ((int)e.length > p_n ? 1 : 0);
			}
			hyphenation_stats.probes++;
			if (cmp == 0) {
				for (uint32_t k = 0; k < e.count; k++) {
					const int at = exception_at[e.at + k];
					if (at >= 1 && at < p_n) {
						r_out[count++] = at;
					}
				}
				return count;
			}
			if (cmp < 0) {
				lo = mid + 1;
			} else {
				hi = mid - 1;
			}
		}
	}
	hyphenation_stats.words_walked++;
	// ".word.": values[m] sits between w[m - 1] and w[m]; w[k + 1] is p_word[k], so the break before p_word[k] is values[k + 1].
	const int total = p_n + 2;
	uint8_t stack_values[MEMO_WORD_MAX + 3];
	LocalVector<uint8_t> heap_values;
	uint8_t *values = stack_values;
	if (p_n > MEMO_WORD_MAX) {
		heap_values.resize(p_n + 3);
		values = heap_values.ptr();
	}
	for (int i = 0; i < p_n + 3; i++) {
		values[i] = 0;
	}
	for (int i = 0; i < total; i++) {
		uint32_t node = 0;
		for (int len = 1; i + len <= total; len++) {
			const int j = i + len - 1;
			const char32_t c = (j == 0 || j == total - 1) ? U'.' : p_word[j - 1];
			hyphenation_stats.probes++;
			node = child(node, c);
			if (node == 0) {
				break;
			}
			const uint32_t d = nodes[node].digits;
			if (d != NO_DIGITS) {
				for (int k = 0; k <= len; k++) {
					values[i + k] = MAX(values[i + k], digit_pool[d + k]);
				}
			}
		}
	}
	for (int k = 1; k < p_n; k++) {
		if (values[k + 1] & 1) {
			r_out[count++] = k;
		}
	}
	return count;
}

// What the words said before: for each (dictionary, word) its break points, in an open-addressing table with its letters and points
// in two pools, so remembering a word and finding it again make no block of their own. When it is full it is emptied.
struct WordMemo {
	struct Entry {
		uint32_t hash = 0;
		uint32_t dictionary = 0;
		uint32_t letters_at = 0;
		uint32_t points_at = 0;
		uint16_t length = 0; // 0: an empty place
		uint16_t count = 0;
	};
	static constexpr uint32_t MAX_ENTRIES = 16384;
	static constexpr uint32_t MAX_LETTERS = 262144;

	LocalVector<Entry> table;
	LocalVector<char32_t> letters;
	LocalVector<uint16_t> points;
	uint32_t used = 0;

	static uint32_t hash_of(uint32_t p_dictionary, const char32_t *p_word, int p_n) {
		uint32_t h = 2166136261u ^ p_dictionary;
		for (int i = 0; i < p_n; i++) {
			h = (h ^ (uint32_t)p_word[i]) * 16777619u;
		}
		return h;
	}

	const Entry *find(uint32_t p_dictionary, uint32_t p_hash, const char32_t *p_word, int p_n) const {
		if (table.is_empty()) {
			return nullptr;
		}
		const uint32_t mask = table.size() - 1;
		for (uint32_t i = p_hash & mask;; i = (i + 1) & mask) {
			const Entry &e = table[i];
			if (e.length == 0) {
				return nullptr;
			}
			if (e.hash == p_hash && e.dictionary == p_dictionary && e.length == p_n) {
				bool same = true;
				for (int k = 0; k < p_n && same; k++) {
					same = letters[e.letters_at + k] == p_word[k];
				}
				if (same) {
					return &e;
				}
			}
		}
	}

	void place(const Entry &p_entry) {
		const uint32_t mask = table.size() - 1;
		uint32_t i = p_entry.hash & mask;
		while (table[i].length != 0) {
			i = (i + 1) & mask;
		}
		table[i] = p_entry;
	}

	void add(uint32_t p_dictionary, uint32_t p_hash, const char32_t *p_word, int p_n, const int *p_points, int p_count) {
		if (used >= MAX_ENTRIES || letters.size() + p_n > MAX_LETTERS) {
			clear();
		}
		if (table.is_empty()) {
			table.resize(256);
		} else if ((used + 1) * 2 > table.size()) {
			LocalVector<Entry> old = std::move(table);
			table = LocalVector<Entry>();
			table.resize(old.size() * 2);
			for (const Entry &e : old) {
				if (e.length != 0) {
					place(e);
				}
			}
		}
		Entry e;
		e.hash = p_hash;
		e.dictionary = p_dictionary;
		e.letters_at = letters.size();
		e.points_at = points.size();
		e.length = (uint16_t)p_n;
		e.count = (uint16_t)p_count;
		for (int i = 0; i < p_n; i++) {
			letters.push_back(p_word[i]);
		}
		for (int i = 0; i < p_count; i++) {
			points.push_back((uint16_t)p_points[i]);
		}
		place(e);
		used++;
	}

	void clear() {
		table.reset();
		letters.reset();
		points.reset();
		used = 0;
	}
};

Mutex hyphenation_lock;
HashMap<String, PatternDictionary *> registered;
HashMap<String, PatternDictionary *> builtin;
HashMap<String, const PatternDictionary *> resolved; // a language as a page wrote it -> its dictionary (or none), so a page's lang is read once
WordMemo memo;
bool settings_loaded = false;
uint32_t next_dictionary_id = 1;

String normalise(const String &p_language) {
	return p_language.strip_edges().to_lower().replace("_", "-");
}

PatternDictionary *make_dictionary(const String &p_tag, const String &p_patterns) {
	PatternDictionary *d = memnew(PatternDictionary);
	d->parse(p_patterns);
	d->english = p_tag.begins_with("en");
	d->id = next_dictionary_id++;
	return d;
}

// A built-in dictionary, read from its bytes the first time a page asks for it: a page in German does not pay for the English ones.
const PatternDictionary *builtin_get(const String &p_tag) {
	if (PatternDictionary *const *found = builtin.getptr(p_tag)) {
		return *found;
	}
#ifdef HTML_UI_HYPHENATION_DISABLED
	if (p_tag.begins_with("en")) { // (the built-in patterns are English only)
		WARN_PRINT_ONCE("HtmlView: this build has no built-in hyphenation patterns (built with html_ui_hyphenation=no), so `hyphens: auto` breaks no word in a language the project has not registered patterns for.");
	}
#else
	for (const HyphenationBuiltin &b : hyphenation_builtins) {
		if (p_tag == b.language) {
			PatternDictionary *d = make_dictionary(p_tag, String::utf8(b.patterns));
			builtin[p_tag] = d;
			return d;
		}
	}
#endif
	return nullptr;
}

void forget_resolved() {
	resolved.clear();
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
// maps them (`en` and the American ones to en-us, the others to en-gb). The lock is held.
const PatternDictionary *resolve(const String &p_language) {
	hyphenation_stats.lookup_strings += 3;
	String tag = normalise(p_language);
	if (tag.is_empty()) {
		return nullptr;
	}
	auto lookup = [&](const String &p_tag) -> const PatternDictionary * {
		if (PatternDictionary *const *d = registered.getptr(p_tag)) {
			return *d;
		}
		return builtin_get(p_tag);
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

// The lock is held.
const PatternDictionary *find(const String &p_language) {
	load_settings();
	if (const PatternDictionary *const *known = resolved.getptr(p_language)) {
		return *known;
	}
	const PatternDictionary *d = resolve(p_language);
	if (resolved.size() >= 64) {
		resolved.clear();
	}
	resolved[p_language] = d;
	return d;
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
	return (char32_t)_find_lower(p_c) != p_c;
}

// The break points of a lower case word, from the memory of earlier ones or by walking the dictionary (and remembering them). The lock
// is held. p_emit is called with each offset, ascending.
template <typename F>
void word_points(const PatternDictionary *p_dictionary, const char32_t *p_word, int p_n, F p_emit) {
	if (p_n <= MEMO_WORD_MAX) {
		const uint32_t hash = WordMemo::hash_of(p_dictionary->id, p_word, p_n);
		if (const WordMemo::Entry *e = memo.find(p_dictionary->id, hash, p_word, p_n)) {
			hyphenation_stats.memo_hits++;
			for (int i = 0; i < e->count; i++) {
				p_emit((int)memo.points[e->points_at + i]);
			}
			return;
		}
		int found[MEMO_WORD_MAX];
		const int count = p_dictionary->points(p_word, p_n, found);
		memo.add(p_dictionary->id, hash, p_word, p_n, found, count);
		for (int i = 0; i < count; i++) {
			p_emit(found[i]);
		}
		return;
	}
	LocalVector<int> found;
	found.resize(p_n);
	const int count = p_dictionary->points(p_word, p_n, found.ptr());
	for (int i = 0; i < count; i++) {
		p_emit(found[i]);
	}
}

} // namespace

HyphenationStats &Hyphenation::stats() {
	return hyphenation_stats;
}

void Hyphenation::reset_stats() {
	hyphenation_stats = HyphenationStats();
}

void Hyphenation::unload_builtin() {
	MutexLock guard(hyphenation_lock);
	for (KeyValue<String, PatternDictionary *> &kv : builtin) {
		memdelete(kv.value);
	}
	builtin.clear();
	forget_resolved();
	memo.clear();
}

void Hyphenation::register_patterns(const String &p_language, const String &p_patterns) {
	const String tag = normalise(p_language);
	ERR_FAIL_COND_MSG(tag.is_empty(), "Hyphenation: a dictionary needs a language.");
	MutexLock guard(hyphenation_lock);
	PatternDictionary *d = make_dictionary(tag, p_patterns);
	if (PatternDictionary **old = registered.getptr(tag)) {
		memdelete(*old);
	}
	registered[tag] = d;
	forget_resolved();
	memo.clear();
}

void Hyphenation::clear_registered() {
	MutexLock guard(hyphenation_lock);
	for (KeyValue<String, PatternDictionary *> &kv : registered) {
		memdelete(kv.value);
	}
	registered.clear();
	settings_loaded = false;
	forget_resolved();
	memo.clear();
}

bool Hyphenation::has_dictionary(const String &p_language) {
	MutexLock guard(hyphenation_lock);
	return find(p_language) != nullptr;
}

void Hyphenation::hyphenate_word(const String &p_language, const String &p_word, LocalVector<int> &r_points) {
	MutexLock guard(hyphenation_lock);
	const PatternDictionary *d = find(p_language);
	ERR_FAIL_NULL(d);
	const int n = p_word.length();
	LocalVector<char32_t> lower;
	lower.resize(n);
	for (int i = 0; i < n; i++) {
		lower[i] = _find_lower(p_word[i]);
	}
	word_points(d, lower.ptr(), n, [&](int p_point) { r_points.push_back(p_point); });
}

void Hyphenation::hyphenate_run(const String &p_language, const String &p_text, int p_begin, int p_end, const HyphenationLimits &p_limits, LocalVector<int> &r_points) {
	MutexLock guard(hyphenation_lock);
	const PatternDictionary *d = find(p_language);
	if (!d) {
		return;
	}
	const char32_t *text = p_text.ptr();
	// The run less its spaces at the end, then the word of it: no leading spaces and opening punctuation, no trailing punctuation.
	int begin = p_begin, end = p_end;
	while (begin < end && is_skip_leading(text[begin])) {
		begin++;
	}
	while (end > begin && is_skip_trailing(text[end - 1])) {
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
	if (d->english && is_upper(text[begin])) {
		return;
	}
	char32_t stack_word[MEMO_WORD_MAX];
	LocalVector<char32_t> heap_word;
	char32_t *word = stack_word;
	if (length > MEMO_WORD_MAX) {
		heap_word.resize(length);
		word = heap_word.ptr();
	}
	for (int i = 0; i < length; i++) {
		const char32_t c = _find_lower(text[begin + i]);
		if (!d->has_letter(c)) {
			return; // a digit, an apostrophe, a soft hyphen: not a word the dictionary can speak for
		}
		word[i] = c;
	}
	const int lo = MAX(MIN_PREFIX, before), hi = length - MAX(MIN_SUFFIX, after);
	word_points(d, word, length, [&](int p_point) {
		if (p_point >= lo && p_point <= hi) {
			r_points.push_back(begin + p_point);
		}
	});
}

} // namespace HtmlUI
