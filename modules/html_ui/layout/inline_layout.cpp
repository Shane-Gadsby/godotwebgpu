/**************************************************************************/
/*  inline_layout.cpp                                                     */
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

#include "../dom/html_limits.h"
#include "../style/css_values.h"
#include "hyphenation.h"
#include "layout_internal.h"
#include "layout_work_stats.h"
#include "paragraph_cache.h"
#include "text_stats.h"
#include "text_transform_data.h"

#include "core/os/os.h"
#include "servers/text/text_server.h"

// Inline formatting context (CSS 2 section 9.4.2 / 10.8, CSS Inline 3, CSS Text 3).
//
// One shaped paragraph per IFC root, shaped by Godot's TextServer, with one span per text run (each in its own font) and an
// embedded object per atomic inline. Inline boxes (<span>) contribute no characters; their start/end edges are widths
// that the line breaker adds at the right offsets. Lines are broken here (greedy, CSS Text 3 section 5) from the break
// opportunities the TextServer reports (ICU line breaking), with word-break / overflow-wrap / white-space applied per
// character. Each line is then cut into text fragments with TextServer::shaped_text_substr().
//
// Known limits: fractional font sizes are rounded to whole pixels (the TextServer takes integers); letter-spacing and
// word-spacing are rounded to whole pixels too and taken from the IFC root's style for the whole paragraph; BiDi inside a
// line is handled per fragment, and a right-to-left paragraph mirrors the whole line (correct for pure RTL text).

namespace HtmlUI {

bool is_single_plain_word(const String &p_text) {
	const int n = p_text.length();
	const char32_t *c = p_text.ptr();
	for (int i = 0; i < n; i++) {
		if (is_ascii_alphanumeric_char(c[i])) {
			continue;
		}
		// $5: the line breaker keeps a currency sign with the number after it (a money counter changes every frame; shaping it was
		// finding its breaks every time).
		if (i == 0 && c[i] == '$' && i + 1 < n && is_digit(c[i + 1])) {
			continue;
		}
		// 1,234.5 and 12:34 and 50/100 and 75%.
		const bool after_digit = i > 0 && is_digit(c[i - 1]);
		if (after_digit && c[i] == '%' && i + 1 == n) {
			continue;
		}
		if (after_digit && i + 1 < n && is_digit(c[i + 1]) && (c[i] == ',' || c[i] == '.' || c[i] == ':' || c[i] == '/')) {
			continue;
		}
		return false;
	}
	return true;
}

bool is_plain_words(const String &p_text) {
	const int n = p_text.length();
	const char32_t *c = p_text.ptr();
	for (int i = 0; i < n; i++) {
		if (is_ascii_alphanumeric_char(c[i])) {
			continue;
		}
		if (c[i] == '$' && (i == 0 || c[i - 1] == ' ') && i + 1 < n && is_digit(c[i + 1])) {
			continue; // $5 at the start of a word
		}
		if (i == 0) {
			return false;
		}
		const bool ends_word = i + 1 == n || c[i + 1] == ' ';
		if (c[i] == ' ') {
			if (c[i - 1] == ' ' || i + 1 == n || !(is_ascii_alphanumeric_char(c[i + 1]) || (c[i + 1] == '$' && i + 2 < n && is_digit(c[i + 2])))) {
				return false;
			}
			continue;
		}
		if (!is_ascii_alphanumeric_char(c[i - 1])) {
			return false;
		}
		if (ends_word && (c[i] == '.' || c[i] == ',' || c[i] == ':' || c[i] == '!' || c[i] == '?' || (c[i] == '%' && is_digit(c[i - 1])))) {
			continue;
		}
		if (!ends_word && is_digit(c[i - 1]) && is_digit(c[i + 1]) && (c[i] == ',' || c[i] == '.' || c[i] == ':' || c[i] == '/')) {
			continue;
		}
		return false;
	}
	return true;
}

namespace {

enum ItemKind : uint8_t {
	ITEM_TEXT,
	ITEM_OPEN,
	ITEM_CLOSE,
	ITEM_ATOMIC,
	ITEM_BREAK,
	ITEM_OOF,
	ITEM_FLOAT, // a float: placed by the line loop, no piece of its own
	ITEM_BIDI, // a Unicode bidi control character (an embedding, isolate or override of an inline box): no piece, no width
};

struct Item {
	ItemKind kind = ITEM_TEXT;
	BoxId box = INVALID_BOX;
	int start = 0; // paragraph offsets
	int end = 0;
	float edge = 0.0f; // OPEN/CLOSE: margin + border + padding on that side
	bool clone = false; // OPEN/CLOSE: box-decoration-break: clone (each line the box is cut over gets both its edges)
	float w = 0.0f; // ATOMIC: margin box
	float h = 0.0f;
	float asc = 0.0f; // ATOMIC: margin-box top to baseline
	// TEXT: the style the run is shaped and drawn with when it is not its box's (the first line of a block with ::first-line), and
	// where in the box's text the run starts (a box's text is cut where its first line ends).
	const ComputedStyle *style = nullptr;
	int box_offset = 0;
	// TEXT: set as one upright cell in vertical text (text-combine-upright): one em along the line, the characters side by side across it.
	bool combine = false;
};

// What ::first-line changes: the style each text and inline box has on the first line of the block (the root of an inline formatting
// context), computed from the declarations of the ::first-line rules of the block and of the blocks it is the first content of.
struct FirstLinePlan {
	HashMap<BoxId, const ComputedStyle *> styles;
	TextTransform transform = TEXT_TRANSFORM_NONE; // the text-transform the ::first-line rules declare, applied on top of the box's own
	const ComputedStyle *decor = nullptr; // the ::first-line background: a style with only the declared background properties set
	bool active() const { return !styles.is_empty(); }
	const ComputedStyle *get(BoxId p_box) const {
		const ComputedStyle *const *found = styles.getptr(p_box);
		return found ? *found : nullptr;
	}
};

enum CharFlag : uint8_t {
	F_TRIM = 1 << 0, // collapsible space: removed at the end of a line
	F_HANG = 1 << 1, // preserved space that hangs at the end of a wrapped line (pre-wrap)
	F_NL = 1 << 2, // forced line break
	F_NOWRAP = 1 << 3, // no soft wrap opportunity after this character
	F_BREAKALL = 1 << 4, // word-break: break-all
	F_EMERGENCY = 1 << 5, // overflow-wrap: break-word / anywhere
	F_JUST = 1 << 6, // a justification opportunity (a space)
	F_ANYWHERE = 1 << 7, // overflow-wrap: anywhere (counts for min-content)
};

static bool ctx_pre_wrap(const ComputedStyle *p_s) {
	return p_s && (p_s->white_space_collapse == WS_PRESERVE || p_s->white_space_collapse == WS_BREAK_SPACES) && p_s->text_wrap_mode == TEXT_WRAP;
}

struct InlineMetrics {
	float asc = 0.0f; // half-leading-adjusted ascent A' (above the box's baseline)
	float desc = 0.0f; // half-leading-adjusted descent D'
	float font_asc = 0.0f; // content area ascent (unleaded)
	float font_desc = 0.0f;
	const ComputedStyle *style = nullptr; // for the x-height, which only vertical-align: middle reads, so it is measured then
	float font_size = 16.0f;
	float line_height = 0.0f;
	float shift = 0.0f; // the box's baseline below the root baseline (y down)
	uint8_t align_kind = 0; // 0 normal, 1 top, 2 bottom
};

// A glyph drawn by a fallback font (not its run's primary one) whose ascent or descent, rounded as Chrome does, is more than the
// primary font's: with line-height: normal it makes the line taller (Chrome counts the fonts a line uses). By paragraph offset.
struct UsedFontExtent {
	int start = 0;
	float asc = 0.0f;
	float desc = 0.0f;
	bool operator<(const UsedFontExtent &p_o) const { return start < p_o.start; }
};

struct Ifc {
	BoxId root = INVALID_BOX;
	bool rtl = false;
	// Vertical text (layout/layout_frame.h): the lines run down the page, so the frame is not the horizontal one. `upright_ok` is for
	// the writing modes whose characters can stand upright (vertical-rl and vertical-lr; sideways-rl and -lr set all of them sideways),
	// and `central` for the ones whose lines keep to the central baseline, not the alphabetic one (those with text-orientation: sideways
	// do not).
	uint8_t frame = 0;
	bool vertical = false;
	bool upright_ok = false;
	bool central = false;
	HashMap<int, float> combine_scale; // by the paragraph offset a combined run starts at: how much narrower than its natural width it is drawn
	bool plaintext = false; // unicode-bidi: plaintext on the root: the paragraph direction is the first strong character's
	bool has_bidi = false; // bidi controls or right-to-left characters: lines are reordered visually (reorder_pieces)
	float cb_width = 0.0f;
	float cb_height = -1.0f; // the content height of the block container the paragraph is in, -1 while it is auto: what an atomic inline's percentage height resolves against
	LocalVector<Item> items;
	String text;
	LocalVector<float> adv;
	LocalVector<UsedFontExtent> used_fonts; // sorted by start
	LocalVector<uint8_t> flags;
	LocalVector<uint8_t> brk; // soft break opportunity at this offset (before the character at the offset)
	LocalVector<uint8_t> gend; // grapheme boundary at this offset
	LocalVector<float> hyph_kern; // at a break only the dictionary allows: what the last letter of the line is wider by than in the word (Chrome shapes the line's end apart from the rest of the word, so the pair kerning across the break is gone); 0 elsewhere
	LocalVector<float> hyph; // at a soft hyphen (U+00AD), or where hyphens: auto may break a word: the width of the hyphen drawn when a line ends after that character; 0 elsewhere
	int last_word_start = -1; // where the last word of the text starts, when the dictionary's hyphens may not be used in it (see find_line_end()); -1 when they may
	LocalVector<uint8_t> virt; // 1 at an offset where only the hyphenation dictionary allows a break (no soft hyphen is there), 2 where only the rest of a word broken before allows one (see rest_points); empty when none
	// A line that starts inside a word the dictionary broke before hyphenates the rest of the word as a word of its own (Chrome: "re-ar-ranges" breaks
	// where "arranges" does, not where "rearranges" does): the breaks of the rest from that offset to `end`, ascending.
	struct RestPoints {
		int end = 0;
		LocalVector<int> points;
	};
	HashMap<int, RestPoints> rest_points; // by the offset the rest starts at
	// box-decoration-break: clone: a line that starts at an offset inside such a box begins with its start edge (the edges of every cloned
	// box open there, summed). Empty without a cloned box.
	LocalVector<float> clone_start;
	LocalVector<float> start_edge; // sum of OPEN edges at an offset
	LocalVector<float> end_edge; // sum of CLOSE edges at an offset
	LocalVector<float> cum; // cum[o] = width of [0, o) including edges (see line_width())
	RID para;
	HashMap<BoxId, InlineMetrics> metrics;
	HashMap<BoxId, InlineMetrics> metrics_fl; // the same for the first line, when ::first-line gives its boxes other styles
	const FirstLinePlan *plan = nullptr;
	int fl_limit = -1; // paragraph offset before which text takes the first-line style (INT32_MAX: all of it, -1: none)
	// text-processing state
	bool last_was_space = false;
	bool at_line_start = true;
	int column = 0;
	bool prev_letter = false;
	bool prev_letter_fl = false; // the same for the text-transform of ::first-line, which applies to the text the box's own gave

	// Back to what a new one is, keeping the room its arrays and tables have (task 707, TXT-16: a paragraph is made once per question asked of
	// it, and each used to allocate a dozen arrays). Every member is here: one that is added to the struct must be added to this too.
	void reset() {
		root = INVALID_BOX;
		rtl = false;
		frame = 0;
		vertical = false;
		upright_ok = false;
		central = false;
		combine_scale.clear();
		plaintext = false;
		has_bidi = false;
		cb_width = 0.0f;
		cb_height = -1.0f;
		items.clear();
		text = String();
		adv.clear();
		used_fonts.clear();
		flags.clear();
		brk.clear();
		gend.clear();
		hyph_kern.clear();
		hyph.clear();
		last_word_start = -1;
		virt.clear();
		rest_points.clear();
		clone_start.clear();
		start_edge.clear();
		end_edge.clear();
		cum.clear();
		para = RID();
		metrics.clear();
		metrics_fl.clear();
		plan = nullptr;
		fl_limit = -1;
		last_was_space = false;
		at_line_start = true;
		column = 0;
		prev_letter = false;
		prev_letter_fl = false;
	}

	// Whether it grew so much (a page-long paragraph) that it should not keep what it has.
	bool oversized() const { return adv.get_capacity() > 32768 || items.get_capacity() > 8192; }
};

enum BuildMode : uint8_t {
	BUILD_LAYOUT,
	BUILD_MIN,
	BUILD_MAX,
};

// The hyphen a line that is broken inside a word ends with: hyphenate-character, else U+2010 when the font has it (Chrome's choice), else
// the hyphen-minus.
String hyphen_text(const ComputedStyle &p_s, const Ref<Font> &p_font) {
	if (!p_s.inherited_text().hyphenate_character.is_empty()) {
		return p_s.inherited_text().hyphenate_character;
	}
	return p_font.is_valid() && p_font->has_char(0x2010) ? String::chr(0x2010) : String("-");
}

bool is_css_space(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\r' || p_c == '\f';
}

// A character of a right-to-left script (Hebrew, Arabic, Syriac, Thaana, N'Ko ..., their presentation forms and the
// supplementary-plane ones): a paragraph that has one is ordered by the bidi algorithm.
bool is_rtl_character(char32_t p_c) {
	return (p_c >= 0x0590 && p_c <= 0x08FF) || (p_c >= 0xFB1D && p_c <= 0xFDFF) || (p_c >= 0xFE70 && p_c <= 0xFEFF) || (p_c >= 0x10800 && p_c <= 0x10FFF) || (p_c >= 0x1E800 && p_c <= 0x1EFFF) || p_c == 0x200F || p_c == 0x202B || p_c == 0x202E || p_c == 0x2067;
}

// An ideograph, kana or hangul syllable: the characters word-break: keep-all keeps together.
bool is_cjk_letter(char32_t p_c) {
	return (p_c >= 0x3040 && p_c <= 0x30FF) || (p_c >= 0x3400 && p_c <= 0x4DBF) || (p_c >= 0x4E00 && p_c <= 0x9FFF) || (p_c >= 0xAC00 && p_c <= 0xD7AF) || (p_c >= 0x1100 && p_c <= 0x11FF) || (p_c >= 0x3130 && p_c <= 0x318F) || (p_c >= 0xF900 && p_c <= 0xFAFF) || (p_c >= 0xFF66 && p_c <= 0xFF9F) || (p_c >= 0x20000 && p_c <= 0x2FA1F);
}

// line-break (CSS Text 3 section 5.3), on top of the TextServer's break opportunities (ICU's `normal`).
// strict: no break before a small kana or the prolonged sound mark (ICU class CJ). loose: also allow one before an iteration
// mark, a wave dash, a hyphen-like or a centred punctuation mark that follows kana or an ideograph.
bool is_line_break_cj(char32_t p_c) {
	return p_c == 0x30FC || p_c == 0xFF70 || p_c == 0x3041 || p_c == 0x3043 || p_c == 0x3045 || p_c == 0x3047 || p_c == 0x3049 || p_c == 0x3063 || p_c == 0x3083 || p_c == 0x3085 || p_c == 0x3087 || p_c == 0x308E || p_c == 0x3095 || p_c == 0x3096 ||
			p_c == 0x30A1 || p_c == 0x30A3 || p_c == 0x30A5 || p_c == 0x30A7 || p_c == 0x30A9 || p_c == 0x30C3 || p_c == 0x30E3 || p_c == 0x30E5 || p_c == 0x30E7 || p_c == 0x30EE || p_c == 0x30F5 || p_c == 0x30F6 || (p_c >= 0x31F0 && p_c <= 0x31FF) || (p_c >= 0xFF67 && p_c <= 0xFF6F);
}

bool is_line_break_loose_start(char32_t p_c) {
	return p_c == 0x3005 || p_c == 0x303B || p_c == 0x309D || p_c == 0x309E || p_c == 0x30FD || p_c == 0x30FE || p_c == 0x301C || p_c == 0xFF5E || p_c == 0x30A0 || p_c == 0x2010 || p_c == 0x30FB || p_c == 0xFF65 || p_c == 0x2025 || p_c == 0x2026;
}

// CSS Fonts 4: font-feature-settings: "liga" 0, "smcp" on
Dictionary parse_features(const ComputedStyle &p_s) {
	if (p_s.font_kerning && p_s.inherited_text().font_feature_settings.is_empty() && p_s.font_variant.is_default()) {
		// Nearly every text: one dictionary for all of them, which nobody writes to.
		static const Dictionary plain = []() {
			Dictionary f;
			f["precise_advances"] = 1;
			f["text_emoji_glyphs"] = 1;
			return f;
		}();
		return plain;
	}
	Dictionary d;
	// Not an OpenType feature: TextServerAdvanced shapes the span with exact advances, not ones rounded to 1/64 px per glyph, so a line
	// that exactly fits in Chrome fits here (and one that does not, does not). The other text servers ignore it.
	d["precise_advances"] = 1;
	d["text_emoji_glyphs"] = 1; // an emoji a family of the page has its own glyph for is drawn from it, as Chrome does (TextServerAdvanced)
	if (!p_s.font_variant.is_default()) {
		css_font_variant_features(p_s.font_variant, d);
	}
	if (!p_s.font_kerning) {
		d["kern"] = 0;
	}
	if (p_s.inherited_text().font_feature_settings.is_empty()) {
		return d;
	}
	Vector<String> parts = p_s.inherited_text().font_feature_settings.split(",", false);
	for (const String &part : parts) {
		String t = part.strip_edges();
		int q1 = t.find_char('"');
		if (q1 < 0) {
			q1 = t.find_char('\'');
		}
		if (q1 < 0 || q1 + 5 > t.length()) {
			continue;
		}
		String tag = t.substr(q1 + 1, 4);
		String rest = t.substr(q1 + 6).strip_edges();
		int value = 1;
		if (rest == "off") {
			value = 0;
		} else if (rest.is_valid_int()) {
			value = rest.to_int();
		}
		d[tag] = value;
	}
	return d;
}

float resolve_line_height(const ComputedStyle &p_s, const FontMetricsPx &p_fm) {
	switch (p_s.line_height.kind) {
		case LineHeight::NUMBER:
			return snap_lu(p_s.line_height.value * p_s.font_size);
		case LineHeight::LENGTH:
			return snap_lu(p_s.line_height.value);
		default:
			return p_fm.ascent + p_fm.descent + p_fm.line_gap;
	}
}

// Blink's CalculateLeadingSpace(): the ascent side gets the floor of the half-leading, the descent side the rest.
void leaded_extents(float p_line_height, float p_ascent, float p_descent, float &r_asc, float &r_desc) {
	float half = Math::floor((p_line_height - (p_ascent + p_descent)) / 2.0f);
	r_asc = p_ascent + half;
	r_desc = p_line_height - r_asc;
}

} // namespace

struct LineScratch;

// The scratch of the paragraphs and lines being laid out, kept by the layout engine between layouts (task 707, TXT-16): the arrays of a
// paragraph and of each line are cleared, not freed, so a page of labels laid out again makes almost none of them. A layout inside a layout
// (an inline-block in a line) takes the next ones: they are lent out like a stack.
struct InlineScratch {
	LocalVector<Ifc *> ifcs;
	uint32_t ifc_depth = 0;
	LocalVector<LineScratch *> lines;
	uint32_t line_depth = 0;
	~InlineScratch();
};

// ---------------------------------------------------------------------------------------------------------------------

namespace {

// An Ifc for as long as the lease lives.
struct IfcLease {
	InlineScratch &pool;
	Ifc *ifc = nullptr;
	explicit IfcLease(LayoutEngine &p_eng) :
			pool(p_eng.inline_scratch_get()) {
		if (pool.ifc_depth == pool.ifcs.size()) {
			pool.ifcs.push_back(memnew(Ifc));
		}
		ifc = pool.ifcs[pool.ifc_depth++];
		ifc->reset();
	}
	~IfcLease() {
		pool.ifc_depth--;
		if (ifc->oversized()) {
			*ifc = Ifc(); // (let go of what a page-long paragraph grew to)
		}
	}
};

struct InlineBuilder {
	FlowCtx &ctx;
	Ifc &ifc;
	BuildMode mode;
	Ref<TextServer> ts;
	HashMap<uint64_t, String> case_cache;

	InlineBuilder(FlowCtx &p_ctx, Ifc &p_ifc, BuildMode p_mode) :
			ctx(p_ctx), ifc(p_ifc), mode(p_mode) {
		ts = TextServerManager::get_singleton()->get_primary_interface();
	}

	// text-transform: full-width turns the spaces that are left after white space processing into U+3000 (set per character in process_text()).
	bool space_is_full_width = false;

	void push_char(char32_t p_c, uint8_t p_flags, LocalVector<char32_t> &r_out) {
		if (p_c == ' ' && space_is_full_width) {
			p_c = 0x3000;
		}
		r_out.push_back(p_c);
		ifc.flags.push_back(p_flags);
	}

	uint8_t style_flags(const ComputedStyle &p_s) {
		uint8_t f = 0;
		if (p_s.text_wrap_mode == TEXT_NOWRAP) {
			f |= F_NOWRAP;
		}
		if (p_s.word_break == WORD_BREAK_BREAK_ALL || p_s.line_break == LINE_BREAK_ANYWHERE) {
			f |= F_BREAKALL;
		}
		if (p_s.line_break == LINE_BREAK_ANYWHERE) {
			f |= F_EMERGENCY | F_ANYWHERE; // a break around every typographic character unit, and so in the min-content width too
		}
		if (p_s.overflow_wrap != OVERFLOW_WRAP_NORMAL) {
			f |= F_EMERGENCY;
		}
		if (p_s.overflow_wrap == OVERFLOW_WRAP_ANYWHERE) {
			f |= F_ANYWHERE;
		}
		return f;
	}

	// One source character of a text node through text-transform: the character it becomes, which is one or more (ß in upper case is SS,
	// the ligatures split, İ in lower case is i and a combining dot) and so changes the length of the text the lines are broken in.
	// Chrome maps with ICU's full case mapping; the TextServer does the same when it has the data.
	String map_case(char32_t p_c, bool p_upper, const StringName &p_lang) {
		if (p_c < 0x80) {
			return String::chr(p_upper ? ((p_c >= 'a' && p_c <= 'z') ? p_c - 32 : p_c) : ((p_c >= 'A' && p_c <= 'Z') ? p_c + 32 : p_c));
		}
		const uint64_t key = uint64_t(p_c) | (uint64_t(p_upper) << 32) | ((uint64_t)p_lang.hash() << 33);
		if (const String *found = case_cache.getptr(key)) {
			return *found;
		}
		const String language = p_lang.is_empty() ? String("en") : String(p_lang).replace("_", "-");
		const String one = String::chr(p_c);
		String r;
		if (ts.is_valid()) {
			r = p_upper ? ts->string_to_upper(one, language) : ts->string_to_lower(one, language);
		} else {
			r = p_upper ? one.to_upper() : one.to_lower();
		}
		if (r.is_empty()) {
			r = one;
		}
		case_cache[key] = r;
		return r;
	}

	static bool is_cased_letter(char32_t p_c) {
		return String::chr(p_c).to_upper() != String::chr(p_c).to_lower();
	}

	template <size_t N>
	static String map_through(const String &p_in, const TextTransformEntry (&p_table)[N]) {
		String out;
		for (int i = 0; i < p_in.length(); i++) {
			const char32_t *to = nullptr;
			if (text_transform_lookup(p_table, p_in[i], to)) {
				for (int k = 0; k < 3 && to[k]; k++) {
					out += String::chr(to[k]);
				}
			} else {
				out += String::chr(p_in[i]);
			}
		}
		return out;
	}

	// One source character through text-transform: the case keyword first, then full-width and full-size-kana on what it made.
	String transform_char(const String &p_raw, int p_i, TextTransform p_transform, const StringName &p_lang, bool &r_prev_letter) {
		const char32_t c = p_raw[p_i];
		String r;
		switch (p_transform & TEXT_TRANSFORM_CASE_MASK) {
			case TEXT_TRANSFORM_UPPERCASE:
				r = map_case(c, true, p_lang);
				break;
			case TEXT_TRANSFORM_LOWERCASE:
				if (c == 0x3A3 && p_i > 0 && is_cased_letter(p_raw[p_i - 1]) && !(p_i + 1 < p_raw.length() && is_cased_letter(p_raw[p_i + 1]))) {
					r = String::chr(0x3C2); // a capital sigma at the end of a word is the final sigma
				} else {
					r = map_case(c, false, p_lang);
				}
				break;
			case TEXT_TRANSFORM_CAPITALIZE: {
				const bool letter = (c >= '0' && c <= '9') || is_cased_letter(c) || c > 0x7f;
				r = String::chr(c);
				if (letter && !r_prev_letter) {
					const char32_t *title = nullptr;
					if (c > 0x7f && text_transform_lookup(TEXT_TRANSFORM_TITLE_TABLE, c, title)) {
						// A character with a title case of its own (the DZ and LJ digraphs: U+01C6 becomes U+01C5, not the capital U+01C4; Greek with iota subscript).
						r = String();
						for (int k = 0; k < 3 && title[k]; k++) {
							r += String::chr(title[k]);
						}
					} else {
						r = map_case(c, true, p_lang);
						if (r.length() > 1) {
							r = r.substr(0, 1) + r.substr(1).to_lower(); // title case: ß is Ss, ﬁ is Fi
						}
					}
				}
				r_prev_letter = letter && !is_css_space(c);
				break;
			}
			default:
				r = String::chr(c);
				break;
		}
		if (p_transform & TEXT_TRANSFORM_FULL_WIDTH) {
			r = map_through(r, TEXT_TRANSFORM_FULL_WIDTH_TABLE);
		}
		if (p_transform & TEXT_TRANSFORM_FULL_SIZE_KANA) {
			r = map_through(r, TEXT_TRANSFORM_FULL_SIZE_KANA_TABLE);
		}
		return r;
	}

	// One character of a text run through white space processing (the characters of its text-transform are already made).
	void process_char(char32_t c, const ComputedStyle &s, uint8_t base, LocalVector<char32_t> &out) {
		switch (s.white_space_collapse) {
			case WS_COLLAPSE: {
				if (is_css_space(c)) {
					if (!ifc.last_was_space && !ifc.at_line_start) {
						push_char(' ', base | F_TRIM | F_JUST, out);
						ifc.last_was_space = true;
					}
					return;
				}
				push_char(c, base, out);
				ifc.last_was_space = false;
				ifc.at_line_start = false;
			} break;
			case WS_PRESERVE_BREAKS: {
				if (c == '\n') {
					if (ifc.last_was_space && !out.is_empty() && (out[out.size() - 1] == ' ' || (space_is_full_width && out[out.size() - 1] == 0x3000))) {
						out.resize(out.size() - 1);
						ifc.flags.resize(ifc.flags.size() - 1);
					}
					push_char('\n', base | F_NL, out);
					ifc.last_was_space = false;
					ifc.at_line_start = true;
					return;
				}
				if (is_css_space(c)) {
					if (!ifc.last_was_space && !ifc.at_line_start) {
						push_char(' ', base | F_TRIM | F_JUST, out);
						ifc.last_was_space = true;
					}
					return;
				}
				push_char(c, base, out);
				ifc.last_was_space = false;
				ifc.at_line_start = false;
			} break;
			default: { // WS_PRESERVE, WS_BREAK_SPACES
				uint8_t space_flags = base | F_JUST | (s.white_space_collapse == WS_PRESERVE && s.text_wrap_mode == TEXT_WRAP ? F_HANG : 0);
				if (c == '\n') {
					push_char('\n', base | F_NL, out);
					ifc.column = 0;
				} else if (c == '\r') {
					return;
				} else if (c == '\t') {
					int tab = MAX(1, (int)s.inherited_text().tab_size);
					int n = tab - (ifc.column % tab);
					const bool full_width_space = space_is_full_width;
					space_is_full_width = false; // a tab keeps its width: it is a tab character, not spaces, in the text Chrome transforms
					for (int k = 0; k < n; k++) {
						push_char(' ', space_flags & ~F_JUST, out);
					}
					space_is_full_width = full_width_space;
					ifc.column += n;
				} else if (c == ' ') {
					push_char(' ', space_flags, out);
					ifc.column++;
				} else {
					push_char(c, base, out);
					ifc.column++;
				}
				ifc.last_was_space = false;
				ifc.at_line_start = c == '\n';
			} break;
		}
	}

	// CSS Text 3 section 4.1: white space processing of one text run.
	String process_text(BoxId p_box, const ComputedStyle *p_first_line) {
		Box &bx = ctx.b(p_box);
		const ComputedStyle &normal_style = *bx.style;
		String raw;
		if (bx.node != INVALID_NODE && bx.pseudo == PSEUDO_ELEMENT_NONE && ctx.dom.is_alive(bx.node) && ctx.dom.get(bx.node).type == NODE_TEXT) {
			raw = ctx.dom.get_display_text(bx.node); // localised
			if (bx.raw_end >= 0 || bx.raw_begin > 0) { // ::first-letter cut the text node in two
				raw = raw.substr(bx.raw_begin, bx.raw_end >= 0 ? bx.raw_end - bx.raw_begin : -1);
			}
		} else {
			raw = bx.text;
		}
		// The characters go into a buffer and become the String once: a String grown a character at a time reallocates for each, and the
		// transform of a character used to make a String of its own even when the text has no text-transform (nearly all of it).
		LocalVector<char32_t> out;
		const int len = raw.length();
		out.reserve(len);
		ifc.flags.reserve(ifc.flags.size() + len);
		for (int i = 0; i < len; i++) {
			// Text before the end of the first line has the first line's style, text after it the box's own.
			const ComputedStyle &s = p_first_line && ifc.text.length() + (int)out.size() < ifc.fl_limit ? *p_first_line : normal_style;
			const uint8_t base = style_flags(s);
			space_is_full_width = (normal_style.text_transform & TEXT_TRANSFORM_FULL_WIDTH) || (&s != &normal_style && ifc.plan && (ifc.plan->transform & TEXT_TRANSFORM_FULL_WIDTH));
			const bool second_pass = &s != &normal_style && ifc.plan && ifc.plan->transform != TEXT_TRANSFORM_NONE;
			if (normal_style.text_transform == TEXT_TRANSFORM_NONE && !second_pass) {
				process_char(raw[i], s, base, out);
				continue;
			}
			// text-transform: the full case mapping, which can change the length (ß is SS in upper case).
			// The first line's transform applies to what the box's own made of the text (Chrome composes them: an upper case paragraph
			// whose ::first-line says `capitalize` stays upper case, one that says `none` too).
			String transformed = transform_char(raw, i, normal_style.text_transform, normal_style.lang, ifc.prev_letter);
			if (second_pass) {
				String second;
				for (int tk = 0; tk < transformed.length(); tk++) {
					second += transform_char(transformed, tk, ifc.plan->transform, normal_style.lang, ifc.prev_letter_fl);
				}
				transformed = second;
			}
			for (int tk = 0; tk < transformed.length(); tk++) {
				process_char(transformed[tk], s, base, out);
			}
		}
		return out.is_empty() ? String() : String::utf32(Span<char32_t>(out.ptr(), out.size()));
	}

	// The characters that give an inline box its unicode-bidi (CSS Writing Modes 3 section 2.4, the HTML Rendering section): an
	// embedding (LRE/RLE ... PDF), an isolate (LRI/RLI ... PDI), an override (LRO/RLO ... PDF) or both, or plaintext (FSI ... PDI).
	// The paragraph carries them, so the TextServer's bidi algorithm does the isolating; they have no width and no piece.
	static void bidi_controls(const ComputedStyle &p_s, bool p_root, String &r_open, String &r_close) {
		const bool rtl = p_s.direction == DIRECTION_RTL;
		switch (p_s.unicode_bidi) {
			case UNICODE_BIDI_NORMAL:
				break;
			case UNICODE_BIDI_EMBED:
				if (!p_root) {
					r_open = String::chr(rtl ? 0x202B : 0x202A);
					r_close = String::chr(0x202C);
				}
				break;
			case UNICODE_BIDI_ISOLATE:
				if (!p_root) {
					r_open = String::chr(rtl ? 0x2067 : 0x2066);
					r_close = String::chr(0x2069);
				}
				break;
			case UNICODE_BIDI_BIDI_OVERRIDE:
				r_open = String::chr(rtl ? 0x202E : 0x202D);
				r_close = String::chr(0x202C);
				break;
			case UNICODE_BIDI_ISOLATE_OVERRIDE:
				if (p_root) {
					r_open = String::chr(rtl ? 0x202E : 0x202D);
					r_close = String::chr(0x202C);
				} else {
					r_open = String::chr(rtl ? 0x2067 : 0x2066) + String::chr(rtl ? 0x202E : 0x202D);
					r_close = String::chr(0x202C) + String::chr(0x2069);
				}
				break;
			case UNICODE_BIDI_PLAINTEXT:
				if (!p_root) {
					r_open = String::chr(0x2068);
					r_close = String::chr(0x2069);
				}
				break;
		}
	}

	void add_bidi_items(BoxId p_box, const String &p_controls) {
		for (int i = 0; i < p_controls.length(); i++) {
			Item it;
			it.kind = ITEM_BIDI;
			it.box = p_box;
			it.start = ifc.text.length();
			ifc.text += String::chr(p_controls[i]);
			it.end = ifc.text.length();
			ifc.flags.push_back(F_NOWRAP);
			ifc.items.push_back(it);
			ifc.has_bidi = true;
		}
	}

	void add_edge_items(BoxId p_box, bool p_open) {
		Box &bx = ctx.b(p_box);
		float ml = bx.margin.left, mr = bx.margin.right;
		float bl = bx.border.left, br = bx.border.right;
		float pl = bx.padding.left, pr = bx.padding.right;
		float start = ml + bl + pl;
		float end = mr + br + pr;
		if (ctx.st(p_box).direction == DIRECTION_RTL) {
			SWAP(start, end); // the inline-start side of a right-to-left box is its right
		}
		// The pieces of a split inline (block-level children): only the first has the start edge, only the last the end edge.
		if (bx.no_start_edge) {
			start = 0.0f;
		}
		if (bx.no_end_edge) {
			end = 0.0f;
		}
		Item it;
		it.kind = p_open ? ITEM_OPEN : ITEM_CLOSE;
		it.box = p_box;
		it.start = it.end = ifc.text.length();
		it.edge = p_open ? start : end;
		it.clone = ctx.st(p_box).effects().box_decoration_break == 1;
		ifc.items.push_back(it);
	}

	void collect(BoxId p_parent) {
		for (BoxId c = ctx.b(p_parent).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
			Box &cb = ctx.b(c);
			if (ctx.is_outside_marker(c)) {
				continue;
			}
			if (ctx.is_float(c)) {
				if (mode == BUILD_LAYOUT) {
					Item it;
					it.kind = ITEM_FLOAT;
					it.box = c;
					it.start = it.end = ifc.text.length();
					ifc.items.push_back(it);
				}
				continue;
			}
			if (ctx.is_out_of_flow(c)) {
				Item it;
				it.kind = ITEM_OOF;
				it.box = c;
				it.start = it.end = ifc.text.length();
				ifc.items.push_back(it);
				continue;
			}
			switch (cb.type) {
				case BOX_TEXT: {
					const ComputedStyle *first_line = ifc.plan ? ifc.plan->get(c) : nullptr;
					String t = process_text(c, first_line);
					Item it;
					it.kind = ITEM_TEXT;
					it.box = c;
					it.start = ifc.text.length();
					ifc.text += t;
					it.end = ifc.text.length();
					ctx.b(c).text = t;
					if (!first_line && ifc.upright_ok && cb.style->text_combine_upright != 0 && it.end > it.start) {
						// text-combine-upright: all of the text is one cell; `digits N` combines each run of up to N ASCII digits.
						const int combine_mode = cb.style->text_combine_upright;
						if (combine_mode == 1) {
							it.combine = true;
							ifc.items.push_back(it);
						} else {
							const int n = t.length();
							int i = 0;
							while (i < n) {
								const bool digit = t[i] >= '0' && t[i] <= '9';
								int j = i + 1;
								while (j < n && ((t[j] >= '0' && t[j] <= '9') == digit)) {
									j++;
								}
								Item part = it;
								part.start = it.start + i;
								part.end = it.start + j;
								part.box_offset = it.box_offset + i;
								part.combine = digit && j - i <= combine_mode;
								ifc.items.push_back(part);
								i = j;
							}
						}
					} else if (first_line && it.start < ifc.fl_limit) {
						if (it.end <= ifc.fl_limit) {
							it.style = first_line;
							ifc.items.push_back(it);
						} else {
							// The first line ends inside this text: two runs, the first with the first line's style.
							Item head = it;
							head.end = ifc.fl_limit;
							head.style = first_line;
							Item tail = it;
							tail.start = ifc.fl_limit;
							tail.box_offset = ifc.fl_limit - it.start;
							ifc.items.push_back(head);
							ifc.items.push_back(tail);
						}
					} else {
						ifc.items.push_back(it);
					}
				} break;
				case BOX_INLINE: {
					ctx.resolve_edges(c, ifc.cb_width);
					String open_controls, close_controls;
					bidi_controls(*cb.style, false, open_controls, close_controls);
					add_bidi_items(c, open_controls);
					add_edge_items(c, true);
					collect(c);
					add_edge_items(c, false);
					add_bidi_items(c, close_controls);
				} break;
				case BOX_LINE_BREAK: {
					Item it;
					it.kind = ITEM_BREAK;
					it.box = c;
					it.start = ifc.text.length();
					ifc.text += "\n";
					it.end = ifc.text.length();
					ifc.flags.push_back(style_flags(*cb.style) | F_NL);
					ifc.items.push_back(it);
					ifc.last_was_space = false;
					ifc.at_line_start = true;
					ifc.column = 0;
				} break;
				default: {
					// Atomic inline: inline-block, inline-flex/grid, replaced.
					Item it;
					it.kind = ITEM_ATOMIC;
					it.box = c;
					it.start = ifc.text.length();
					ifc.text += String::chr(0xFFFC);
					it.end = ifc.text.length();
					// A line may break around an atomic inline as its parent's white-space says, not its own (a time field is `white-space: pre`
					// and still wraps, Chrome).
					ifc.flags.push_back(style_flags(ctx.st(p_parent)));
					measure_atomic(it);
					ifc.items.push_back(it);
					ifc.last_was_space = false;
					ifc.at_line_start = false;
				} break;
			}
		}
	}

	void measure_atomic(Item &r_item) {
		BoxId c = r_item.box;
		Box &cb = ctx.b(c);
		if (mode == BUILD_LAYOUT) {
			AvailableSpace sp;
			sp.width = ifc.cb_width;
			ctx.eng.layout_box(c, sp, ifc.cb_width, ifc.cb_height);
			Box &lb = ctx.b(c);
			if (lb.type == BOX_REPLACED || lb.type == BOX_FLEX || lb.type == BOX_GRID) {
				ctx.resolve_edges(c, ifc.cb_width);
			}
			Box &rb = ctx.b(c);
			r_item.w = rb.border_rect.size.x + rb.margin.left + rb.margin.right;
			r_item.h = rb.border_rect.size.y + rb.margin.top + rb.margin.bottom;
			// Baseline: the last line box for inline-block (first for flex/grid), the bottom margin edge otherwise.
			float base_rel = NAN;
			// content-visibility: hidden (or auto, away) skips the contents, so there is no line to take a baseline from: the box sits on its bottom margin edge
			// (Chrome; a container-type: size box still takes the baseline of its laid out content).
			// (a flex or grid container that scrolls keeps its first item's baseline: only the inline-block rule, a block container's last line, gives way to the margin edge)
			if ((!rb.style->is_scroll_container() || rb.type == BOX_FLEX || rb.type == BOX_GRID) && !rb.style->contains_layout() && !(rb.contents_skipped && rb.style->content_visibility != CONTENT_VISIBILITY_VISIBLE && (ctx.eng.size_axes(c) & CONTAINER_AXIS_BLOCK))) { // (overflow: clip is not one: Chrome keeps the content's baseline)
				if (rb.type == BOX_BLOCK_CONTAINER) {
					base_rel = rb.last_baseline;
				} else if (rb.type == BOX_FLEX || rb.type == BOX_GRID) {
					base_rel = Math::is_nan(rb.first_baseline) ? rb.last_baseline : rb.first_baseline;
				} else if (rb.type == BOX_REPLACED) {
					base_rel = rb.first_baseline;
				}
			}
			if (ifc.central && rb.ruby != 1) {
				// The central baseline: an atomic inline sits centred on the line (a ruby column keeps its base on it). A form control is centred by
				// its border box (Chrome: an input with a margin on one side only); a box that scrolls (a text area), an image and an inline-block
				// of boxes by their margin box.
				bool text_control = false;
				if (rb.node != INVALID_NODE && ctx.dom.is_alive(rb.node) && rb.pseudo == PSEUDO_ELEMENT_NONE) {
					const StringName &tag = ctx.dom.get(rb.node).tag;
					if (tag == SNAME("select") || tag == SNAME("button")) {
						text_control = true;
					} else if (tag == SNAME("input")) {
						const String *type = ctx.dom.get_attribute(rb.node, SNAME("type"));
						const String t = type ? type->strip_edges().to_lower() : String();
						text_control = !(t == "image" || t == "hidden"); // (a box and a mark are centred by their border box too: Chrome, with a margin on one side only)
					}
				}
				r_item.asc = text_control ? rb.margin.top + rb.border_rect.size.y / 2.0f : r_item.h / 2.0f;
			} else if (rb.border_edge_baseline) {
				r_item.asc = rb.margin.top + rb.border_rect.size.y;
			} else if (Math::is_nan(base_rel) && rb.node != INVALID_NODE && ctx.dom.get(rb.node).tag == SNAME("button")) {
				// An empty <button> has no line to take a baseline from: Blink uses the bottom of its content box.
				r_item.asc = rb.margin.top + rb.border_rect.size.y - rb.border.bottom - rb.padding.bottom;
			} else if (Math::is_nan(base_rel)) {
				r_item.asc = r_item.h;
			} else {
				r_item.asc = rb.margin.top + (base_rel - rb.border_rect.position.y);
			}
		} else {
			ctx.resolve_edges(c, ifc.cb_width);
			r_item.w = ctx.intrinsic_contribution(c, mode == BUILD_MIN ? INTRINSIC_MIN : INTRINSIC_MAX, ifc.cb_width);
			r_item.h = 0.0f;
			r_item.asc = 0.0f;
		}
		(void)cb;
	}

	// ---- Shaping and the per-character tables.
	// Adds one piece of text to the paragraph. In vertical text with upright characters it goes in runs of upright and sideways ones,
	// the upright ones shaped with the font's vertical forms (the `vert` feature: brackets, the long vowel mark, the small kana and
	// the punctuation of Japanese turn to their forms for vertical text).
	// The language tag and the features of each style a run of this paragraph was added with: a paragraph is mostly runs of a few styles, and
	// each run would make the String and the Dictionary again (task 707, TXT-20).
	struct RunStyle {
		String lang;
		Dictionary features;
	};
	HashMap<const ComputedStyle *, RunStyle> run_styles;

	void add_text_run(const String &p_text, const TypedArray<RID> &p_rids, int p_size, const ComputedStyle &p_style) {
		RunStyle *known = run_styles.getptr(&p_style);
		if (!known) {
			text_work().run_styles_made++;
			RunStyle made;
			made.lang = String(p_style.lang).replace("_", "-");
			made.features = parse_features(p_style);
			known = &run_styles.insert(&p_style, made)->value;
		}
		const String &lang = known->lang;
		if (!ifc.upright_ok) {
			ts->shaped_text_add_string(ifc.para, p_text, p_rids, p_size, known->features, lang);
			return;
		}
		const int n = p_text.length();
		int from = 0;
		while (from < n) {
			const bool upright = char_is_upright(p_text[from], p_style.text_orientation);
			int to = from + 1;
			while (to < n && char_is_upright(p_text[to], p_style.text_orientation) == upright) {
				to++;
			}
			Dictionary features = known->features;
			if (upright) {
				features = features.duplicate();
				features["vert"] = 1;
				features["kern"] = 0; // upright text is kerned along the vertical (vkrn), which the horizontal shaping cannot do: not at all
			}
			ts->shaped_text_add_string(ifc.para, p_text.substr(from, to - from), p_rids, p_size, features, lang);
			from = to;
		}
	}

	const ComputedStyle &istyle(const Item &p_item) {
		return p_item.style ? *p_item.style : ctx.st(p_item.box);
	}

	void shape() {
		// A paragraph shaped from the same runs before is reused (paragraph_cache.h); the signature lists what shaping reads.
		// What the shaping reads, as a 64-bit key. p_mask_digits: the same with every digit of the text the same one, which tells where another text
		// that differs from this one in digits alone was shaped (a counter's, a score's).
		LocalVector<char32_t> masked;
		auto compute_signature = [&](bool p_mask_digits) {
			uint64_t signature = ifc.plaintext ? 3 : (ifc.rtl ? 1 : 2);
			if (ifc.upright_ok) {
				signature = mix64(signature, 0x55 + ifc.frame); // the characters that stand upright are shaped apart, with the vertical forms
			}
			for (const Item &it : ifc.items) {
				if (it.kind == ITEM_TEXT) {
					if (it.end == it.start) {
						continue;
					}
					const ComputedStyle &s = istyle(it);
					FontMetricsPx fm = ctx.font_metrics(s);
					if (fm.font.is_null()) {
						continue;
					}
					ctx.tree.keep_font(fm.font); // the shaped text only holds RIDs
					signature = mix64(signature, 0x54);
					signature = mix64(signature, paragraph_font_key(fm.font));
					signature = mix64(signature, (uint64_t)fm.size);
					signature = mix64(signature, s.font_kerning ? 1 : 0);
					if (ifc.upright_ok) {
						signature = mix64(signature, 0x6F + s.text_orientation);
					}
					if (s.lang != StringName()) {
						signature = mix64(signature, (uint64_t)s.lang.hash()); // the language picks glyph forms (locl) and fallback faces
					}
					signature = mix64(signature, FontResolver::unicode_range_key(s)); // which faces draw which characters (0: no unicode-range family)
					if (!s.font_variant.is_default()) {
						signature = mix64(signature, (uint64_t)s.font_variant.caps | ((uint64_t)s.font_variant.position << 8) | ((uint64_t)s.font_variant.ligatures << 16) | ((uint64_t)s.font_variant.numeric << 32) | ((uint64_t)s.font_variant.east_asian << 48));
					}
					if (!s.inherited_text().font_feature_settings.is_empty()) {
						signature = mix64(signature, s.inherited_text().font_feature_settings.hash64());
					}
					// (the run is hashed where it stands: a copy of every run of every build, to be hashed, was a String made for nothing)
					const String &box_text = ctx.b(it.box).text;
					const int run_from = MIN(it.box_offset, box_text.length());
					const int run_length = MIN(it.end - it.start, box_text.length() - run_from);
					const char32_t *run_chars = box_text.ptr() + run_from;
					if (p_mask_digits) {
						// The text with every digit the same one (a twin, see paragraph_cache_twin()).
						masked.resize(run_length);
						for (int c = 0; c < run_length; c++) {
							masked[c] = run_chars[c] >= U'0' && run_chars[c] <= U'9' ? U'0' : run_chars[c];
						}
						run_chars = masked.ptr();
					}
					signature = mix64(signature, ((uint64_t)hash_murmur3_buffer(run_chars, run_length * (int)sizeof(char32_t), 0x9E3779B9u) << 32) | hash_murmur3_buffer(run_chars, run_length * (int)sizeof(char32_t), 0x85EBCA6Bu));
					signature = mix64(signature, (uint64_t)run_length);
				} else if (it.kind == ITEM_ATOMIC) {
					// An atomic inline is a place in the text, whatever its box or size: layout gives its character its own width afterwards
					// (ifc.adv), so the text beside an icon is shaped once for every icon, and for every row that has the same label.
					signature = mix64(signature, 0x41);
				} else if (it.kind == ITEM_BIDI) {
					const ComputedStyle &s = ctx.st(it.box);
					FontMetricsPx fm = ctx.font_metrics(s);
					if (fm.font.is_valid()) {
						ctx.tree.keep_font(fm.font);
						signature = mix64(signature, 0x49);
						signature = mix64(signature, (uint64_t)ifc.text[it.start]);
						signature = mix64(signature, paragraph_font_key(fm.font));
						signature = mix64(signature, (uint64_t)fm.size);
					}
				} else if (it.kind == ITEM_BREAK) {
					const ComputedStyle &s = ctx.st(it.box);
					FontMetricsPx fm = ctx.font_metrics(s);
					if (fm.font.is_valid()) {
						ctx.tree.keep_font(fm.font);
						signature = mix64(signature, 0x42);
						signature = mix64(signature, paragraph_font_key(fm.font));
						signature = mix64(signature, (uint64_t)fm.size);
					}
				}
			}
			return signature;
		};
		const uint64_t signature = compute_signature(false);
		ifc.para = paragraph_cache_acquire(signature);
		bool fresh = !ifc.para.is_valid();
		// Not shaped before, but a text that differs in digits alone may have been (a counter that moved on, a score): when the font draws the digits
		// alike, that paragraph shows this text by other glyphs, and nothing is shaped (task 789).
		bool twinned = false;
		uint64_t twin_key = 0;
		if (fresh && !ifc.plaintext && !ifc.upright_ok) {
			bool only_text = true;
			for (const Item &it : ifc.items) {
				only_text = only_text && (it.kind == ITEM_TEXT || it.kind == ITEM_OPEN || it.kind == ITEM_CLOSE); // (the edges of inline boxes add nothing to the text)
			}
			bool has_digit = false;
			for (int i = 0; i < ifc.text.length() && only_text && !has_digit; i++) {
				has_digit = ifc.text[i] >= U'0' && ifc.text[i] <= U'9';
			}
			if (only_text && has_digit) {
				twin_key = compute_signature(true);
				ifc.para = paragraph_cache_twin(twin_key, ifc.text, signature);
				if (ifc.para.is_valid()) {
					fresh = false;
					twinned = true;
				}
			}
		}
		Vector<Ref<Font>> shaped_with; // what the cache keeps alive for the paragraph's glyphs
		int objects = 0; // the atomic inlines added so far: each is told apart by its place in the paragraph
		if (fresh) {
			text_work().paragraphs_shaped++;
			ifc.para = ts->create_shaped_text(ifc.plaintext ? TextServer::DIRECTION_AUTO : (ifc.rtl ? TextServer::DIRECTION_RTL : TextServer::DIRECTION_LTR));
			for (const Item &it : ifc.items) {
				if (it.kind == ITEM_TEXT) {
					if (it.end == it.start) {
						continue;
					}
					const ComputedStyle &s = istyle(it);
					FontMetricsPx fm = ctx.font_metrics(s);
					if (fm.font.is_null()) {
						continue;
					}
					shaped_with.push_back(fm.font);
					// A family with unicode-range faces draws each character from the face that covers it: one run per change of face.
					const String piece = ctx.b(it.box).text.substr(it.box_offset, it.end - it.start);
					Vector<FontResolver::UnicodeRun> uruns;
					if (FontResolver::split_by_unicode_range(s, piece, uruns)) {
						for (const FontResolver::UnicodeRun &run : uruns) {
							ctx.tree.keep_font(run.font);
							shaped_with.push_back(run.font);
							add_text_run(piece.substr(run.start, run.end - run.start), run.font.is_valid() ? run.font->get_rids() : fm.font->get_rids(), fm.size, s);
						}
					} else {
						add_text_run(piece, fm.font->get_rids(), fm.size, s);
					}
				} else if (it.kind == ITEM_ATOMIC) {
					ts->shaped_text_add_object(ifc.para, (int64_t)objects++, Size2(1.0f, 1.0f), INLINE_ALIGNMENT_CENTER, 1, 0.0);
				} else if (it.kind == ITEM_BREAK) {
					const ComputedStyle &s = ctx.st(it.box);
					FontMetricsPx fm = ctx.font_metrics(s);
					if (fm.font.is_valid()) {
						shaped_with.push_back(fm.font);
						ts->shaped_text_add_string(ifc.para, "\n", fm.font->get_rids(), fm.size, Dictionary(), String());
					}
				} else if (it.kind == ITEM_BIDI) {
					const ComputedStyle &s = ctx.st(it.box);
					FontMetricsPx fm = ctx.font_metrics(s);
					if (fm.font.is_valid()) {
						shaped_with.push_back(fm.font);
						ts->shaped_text_add_string(ifc.para, String::chr(ifc.text[it.start]), fm.font->get_rids(), fm.size, Dictionary(), String());
					}
				}
			}
			paragraph_cache_register(ifc.para, signature, shaped_with, twin_key);
		}
		if (ifc.plaintext && ifc.para.is_valid()) {
			// unicode-bidi: plaintext: the paragraph's direction is its first strong character's, or the direction property's.
			ts->shaped_text_get_glyph_count(ifc.para); // shapes it: the direction is settled by then
			ifc.rtl = ts->shaped_text_get_inferred_direction(ifc.para) == TextServer::DIRECTION_RTL;
		}
		const int n = ifc.text.length();
		ifc.adv.resize(n + 1);
		ifc.brk.resize(n + 1);
		ifc.gend.resize(n + 1);
		for (int i = 0; i <= n; i++) {
			ifc.adv[i] = 0.0f;
			ifc.brk[i] = 0;
			ifc.gend[i] = 0;
		}
		if (n == 0) {
			return;
		}
		LocalVector<float> lsp, wsp; // empty when no text of the paragraph has spacing of its own
		bool spaced = false;
		bool marks = ctx.st(ifc.root).text_align == TEXT_ALIGN_JUSTIFY || ctx.b(ifc.root).ruby != 0; // the TextServer stretches the spaces it marked
		for (const Item &it : ifc.items) {
			spaced = spaced || (it.kind == ITEM_TEXT && (istyle(it).letter_spacing != 0.0f || istyle(it).inherited_text().word_spacing != 0.0f));
			marks = marks || (it.kind == ITEM_TEXT && istyle(it).inherited_text().word_spacing != 0.0f);
		}
		if (is_single_plain_word(ifc.text)) {
			// Nothing to find.
		} else if (is_plain_words(ifc.text)) {
			// A line may break after each space. The paragraph may be another's, that had no use for the marks: they are asked for by whoever has.
			if (marks) {
				ts->shaped_text_update_breaks(ifc.para);
			} else {
				for (int i = 0; i < n; i++) {
					if (ifc.text[i] == ' ') {
						ifc.brk[i + 1] = 1;
					}
				}
			}
		} else if (fresh || twinned) {
			ts->shaped_text_update_breaks(ifc.para);
		}
		if (spaced) {
			lsp.resize(n + 1);
			wsp.resize(n + 1);
			for (int i = 0; i <= n; i++) {
				lsp[i] = 0.0f;
				wsp[i] = 0.0f;
			}
		}
		for (const Item &it : ifc.items) {
			if (spaced && it.kind == ITEM_TEXT) {
				const ComputedStyle &ts_ = istyle(it);
				for (int i = it.start; i < it.end && i < n; i++) {
					lsp[i] = ts_.letter_spacing;
					wsp[i] = ts_.inherited_text().word_spacing;
				}
			}
		}
		// The characters of vertical text that stand upright advance by the glyph's vertical advance: the font's own, when it has vertical
		// metrics (a full-width glyph: one em), else the height of its content area (what HarfBuzz and so Chrome use).
		LocalVector<uint8_t> upright;
		if (ifc.upright_ok) {
			upright.resize(n + 1);
			for (int i = 0; i <= n; i++) {
				upright[i] = 0;
			}
			for (const Item &it : ifc.items) {
				if (it.kind == ITEM_TEXT) {
					const ComputedStyle &us = istyle(it);
					for (int i = it.start; i < it.end && i < n; i++) {
						upright[i] = char_is_upright(ifc.text[i], us.text_orientation) ? 1 : 0;
					}
				}
			}
		}
		const Glyph *glyphs = ts->shaped_text_get_glyphs(ifc.para);
		int gc = ts->shaped_text_get_glyph_count(ifc.para);
		ifc.used_fonts.clear();
		// The run a glyph belongs to: its style's primary font and its extent, for the used-fonts check below.
		int run = -1;
		int run_hint = 0; // the item the last glyph was found in: the next run is looked for from there (the glyphs come in the order of the text)
		RID run_primary;
		float run_asc = 0.0f, run_desc = 0.0f, run_fs = 0.0f;
		// The metrics of the last fallback font asked about, at the size of the run (a page of Japanese or emoji is drawn by a fallback font, the
		// same one for most of its glyphs).
		RID fallback_font;
		float fallback_fs = -1.0f, fallback_asc = 0.0f, fallback_desc = 0.0f;
		for (int i = 0; i < gc; i++) {
			const Glyph &g = glyphs[i];
			if (g.start < 0 || g.start >= n) {
				continue;
			}
			if (ctx.b(ifc.root).ruby != 3 && g.font_rid.is_valid() && g.index != 0 && !(g.flags & TextServer::GRAPHEME_IS_VIRTUAL)) {
				if (run < 0 || g.start < ifc.items[run].start || g.start >= ifc.items[run].end) {
					run = -1;
					run_primary = RID();
					const int item_count = (int)ifc.items.size();
					for (int step = 0; step < item_count; step++) {
						text_work().run_search_steps++;
						const int k = run_hint + step < item_count ? run_hint + step : run_hint + step - item_count; // (a glyph is in one text item only, so where the search starts does not change what it finds)
						const Item &it = ifc.items[k];
						if (it.kind == ITEM_TEXT && g.start >= it.start && g.start < it.end) {
							run = k;
							run_hint = k;
							const ComputedStyle &rs = istyle(it);
							if (rs.line_height.kind == LineHeight::NORMAL) {
								const FontMetricsPx fm = ctx.font_metrics(rs);
								const TypedArray<RID> rids = fm.font.is_valid() ? fm.font->get_rids() : TypedArray<RID>();
								if (!rids.is_empty()) {
									run_primary = rids[0];
									run_asc = fm.ascent;
									run_desc = fm.descent;
									run_fs = rs.font_size;
								}
							}
							break;
						}
					}
				}
				if (run_primary.is_valid() && g.font_rid != run_primary) {
					// Unhinted metrics are linear in the size (as in measure_font_metrics()): measure big, scale to the fractional size.
					if (g.font_rid != fallback_font || run_fs != fallback_fs) {
						text_work().fallback_metric_calls += 2;
						fallback_font = g.font_rid;
						fallback_fs = run_fs;
						fallback_asc = Math::round(ts->font_get_ascent(g.font_rid, 1000) * run_fs / 1000.0f);
						fallback_desc = Math::round(ts->font_get_descent(g.font_rid, 1000) * run_fs / 1000.0f);
					}
					const float a = fallback_asc;
					const float d = fallback_desc;
					if (a > run_asc || d > run_desc) {
						ifc.used_fonts.push_back({ g.start, a, d });
					}
				}
			}
			if (!(g.flags & TextServer::GRAPHEME_IS_VIRTUAL)) {
				float glyph_advance = g.advance;
				if (ifc.upright_ok && upright[g.start] && g.font_rid.is_valid()) {
					glyph_advance = upright_glyph_advance(ts.ptr(), g);
				}
				ifc.adv[g.start] += glyph_advance * g.repeat;
				// letter-spacing after every glyph cluster, word-spacing on every space (CSS Text 3 section 8).
				if (g.count > 0) {
					ifc.adv[g.start] += spaced ? lsp[g.start] : 0.0f;
					char32_t ch = ifc.text[g.start];
					if (ch == 0x20 || ch == 0xA0) {
						ifc.adv[g.start] += spaced ? wsp[g.start] : 0.0f;
					}
				}
			}
			if (g.flags & TextServer::GRAPHEME_IS_BREAK_SOFT) {
				if (g.end >= 0 && g.end <= n) {
					ifc.brk[g.end] = 1;
				}
			}
			if (g.count > 0 && !(g.flags & TextServer::GRAPHEME_IS_VIRTUAL) && g.end >= 0 && g.end <= n) {
				ifc.gend[g.end] = 1;
			}
		}
		if (ifc.used_fonts.size() > 1) {
			ifc.used_fonts.sort();
		}
		// word-break: keep-all: no break between letters of Chinese, Japanese or Korean text (only at spaces and punctuation).
		for (const Item &it : ifc.items) {
			if (it.kind == ITEM_TEXT && istyle(it).word_break == WORD_BREAK_KEEP_ALL) {
				for (int i = MAX(it.start, 1); i < it.end && i < n; i++) {
					if (is_cjk_letter(ifc.text[i - 1]) && is_cjk_letter(ifc.text[i])) {
						ifc.brk[i] = 0;
					}
				}
			}
		}
		// line-break: strict and loose move the opportunities before the characters that tell them apart.
		for (const Item &it : ifc.items) {
			if (it.kind != ITEM_TEXT) {
				continue;
			}
			const LineBreak lb = istyle(it).line_break;
			if (lb != LINE_BREAK_STRICT && lb != LINE_BREAK_LOOSE) {
				continue;
			}
			for (int i = MAX(it.start, 1); i < it.end && i < n; i++) {
				const char32_t c = ifc.text[i];
				if (lb == LINE_BREAK_STRICT) {
					if (is_line_break_cj(c)) {
						ifc.brk[i] = 0;
					}
				} else if (is_line_break_loose_start(c) && (is_cjk_letter(ifc.text[i - 1]) || is_line_break_loose_start(ifc.text[i - 1]) || ifc.text[i - 1] == 0x3005) && ifc.gend[i]) {
					ifc.brk[i] = 1;
				}
			}
		}
		// The TextServer shapes at whole-pixel sizes; Chrome shapes at the fractional size. Unhinted advances are linear in
		// the size, so scale each run's advances by font-size / shaped size.
		for (const Item &it : ifc.items) {
			if (it.kind != ITEM_TEXT || it.end <= it.start) {
				continue;
			}
			const ComputedStyle &s = istyle(it);
			int px = MAX(1, (int)Math::round(s.font_size));
			// Chrome's FreeType scaler takes the em size in 26.6 fixed point, truncated (14.4px shapes at 14.390625px).
			const float shaped_size = Math::floor(s.font_size * 64.0f + 0.0001f) / 64.0f;
			if (Math::abs(shaped_size - (float)px) > 0.0001f) {
				float k = shaped_size / (float)px;
				for (int i = it.start; i < it.end && i < n; i++) {
					ifc.adv[i] *= k;
				}
			}
		}
		// text-combine-upright: a combined run advances one em along the line, and a line breaks nowhere inside it. Drawn horizontally in that
		// cell, it is squeezed to fit when it is wider than that.
		for (const Item &it : ifc.items) {
			if (it.kind == ITEM_TEXT && it.combine && it.end > it.start) {
				const float em = istyle(it).font_size;
				float w = 0.0f;
				for (int i = it.start; i < it.end && i < n; i++) {
					w += ifc.adv[i];
					ifc.adv[i] = 0.0f;
					if (i > it.start) {
						ifc.brk[i] = 0;
					}
				}
				ifc.adv[it.start] = em;
				ifc.combine_scale[it.start] = w > em * 1.1f ? em * 1.1f / w : 1.0f; // Chrome squeezes it to a little over an em (the glyphs' side bearings)
			}
		}
		// Our own widths override the TextServer's for objects and newlines.
		for (const Item &it : ifc.items) {
			if (it.kind == ITEM_ATOMIC) {
				ifc.adv[it.start] = it.w;
				// A line may break before and after an atomic inline (ICU gives none between two object characters), but not between it
				// and a space that follows it (UAX 14 LB7): that space hangs at the end of the atomic's line, so it does not start the next.
				ifc.brk[it.start] = 1;
				// (white-space: break-spaces keeps its spaces and may break before them: the space after an atomic goes to the next line.)
				const bool keep_with_space = it.end < n && (ifc.text[it.end] == 0x20 || ifc.text[it.end] == 0x09) && !(it.box != INVALID_BOX && ctx.b(it.box).parent != INVALID_BOX && ctx.st(ctx.b(it.box).parent).white_space_collapse == WS_BREAK_SPACES);
				ifc.brk[it.end] = keep_with_space ? ifc.brk[it.end] : 1;
			} else if (it.kind == ITEM_BREAK || it.kind == ITEM_BIDI) {
				ifc.adv[it.start] = 0.0f;
			}
		}
		for (int i = 0; i < n; i++) {
			if (ifc.flags[i] & F_NL) {
				ifc.adv[i] = 0.0f;
			}
		}
		// Soft hyphens (hyphens: manual and auto): invisible, a break opportunity, and a hyphen when a line ends there. With
		// `hyphens: none` they are not even a break opportunity. `auto` adds the break opportunities the language's dictionary finds in
		// words, each with the same hyphen.
		ifc.hyph.resize(n + 1);
		ifc.hyph_kern.resize(n + 1);
		ifc.virt.clear();
		ifc.rest_points.clear();
		for (int i = 0; i <= n; i++) {
			ifc.hyph[i] = 0.0f;
			ifc.hyph_kern[i] = 0.0f;
		}
		for (const Item &it : ifc.items) {
			if (it.kind != ITEM_TEXT) {
				continue;
			}
			const ComputedStyle &hs = istyle(it);
			FontMetricsPx hfm;
			bool have_font = false;
			float hyphen_w = 0.0f;
			HashMap<char32_t, float> lone_advance; // letter -> its advance shaped alone: the font, size and features are this item's, so it is the same at every break
			auto hyphen_width = [&]() {
				if (!have_font) {
					hfm = ctx.font_metrics(hs);
					have_font = true;
					if (hfm.font.is_valid()) {
						// Shaped like the text, so its advance is fractional as the text's are (get_string_size rounds up to whole pixels).
						const RID hs_shaped = ts->create_shaped_text();
						ts->shaped_text_add_string(hs_shaped, hyphen_text(hs, hfm.font), hfm.font->get_rids(), hfm.size, parse_features(hs), String(hs.lang).replace("_", "-"));
						const Glyph *hg = ts->shaped_text_get_glyphs(hs_shaped);
						const int hgc = ts->shaped_text_get_glyph_count(hs_shaped);
						for (int gi = 0; gi < hgc; gi++) {
							hyphen_w += hg[gi].advance * hg[gi].repeat;
						}
						hyphen_w *= Math::floor(hs.font_size * 64.0f + 0.0001f) / 64.0f / (float)hfm.size;
						ts->free_rid(hs_shaped);
					}
				}
				return hyphen_w;
			};
			// What the letter before a dictionary break is wider by when it ends the line: shaped alone it has no kerning with the letter after it,
			// as Chrome's line end (it reshapes the word's part before the break) has none.
			auto break_kern = [&](int p_o) {
				if (!have_font || !hfm.font.is_valid() || hs.letter_spacing != 0.0f || p_o < 1 || !ifc.gend[p_o - 1] || !ifc.gend[p_o]) {
					return 0.0f;
				}
				const char32_t letter = ifc.text[p_o - 1];
				float alone = 0.0f;
				if (const float *known = lone_advance.getptr(letter)) {
					alone = *known;
				} else {
					Hyphenation::stats().kern_shapings++;
					const RID one = ts->create_shaped_text();
					ts->shaped_text_add_string(one, ifc.text.substr(p_o - 1, 1), hfm.font->get_rids(), hfm.size, parse_features(hs), String(hs.lang).replace("_", "-"));
					const Glyph *g = ts->shaped_text_get_glyphs(one);
					const int glyph_count = ts->shaped_text_get_glyph_count(one);
					for (int gi = 0; gi < glyph_count; gi++) {
						alone += g[gi].advance * g[gi].repeat;
					}
					ts->free_rid(one);
					alone *= Math::floor(hs.font_size * 64.0f + 0.0001f) / 64.0f / (float)hfm.size;
					lone_advance[letter] = alone;
				}
				const float kern = alone - ifc.adv[p_o - 1];
				return Math::abs(kern) < 1.5f ? kern : 0.0f;
			};
			for (int i = it.start; i < it.end && i < n; i++) {
				if (ifc.text[i] != 0x00AD) {
					continue;
				}
				ifc.adv[i] = 0.0f;
				if (hs.hyphens == 0) {
					ifc.brk[i + 1] = 0;
					continue;
				}
				ifc.hyph[i] = hyphen_width();
			}
			if (hs.hyphens == 2 && !hs.lang.is_empty() && Hyphenation::has_dictionary(String(hs.lang)) && hyphen_width() > 0.0f) {
				HyphenationLimits limits;
				limits.word = hs.hyphenate_limit_word;
				limits.before = hs.hyphenate_limit_before;
				limits.after = hs.hyphenate_limit_after;
				const String language = String(hs.lang);
				LocalVector<int> points;
				int run_start = it.start;
				for (int o = it.start + 1; o <= it.end && o <= n; o++) {
					if (o != it.end && !ifc.brk[o]) {
						continue;
					}
					points.clear();
					Hyphenation::hyphenate_run(language, ifc.text, run_start, o, limits, points);
					for (int p : points) {
						if (p <= run_start || p >= o || ifc.brk[p]) {
							continue;
						}
						if (ifc.virt.is_empty()) {
							ifc.virt.resize(n + 1);
							for (int i = 0; i <= n; i++) {
								ifc.virt[i] = 0;
							}
						}
						ifc.brk[p] = 1;
						ifc.virt[p] = 1;
						ifc.hyph[p - 1] = hyphen_width();
						ifc.hyph_kern[p - 1] = break_kern(p);
					}
					// The rest of the word after each of its breaks, hyphenated on its own (and the rest of that after its breaks).
					LocalVector<int> starts;
					for (int p : points) {
						if (p > run_start && p < o) {
							starts.push_back(p);
						}
					}
					for (uint32_t si = 0; si < starts.size(); si++) {
						const int p = starts[si];
						if (ifc.rest_points.has(p)) {
							continue;
						}
						Ifc::RestPoints rest;
						rest.end = o;
						LocalVector<int> found;
						Hyphenation::hyphenate_run(language, ifc.text, p, o, limits, found);
						for (int q : found) {
							if (q <= p || q >= o) {
								continue;
							}
							rest.points.push_back(q);
							if (!ifc.virt[q] && !ifc.brk[q]) {
								ifc.virt[q] = 2;
								ifc.hyph[q - 1] = hyphen_width();
								ifc.hyph_kern[q - 1] = break_kern(q);
							}
							starts.push_back(q);
						}
						ifc.rest_points[p] = rest;
					}
					run_start = o;
				}
			}
		}
		// Chrome does not hyphenate the last word of a paragraph unless it is the first on its line (or the only word): the line before
		// it is cut short at its space instead. Keep where that word starts.
		ifc.last_word_start = -1;
		if (!ifc.virt.is_empty()) {
			int end = n;
			while (end > 0 && (ifc.text[end - 1] == ' ' || ifc.text[end - 1] == '\t' || ifc.text[end - 1] == '\n')) {
				end--;
			}
			int ws = end;
			while (ws > 0 && !(ifc.brk[ws] && !ifc.virt[ws]) && ws > 0) {
				ws--;
			}
			bool text_before = false;
			for (int i = 0; i < ws && !text_before; i++) {
				text_before = !(ifc.text[i] == ' ' || ifc.text[i] == '\t' || ifc.text[i] == '\n');
			}
			if (ws < end && text_before) {
				ifc.last_word_start = ws;
			}
		}
	}

	void compute_cumulative() {
		const int n = ifc.text.length();
		ifc.start_edge.resize(n + 2);
		ifc.end_edge.resize(n + 2);
		for (int i = 0; i < n + 2; i++) {
			ifc.start_edge[i] = 0.0f;
			ifc.end_edge[i] = 0.0f;
		}
		for (const Item &it : ifc.items) {
			if (it.kind == ITEM_OPEN) {
				ifc.start_edge[it.start] += it.edge;
			} else if (it.kind == ITEM_CLOSE) {
				ifc.end_edge[it.start] += it.edge;
			}
		}
		ifc.clone_start.clear();
		for (const Item &it : ifc.items) {
			if (it.kind != ITEM_OPEN || !it.clone) {
				continue;
			}
			// Its matching close is the next CLOSE of the same box after it.
			int close_at = -1;
			for (const Item &c : ifc.items) {
				if (c.kind == ITEM_CLOSE && c.box == it.box && &c > &it) {
					close_at = c.start;
					break;
				}
			}
			if (close_at < 0) {
				continue;
			}
			if (ifc.clone_start.is_empty()) {
				ifc.clone_start.resize(n + 1);
				for (int i = 0; i <= n; i++) {
					ifc.clone_start[i] = 0.0f;
				}
			}
			for (int x = it.start + 1; x < close_at && x <= n; x++) {
				ifc.clone_start[x] += it.edge;
			}
		}
		ifc.cum.resize(n + 1);
		ifc.cum[0] = 0.0f;
		for (int i = 0; i < n; i++) {
			ifc.cum[i + 1] = ifc.cum[i] + ifc.start_edge[i] + ifc.adv[i] + ifc.end_edge[i + 1];
		}
	}

	bool build(float p_content_width, float p_content_height = -1.0f) {
		text_work().ifc_builds++;
		ifc.cb_width = p_content_width;
		ifc.cb_height = p_content_height;
		ifc.rtl = ctx.st(ifc.root).direction == DIRECTION_RTL;
		const ComputedStyle &rs = ctx.st(ifc.root);
		ifc.frame = ctx.b(ifc.root).frame;
		ifc.vertical = frame_vertical(ifc.frame);
		ifc.upright_ok = ifc.vertical && (rs.writing_mode == WRITING_MODE_VERTICAL_RL || rs.writing_mode == WRITING_MODE_VERTICAL_LR);
		ifc.central = ifc.upright_ok && rs.text_orientation != TEXT_ORIENTATION_SIDEWAYS;
		ifc.at_line_start = true;
		(void)rs;
		String root_open, root_close;
		bidi_controls(rs, true, root_open, root_close);
		ifc.plaintext = rs.unicode_bidi == UNICODE_BIDI_PLAINTEXT;
		add_bidi_items(ifc.root, root_open);
		collect(ifc.root);
		add_bidi_items(ifc.root, root_close);
		if (ifc.plaintext || ifc.rtl) {
			ifc.has_bidi = true;
		}
		if (!ifc.has_bidi) {
			for (int i = 0; i < ifc.text.length(); i++) {
				if (is_rtl_character(ifc.text[i])) {
					ifc.has_bidi = true;
					break;
				}
			}
		}
		shape();
		compute_cumulative();
		return true;
	}
};

// Width of [s, e) minus the trailing spaces that disappear or hang at the line end.
float trim_width(const Ifc &p_ifc, int p_s, int p_e) {
	float w = 0.0f;
	for (int i = p_e - 1; i >= p_s; i--) {
		if (p_ifc.flags[i] & (F_TRIM | F_HANG | F_NL)) {
			w += p_ifc.adv[i];
		} else {
			break;
		}
	}
	return w;
}

// p_reshape: a line that ends at a dictionary break is shaped apart from the rest of its word (min-content sizing keeps the whole word's shaping).
float line_width(const Ifc &p_ifc, int p_s, int p_e, bool p_reshape = true) {
	// A line that ends at a soft hyphen shows a hyphen there.
	float hyphen = (p_e > p_s && p_e - 1 < (int)p_ifc.hyph.size()) ? p_ifc.hyph[p_e - 1] : 0.0f;
	if (p_reshape && hyphen > 0.0f && p_e - 1 < (int)p_ifc.hyph_kern.size()) {
		hyphen += p_ifc.hyph_kern[p_e - 1];
	}
	// The edges every cloned box open at the line's start and end repeats.
	// (Blink takes only the edge a cloned box repeats at the start into the fit; the one it repeats at the end may overflow.)
	const float cloned = p_ifc.clone_start.is_empty() ? 0.0f : p_ifc.clone_start[p_s];
	return p_ifc.cum[p_e] - p_ifc.cum[p_s] - trim_width(p_ifc, p_s, p_e) + hyphen + cloned;
}

bool allowed_break(const Ifc &p_ifc, int p_o) {
	uint8_t f = p_ifc.flags[p_o - 1];
	if (f & F_NOWRAP) {
		return false;
	}
	if (p_ifc.brk[p_o]) {
		return true;
	}
	if ((f & F_BREAKALL) && p_ifc.gend[p_o]) {
		return true;
	}
	return false;
}

// Greedy line breaking (CSS Text 3 section 5): the end offset of the line starting at p_s.
int find_line_end(const Ifc &p_ifc, int p_s, float p_avail) {
	const int n = p_ifc.text.length();
	const float eps = 1.0f / 64.0f;
	int best = -1;
	// A line that starts where the dictionary broke a word hyphenates the rest of that word by the rest's own breaks.
	const Ifc::RestPoints *rest = p_ifc.rest_points.is_empty() ? nullptr : p_ifc.rest_points.getptr(p_s);
	for (int o = p_s + 1; o <= n; o++) {
		bool hard = (p_ifc.flags[o - 1] & F_NL) != 0;
		bool opp = o == n || hard || allowed_break(p_ifc, o);
		if (rest && o < rest->end && o < (int)p_ifc.virt.size() && !hard) {
			const bool in_rest = rest->points.find(o) >= 0;
			if (p_ifc.virt[o] == 2) {
				opp = in_rest;
			} else if (p_ifc.virt[o] == 1) {
				opp = in_rest;
			}
		} else if (o < n && o < (int)p_ifc.virt.size() && p_ifc.virt[o] == 2) {
			opp = false; // a break only the rest of a word has
		}
		if (!opp) {
			continue;
		}
		if (o < n && p_ifc.last_word_start > p_s && o > p_ifc.last_word_start && o < (int)p_ifc.virt.size() && p_ifc.virt[o]) {
			continue; // the last word is hyphenated only when the line starts in it
		}
		float w = line_width(p_ifc, p_s, o);
		if (w <= p_avail + eps) {
			best = o;
			if (hard || o == n) {
				return o;
			}
			continue;
		}
		if (best > p_s) {
			return best;
		}
		// Nothing fits: break inside the word when overflow-wrap allows, else let it overflow.
		if (p_ifc.flags[o - 1] & F_EMERGENCY) {
			int g_best = -1;
			int g_first = -1;
			for (int g = p_s + 1; g < o; g++) {
				if (!p_ifc.gend[g]) {
					continue;
				}
				if (g_first < 0) {
					g_first = g;
				}
				if (line_width(p_ifc, p_s, g) <= p_avail + eps) {
					g_best = g;
				} else {
					break;
				}
			}
			if (g_best > p_s) {
				return g_best;
			}
			if (g_first > p_s) {
				return g_first;
			}
		}
		return o;
	}
	return n;
}

// Blink's ScoreLineBreaker (text-wrap: pretty and balance), after Android's high-quality line breaker: every break opportunity of the
// window is a candidate, a line costs the square of its slack (nothing for the last line unless balanced, where it counts too), a
// break at a hyphen costs a penalty, and a break before the last word (a typographic orphan) a very large one. The best way of
// breaking the window into as many lines as the greedy breaker made is taken.
struct ScoreCandidate {
	int offset = 0;
	float pos_no_break = 0.0f; // where the next line starts when the line breaks here (after the spaces)
	float pos_if_break = 0.0f; // where this line ends when it breaks here (before the spaces, plus the hyphen)
	float penalty = 0.0f;
	bool hyphenated = false;
};

// p_from..the end of the text is the window (a paragraph, or the part of one after a forced break); p_lines is how many lines the
// greedy breaker made of it. r_ends gets the offset each line of the optimal breaking ends at. False: keep the greedy lines.
bool score_line_breaks(const Ifc &p_ifc, int p_from, int p_to, int p_lines, float p_avail, float p_indent, float p_font_size, bool p_balanced, bool p_justified, LocalVector<int> &r_ends) {
	const float eps = 1.0f / 64.0f;
	const float hyphen_penalty = p_justified ? p_avail * p_font_size * 0.5f : p_avail * p_font_size * 2.0f;
	const float line_penalty = p_justified ? 0.0f : hyphen_penalty * 2.0f;
	LocalVector<ScoreCandidate> cands;
	{
		ScoreCandidate first;
		first.offset = p_from;
		cands.push_back(first);
	}
	const float origin = p_ifc.cum[p_from];
	for (int o = p_from + 1; o <= p_to; o++) {
		const bool hard = (p_ifc.flags[o - 1] & F_NL) != 0;
		if (!(o == p_to || hard || allowed_break(p_ifc, o))) {
			continue;
		}
		ScoreCandidate c;
		c.offset = o;
		c.pos_no_break = p_ifc.cum[o] - origin;
		float hyphen = o - 1 < (int)p_ifc.hyph.size() ? p_ifc.hyph[o - 1] : 0.0f;
		if (hyphen > 0.0f && o - 1 < (int)p_ifc.hyph_kern.size()) {
			hyphen += p_ifc.hyph_kern[o - 1];
		}
		c.pos_if_break = c.pos_no_break - trim_width(p_ifc, p_from, o) + hyphen;
		c.hyphenated = hyphen > 0.0f && o < p_to;
		c.penalty = c.hyphenated ? hyphen_penalty : 0.0f;
		cands.push_back(c);
	}
	// The first and the last entry are sentinels; with fewer than three break opportunities between them there is nothing to choose.
	if (cands.size() < 5) {
		return false;
	}
	if (cands.size() >= 4) {
		// Typographic orphans: breaking before the last word (and before the hyphenated pieces of it) is very expensive.
		for (int i = (int)cands.size() - 2; i >= 0; i--) {
			cands[i].penalty += 10000.0f;
			if (!cands[i].hyphenated) {
				break;
			}
		}
	}
	const float overfull = 1e12f;
	auto available_to_fit = [&](int p_line) {
		return MAX(0.0f, p_avail - (p_line == 0 ? p_indent : 0.0f)) + eps;
	};
	struct Score {
		float score = 0.0f;
		int prev = 0;
		int line = 0;
	};
	LocalVector<Score> scores;
	scores.push_back(Score());
	int active = 0;
	for (int end = 1; end < (int)cands.size(); end++) {
		const ScoreCandidate &ec = cands[end];
		const bool is_last = end == (int)cands.size() - 1;
		float best = Math::INF;
		int best_prev = 0;
		int last_line = scores[active].line;
		float available = available_to_fit(last_line);
		float start_edge = ec.pos_if_break - available;
		float best_hope = 0.0f;
		for (int start = active; start < end; start++) {
			const Score &ss = scores[start];
			if (ss.line != last_line) {
				last_line = ss.line;
				const float na = available_to_fit(last_line);
				if (na != available) {
					available = na;
					start_edge = ec.pos_if_break - available;
					best_hope = 0.0f;
				}
			}
			if (ss.score + best_hope >= best) {
				continue;
			}
			const float delta = cands[start].pos_no_break - start_edge;
			float width_score = 0.0f;
			float additional = 0.0f;
			if ((is_last || !p_justified) && delta < 0.0f) {
				width_score = overfull;
			} else if (is_last && !p_balanced) {
				additional = 4.0f * cands[start].penalty; // a hyphen on the last line (or a break before its single word) is worse
			} else if (delta < 0.0f) {
				width_score = overfull;
			} else {
				width_score = delta * delta;
			}
			if (delta < 0.0f) {
				active = start + 1;
			} else {
				best_hope = width_score;
			}
			const float score = ss.score + width_score + additional;
			if (score <= best) {
				best = score;
				best_prev = start;
			}
		}
		Score sc;
		sc.score = best + ec.penalty + line_penalty;
		sc.prev = best_prev;
		sc.line = scores[best_prev].line + 1;
		scores.push_back(sc);
	}
	r_ends.clear();
	for (int i = (int)scores.size() - 1; i > 0; i = scores[i].prev) {
		r_ends.push_back(cands[i].offset);
	}
	for (int a = 0, b2 = (int)r_ends.size() - 1; a < b2; a++, b2--) {
		SWAP(r_ends[a], r_ends[b2]);
	}
	if ((int)r_ends.size() != p_lines || r_ends.is_empty() || r_ends[r_ends.size() - 1] != p_to) {
		r_ends.clear();
		return false;
	}
	return true;
}

// min-content: the widest chunk between break opportunities (an atomic inline counts at the width the paragraph was built with).
float ifc_min_width(const Ifc &p_ifc) {
	const int n = p_ifc.text.length();
	float widest = 0.0f;
	int s = 0;
	for (int o = 1; o <= n; o++) {
		const bool hard = (p_ifc.flags[o - 1] & F_NL) != 0;
		const bool anywhere = (p_ifc.flags[o - 1] & F_ANYWHERE) && p_ifc.gend[o];
		if (o == n || hard || anywhere || allowed_break(p_ifc, o)) {
			widest = MAX(widest, line_width(p_ifc, s, o, false));
			s = o;
		}
	}
	return widest;
}

// Whether the text is one run with no more to it than its glyphs: what sits around it in the formatting context is the edges of the
// inline boxes it is in. Then its line depends on the text through its widths alone. Returns the index of its item, or -1.
int simple_text_item(const Ifc &p_ifc) {
	const int n = p_ifc.text.length();
	if (n == 0 || p_ifc.plan || p_ifc.has_bidi || p_ifc.rtl || p_ifc.vertical || p_ifc.frame != 0 || !p_ifc.used_fonts.is_empty() || !p_ifc.virt.is_empty() || !p_ifc.clone_start.is_empty()) {
		return -1;
	}
	int at = -1;
	for (int i = 0; i < (int)p_ifc.items.size(); i++) {
		const Item &it = p_ifc.items[i];
		if (it.kind == ITEM_TEXT && at < 0 && !it.style && !it.combine && it.start == 0 && it.end == n) {
			at = i;
		} else if (it.kind != ITEM_OPEN && it.kind != ITEM_CLOSE) {
			return -1;
		}
	}
	if (at < 0 || is_css_space(p_ifc.text[0]) || is_css_space(p_ifc.text[n - 1])) {
		return -1; // (spaces at the ends are trimmed, hang or make fragments of their own)
	}
	for (int i = 0; i < n; i++) {
		if ((p_ifc.flags[i] & F_NL) || p_ifc.text[i] == 0x00AD) {
			return -1;
		}
	}
	return at;
}

// The shaped text of a line that is the whole paragraph: the paragraph itself, held once more, in place of a copy. The painter sets
// letter and word spacing on what it draws, so a text with either gets a copy (nobody may change a shared paragraph).
RID whole_line_text(TextServer *p_ts, const Ifc &p_ifc, const ComputedStyle &p_style) {
	if (!p_ifc.has_bidi && p_style.letter_spacing == 0.0f && p_style.inherited_text().word_spacing == 0.0f && paragraph_cache_hold(p_ifc.para)) {
		return p_ifc.para;
	}
	return p_ts->shaped_text_substr(p_ifc.para, 0, p_ifc.text.length());
}

float text_advance(const Ifc &p_ifc) {
	float w = 0.0f;
	for (int i = 0; i < p_ifc.text.length(); i++) {
		w += p_ifc.adv[i];
	}
	return w;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------

// What white space between words collapses to. A text with some at its ends keeps one there, which is then not the text the box had
// (what becomes of those depends on what is around it).
static String collapse_inner_spaces(const String &p_text) {
	const int n = p_text.length();
	const char32_t *c = p_text.ptr();
	String out;
	out.resize_uninitialized(n + 1);
	char32_t *w = out.ptrw();
	int length = 0;
	for (int i = 0; i < n; i++) {
		if (!is_css_space(c[i])) {
			w[length++] = c[i];
		} else if (length == 0 || w[length - 1] != ' ') {
			w[length++] = ' ';
		}
	}
	w[length] = 0;
	out.resize_uninitialized(length + 1);
	return out;
}

bool FlowCtx::patch_text(BoxId p_text) {
	const Box &tb = b(p_text);
	if (tb.type != BOX_TEXT || tb.text_fragments.size() != 1 || tb.text_fragments[0].line_max < 0.0f || tb.pseudo != PSEUDO_ELEMENT_NONE || !tb.style) {
		return false;
	}
	BoxId root = tb.parent;
	while (root != INVALID_BOX && b(root).type == BOX_INLINE) {
		root = b(root).parent;
	}
	if (root == INVALID_BOX || b(root).lines.size() != 1 || !b(root).paragraph.is_valid() || !b(root).style) {
		return false;
	}
	if (!tree.paragraph_keeps.is_empty()) {
		tree.paragraph_keeps.erase(root); // (the text changes in place: what the paragraph was made of is no longer so)
	}
	Ref<TextServer> ts = TextServerManager::get_singleton()->get_primary_interface();
	if (ts.is_null()) {
		return false;
	}
	const String old_text = tb.text;
	if (tb.style->text_transform == TEXT_TRANSFORM_NONE && tb.text_fragments[0].shaped == b(root).paragraph) {
		// Other digits in the same places: every width stays.
		String text = dom.get_display_text(tb.node);
		if (text.length() != old_text.length() && tb.style->white_space_collapse == WS_COLLAPSE) {
			text = collapse_inner_spaces(text);
		}
		if (!dom.is_display_paragraph(tb.node) && paragraph_cache_set_digits(b(root).paragraph, text)) {
			// A copy this box made with the first change, which nobody else holds: the new digits are written into it.
			b(p_text).text = text;
			tree.damage.mark_subtree(root);
			tree.text_patches++;
			return true;
		}
		const RID made = dom.is_display_paragraph(tb.node) ? RID() : paragraph_cache_with_digits(b(root).paragraph, text);
		if (made.is_valid() && paragraph_cache_hold(made)) {
			paragraph_cache_release(b(root).paragraph);
			paragraph_cache_release(tb.text_fragments[0].shaped);
			b(p_text).text = text;
			b(p_text).text_fragments.write[0].shaped = made;
			b(root).paragraph = made;
			tree.damage.mark_subtree(root);
			tree.text_patches++;
			return true;
		}
	}
	IfcLease ifc_lease(eng);
	Ifc &ifc = *ifc_lease.ifc;
	ifc.root = root;
	InlineBuilder builder(*this, ifc, BUILD_MIN);
	builder.build(b(root).content_rect().size.x);
	const TextFragment &old = b(p_text).text_fragments[0];
	const int item = simple_text_item(ifc);
	const float eps = 1.0f / 4096.0f;
	if (item < 0 || ifc.items[item].box != p_text || !ifc.para.is_valid() || dom.is_display_paragraph(b(p_text).node) ||
			Math::abs(line_width(ifc, 0, ifc.text.length()) - old.line_max) > eps || Math::abs(ifc_min_width(ifc) - old.line_min) > eps || ceil_lu(text_advance(ifc)) != old.rect.size.x) {
		paragraph_cache_release(ifc.para);
		b(p_text).text = old_text;
		return false;
	}
	TextFragment &f = b(p_text).text_fragments.write[0];
	if (f.shaped.is_valid()) {
		paragraph_cache_release(f.shaped);
	}
	f.shaped = whole_line_text(ts.ptr(), ifc, *b(p_text).style);
	f.text_end = ifc.text.length();
	paragraph_cache_release(b(root).paragraph);
	b(root).paragraph = ifc.para;
	tree.damage.mark_subtree(root);
	tree.text_patches++;
	return true;
}

void FlowCtx::free_ifc_results(BoxId p_root) {
	Ref<TextServer> ts = TextServerManager::get_singleton()->get_primary_interface();
	LocalVector<BoxId> stack;
	stack.push_back(p_root);
	while (!stack.is_empty()) {
		BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		Box &bx = b(id);
		for (int i = 0; i < bx.text_fragments.size(); i++) {
			if (bx.text_fragments[i].shaped.is_valid() && ts.is_valid()) {
				paragraph_cache_release(bx.text_fragments[i].shaped);
			}
		}
		bx.text_fragments.clear();
		bx.hidden_text.clear();
		bx.inline_fragments.clear();
		bx.first_line_style = nullptr;
		if (id == p_root) {
			bx.lines.clear();
			paragraph_cache_release(bx.paragraph);
			bx.paragraph = RID();
		} else {
			// A box the layout leaves without a place (collapsed white space, an empty inline) keeps the rectangle it has: in a
			// layout from scratch that is none, and a layout of an old tree must not keep the last one's.
			bx.border_rect = Rect2();
		}
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = b(c).next_sibling) {
			if (b(c).type == BOX_TEXT || b(c).type == BOX_INLINE) {
				stack.push_back(c);
			} else if (is_out_of_flow(c)) {
				b(c).border_rect = Rect2(); // the static position of an out-of-flow box is where the line leaves it
			}
		}
	}
}

void FlowCtx::inline_intrinsic(BoxId p_root, float &r_min, float &r_max) {
	layout_work().inline_intrinsics++;
	r_min = 0.0f;
	r_max = 0.0f;
	Ref<TextServer> ts = TextServerManager::get_singleton()->get_primary_interface();
	if (ts.is_null()) {
		return;
	}
	// Both sizes come from one paragraph; atomic inlines contribute their max-content width to the max side and their
	// min-content width to the min side, so the paragraph is built with the min contributions and the atomics' max widths
	// are swapped in below.
	IfcLease ifc_lease(eng);
	Ifc &ifc = *ifc_lease.ifc;
	ifc.root = p_root;
	{
		// Build twice only when atomic inlines exist.
		InlineBuilder bmin(*this, ifc, BUILD_MIN);
		bmin.build(0.0f);
	}
	bool has_atomic = false;
	for (const Item &it : ifc.items) {
		if (it.kind == ITEM_ATOMIC) {
			has_atomic = true;
			break;
		}
	}
	const int n = ifc.text.length();
	const ComputedStyle &rs = st(p_root);
	float indent = rs.inherited_text().text_indent.kind == Length::FIXED && b(p_root).ruby == 0 ? (rs.inherited_text().text_indent.has_percent() ? 0.0f : rs.inherited_text().text_indent.px) : 0.0f;

	// ---- min-content: the widest chunk between break opportunities.
	// (Atomics' own widths are already min contributions in this build; edges of empty spans at the very end.)
	r_min = ifc_min_width(ifc);
	if (has_atomic) {
		IfcLease ifc_max_lease(eng);
		Ifc &ifc_max = *ifc_max_lease.ifc;
		ifc_max.root = p_root;
		InlineBuilder bmax(*this, ifc_max, BUILD_MAX);
		bmax.build(0.0f);
		// max-content: the widest forced-break-separated segment.
		float widest = 0.0f;
		int s = 0;
		const int nm = ifc_max.text.length();
		for (int o = 1; o <= nm; o++) {
			if (o == nm || (ifc_max.flags[o - 1] & F_NL)) {
				widest = MAX(widest, line_width(ifc_max, s, o));
				s = o;
			}
		}
		r_max = widest + indent;
		paragraph_cache_release(ifc_max.para);
	} else {
		float widest = 0.0f;
		int s = 0;
		for (int o = 1; o <= n; o++) {
			if (o == n || (ifc.flags[o - 1] & F_NL)) {
				widest = MAX(widest, line_width(ifc, s, o));
				s = o;
			}
		}
		r_max = widest + indent;
	}
	paragraph_cache_release(ifc.para);
	// Collapsed whitespace left the min/max sizes of text-less boxes at their edges only.
	r_min = MAX(0.0f, r_min);
	r_max = MAX(r_min, r_max);
	// Items were measured against Box::text of the text boxes: restore nothing (text is rebuilt by layout_inline()).
}

float LayoutEngine::inline_min_content(BoxId p_ifc_root) {
	FlowCtx ctx(*this);
	float mn, mx;
	ctx.inline_intrinsic(p_ifc_root, mn, mx);
	return mn;
}

float LayoutEngine::inline_max_content(BoxId p_ifc_root) {
	FlowCtx ctx(*this);
	float mn, mx;
	ctx.inline_intrinsic(p_ifc_root, mn, mx);
	return mx;
}

// ---------------------------------------------------------------------------------------------------------------------
// Layout of the lines

namespace {

enum PieceKind : uint8_t {
	PK_TEXT,
	PK_ATOMIC,
	PK_OPEN,
	PK_CLOSE,
	PK_OOF,
	PK_BREAK,
};

struct Piece {
	PieceKind kind = PK_TEXT;
	BoxId box = INVALID_BOX;
	int item = -1;
	int lo = 0; // paragraph offsets (TEXT)
	int hi = 0;
	float x = 0.0f; // logical position from the line's start edge
	float w = 0.0f;
	float extra = 0.0f; // justification added to the width
	bool ellipsis = false;
	bool ell_leading = false; // the ellipsis goes before this piece's text on screen (a right-to-left line is cut at its left)
	bool seg_rtl = false; // TEXT of a visually reordered line: its glyphs run right to left
	float full_w = 0.0f; // ELLIPSIS: the width the piece had before it was cut (Chrome's dump also reports that)
	float hyphen_w = 0.0f; // TEXT ending in a soft hyphen at the end of a line: the width of the hyphen drawn there (included in w)
	int tail_hi = 0; // TEXT reaching the line's content end: the hanging spaces and forced break after it, up to here
	bool synthetic = false; // OPEN/CLOSE of box-decoration-break: clone: the edge a box repeats on a line it only continues on or only starts
	bool line_start = false; // TEXT starting a line
	float oh_start = 0.0f; // a ruby column: how far its annotation reaches over the text before it and after it (ruby-overhang)
	float oh_end = 0.0f;
	bool last_line = false; // TEXT on the last line of the paragraph
	bool tail_only = false; // TEXT with no characters of its own on the line, only the preserved spaces that hang after an atomic inline
	bool hidden = false; // text-overflow: ellipsis cut the line before this piece: it keeps its natural place beyond the ellipsis, takes no room on the line and is never drawn
	int cut_lo = 0; // TEXT cut by an ellipsis: where the piece began and ended before the cut
	int cut_hi = 0;
};

struct LineFragmentRec {
	BoxId box;
	float x0; // logical (physical when the line was reordered visually)
	float x1;
	bool first;
	bool last;
	bool left_edge = false; // visually reordered lines: the box's own margin box edge is at the fragment's left / right
	bool right_edge = false;
};

struct AlignedBox {
	float height;
	uint8_t kind;
	BoxId box;
	int piece;
};

struct OpenRec {
	BoxId box;
	float x0;
	bool first;
};

} // namespace

// What laying out a paragraph and its lines makes room for: the lists and tables each of them fills, cleared where each one starts (task 707, TXT-16).
struct LineScratch {
	LocalVector<BoxId> open_stack;
	LocalVector<int> keep_ends;
	LocalVector<int> float_items;
	HashMap<BoxId, Rect2> inline_union;
	HashMap<BoxId, Rect2> text_union;
	LocalVector<Piece> pieces;
	LocalVector<BoxId> line_open_at_start;
	LocalVector<BoxId> active;
	LocalVector<BoxId> quirk_text;
	LocalVector<AlignedBox> aligned;
	LocalVector<float> atomic_shift;
	LocalVector<LineFragmentRec> frag_recs;
	LocalVector<OpenRec> open_recs;
	bool oversized() const { return pieces.get_capacity() > 4096 || open_stack.get_capacity() > 4096 || float_items.get_capacity() > 4096; }
};

InlineScratch::~InlineScratch() {
	for (Ifc *i : ifcs) {
		memdelete(i);
	}
	for (LineScratch *l : lines) {
		memdelete(l);
	}
}

void inline_scratch_free(InlineScratch *p_scratch) {
	if (p_scratch) {
		memdelete(p_scratch);
	}
}

InlineScratch &LayoutEngine::inline_scratch_get() {
	if (!inline_scratch) {
		inline_scratch = memnew(InlineScratch);
	}
	return *inline_scratch;
}

namespace {

// A LineScratch for as long as the lease lives.
struct LineLease {
	InlineScratch &pool;
	LineScratch *scratch = nullptr;
	explicit LineLease(LayoutEngine &p_eng) :
			pool(p_eng.inline_scratch_get()) {
		if (pool.line_depth == pool.lines.size()) {
			pool.lines.push_back(memnew(LineScratch));
		}
		scratch = pool.lines[pool.line_depth++];
	}
	~LineLease() {
		pool.line_depth--;
		if (scratch->oversized()) {
			*scratch = LineScratch();
		}
	}
};

} // namespace

// The styles of the boxes of an inline formatting context on its first line, when ::first-line rules reach it. The root takes the
// declared properties of the ::first-line styles (the outermost block's first, the root's own last); a text or inline box takes
// those it inherits from the root unchanged, so a span that sets its own colour keeps it.
static void build_first_line_plan(FlowCtx &p_ctx, BoxId p_root, FirstLinePlan &r_plan) {
	LocalVector<FlowCtx::FirstLineSource> sources;
	p_ctx.first_line_sources(p_root, sources);
	if (sources.is_empty()) {
		return;
	}
	const ComputedStyle &root_style = p_ctx.st(p_root);
	// The styles of this block's first line are the ones its last layout made, written again (a block whose text changes every frame
	// would otherwise add a copy of each to the tree at every layout, and the tree frees them only when it is cleared).
	const NodeId root_node = p_ctx.tree.boxes[p_root].node;
	LocalVector<ComputedStyle *> &slots = p_ctx.tree.first_line_styles[root_node != INVALID_NODE ? (uint64_t)root_node : ((uint64_t)1 << 40) | (uint64_t)p_root];
	uint32_t next_slot = 0;
	auto slot = [&]() {
		if (next_slot == slots.size()) {
			ComputedStyle *made = memnew(ComputedStyle);
			p_ctx.tree.anonymous_styles.push_back(made);
			slots.push_back(made);
			text_work().first_line_style_copies++;
		}
		return slots[next_slot++];
	};
	ComputedStyle *root_fl = slot();
	*root_fl = root_style;
	for (const FlowCtx::FirstLineSource &src : sources) {
		for (uint16_t prop : *src.declared) {
			css_copy_property((CssProp)prop, *src.style, *root_fl);
		}
	}
	r_plan.styles[p_root] = root_fl;
	for (const FlowCtx::FirstLineSource &src : sources) {
		for (uint16_t prop : *src.declared) {
			if (prop == CSS_PROP_TEXT_TRANSFORM) {
				r_plan.transform = src.style->text_transform;
			}
		}
	}
	{
		// The background is painted behind the first line as a whole, as an inline box around it would: a style of its own that holds
		// only what the ::first-line rules declared, because the block's own background is not the first line's.
		bool any = false;
		for (const FlowCtx::FirstLineSource &src : sources) {
			for (uint16_t prop : *src.declared) {
				any = any || (prop >= CSS_PROP_BACKGROUND_COLOR && prop <= CSS_PROP_BACKGROUND_ATTACHMENT);
			}
		}
		if (any) {
			ComputedStyle *decor = slot();
			*decor = ComputedStyle();
			for (const FlowCtx::FirstLineSource &src : sources) {
				for (uint16_t prop : *src.declared) {
					if (prop >= CSS_PROP_BACKGROUND_COLOR && prop <= CSS_PROP_BACKGROUND_ATTACHMENT) {
						css_copy_property((CssProp)prop, *src.style, *decor);
					}
				}
			}
			if (decor->background_color.a > 0.0f || !decor->background_layers.is_empty()) {
				r_plan.decor = decor;
			}
		}
	}
	if (UpdateBudget::exceeded()) {
		return; // the root's own first line is all there is time for
	}
	HashMap<const ComputedStyle *, const ComputedStyle *> variants;
	LocalVector<BoxId> stack;
	for (BoxId c = p_ctx.b(p_root).first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
		stack.push_back(c);
	}
	while (!stack.is_empty()) {
		if (UpdateBudget::exceeded()) {
			return;
		}
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &bx = p_ctx.b(id);
		if (!bx.style || (bx.type != BOX_TEXT && bx.type != BOX_INLINE) || p_ctx.is_float(id) || p_ctx.is_out_of_flow(id)) {
			continue;
		}
		const ComputedStyle *variant = nullptr;
		if (bx.style == &root_style) {
			variant = root_fl; // text straight in the block shares its style
		} else if (const ComputedStyle *const *found = variants.getptr(bx.style)) {
			variant = *found;
		} else {
			ComputedStyle *copy = slot();
			*copy = *bx.style;
			for (const FlowCtx::FirstLineSource &src : sources) {
				for (uint16_t prop : *src.declared) {
					if (css_is_inherited((CssProp)prop) && css_styles_equal_property((CssProp)prop, *bx.style, root_style)) {
						css_copy_property((CssProp)prop, *root_fl, *copy);
					}
				}
			}
			variants[bx.style] = copy;
			variant = copy;
		}
		r_plan.styles[id] = variant;
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
			stack.push_back(c);
		}
	}
}

// ---- Keeping the lines of a paragraph when the width changes (task 707, TXT-7)
//
// A paragraph laid out again at another width usually breaks into the lines it had: a label that fits, a text that wraps at the same words.
// What differs then is where the lines sit, and only so for the width the box has and the way text-align places the line. layout_inline()
// makes a note of such a paragraph when it has laid it out (ParagraphKeep); the next layout builds the paragraph again (that is what says
// nothing it is made of has changed: ifc_signature()), breaks it again over the arrays it has (a pass over the text, nothing made) and, when
// every line ends where it ended, moves the lines and the fragments of the boxes in it instead of making them again.

namespace {

_FORCE_INLINE_ uint64_t mix_float(uint64_t p_hash, float p_value) {
	uint32_t bits = 0;
	memcpy(&bits, &p_value, sizeof(bits));
	return mix64(p_hash, bits);
}

template <typename T>
_FORCE_INLINE_ uint64_t mix_array(uint64_t p_hash, const LocalVector<T> &p_array) {
	if (p_array.is_empty()) {
		return mix64(p_hash, 0x5A5A);
	}
	const int bytes = (int)(p_array.size() * sizeof(T));
	return mix64(mix64(p_hash, ((uint64_t)hash_murmur3_buffer(p_array.ptr(), bytes, 0x9E3779B9u) << 32) | hash_murmur3_buffer(p_array.ptr(), bytes, 0x85EBCA6Bu)), (uint64_t)p_array.size());
}

// Everything a paragraph is made of that its lines and fragments are made from, apart from the width they are laid out at: the shaped text,
// every item (box, place, size of its edges) and the style of its box, and the advance and flags of every character.
uint64_t ifc_signature(FlowCtx &p_ctx, const Ifc &p_ifc) {
	uint64_t h = mix64(0x4B454550u, (uint64_t)p_ifc.text.length());
	h = mix64(h, p_ifc.text.hash64());
	h = mix64(h, (uint64_t)p_ifc.para.get_id());
	h = mix64(h, (uint64_t)(uintptr_t)&p_ctx.st(p_ifc.root));
	h = mix64(h, (uint64_t)(int64_t)p_ifc.last_word_start);
	for (const Item &it : p_ifc.items) {
		h = mix64(h, (uint64_t)it.kind | ((uint64_t)it.clone << 8) | ((uint64_t)it.combine << 9) | ((uint64_t)(uint32_t)it.box << 16));
		h = mix64(h, ((uint64_t)(uint32_t)it.start << 32) | (uint32_t)it.end);
		h = mix_float(h, it.edge);
		h = mix_float(h, it.w);
		h = mix_float(h, it.h);
		h = mix_float(h, it.asc);
		h = mix64(h, (uint64_t)(uintptr_t)it.style);
		h = mix64(h, (uint64_t)(uint32_t)it.box_offset);
		if (it.box != INVALID_BOX) {
			h = mix64(h, (uint64_t)(uintptr_t)p_ctx.b(it.box).style);
		}
	}
	h = mix_array(h, p_ifc.adv);
	h = mix_array(h, p_ifc.flags);
	h = mix_array(h, p_ifc.brk);
	h = mix_array(h, p_ifc.gend);
	h = mix_array(h, p_ifc.hyph);
	h = mix_array(h, p_ifc.hyph_kern);
	h = mix_array(h, p_ifc.clone_start);
	h = mix_array(h, p_ifc.virt);
	return h;
}

// Where text-align puts a line of p_used px in p_avail px, for a line that starts at the left (the horizontal, left-to-right lines a paragraph
// keeps its lines for); the same numbers as the alignment of the line loop.
float keep_align_offset(uint8_t p_align, float p_avail, float p_used) {
	switch ((TextAlign)p_align) {
		case TEXT_ALIGN_END:
		case TEXT_ALIGN_RIGHT:
		case TEXT_ALIGN_WEBKIT_RIGHT:
			return MAX(0.0f, p_avail - p_used);
		case TEXT_ALIGN_CENTER:
		case TEXT_ALIGN_WEBKIT_CENTER:
			return MAX(0.0f, floor_lu((p_avail - p_used) / 2.0f));
		default:
			return 0.0f;
	}
}

// The text-align a paragraph of one line is laid out with: the line is the last, so justification does not reach it.
_FORCE_INLINE_ uint8_t keep_effective_align(const ComputedStyle &p_style) {
	return p_style.text_align == TEXT_ALIGN_JUSTIFY ? TEXT_ALIGN_START : p_style.text_align;
}

// The width the line loop gives a line that no float is beside (what it works out from the band's two edges).
_FORCE_INLINE_ float keep_line_width(FlowCtx &p_ctx, float p_content_left, float p_content_width) {
	const float band_left = p_ctx.eng.float_origin.x + p_content_left;
	return MAX(0.0f, (band_left + p_content_width) - band_left);
}

// Whether the block is a multicol container or is in one: the columns move the lines and fragments of what they hold after it is laid out.
bool keep_in_columns(FlowCtx &p_ctx, BoxId p_box) {
	for (BoxId a = p_box; a != INVALID_BOX; a = p_ctx.b(a).parent) {
		const Box &ab = p_ctx.b(a);
		if (ab.style && ab.type == BOX_BLOCK_CONTAINER && ab.style->is_multicol()) {
			return true;
		}
	}
	return false;
}

_FORCE_INLINE_ bool keep_floats_free(FlowCtx &p_ctx) {
	return p_ctx.eng.float_ctx == nullptr || p_ctx.eng.float_ctx->floats.is_empty();
}

// Whether the block has a note of its last layout that could still say its results are the ones to keep: a cheap look before the paragraph is built.
bool keep_candidate(FlowCtx &p_ctx, BoxId p_root) {
	if (!p_ctx.tree.paragraph_keep_enabled) {
		return false;
	}
	const ParagraphKeep *rec = p_ctx.tree.paragraph_keeps.getptr(p_root);
	if (!rec) {
		return false;
	}
	const Box &rb = p_ctx.b(p_root);
	return rb.style == rec->style && (int)rb.lines.size() == rec->line_count && rb.paragraph.is_valid() && rb.mc_cut == 0 && rb.ruby == 0 && keep_floats_free(p_ctx);
}

// The paragraph just built, laid out at p_width: when it breaks into the lines it had, they and the fragments in them are moved to where the
// layout of the block puts them now and nothing is made again. False: lay it out.
bool keep_paragraph(FlowCtx &p_ctx, BoxId p_root, const Ifc &p_ifc, float p_width) {
	ParagraphKeep *rec = p_ctx.tree.paragraph_keeps.getptr(p_root);
	Box &rb = p_ctx.b(p_root);
	const ComputedStyle &rs = p_ctx.st(p_root);
	const int n = p_ifc.text.length();
	if (!rec || n == 0 || p_ifc.rtl || p_ifc.vertical || p_ifc.frame != 0 || p_ifc.has_bidi || p_ifc.plaintext || p_ifc.items.is_empty()) {
		return false;
	}
	int fragments = 0;
	for (const Item &it : p_ifc.items) {
		if (it.kind == ITEM_TEXT) {
			fragments += (int)p_ctx.b(it.box).text_fragments.size();
		} else if (it.kind == ITEM_OPEN) {
			fragments += (int)p_ctx.b(it.box).inline_fragments.size();
		} else if (it.kind != ITEM_CLOSE && it.kind != ITEM_BREAK) {
			return false;
		}
	}
	if (fragments != rec->fragments || rb.paragraph != p_ifc.para || ifc_signature(p_ctx, p_ifc) != rec->signature) {
		return false; // (a paragraph with other digits written into it by a text patch is not the one the lines were cut from)
	}
	const float content_left = rb.border_rect.position.x + rb.border.left + rb.padding.left;
	const float content_top = rb.border_rect.position.y + rb.border.top + rb.padding.top;
	const float indent = rs.inherited_text().text_indent.kind == Length::FIXED ? rs.inherited_text().text_indent.resolve(p_width) : 0.0f;
	const float full = keep_line_width(p_ctx, content_left, p_width);
	const float eps = 1.0f / 64.0f;
	int s = 0;
	for (int i = 0; i < rec->line_count; i++) {
		const float avail = MAX(0.0f, full - (i == 0 ? indent : 0.0f));
		const int e = find_line_end(p_ifc, s, avail);
		if (e != (i < (int)rec->ends.size() ? rec->ends[i] : n) || line_width(p_ifc, s, e) > avail + eps) {
			return false;
		}
		s = e;
	}
	// The same lines: they move by how far the block's content box moved, and the one line by how far its alignment moves it.
	const Vector2 first = rb.lines[0].rect.position;
	const float dy = (content_top + rec->top_gap) - first.y;
	const float dx = content_left - first.x;
	float offset = rec->offset;
	if (rec->line_count == 1) {
		offset = keep_align_offset(rec->align, MAX(0.0f, full - indent), rec->used);
	}
	for (int i = 0; i < (int)rb.lines.size(); i++) {
		LineBox &l = rb.lines.write[i];
		l.rect.position.x = content_left;
		l.rect.position.y += dy;
		l.rect.size.x = p_width;
		l.baseline += dy;
	}
	const Vector2 delta(dx + (offset - rec->offset), dy);
	if (delta != Vector2()) {
		// The boxes of the paragraph (text, inline boxes and breaks, as free_ifc_results() walks them), the way shift_subtree() moves a box, except
		// that one the layout left without a place keeps having none (an empty rectangle and no fragment).
		LocalVector<BoxId> &stack = p_ctx.eng.shift_stack;
		stack.clear();
		for (BoxId c = rb.first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
			const BoxType t = p_ctx.b(c).type;
			if (t == BOX_TEXT || t == BOX_INLINE || t == BOX_LINE_BREAK) {
				stack.push_back(c);
			}
		}
		while (!stack.is_empty()) {
			const BoxId id = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			Box &bx = p_ctx.b(id);
			if (!(bx.border_rect == Rect2() && bx.text_fragments.is_empty() && bx.inline_fragments.is_empty() && bx.hidden_text.is_empty())) {
				bx.border_rect.position += delta;
			}
			bx.anchor += delta;
			for (int i = 0; i < bx.text_fragments.size(); i++) {
				TextFragment &f = bx.text_fragments.write[i];
				f.rect.position += delta;
				f.baseline += f.baseline_x ? delta.x : delta.y;
				f.shift_alpha_baseline(f.baseline_x ? delta.x : delta.y);
			}
			for (int i = 0; i < bx.hidden_text.size(); i++) {
				bx.hidden_text.write[i].rect.position += delta;
			}
			for (int i = 0; i < bx.inline_fragments.size(); i++) {
				bx.inline_fragments.write[i].border_rect.position += delta;
			}
			for (BoxId c = bx.first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
				const BoxType t = p_ctx.b(c).type;
				if (t == BOX_TEXT || t == BOX_INLINE || t == BOX_LINE_BREAK) {
					stack.push_back(c);
				}
			}
		}
	}
	rec->offset = offset;
	paragraph_cache_release(p_ifc.para); // (the one the build took: the block holds the same paragraph)
	text_work().paragraphs_kept++;
	return true;
}

} // namespace

namespace {

// One paragraph's lines being laid out (FlowCtx::layout_inline() builds the paragraph, this breaks it into lines and places them).
// The members are the state of the layout: the paragraph's first (set up once by begin_paragraph(), then the cursors that walk it), then
// the line being laid out (each step of lay_out_line() writes what the later ones read). A step is a member function of its own; the order
// they run in is lay_out_line()'s (task 620: this was one 2,300-line function).
struct InlineRun {
	FlowCtx &flow;
	LayoutEngine &eng;
	LayoutTree &tree;
	const Dom &dom;

	Ref<TextServer> ts;
	const ComputedStyle &rs; // the formatting context root's style
	FirstLinePlan &first_line_plan;
	Ifc &ifc;
	InlineBuilder &builder;
	BoxId p_root;
	float p_content_width;
	float p_content_height;
	int n = 0; // (changes once, when ::first-line's text-transform makes the first line's text another length than the rest's)
	bool rtl = false;
	float content_left = 0.0f;
	float content_top = 0.0f;
	float indent = 0.0f; // text-indent, the first line only
	bool fl_mode = false; // the line being laid out is the first, and ::first-line changes the boxes' styles
	int item_cursor = 0;
	LocalVector<BoxId> &open_stack;
	float y_cursor = 0.0f;
	int item_count = 0;
	float ell_w = 0.0f; // text-overflow: ellipsis: the ellipsis' width, or -1 when the box does not cut
	Vector<LineBox> lines_out;
	// What the paragraph keeps of this layout for the next one (ParagraphKeep, TXT-7): where each line ends, and for one line how it sits.
	LocalVector<int> &keep_ends;
	bool keep_ok = false;
	float keep_used = 0.0f;
	float keep_offset = 0.0f;
	float keep_gap = 0.0f;
	float keep_avail = 0.0f;
	// Boxes whose first fragment must be reported (for union rects).
	HashMap<BoxId, Rect2> &inline_union;
	HashMap<BoxId, Rect2> &text_union;
	// Floats of this inline formatting context, in order: placed beside the lines as they reach them (CSS 2 section 9.5.1).
	FloatContext *fc = nullptr;
	Vector2 flo;
	LocalVector<int> &float_items;
	bool floats_active = false;
	int float_cursor = 0;
	float est_line_h = 0.0f;
	float band_left = 0.0f; // the content box's edges in the float context's frame
	float band_right = 0.0f;
	int clamp_lines = 0; // -webkit-line-clamp
	float clamp_ell_w = 0.0f;
	float balanced_width = -1.0f; // text-wrap: balance and pretty
	int balanced_until = 0; // the bisected width holds for the lines that start before this offset
	LocalVector<int> scored_start; // the lines the scorer chose: where each starts and ends
	LocalVector<int> scored_end;
	bool ann_any = false; // ruby annotations that the lines around them leave room for
	float ann_prev_space = 0.0f;
	float ann_prev_overflow = 0.0f;
	int next_s = 0;
	bool lines_done = false;

	int li = 0;
	int s = 0; // the line's first character, and (e) where it ends; ce is the end of its content (trailing collapsible spaces removed)
	int e = 0;
	int ce = 0;
	bool first_line = false;
	bool is_last_line = false;
	bool clamp_here = false;
	bool forced_end = false;
	float float_shift = 0.0f; // how far floats on the left push the line's start
	float line_avail_full = 0.0f;
	float line_y = 0.0f;
	LocalVector<Piece> &pieces;
	LocalVector<BoxId> &line_open_at_start;
	float avail = 0.0f;
	float used = 0.0f;
	bool ellipsized = false;
	float line_ell_w = 0.0f;
	bool visual = false;
	bool ell_leading = false;
	float line_left = 0.0f;
	float line_width_avail = 0.0f;
	float offset = 0.0f;
	bool justify = false;
	float natural_x = 0.0f;
	float x_start = 0.0f;
	bool has_content = false;
	LocalVector<BoxId> &active; // the boxes with content on this line, in the order they were found
	float top_rel = 0.0f;
	float bottom_rel = 0.0f;
	bool lh_quirk = false;
	LocalVector<BoxId> &quirk_text;
	bool quirk_atomic = false;
	bool quirk_break = false;
	LocalVector<AlignedBox> &aligned;
	LocalVector<float> &atomic_shift;
	LocalVector<float> ruby_ex_top;
	LocalVector<float> ruby_ex_bot;
	float cont_over = 0.0f;
	float cont_under = 0.0f;
	bool ann_over = false;
	bool ann_under = false;
	float ann_shift_up = 0.0f;
	float ann_grow_top = 0.0f;
	float ann_grow_bottom = 0.0f;
	bool empty_line = false;
	float line_h = 0.0f;
	float line_top = 0.0f;
	float baseline_y = 0.0f;
	float line_bottom = 0.0f;
	LocalVector<LineFragmentRec> &frag_recs;
	LocalVector<OpenRec> &open_recs;
	bool ellipsis_placed = false;

	InlineRun(FlowCtx &p_flow, BoxId p_root_box, float p_width, float p_height, const Ref<TextServer> &p_ts, FirstLinePlan &p_plan, Ifc &p_ifc, LineScratch &p_scratch, InlineBuilder &p_builder) :
			flow(p_flow), eng(p_flow.eng), tree(p_flow.tree), dom(p_flow.dom), ts(p_ts), rs(p_flow.st(p_root_box)), first_line_plan(p_plan), ifc(p_ifc), builder(p_builder), p_root(p_root_box), p_content_width(p_width), p_content_height(p_height), open_stack(p_scratch.open_stack), keep_ends(p_scratch.keep_ends), inline_union(p_scratch.inline_union), text_union(p_scratch.text_union), float_items(p_scratch.float_items), pieces(p_scratch.pieces), line_open_at_start(p_scratch.line_open_at_start), active(p_scratch.active), quirk_text(p_scratch.quirk_text), aligned(p_scratch.aligned), atomic_shift(p_scratch.atomic_shift), frag_recs(p_scratch.frag_recs), open_recs(p_scratch.open_recs) {}

	_FORCE_INLINE_ Box &b(BoxId p_id) { return flow.b(p_id); }
	_FORCE_INLINE_ const ComputedStyle &st(BoxId p_id) { return flow.st(p_id); }

	// The paragraph-wide state: the ifc's measures, floats, line clamp, the text-wrap plan and the ruby annotations' bookkeeping.
	void begin_paragraph();
	// The width of the ellipsis in the root's font (text-overflow: ellipsis, -webkit-line-clamp).
	float ellipsis_advance();
	// The metrics of an inline box, cached (the ::first-line ones when the line being laid out is the first).
	const InlineMetrics &get_metrics(BoxId p_box);
	// Whether the box is a ruby column (an annotation box).
	bool ab_ruby(BoxId p_box);
	// text-combine-upright: the scale the combined text is squeezed by.
	float combine_scale_of(const Item &p_item);
	// What paint needs to draw a fragment of vertical text.
	void set_vertical_fields(TextFragment &r_frag, float p_baseline, const ComputedStyle &p_style);
	// Visual order of a line (UAX 9 L2, at the level of the line's pieces).
	void reorder_pieces(int line_from, int line_to, LocalVector<Piece> &r_pieces, LocalVector<BoxId> &open_stack_ref, bool &r_visual);
	// text-wrap: balance and pretty: the lines the scorer chose, or the bisected width.
	void plan_text_wrap();
	// Step 1 of a line: where it ends, beside the floats (a float in the line or a first word that does not fit moves it).
	void find_line_break();
	// Step 2: the first line's end is known, so the paragraph is built again with ::first-line's styles on the text before it only.
	void rebuild_for_first_line();
	// Step 3: the line's flags (last, forced end, clamp) and where its content ends.
	void begin_line();
	// Step 4: the line's pieces (text runs, atomic inlines, box edges, breaks) cut from the paragraph's items.
	void cut_line_pieces();
	// Step 5: a line that ends at a soft hyphen carries the width of the hyphen drawn after it.
	void hang_soft_hyphen();
	// Step 6: box-decoration-break: clone repeats a box's edges on every line it is on.
	void repeat_cloned_edges();
	// text-overflow: ellipsis on a left-to-right line: cuts the pieces in logical order.
	void cut_logical();
	// text-overflow: ellipsis on a left-to-right line with right-to-left runs: cut at its right, on screen.
	void cut_visual_ltr();
	// text-overflow: ellipsis on a right-to-left line: cut at its left, on screen.
	void cut_visual_rtl();
	// Step 7: widths, visual order for bidi text, and the ellipsis cut (text-overflow, -webkit-line-clamp).
	void apply_text_overflow();
	// Step 8: ruby overhang (CSS Ruby 1 section 4.3): an annotation wider than its base reaches over the text beside it.
	void shrink_for_ruby_overhang();
	// Step 9: text-align (CSS Text 3 section 7): the line's offset.
	void align_line();
	// Step 10: text-align: justify spreads the slack over the line's spaces.
	void justify_line();
	// Step 11: the pieces' logical x positions from the line's start edge.
	void position_pieces();
	// The physical x of a piece at the logical x p_logical.
	float phys_x(float p_logical, float p_w);
	// Marks a box and its parents up to the root as having content on this line.
	void mark_chain(BoxId p_from);
	// The line height quirk: whether an inline box counts for the height of the line.
	bool quirk_counts(BoxId p_box);
	// Step 12a: the line's height from its content: what counts under the line height quirk.
	void begin_vertical_metrics();
	// Step 12b: the strut (the root's own metrics), unless the quirk says there is none.
	void start_line_strut();
	// Step 12c: the annotations of a line are at one level (Blink, ruby_utils.cc).
	void measure_ruby_levels();
	// The vertical extent of a text piece: the fallback fonts of its glyphs and the annotations' room.
	void measure_text_piece(int pi);
	// The vertical extent of an atomic inline: vertical-align, ruby columns, top and bottom aligned boxes.
	void measure_atomic_piece(int pi);
	// Step 12d: every piece's part in the line's extent.
	void measure_pieces();
	// Step 12e: the inline boxes that count, top and bottom aligned boxes, a list marker image, a forced break.
	void settle_line_extent();
	// Step 12f: the room around the line's ruby annotations (Blink, SetAnnotationOverflow()).
	void settle_annotation_overflow();
	// Step 12g: the line box: its height, top, baseline and bottom.
	void settle_line_box();
	// Step 12: the vertical metrics of the line.
	void measure_line();
	// A visually reordered line: a box's fragment is the hull of its content and its edges.
	void collect_visual_fragments();
	// Where an inline box's baseline is on this line (top and bottom aligned boxes sit on the line's edges).
	float box_baseline(BoxId p_box);
	// Places the start edge of an inline box (opens its fragment).
	void place_open_piece(int pi);
	// Places the end edge of an inline box (closes its fragment).
	void place_close_piece(int pi);
	// Makes a text piece's fragments (text, hyphen, hanging spaces, a preserved newline) and its hidden text.
	void place_text_piece(int pi);
	// Moves an atomic inline to its place on the line.
	void place_atomic_piece(int pi);
	// A <br>: its box is at the line's end.
	void place_break_piece(int pi);
	// The static position of an out-of-flow box.
	void place_oof_piece(int pi);
	// Step 13: fragments, atomics and static positions, then the inline boxes' fragments.
	void place_pieces();
	// The fragments of the inline boxes on the line (their borders, backgrounds and margins).
	void emit_inline_fragments();
	// Step 14: ::first-line's background, the line's content as an inline box around it.
	void emit_first_line_background();
	// Step 15: the line box, and what the paragraph keeps of the first line.
	void record_line();
	// Step 16: <br clear>: the next line starts below the floats it names.
	void clear_past_floats();
	// The paragraph's results on the boxes: lines, union rectangles, positioned boxes inside inline boxes.
	void store_results();
	// The note the next layout of this paragraph reads (keep_paragraph()).
	void record_paragraph_keep();
	// One line, step by step.
	void lay_out_line();
	// Every line of the paragraph.
	void lay_out_lines();
	// After the last line.
	void settle_results();
};

void InlineRun::begin_paragraph() {
	n = ifc.text.length(); // (changes once, when ::first-line's text-transform makes the first line's text another length than the rest's)
	rtl = ifc.rtl;
	content_left = b(p_root).border_rect.position.x + b(p_root).border.left + b(p_root).padding.left;
	content_top = b(p_root).border_rect.position.y + b(p_root).border.top + b(p_root).padding.top;

	// text-indent (percentages of the content width), applies to the first line only.
	indent = rs.inherited_text().text_indent.kind == Length::FIXED && b(p_root).ruby == 0 ? rs.inherited_text().text_indent.resolve(p_content_width) : 0.0f; // (a ruby base or annotation is not indented)

	// ---- Inline box metrics (per box, shared by all lines).
	fl_mode = false; // the line being laid out is the first, and ::first-line changes the boxes' styles
	get_metrics(p_root);

	// ---- Walk the lines.
	item_cursor = 0;
	open_stack.clear();
	y_cursor = content_top;
	item_count = ifc.items.size();
	ell_w = (rs.misc().text_overflow == TEXT_OVERFLOW_ELLIPSIS && (rs.overflow_x != OVERFLOW_VISIBLE)) ? ellipsis_advance() : -1.0f;

	// What the paragraph keeps of this layout for the next one (ParagraphKeep, TXT-7): where each line ends, and for one line how it sits.
	keep_ends.clear();
	keep_ok = tree.paragraph_keep_enabled;
	// Boxes whose first fragment must be reported (for union rects).
	inline_union.clear();
	text_union.clear();

	// Floats of this inline formatting context, in order: placed beside the lines as they reach them (CSS 2 section 9.5.1).
	fc = eng.float_ctx;
	flo = eng.float_origin;
	float_items.clear();
	for (int i = 0; i < item_count; i++) {
		if (ifc.items[i].kind == ITEM_FLOAT) {
			float_items.push_back(i);
		}
	}
	floats_active = fc != nullptr && !float_items.is_empty();
	float_cursor = 0;
	est_line_h = MAX(1.0f, ifc.metrics[p_root].line_height);
	band_left = flo.x + content_left; // the content box's edges in the float context's frame
	band_right = band_left + p_content_width;

	// -webkit-line-clamp (display: -webkit-box, -webkit-box-orient: vertical): this box shows that many lines, the last one ending
	// in an ellipsis when more text follows. Only the box's own inline content is clamped.
	clamp_lines = (rs.line_clamp > 0 && rs.display_webkit_box && rs.box_orient == 1) ? rs.line_clamp : 0;
	clamp_ell_w = clamp_lines > 0 ? ellipsis_advance() : 0.0f;

	// text-wrap: balance and pretty (CSS Text 4), as Blink does them: its ScoreLineBreaker (score_line_breaks()) over the last four lines
	// of a paragraph for pretty (and only when the last line is a short single word, or two hyphens end the lines before it), over all
	// of up to six lines for balance, with balance falling back to bisection (the narrowest width that keeps the greedy line count).
	// Neither applies beside floats.
	balanced_width = -1.0f;
	balanced_until = 0; // the bisected width holds for the lines that start before this offset
	plan_text_wrap();

	// Ruby annotations and the space the lines around them leave (Blink, InlineLayoutAlgorithm::SetAnnotationOverflow()): an annotation that reaches
	// past its line box borrows the room the previous line leaves under its text, and only the rest moves the line down. Kept from line to line:
	// the previous line's spare space under its content, or how far its own annotations overflowed. Only a paragraph with ruby columns keeps it.
	ann_any = false;
	for (const Item &ai : ifc.items) {
		if (ai.kind == ITEM_ATOMIC && b(ai.box).ruby == 1 && b(ai.box).rare().ruby_two) {
			ann_any = true;
			break;
		}
	}
	ann_prev_space = b(p_root).padding.top + b(p_root).border.top;
	ann_prev_overflow = 0.0f;
	next_s = 0;
	lines_done = false;
}

float InlineRun::ellipsis_advance() {
	FontMetricsPx fm = flow.font_metrics(rs);
	return fm.font.is_valid() ? fm.font->get_string_size(String::chr(0x2026), HORIZONTAL_ALIGNMENT_LEFT, -1, fm.size).x : 0.0f;
}

const InlineMetrics &InlineRun::get_metrics(BoxId p_box) {
	HashMap<BoxId, InlineMetrics> &cache = fl_mode ? ifc.metrics_fl : ifc.metrics;
	const InlineMetrics *found = cache.getptr(p_box);
	if (found) {
		return *found;
	}
	const ComputedStyle *fl_style = fl_mode ? first_line_plan.get(p_box) : nullptr;
	const ComputedStyle &ms = fl_style ? *fl_style : st(p_box);
	FontMetricsPx fm = flow.font_metrics(ms);
	InlineMetrics m;
	m.font_asc = fm.ascent;
	m.font_desc = fm.descent;
	float asc_for_lead = fm.ascent, desc_for_lead = fm.descent;
	if (ifc.central) {
		// The central baseline: the content area is centred on it, whatever the font's ascent and descent are.
		m.font_asc = m.font_desc = asc_for_lead = desc_for_lead = (fm.ascent + fm.descent) / 2.0f;
	} else if (ifc.frame == FRAME_LR) {
		// vertical-lr: the lines' over side is the physical right, which is the logical bottom here: ascent counts downwards.
		m.font_asc = asc_for_lead = fm.descent;
		m.font_desc = desc_for_lead = fm.ascent;
	}
	m.style = &ms;
	m.font_size = ms.font_size;
	m.line_height = resolve_line_height(ms, fm);
	if (ifc.frame == FRAME_LR) {
		// The floor of the half-leading goes to the over side, which is the frame's bottom in vertical-lr (the extents are swapped above).
		leaded_extents(m.line_height, desc_for_lead, asc_for_lead, m.desc, m.asc);
	} else {
		leaded_extents(m.line_height, asc_for_lead, desc_for_lead, m.asc, m.desc);
	}
	if (ms.inherited_text().text_emphasis_shape != 0) {
		// text-emphasis marks go beside the content area; what the line's half-leading does not give them makes the line taller on that side.
		const float mark = Math::round(0.35f * ms.font_size);
		const float half_leading = MAX(0.0f, (m.line_height - (asc_for_lead + desc_for_lead)) / 2.0f);
		const float extra = MAX(0.0f, mark - half_leading);
		// Which side of the logical frame: the top of the frame is where blocks start, the physical side listed by frame_side().
		const int physical_side = ifc.vertical ? (ms.text_emphasis_left ? 3 : 1) : (ms.text_emphasis_under ? 2 : 0);
		if (physical_side == frame_side(ifc.frame, 0)) {
			m.asc += extra;
		} else if (physical_side == frame_side(ifc.frame, 2)) {
			m.desc += extra;
		}
	}
	if (p_box != p_root) {
		BoxId parent = b(p_box).parent;
		const InlineMetrics pm = get_metrics(parent);
		const VerticalAlign &va = ms.vertical_align;
		// Shifts are worked out in the line's own terms: positive towards the under side. The frame's down is under, except in
		// vertical-lr, where the over side is the frame's bottom (so its extents change places and the shift changes sign).
		const bool lr = ifc.frame == FRAME_LR;
		const float over = lr ? m.desc : m.asc, under = lr ? m.asc : m.desc;
		const float p_over = lr ? pm.font_desc : pm.font_asc, p_under = lr ? pm.font_asc : pm.font_desc;
		float rel = 0.0f;
		switch (va.kind) {
			case VerticalAlign::BASELINE:
				break;
			case VerticalAlign::SUB:
				rel = Math::floor((pm.font_size / 5.0f + 1.0f) * 64.0f) / 64.0f;
				break;
			case VerticalAlign::SUPER:
				rel = -Math::floor((pm.font_size / 3.0f + 1.0f) * 64.0f) / 64.0f;
				break;
			case VerticalAlign::TEXT_TOP:
				rel = over - p_over;
				break;
			case VerticalAlign::TEXT_BOTTOM:
				rel = p_under - under;
				break;
			case VerticalAlign::MIDDLE:
				rel = -(pm.style ? measure_x_height(*pm.style) : 0.0f) / 2.0f + (over - under) / 2.0f;
				break;
			case VerticalAlign::BASELINE_MIDDLE:
				rel = (over - under) / 2.0f;
				break;
			case VerticalAlign::LENGTH:
				rel = -resolve_len(va.length, m.line_height);
				break;
			case VerticalAlign::TOP:
				m.align_kind = lr ? 2 : 1; // (line-over is the logical bottom in vertical-lr)
				break;
			case VerticalAlign::BOTTOM:
				m.align_kind = lr ? 1 : 2;
				break;
		}
		m.shift = pm.shift + (lr ? -rel : rel);
	}
	cache[p_box] = m;
	return *cache.getptr(p_box);
}

bool InlineRun::ab_ruby(BoxId p_box) {
	return b(p_box).ruby == 1;
}

float InlineRun::combine_scale_of(const Item &p_item) {
	const float *k = ifc.combine_scale.getptr(p_item.start);
	return k ? *k : 1.0f;
}

void InlineRun::set_vertical_fields(TextFragment &r_frag, float p_baseline, const ComputedStyle &p_style) {
	r_frag.flow = ifc.frame;
	r_frag.orientation = p_style.text_orientation;
	r_frag.set_alpha_baseline(p_baseline);
	if (ifc.central) {
		const FontMetricsPx fm = flow.font_metrics(p_style);
		r_frag.central = true;
		r_frag.set_alpha_baseline(p_baseline + (ifc.frame == FRAME_LR ? -1.0f : 1.0f) * (fm.ascent - fm.descent) / 2.0f);
	}
}

void InlineRun::reorder_pieces(int line_from, int line_to, LocalVector<Piece> &r_pieces, LocalVector<BoxId> &open_stack_ref, bool &r_visual) {
	r_visual = false;
	const int span = line_to - line_from;
	// What the logical walk does to the stack of open boxes, whatever the order.
	LocalVector<BoxId> stack_after;
	for (BoxId ob : open_stack_ref) {
		stack_after.push_back(ob);
	}
	for (const Piece &p : r_pieces) {
		if (p.synthetic) {
			continue; // the edge a cloned box repeats: the box stays open, as it was
		}
		if (p.kind == PK_OPEN) {
			stack_after.push_back(p.box);
		} else if (p.kind == PK_CLOSE) {
			for (int k = (int)stack_after.size() - 1; k >= 0; k--) {
				if (stack_after[k] == p.box) {
					stack_after.remove_at(k);
					break;
				}
			}
		}
	}
	if (span <= 0 || r_pieces.is_empty()) {
		return;
	}
	LocalVector<int32_t> owner;
	owner.resize(span);
	for (int i = 0; i < span; i++) {
		owner[i] = -1;
	}
	bool any_text = false;
	for (int pi = 0; pi < (int)r_pieces.size(); pi++) {
		const Piece &p = r_pieces[pi];
		int lo = -1, hi = -1;
		if (p.kind == PK_TEXT) {
			lo = p.lo;
			hi = p.hi;
		} else if (p.kind == PK_ATOMIC) {
			lo = ifc.items[p.item].start;
			hi = ifc.items[p.item].end;
		}
		for (int o = MAX(lo, line_from); o < MIN(hi, line_to); o++) {
			owner[o - line_from] = pi;
			any_text = true;
		}
	}
	if (!any_text) {
		return;
	}
	LocalVector<uint8_t> ctrl; // the characters that are bidi controls: invisible to the order
	ctrl.resize(span);
	for (int i = 0; i < span; i++) {
		ctrl[i] = 0;
	}
	for (const Item &it : ifc.items) {
		if (it.kind == ITEM_BIDI && it.start >= line_from && it.start < line_to) {
			ctrl[it.start - line_from] = 1;
		}
	}
	auto skippable = [&](int p_from, int p_to) { // [from, to) holds nothing but controls and characters no piece owns
		for (int o = MAX(p_from, line_from); o < MIN(p_to, line_to); o++) {
			if (owner[o - line_from] >= 0 && !ctrl[o - line_from]) {
				return false;
			}
		}
		return true;
	};
	RID line = ts->shaped_text_substr(ifc.para, line_from, span);
	if (!line.is_valid()) {
		return;
	}
	struct Seg {
		int piece;
		int lo;
		int hi;
		bool rtl;
	};
	LocalVector<Seg> segs;
	const Glyph *glyphs = ts->shaped_text_get_glyphs(line);
	const int gcount = ts->shaped_text_get_glyph_count(line);
	for (int gi = 0; gi < gcount; gi++) {
		const Glyph &g = glyphs[gi];
		if (g.start < line_from || g.start >= line_to) {
			continue;
		}
		const int own = owner[g.start - line_from];
		if (own < 0 || ctrl[g.start - line_from]) {
			continue;
		}
		const bool rtl_g = (g.flags & TextServer::GRAPHEME_IS_RTL) != 0;
		const int glo = g.start, ghi = MIN(MAX(g.end, g.start + 1), line_to);
		if (!segs.is_empty()) {
			Seg &last = segs[segs.size() - 1];
			if (last.piece == own && last.rtl == rtl_g) {
				if (!rtl_g && skippable(last.hi, glo)) {
					last.hi = MAX(last.hi, ghi);
					continue;
				}
				if (rtl_g && skippable(ghi, last.lo)) {
					last.lo = MIN(last.lo, glo);
					continue;
				}
			}
		}
		segs.push_back({ own, glo, ghi, rtl_g });
	}
	ts->free_rid(line);
	if (segs.is_empty()) {
		return;
	}
	// The pieces' text must be covered exactly once.
	LocalVector<Piece> seg_pieces;
	LocalVector<float> covered;
	covered.resize(r_pieces.size());
	for (int i = 0; i < (int)r_pieces.size(); i++) {
		covered[i] = 0.0f;
	}
	for (const Seg &sg : segs) {
		const Piece &op = r_pieces[sg.piece];
		Piece np = op;
		if (op.kind == PK_TEXT) {
			np.lo = MAX(sg.lo, op.lo);
			np.hi = MIN(sg.hi, op.hi);
			np.w = 0.0f;
			for (int i = np.lo; i < np.hi; i++) {
				np.w += ifc.adv[i];
			}
			const bool at_start = np.lo == op.lo;
			const bool at_end = np.hi == op.hi;
			np.line_start = op.line_start && at_start;
			np.ellipsis = op.ellipsis && at_end;
			np.seg_rtl = sg.rtl;
			np.full_w = at_end ? op.full_w : 0.0f;
			np.tail_hi = at_end ? op.tail_hi : np.hi;
			covered[sg.piece] += np.w;
		} else {
			covered[sg.piece] += np.w;
		}
		seg_pieces.push_back(np);
	}
	for (int i = 0; i < (int)r_pieces.size(); i++) {
		const Piece &op = r_pieces[i];
		if ((op.kind == PK_TEXT || op.kind == PK_ATOMIC) && Math::abs(covered[i] - op.w) > 0.01f) {
			return;
		}
	}
	// The inline boxes with edges on this line: where their content is, visually.
	struct BoxEdges {
		BoxId box;
		int open = -1;
		int close = -1;
		int first_vis = INT32_MAX;
		int last_vis = -1;
		int depth = 0;
	};
	LocalVector<BoxEdges> boxes;
	auto box_slot = [&](BoxId p_box) -> int {
		for (int i = 0; i < (int)boxes.size(); i++) {
			if (boxes[i].box == p_box) {
				return i;
			}
		}
		BoxEdges be;
		be.box = p_box;
		for (BoxId a = p_box; a != INVALID_BOX && a != p_root; a = b(a).parent) {
			be.depth++;
		}
		boxes.push_back(be);
		return (int)boxes.size() - 1;
	};
	for (int pi = 0; pi < (int)r_pieces.size(); pi++) {
		if (r_pieces[pi].kind == PK_OPEN) {
			boxes[box_slot(r_pieces[pi].box)].open = pi;
		} else if (r_pieces[pi].kind == PK_CLOSE) {
			boxes[box_slot(r_pieces[pi].box)].close = pi;
		}
	}
	for (int v = 0; v < (int)segs.size(); v++) {
		const Piece &sp = seg_pieces[v];
		for (BoxId a = b(sp.box).parent; a != INVALID_BOX && a != p_root; a = b(a).parent) {
			for (BoxEdges &be : boxes) {
				if (be.box == a) {
					be.first_vis = MIN(be.first_vis, v);
					be.last_vis = MAX(be.last_vis, v);
				}
			}
		}
	}
	// Pieces that have no place of their own (a break, an out-of-flow box, the edges of a box with no content on the line) follow
	// the text that comes before them in the paragraph, on the side of its direction.
	struct Anchored {
		int piece;
		int seg; // the visual index of the segment they follow; -1: the start of the line
	};
	LocalVector<Anchored> anchored;
	auto follow_seg = [&](int p_piece_index) -> int {
		int best = -1, best_hi = -1;
		for (int v = 0; v < (int)segs.size(); v++) {
			if (segs[v].piece < p_piece_index && segs[v].hi >= best_hi) {
				best = v;
				best_hi = segs[v].hi;
			}
		}
		return best;
	};
	LocalVector<LocalVector<int>> left_at, right_at;
	left_at.resize(segs.size());
	right_at.resize(segs.size());
	for (int pi = 0; pi < (int)r_pieces.size(); pi++) {
		const Piece &p = r_pieces[pi];
		if (p.kind == PK_BREAK || p.kind == PK_OOF) {
			anchored.push_back({ pi, follow_seg(pi) });
		}
	}
	for (const BoxEdges &be : boxes) {
		const bool ltr = st(be.box).direction != DIRECTION_RTL;
		const int left_idx = ltr ? be.open : be.close;
		const int right_idx = ltr ? be.close : be.open;
		if (be.last_vis < 0) {
			if (be.open >= 0) {
				anchored.push_back({ be.open, follow_seg(be.open) });
			}
			if (be.close >= 0) {
				anchored.push_back({ be.close, follow_seg(be.close) });
			}
			continue;
		}
		if (left_idx >= 0) {
			left_at[be.first_vis].push_back(left_idx);
		}
		if (right_idx >= 0) {
			right_at[be.last_vis].push_back(right_idx);
		}
	}
	auto depth_of = [&](int p_piece) {
		for (const BoxEdges &be : boxes) {
			if (be.open == p_piece || be.close == p_piece) {
				return be.depth;
			}
		}
		return 0;
	};
	LocalVector<Piece> out;
	for (const Anchored &an : anchored) {
		if (an.seg < 0) {
			out.push_back(r_pieces[an.piece]);
		}
	}
	for (int v = 0; v < (int)segs.size(); v++) {
		LocalVector<int> &lefts = left_at[v];
		for (uint32_t i = 1; i < lefts.size(); i++) { // outer boxes first
			for (uint32_t j = i; j > 0 && depth_of(lefts[j]) < depth_of(lefts[j - 1]); j--) {
				SWAP(lefts[j], lefts[j - 1]);
			}
		}
		LocalVector<int> &rights = right_at[v];
		for (uint32_t i = 1; i < rights.size(); i++) { // inner boxes first
			for (uint32_t j = i; j > 0 && depth_of(rights[j]) > depth_of(rights[j - 1]); j--) {
				SWAP(rights[j], rights[j - 1]);
			}
		}
		for (int idx : lefts) {
			out.push_back(r_pieces[idx]);
		}
		for (const Anchored &an : anchored) {
			if (an.seg == v && segs[v].rtl) {
				out.push_back(r_pieces[an.piece]);
			}
		}
		out.push_back(seg_pieces[v]);
		for (const Anchored &an : anchored) {
			if (an.seg == v && !segs[v].rtl) {
				out.push_back(r_pieces[an.piece]);
			}
		}
		for (int idx : rights) {
			out.push_back(r_pieces[idx]);
		}
	}
	r_pieces.clear();
	for (const Piece &op : out) {
		r_pieces.push_back(op);
	}
	open_stack_ref.clear();
	for (BoxId ob : stack_after) {
		open_stack_ref.push_back(ob);
	}
	r_visual = true;
}

void InlineRun::plan_text_wrap() {
	if (n > 0 && rs.text_wrap_mode == TEXT_WRAP && rs.text_wrap_style != 0 && !floats_active && !(fc && !fc->floats.is_empty())) {
		// Balance works on the first paragraph only: the text up to the first forced break.
		int balance_end = n;
		for (int i = 0; i < n; i++) {
			if (ifc.flags[i] & F_NL) {
				balance_end = i + 1;
				break;
			}
		}
		auto breaks_at = [&](float p_width, LocalVector<int> *r_ends, int p_limit = INT32_MAX) {
			int count = 0, from = 0;
			if (r_ends) {
				r_ends->clear();
			}
			while (from < n && from < p_limit && count < 1000) {
				int end = find_line_end(ifc, from, MAX(0.0f, p_width - (count == 0 ? indent : 0.0f)));
				if (end <= from) {
					end = n;
				}
				from = end;
				count++;
				if (r_ends) {
					r_ends->push_back(end);
				}
			}
			return count;
		};
		LocalVector<int> ends;
		const int full_count = breaks_at(p_content_width, &ends);
		const bool justified = rs.text_align == TEXT_ALIGN_JUSTIFY;
		const bool scoring_allowed = rs.white_space_collapse != WS_BREAK_SPACES && ifc.clone_start.is_empty(); // Blink turns it off with a cloned box
		// A greedy line that overflows (a word wider than the box) turns the scorer off.
		auto overflows = [&](int p_first_line, int p_last_line) {
			for (int li2 = p_first_line; li2 <= p_last_line; li2++) {
				const int ls = li2 == 0 ? 0 : ends[li2 - 1];
				if (line_width(ifc, ls, ends[li2]) > MAX(0.0f, p_content_width - (li2 == 0 ? indent : 0.0f)) + 1.0f / 64.0f) {
					return true;
				}
			}
			return false;
		};
		auto take = [&](int p_first_start, const LocalVector<int> &p_ends) {
			for (int k = 0; k < (int)p_ends.size(); k++) {
				scored_start.push_back(k == 0 ? p_first_start : p_ends[k - 1]);
				scored_end.push_back(p_ends[k]);
			}
		};
		const int balance_count = rs.text_wrap_style == 1 ? breaks_at(p_content_width, nullptr, balance_end) : 0;
		if (rs.text_wrap_style == 1 && balance_count >= 2 && balance_count <= 6) {
			LocalVector<int> chosen;
			const int score_to = (ifc.flags[balance_end - 1] & F_NL) != 0 ? balance_end - 1 : balance_end;
			if (scoring_allowed && !overflows(0, balance_count - 1) && score_line_breaks(ifc, 0, score_to, balance_count, p_content_width, indent, rs.font_size, true, justified, chosen)) {
				chosen[chosen.size() - 1] = balance_end; // the line keeps its forced break
				take(0, chosen);
			} else {
				float lo = 0.0f, hi = p_content_width;
				for (int it = 0; it < 24 && hi - lo > 1.0f / 128.0f; it++) {
					const float mid = (lo + hi) * 0.5f;
					if (breaks_at(mid, nullptr, balance_end) <= balance_count) {
						hi = mid;
					} else {
						lo = mid;
					}
				}
				balanced_width = hi;
				balanced_until = balance_end;
			}
		} else if (rs.text_wrap_style == 3 && full_count >= 2 && scoring_allowed) {
			// Each part of the text between forced breaks is a paragraph of its own.
			int seg_first = 0;
			for (int line = 0; line < full_count; line++) {
				const bool forced = (ifc.flags[ends[line] - 1] & F_NL) != 0;
				if (!forced && line != full_count - 1) {
					continue;
				}
				const int seg_last = line;
				const int window_first = MAX(seg_first, seg_last - 3);
				const int window_lines = seg_last - window_first + 1;
				const int seg_end = ends[seg_last] - (forced ? 1 : 0); // the forced break itself is not part of what is broken
				const int window_start = window_first == 0 ? 0 : ends[window_first - 1];
				seg_first = line + 1;
				if (window_lines < 2 || overflows(window_first, seg_last)) {
					continue;
				}
				// Only when the last line is short (under a third of the box) and one word, or the two lines before it end in hyphens.
				const int last_start = ends[seg_last - 1];
				bool should = false;
				if (line_width(ifc, last_start, seg_end) < p_content_width / 3.0f) {
					bool single_word = true;
					for (int o = last_start + 1; o < seg_end && single_word; o++) {
						single_word = !allowed_break(ifc, o) || (o < (int)ifc.virt.size() && ifc.virt[o]);
					}
					should = single_word;
				}
				if (!should && window_lines >= 3) {
					const int e1 = ends[seg_last - 1], e2 = ends[seg_last - 2];
					should = e1 > 0 && e2 > 0 && ifc.hyph[e1 - 1] > 0.0f && ifc.hyph[e2 - 1] > 0.0f;
				}
				if (!should) {
					continue;
				}
				LocalVector<int> chosen;
				if (score_line_breaks(ifc, window_start, seg_end, window_lines, p_content_width, window_first == 0 ? indent : 0.0f, rs.font_size, false, justified, chosen)) {
					if (forced) {
						chosen[chosen.size() - 1] = ends[seg_last]; // the line keeps its forced break
					}
					take(window_start, chosen);
				}
			}
		}
	}
}

void InlineRun::find_line_break() {
	s = next_s;
	first_line = li == 0;
	fl_mode = first_line && first_line_plan.active();
	e = n;
	float_shift = 0.0f; // how far floats on the left push the line's start
	line_avail_full = p_content_width;
	line_y = y_cursor;
	for (int guard = 0; guard < 256; guard++) {
		if (floats_active) {
			// Floats that come before the line's first character sit at the top of this line.
			while (float_cursor < (int)float_items.size() && ifc.items[float_items[float_cursor]].start <= s) {
				BoxId fb = ifc.items[float_items[float_cursor]].box;
				flow.place_float(fb, content_left, content_left + p_content_width, line_y, p_content_width, p_content_height);
				float_cursor++;
			}
		}
		float l = band_left, r = band_right;
		if (fc && !fc->floats.is_empty()) {
			fc->bounds(flo.y + line_y, flo.y + line_y + est_line_h, l, r);
		}
		float_shift = l - band_left;
		line_avail_full = MAX(0.0f, r - l);
		float line_avail = MAX(0.0f, line_avail_full - (first_line ? indent : 0.0f));
		if (balanced_width >= 0.0f && s < balanced_until) {
			line_avail = MIN(line_avail, MAX(0.0f, balanced_width - (first_line ? indent : 0.0f)));
		}
		if (n == 0) {
			e = 0;
		} else {
			e = find_line_end(ifc, s, line_avail);
			if (e <= s) {
				e = n; // Safety: never loop.
			}
			for (int k = 0; k < (int)scored_start.size(); k++) {
				if (scored_start[k] == s) {
					e = scored_end[k];
					break;
				}
			}
		}
		const bool last = e >= n;
		bool landed = false;
		if (floats_active) {
			// A float in the middle of the line goes to the line's top when it fits beside what precedes it, else below.
			while (float_cursor < (int)float_items.size()) {
				const Item &fi = ifc.items[float_items[float_cursor]];
				if (!(fi.start < e || (last && fi.start <= e))) {
					break;
				}
				const Vector2 outer = flow.layout_float(fi.box, p_content_width, p_content_height);
				const float before = fi.start > s ? ifc.cum[fi.start] - ifc.cum[s] : 0.0f;
				const bool fits = before + outer.x <= line_avail_full + 0.01f;
				const float y_min = fits ? line_y : line_y + est_line_h;
				flow.place_laid_out_float(fi.box, outer, content_left, content_left + p_content_width, y_min);
				float_cursor++;
				if (fits) {
					landed = true;
					break;
				}
			}
		}
		if (landed) {
			continue; // the band changed: break the line again
		}
		if (fc && n > 0 && (l > band_left || r < band_right) && line_width(ifc, s, e) > line_avail + 1.0f / 64.0f) {
			// Not even the first word fits beside the floats: the line moves down past the nearest one.
			const float nb = fc->next_bottom(flo.y + line_y, flo.y + line_y + est_line_h);
			if (nb != INFINITY) {
				line_y = nb - flo.y;
				continue;
			}
		}
		break;
	}
}

void InlineRun::rebuild_for_first_line() {
	if (fl_mode && n > 0 && !UpdateBudget::exceeded()) {
		// The first line's end is known: build the paragraph again with the first line's styles on the text before it only.
		paragraph_cache_release(ifc.para);
		ifc.reset();
		ifc.root = p_root;
		ifc.plan = &first_line_plan;
		ifc.fl_limit = e;
		builder.build(p_content_width, p_content_height);
		b(p_root).paragraph = ifc.para;
		item_count = ifc.items.size();
		n = ifc.text.length();
		float_items.clear();
		for (int i = 0; i < item_count; i++) {
			if (ifc.items[i].kind == ITEM_FLOAT) {
				float_items.push_back(i);
			}
		}
		get_metrics(p_root);
	}
}

void InlineRun::begin_line() {
	y_cursor = line_y;
	is_last_line = e >= n;
	clamp_here = clamp_lines > 0 && li == clamp_lines - 1 && !is_last_line;
	next_s = e;
	lines_done = is_last_line;
	forced_end = e > s && (ifc.flags[e - 1] & F_NL);

	// Content end (trailing collapsible spaces removed).
	ce = e;
	while (ce > s && (ifc.flags[ce - 1] & (F_TRIM | F_HANG | F_NL))) {
		ce--;
	}
}

void InlineRun::cut_line_pieces() {
	// ---- Pieces of this line.
	pieces.clear();
	line_open_at_start.clear();
	for (BoxId ob : open_stack) {
		line_open_at_start.push_back(ob);
	}
	bool cut_done = false;
	while (item_cursor < item_count && !cut_done) {
		const Item &it = ifc.items[item_cursor];
		bool belongs = false;
		if (it.kind == ITEM_CLOSE) {
			belongs = it.start <= e;
		} else if (it.kind == ITEM_OPEN || it.kind == ITEM_OOF) {
			belongs = it.start < e || is_last_line;
		} else if (it.kind == ITEM_FLOAT) {
			belongs = it.start <= e; // placed by the line loop above; no piece
		} else {
			belongs = it.start < e;
		}
		if (!belongs) {
			break;
		}
		if (it.kind == ITEM_CLOSE && it.start < s) {
			// A close belonging to an earlier line cannot happen; treat as this line's.
		}
		if (it.kind == ITEM_FLOAT) {
			item_cursor++;
			continue;
		}
		Piece p;
		p.item = item_cursor;
		p.box = it.box;
		switch (it.kind) {
			case ITEM_TEXT: {
				int lo = MAX(it.start, s);
				int hi = MIN(it.end, ce);
				if (hi > lo) {
					p.kind = PK_TEXT;
					p.lo = lo;
					p.hi = hi;
					p.line_start = lo == s;
					p.last_line = is_last_line;
					p.tail_hi = hi == ce ? MIN(it.end, e) : hi;
					for (int i = lo; i < hi; i++) {
						p.w += ifc.adv[i];
					}
					pieces.push_back(p);
				} else if (hi == lo && lo == ce && lo < e && lo > s && (ifc.flags[lo] & F_HANG) && !(ifc.flags[lo] & F_NL)) {
					// Preserved spaces that hang after an atomic inline (nothing of this text comes before them on the line): Chrome reports them as a
					// rectangle of their own, which only this piece, empty but for its tail, can emit.
					p.kind = PK_TEXT;
					p.lo = p.hi = lo;
					p.last_line = is_last_line;
					p.tail_hi = MIN(it.end, e);
					p.tail_only = true;
					pieces.push_back(p);
				}
				if (it.end > e) {
					cut_done = true; // The item continues on the next line.
				}
			} break;
			case ITEM_ATOMIC:
				p.kind = PK_ATOMIC;
				p.lo = it.start;
				p.hi = it.end;
				p.w = it.w;
				pieces.push_back(p);
				break;
			case ITEM_OPEN:
				p.kind = PK_OPEN;
				p.w = it.edge;
				pieces.push_back(p);
				break;
			case ITEM_CLOSE:
				p.kind = PK_CLOSE;
				p.w = it.edge;
				pieces.push_back(p);
				break;
			case ITEM_OOF:
				p.kind = PK_OOF;
				pieces.push_back(p);
				break;
			case ITEM_FLOAT:
				break;
			case ITEM_BREAK:
				p.kind = PK_BREAK;
				pieces.push_back(p);
				break;
			case ITEM_BIDI:
				break;
		}
		item_cursor++;
	}
	// Ends of items processed (the item that straddles the end stays for the next line).
	if (cut_done && item_cursor < item_count && ifc.items[item_cursor].kind == ITEM_TEXT && ifc.items[item_cursor].end > e) {
		// Not consumed: the next line starts inside this item. Re-run it by not advancing past it.
	}

	// Items that straddle a break are re-visited: they are consumed when their end <= the line end. Handle by
	// stepping back for the straddling text item.
	// (The loop above consumed it; correct that so the next line sees it.)
	if (cut_done) {
		item_cursor--; // the straddling item is re-examined on the next line
	}
}

void InlineRun::hang_soft_hyphen() {
	// A line that ends at a soft hyphen: its last text piece carries the width of the hyphen drawn after it.
	if (ce > s && ce - 1 < (int)ifc.hyph.size() && ifc.hyph[ce - 1] > 0.0f && (ifc.text[ce - 1] == 0x00AD || (ce < (int)ifc.virt.size() && ifc.virt[ce]))) {
		for (int pi = (int)pieces.size() - 1; pi >= 0; pi--) {
			if (pieces[pi].kind == PK_TEXT && pieces[pi].hi == ce) {
				pieces[pi].hyphen_w = ifc.hyph[ce - 1];
				pieces[pi].w += ifc.hyph[ce - 1] + (ce - 1 < (int)ifc.hyph_kern.size() ? ifc.hyph_kern[ce - 1] : 0.0f);
				break;
			}
			if (pieces[pi].kind == PK_TEXT || pieces[pi].kind == PK_ATOMIC) {
				break;
			}
		}
	}
}

void InlineRun::repeat_cloned_edges() {
	// box-decoration-break: clone: a cloned box that was already open when the line began opens again at its start, one that is still
	// open when it ends closes at its end (each with the edge on that side), as the box of its own that every fragment is.
	if (!ifc.clone_start.is_empty()) {
		auto clone_edge = [&](BoxId p_box, bool p_open) {
			const Box &cb = b(p_box);
			float start = cb.margin.left + cb.border.left + cb.padding.left;
			float end = cb.margin.right + cb.border.right + cb.padding.right;
			if (st(p_box).direction == DIRECTION_RTL) {
				SWAP(start, end);
			}
			return p_open ? start : end;
		};
		LocalVector<BoxId> still_open;
		for (BoxId ob : line_open_at_start) {
			still_open.push_back(ob);
		}
		LocalVector<Piece> with_clones;
		for (BoxId ob : line_open_at_start) {
			if (st(ob).effects().box_decoration_break == 1) {
				Piece sp;
				sp.kind = PK_OPEN;
				sp.box = ob;
				sp.w = clone_edge(ob, true);
				sp.synthetic = true;
				with_clones.push_back(sp);
			}
		}
		for (const Piece &p : pieces) {
			with_clones.push_back(p);
			if (p.kind == PK_OPEN) {
				still_open.push_back(p.box);
			} else if (p.kind == PK_CLOSE) {
				for (int k = (int)still_open.size() - 1; k >= 0; k--) {
					if (still_open[k] == p.box) {
						still_open.remove_at(k);
						break;
					}
				}
			}
		}
		if (!is_last_line) {
			for (int k = (int)still_open.size() - 1; k >= 0; k--) {
				if (st(still_open[k]).effects().box_decoration_break == 1) {
					Piece sp;
					sp.kind = PK_CLOSE;
					sp.box = still_open[k];
					sp.w = clone_edge(still_open[k], false);
					sp.synthetic = true;
					with_clones.push_back(sp);
				}
			}
		}
		pieces.clear();
		for (const Piece &p : with_clones) {
			pieces.push_back(p);
		}
	}
}

void InlineRun::cut_logical() {
	if (clamp_here || (ell_w >= 0.0f && used > avail + 0.01f)) {
		// text-overflow: ellipsis (and the last line of a clamp): cut the pieces so that the rest plus the ellipsis fits.
		float limit = avail - line_ell_w;
		float acc = 0.0f;
		int cut_piece = -1;
		for (int pi = 0; pi < (int)pieces.size(); pi++) {
			Piece &p = pieces[pi];
			if (p.kind == PK_TEXT) {
				if (acc + p.w > limit) {
					// Find the character offset where the limit is reached.
					float a2 = acc;
					int c = p.lo;
					while (c < p.hi && a2 + ifc.adv[c] <= limit) {
						a2 += ifc.adv[c];
						c++;
					}
					while (c > p.lo && !ifc.gend[c]) {
						c--;
					}
					if (c <= p.lo && acc <= 0.0f) {
						// Chrome keeps the first glyph of a line whatever the room, and the box clips it (and the ellipsis after it).
						c = p.lo + 1;
						while (c < p.hi && !ifc.gend[c]) {
							c++;
						}
						c = MIN(c, p.hi);
					}
					p.full_w = p.w;
					p.cut_hi = p.hi;
					p.hi = c;
					p.w = a2 - acc;
					// Recompute width for [lo, hi).
					p.w = 0.0f;
					for (int i = p.lo; i < p.hi; i++) {
						p.w += ifc.adv[i];
					}
					p.ellipsis = true;
					cut_piece = pi;
					break;
				}
				acc += p.w;
			} else if (p.kind == PK_ATOMIC) {
				if (acc + p.w > limit) {
					cut_piece = pi - 1;
					break;
				}
				acc += p.w;
			} else {
				acc += p.w;
			}
		}
		if (clamp_here && cut_piece < 0 && acc <= limit) {
			cut_piece = (int)pieces.size(); // The line fits with room for the ellipsis: keep every piece, add the ellipsis.
		}
		if (cut_piece >= 0 || acc > limit) {
			// What comes after the cut is hidden, not dropped (Chrome keeps it at its natural place beyond the ellipsis, so the
			// boxes it makes and the text it holds have the geometry they would have without the cut). A line-clamp cut drops it.
			const bool keep_hidden = true;
			LocalVector<Piece> kept;
			bool dropping = false;
			for (int pi = 0; pi < (int)pieces.size(); pi++) {
				Piece &p = pieces[pi];
				const bool box_part = p.kind == PK_TEXT || p.kind == PK_ATOMIC || p.kind == PK_OPEN || p.kind == PK_CLOSE;
				if (keep_hidden && box_part && (pi > cut_piece || (pi == cut_piece && p.kind == PK_TEXT && p.hi <= p.lo))) {
					if (pi == cut_piece) {
						p.hi = p.cut_hi; // nothing of it fits: all of it is hidden
						p.w = p.full_w;
						p.full_w = 0.0f;
						p.ellipsis = false;
					}
					p.hidden = true;
					kept.push_back(p);
					continue;
				}
				if (pi > cut_piece && (p.kind == PK_TEXT || p.kind == PK_ATOMIC)) {
					dropping = true;
					continue;
				}
				if (pi == cut_piece && p.kind == PK_TEXT && p.hi <= p.lo) {
					continue;
				}
				if (dropping && (p.kind == PK_OPEN)) {
					p.w = 0.0f;
				}
				kept.push_back(p);
			}
			// Make sure the last text piece carries the ellipsis even when the cut fell on an atomic.
			for (int pi = (int)kept.size() - 1; pi >= 0; pi--) {
				if (kept[pi].kind == PK_TEXT && !kept[pi].hidden) {
					kept[pi].ellipsis = true;
					break;
				}
			}
			pieces = kept;
			used = 0.0f;
			for (const Piece &p : pieces) {
				if (!p.hidden) {
					used += p.w;
				}
			}
			used += line_ell_w;
			ellipsized = true;
		}
	}
}

void InlineRun::cut_visual_ltr() {
	// A left-to-right line with right-to-left runs is cut at its right, on screen: the part that stays is the visual left of the
	// line, a left-to-right run keeping the start of its text and a right-to-left one the end. What is cut stays where it would
	// be, past the ellipsis.
	const float limit = avail - line_ell_w;
	float acc = 0.0f;
	int boundary = -1;
	bool cut = false;
	for (int pi = 0; pi < (int)pieces.size() && !cut; pi++) {
		Piece &p = pieces[pi];
		if (p.kind == PK_TEXT) {
			if (acc + p.w > limit) {
				float a2 = acc;
				p.cut_lo = p.lo;
				p.cut_hi = p.hi;
				if (!p.seg_rtl) {
					int c = p.lo;
					while (c < p.hi && a2 + ifc.adv[c] <= limit) {
						a2 += ifc.adv[c];
						c++;
					}
					while (c > p.lo && !ifc.gend[c]) {
						c--;
					}
					if (c <= p.lo && acc <= 0.0f) {
						// the first glyph stays whatever the room
						c = p.lo + 1;
						while (c < p.hi && !ifc.gend[c]) {
							c++;
						}
						c = MIN(c, p.hi);
					}
					p.hi = c;
				} else {
					int c = p.hi;
					while (c > p.lo && a2 + ifc.adv[c - 1] <= limit) {
						a2 += ifc.adv[c - 1];
						c--;
					}
					while (c < p.hi && !ifc.gend[c]) {
						c++;
					}
					if (c >= p.hi && acc <= 0.0f && p.hi > p.lo) {
						c = p.hi - 1;
						while (c > p.lo && !ifc.gend[c]) {
							c--;
						}
					}
					p.lo = c;
				}
				p.full_w = p.w;
				p.w = 0.0f;
				for (int i = p.lo; i < p.hi; i++) {
					p.w += ifc.adv[i];
				}
				boundary = pi;
				cut = true;
			} else {
				acc += p.w;
			}
		} else if (p.kind == PK_ATOMIC) {
			if (acc + p.w > limit) {
				boundary = pi;
				cut = true;
			} else {
				acc += p.w;
			}
		} else {
			acc += p.w;
		}
	}
	if (cut || clamp_here) {
		LocalVector<Piece> kept;
		for (int pi = 0; pi < (int)pieces.size(); pi++) {
			Piece &p = pieces[pi];
			const bool box_part = p.kind == PK_TEXT || p.kind == PK_ATOMIC || p.kind == PK_OPEN || p.kind == PK_CLOSE;
			const bool gone = cut && (pi > boundary || (pi == boundary && (p.kind == PK_ATOMIC || (p.kind == PK_TEXT && p.hi <= p.lo))));
			if (gone && !clamp_here && box_part) {
				if (pi == boundary && p.kind == PK_TEXT) {
					p.lo = p.cut_lo;
					p.hi = p.cut_hi;
					p.w = p.full_w;
					p.full_w = 0.0f;
				}
				p.hidden = true;
				kept.push_back(p);
				continue;
			}
			if (gone && (p.kind == PK_TEXT || p.kind == PK_ATOMIC)) {
				continue;
			}
			if (cut && pi > boundary && (p.kind == PK_OPEN || p.kind == PK_CLOSE)) {
				p.w = 0.0f; // the content of the boxes to the right is gone
			}
			kept.push_back(p);
		}
		pieces = kept;
		used = 0.0f;
		for (const Piece &p : pieces) {
			if (!p.hidden) {
				used += p.w;
			}
		}
		used += line_ell_w;
		ellipsized = true;
		for (int pi = (int)pieces.size() - 1; pi >= 0; pi--) {
			if (pieces[pi].kind == PK_TEXT && !pieces[pi].hidden) {
				pieces[pi].ellipsis = true; // after the last text on screen
				break;
			}
		}
	}
}

void InlineRun::cut_visual_rtl() {
	// A right-to-left line is cut at its left, where its end is: the part that stays is the visual right of the line, a
	// left-to-right run keeping the end of its text and a right-to-left one the start.
	const float limit = avail - line_ell_w;
	float acc = 0.0f;
	int boundary = -1;
	bool cut = false;
	for (int pi = (int)pieces.size() - 1; pi >= 0 && !cut; pi--) {
		Piece &p = pieces[pi];
		if (p.kind == PK_TEXT) {
			if (acc + p.w > limit) {
				float a2 = acc;
				p.cut_lo = p.lo;
				p.cut_hi = p.hi;
				if (!p.seg_rtl) {
					int c = p.hi;
					while (c > p.lo && a2 + ifc.adv[c - 1] <= limit) {
						a2 += ifc.adv[c - 1];
						c--;
					}
					while (c < p.hi && !ifc.gend[c]) {
						c++;
					}
					if (c >= p.hi && acc <= 0.0f && p.hi > p.lo) {
						// the last glyph stays, as the first does in a left-to-right line
						c = p.hi - 1;
						while (c > p.lo && !ifc.gend[c]) {
							c--;
						}
					}
					p.lo = c;
				} else {
					int c = p.lo;
					while (c < p.hi && a2 + ifc.adv[c] <= limit) {
						a2 += ifc.adv[c];
						c++;
					}
					while (c > p.lo && !ifc.gend[c]) {
						c--;
					}
					if (c <= p.lo && acc <= 0.0f) {
						c = p.lo + 1;
						while (c < p.hi && !ifc.gend[c]) {
							c++;
						}
						c = MIN(c, p.hi);
					}
					p.hi = c;
				}
				p.full_w = p.w;
				p.w = 0.0f;
				for (int i = p.lo; i < p.hi; i++) {
					p.w += ifc.adv[i];
				}
				boundary = pi;
				cut = true;
			} else {
				acc += p.w;
			}
		} else if (p.kind == PK_ATOMIC) {
			if (acc + p.w > limit) {
				boundary = pi;
				cut = true;
			} else {
				acc += p.w;
			}
		} else {
			acc += p.w;
		}
	}
	if (cut || clamp_here) {
		LocalVector<Piece> kept;
		for (int pi = 0; pi < (int)pieces.size(); pi++) {
			Piece &p = pieces[pi];
			const bool box_part = p.kind == PK_TEXT || p.kind == PK_ATOMIC || p.kind == PK_OPEN || p.kind == PK_CLOSE;
			if (cut && !clamp_here && box_part && (pi < boundary || (pi == boundary && (p.kind == PK_ATOMIC || (p.kind == PK_TEXT && p.hi <= p.lo))))) {
				// Cut away at the left: it stays where it would be, past the ellipsis.
				if (pi == boundary && p.kind == PK_TEXT) {
					p.lo = p.cut_lo;
					p.hi = p.cut_hi;
					p.w = p.full_w;
					p.full_w = 0.0f;
				}
				p.hidden = true;
				kept.push_back(p);
				continue;
			}
			if (cut && (p.kind == PK_TEXT || p.kind == PK_ATOMIC) && (pi < boundary || (pi == boundary && (p.kind == PK_ATOMIC || p.hi <= p.lo)))) {
				continue;
			}
			if (cut && pi < boundary && (p.kind == PK_OPEN || p.kind == PK_CLOSE)) {
				p.w = 0.0f; // the content of the boxes to the left is gone
			}
			kept.push_back(p);
		}
		pieces = kept;
		used = 0.0f;
		for (const Piece &p : pieces) {
			if (!p.hidden) {
				used += p.w;
			}
		}
		used += line_ell_w;
		ellipsized = true;
	}
}

void InlineRun::apply_text_overflow() {
	avail = MAX(0.0f, line_avail_full - (first_line ? indent : 0.0f));
	used = 0.0f;
	for (const Piece &p : pieces) {
		used += p.w;
	}
	ellipsized = false;
	line_ell_w = clamp_here ? clamp_ell_w : ell_w;
	if (!rtl && !ifc.has_bidi) {
		cut_logical(); // a line with right-to-left text is cut after it has been put in visual order, at the end of what is on screen
	}

	// ---- Visual order, for a paragraph with right-to-left text or bidi controls.
	visual = false;
	if (ifc.has_bidi) {
		reorder_pieces(s, ce, pieces, open_stack, visual);
	}
	if (!visual && (rtl || ifc.has_bidi)) {
		cut_logical();
	} else if (!rtl && visual && (clamp_here || (ell_w >= 0.0f && used > avail + 0.01f))) {
		cut_visual_ltr();
	} else if (rtl && (clamp_here || (ell_w >= 0.0f && used > avail + 0.01f))) {
		cut_visual_rtl();
	}
	// A right-to-left line was cut at its left: the ellipsis stands before the leftmost text that is left.
	ell_leading = ellipsized && rtl && visual;
	if (ell_leading) {
		bool placed = false;
		for (Piece &p : pieces) {
			p.ell_leading = false;
			if (p.kind == PK_TEXT && !p.hidden) {
				p.ellipsis = !placed;
				p.ell_leading = !placed;
				placed = true;
			}
		}
	}
}

void InlineRun::shrink_for_ruby_overhang() {
	for (int pi = 0; pi < (int)pieces.size(); pi++) {
		Piece &p = pieces[pi];
		p.oh_start = p.oh_end = 0.0f;
		if (p.kind != PK_ATOMIC || b(p.box).ruby != 1 || b(p.box).rare().ruby_ann_w <= b(p.box).rare().ruby_base_w || st(p.box).ruby_overhang != RUBY_OVERHANG_AUTO) {
			continue;
		}
		const Box &col = b(p.box);
		auto text_beside = [&](int p_from, int p_step) {
			for (int k = p_from; k >= 0 && k < (int)pieces.size(); k += p_step) {
				const Piece &q = pieces[k];
				if (q.hidden) {
					return false;
				}
				if (q.kind == PK_OPEN || q.kind == PK_CLOSE) {
					if (q.w > 0.0f) {
						return false; // the edge of an inline box (padding, border) is in between
					}
					continue;
				}
				return q.kind == PK_TEXT && q.hi > q.lo && q.w > 0.0f;
			}
			return false;
		};
		const float want = MIN((col.rare().ruby_ann_w - col.rare().ruby_base_w) / 2.0f, col.rare().ruby_ann_size / 2.0f);
		p.oh_start = text_beside(pi - 1, -1) ? want : 0.0f;
		p.oh_end = text_beside(pi + 1, 1) ? want : 0.0f;
		p.w -= p.oh_start + p.oh_end;
		used -= p.oh_start + p.oh_end;
	}
}

void InlineRun::align_line() {
	// ---- Alignment (CSS Text 3 section 7).
	TextAlign align = rs.text_align;
	bool last_like = is_last_line || forced_end;
	if (last_like && rs.text_align_last != TEXT_ALIGN_START) {
		align = rs.text_align_last;
	} else if (last_like && align == TEXT_ALIGN_JUSTIFY) {
		align = TEXT_ALIGN_START;
	}
	if (ellipsized) {
		align = TEXT_ALIGN_START; // the line overflowed before it was cut: it starts at the start edge, whatever text-align says (Chrome)
	}
	line_left = content_left + float_shift + ((first_line && !rtl) ? indent : 0.0f);
	line_width_avail = avail;
	offset = 0.0f;
	justify = false;
	switch (align) {
		case TEXT_ALIGN_START:
			offset = rtl ? line_width_avail - used : 0.0f; // a right-to-left line that is too long overflows at its left (Chrome): the offset is negative
			break;
		case TEXT_ALIGN_END:
			offset = rtl ? 0.0f : MAX(0.0f, line_width_avail - used);
			break;
		case TEXT_ALIGN_LEFT:
		case TEXT_ALIGN_WEBKIT_LEFT:
			offset = 0.0f;
			break;
		case TEXT_ALIGN_RIGHT:
		case TEXT_ALIGN_WEBKIT_RIGHT:
			offset = MAX(0.0f, line_width_avail - used);
			break;
		case TEXT_ALIGN_CENTER:
		case TEXT_ALIGN_WEBKIT_CENTER:
			offset = MAX(0.0f, floor_lu((line_width_avail - used) / 2.0f));
			break;
		case TEXT_ALIGN_JUSTIFY:
			justify = true;
			offset = rtl ? line_width_avail - used : 0.0f;
			break;
	}
}

void InlineRun::justify_line() {
	if (justify) {
		int spaces = 0;
		for (const Piece &p : pieces) {
			if (p.kind == PK_TEXT) {
				for (int i = p.lo; i < p.hi; i++) {
					if (ifc.flags[i] & F_JUST) {
						spaces++;
					}
				}
			}
		}
		float slack = line_width_avail - used;
		if (spaces > 0 && slack > 0.0f && !ellipsized) {
			float per = slack / spaces;
			for (Piece &p : pieces) {
				if (p.kind == PK_TEXT) {
					int cnt = 0;
					for (int i = p.lo; i < p.hi; i++) {
						if (ifc.flags[i] & F_JUST) {
							cnt++;
						}
					}
					p.extra = per * cnt;
					p.w += p.extra;
				}
			}
			used = line_width_avail;
			offset = 0.0f;
		}
	}
}

void InlineRun::position_pieces() {
	// Logical x positions from the line's start edge (a leading ellipsis takes the first of it).
	float x = ell_leading ? line_ell_w : 0.0f;
	natural_x = x; // where the next hidden piece goes: after the text as it was before the cut
	if (visual && rtl && ellipsized && !pieces.is_empty() && pieces[0].hidden) {
		// A right-to-left line cut at its left: what is hidden goes left of what is shown, back from where the shown text would begin
		// had the cut not taken part of it.
		int first = 0;
		while (first < (int)pieces.size() && pieces[first].hidden) {
			first++;
		}
		float end = x;
		for (int k = first; k < (int)pieces.size(); k++) {
			if (pieces[k].kind == PK_TEXT && !pieces[k].hidden) {
				end -= pieces[k].full_w > pieces[k].w ? pieces[k].full_w - pieces[k].w : 0.0f;
				break;
			}
		}
		for (int k = first - 1; k >= 0; k--) {
			end -= pieces[k].w;
			pieces[k].x = end;
		}
	}
	for (Piece &p : pieces) {
		if (p.hidden) {
			if (visual && rtl) {
				continue; // placed above
			}
			p.x = natural_x;
			natural_x += p.w;
			continue;
		}
		p.x = x;
		x += p.w;
		natural_x = p.x + (p.ellipsis && p.full_w > p.w ? p.full_w : p.w);
	}
	const float total = x + (ellipsized ? line_ell_w : 0.0f);
	(void)total;
	x_start = line_left + offset;
}

float InlineRun::phys_x(float p_logical, float p_w) {
	if (!rtl || visual) {
		return x_start + p_logical;
	}
	return x_start + (used - p_logical - p_w);
}

void InlineRun::mark_chain(BoxId p_from) {
	for (BoxId a = p_from; a != INVALID_BOX && a != p_root; a = b(a).parent) {
		if (active.find(a) >= 0) {
			break; // the rest of the chain is there already
		}
		active.push_back(a);
	}
}

bool InlineRun::quirk_counts(BoxId p_box) {
	if (!lh_quirk || quirk_text.find(p_box) >= 0) {
		return true;
	}
	const Box &qb = b(p_box);
	if (p_box == p_root) {
		// A line of nothing but a break is a line of the block's own height; so is the first line of a list item (its marker).
		return (quirk_break && !quirk_atomic && quirk_text.is_empty()) || (st(p_root).display == DISPLAY_LIST_ITEM && first_line);
	}
	return qb.border.left + qb.border.right + qb.padding.left + qb.padding.right > 0.0f;
}

void InlineRun::begin_vertical_metrics() {
	// ---- Vertical metrics of the line.
	has_content = false;
	// The boxes with content on this line, in the order they were found (a box is there with its whole chain of parents to the root).
	active.clear();
	active.push_back(p_root);
	top_rel = 0.0f;
	bottom_rel = 0.0f;
	// The line height quirk (quirks and limited quirks mode): an inline box, the line's own included, counts for the height of the
	// line only when it holds text of its own on the line or has side padding or border; a line of images is as tall as them.
	lh_quirk = dom.has_line_height_quirk();
	// (quirk_text: the boxes with text of their own on this line)
	quirk_text.clear();
	quirk_atomic = false;
	quirk_break = false;
	if (lh_quirk) {
		for (const Piece &p : pieces) {
			if (p.kind == PK_TEXT) {
				if (p.hi > p.lo) {
					if (quirk_text.find(b(p.box).parent) < 0) {
						quirk_text.push_back(b(p.box).parent);
					}
				}
			} else if (p.kind == PK_ATOMIC) {
				quirk_atomic = true;
			} else if (p.kind == PK_BREAK) {
				quirk_break = true;
			}
		}
	}
}

void InlineRun::start_line_strut() {
	if (quirk_counts(p_root)) {
		const InlineMetrics &rm = get_metrics(p_root);
		top_rel = -rm.asc;
		bottom_rel = rm.desc;
	} else {
		// No strut: the line is what its content spans, which may lie wholly on one side of the baseline.
		top_rel = 1e30f;
		bottom_rel = -1e30f;
	}
}

void InlineRun::measure_ruby_levels() {
	aligned.clear();
	// Atomic placements need their own shift; keep per piece.
	atomic_shift.clear();
	atomic_shift.resize(pieces.size());
	// The annotations of a line are at one level: from the tallest em box among its ruby bases and the deepest among its annotations, on
	// each side of the text (Blink, ruby_utils.cc). A column that gets a bigger gap than its own grows by the difference.
	ruby_ex_top.resize(pieces.size());
	ruby_ex_bot.resize(pieces.size());
	for (uint32_t k = 0; k < pieces.size(); k++) {
		ruby_ex_top[k] = ruby_ex_bot[k] = 0.0f;
	}
	// What the line's content and annotations span from the baseline (the content's em boxes, not its line box), for the room around them.
	cont_over = 0.0f;
	cont_under = 0.0f;
	ann_over = false;
	ann_under = false;
	{
		float max_base[2] = { 0.0f, 0.0f }, max_ann[2] = { 0.0f, 0.0f };
		bool any_ruby = false;
		for (const Piece &p : pieces) {
			if (p.kind == PK_ATOMIC && !p.hidden && ab_ruby(p.box) && b(p.box).rare().ruby_two) {
				const Box &col = b(p.box);
				const int side = col.rare().ruby_before ? 0 : 1;
				max_base[side] = MAX(max_base[side], col.rare().ruby_em_base);
				max_ann[side] = MAX(max_ann[side], col.rare().ruby_em_ann);
				any_ruby = true;
			}
		}
		for (int pi = 0; any_ruby && pi < (int)pieces.size(); pi++) {
			const Piece &p = pieces[pi];
			if (p.kind == PK_ATOMIC && !p.hidden && ab_ruby(p.box) && b(p.box).rare().ruby_two) {
				const int side = b(p.box).rare().ruby_before ? 0 : 1;
				flow.layout_ruby_level(p.box, max_base[side] + max_ann[side], ruby_ex_top[pi], ruby_ex_bot[pi]);
			}
		}
	}
}

void InlineRun::measure_text_piece(int pi) {
	Piece &p = pieces[pi];
	has_content = true;
	mark_chain(b(p.box).parent);
	if (ann_any && p.hi > p.lo && !p.hidden && b(p_root).ruby == 0) {
		const InlineMetrics &em_m = get_metrics(b(p.box).parent);
		HashSet<RID> faces;
		const Glyph *gl = ts->shaped_text_get_glyphs(ifc.para);
		const int gcount = ts->shaped_text_get_glyph_count(ifc.para);
		for (int gi = 0; gl && gi < gcount; gi++) {
			if (gl[gi].start >= p.lo && gl[gi].start < p.hi && gl[gi].font_rid.is_valid() && gl[gi].count > 0) {
				faces.insert(gl[gi].font_rid);
			}
		}
		const EmExtent em = ruby_run_em(flow, ifc.items[p.item].style ? *ifc.items[p.item].style : st(ifc.items[p.item].box), faces, ifc.central, ifc.frame == FRAME_LR && !ifc.central);
		cont_over = MIN(cont_over, em_m.shift - em.up);
		cont_under = MAX(cont_under, em_m.shift + em.down);
	}
	if (!ifc.used_fonts.is_empty() && p.hi > p.lo) {
		// line-height: normal counts a fallback font a glyph of this piece is drawn with (the glyphs are in the paragraph's order).
		const InlineMetrics &tm = get_metrics(b(p.box).parent);
		if (tm.align_kind == 0) {
			int lo = 0, hi = (int)ifc.used_fonts.size();
			while (lo < hi) {
				const int mid = (lo + hi) / 2;
				if (ifc.used_fonts[mid].start < p.lo) {
					lo = mid + 1;
				} else {
					hi = mid;
				}
			}
			for (int k = lo; k < (int)ifc.used_fonts.size() && ifc.used_fonts[k].start < p.hi; k++) {
				float ua = ifc.used_fonts[k].asc, ud = ifc.used_fonts[k].desc;
				if (ifc.central) {
					ua = ud = (ua + ud) / 2.0f; // the central baseline centres the content area
				} else if (ifc.frame == FRAME_LR) {
					SWAP(ua, ud); // the over side is the frame's bottom
				}
				top_rel = MIN(top_rel, tm.shift - ua);
				bottom_rel = MAX(bottom_rel, tm.shift + ud);
			}
		}
	}
}

void InlineRun::measure_atomic_piece(int pi) {
	Piece &p = pieces[pi];
	has_content = true;
	mark_chain(b(p.box).parent);
	const Item &it = ifc.items[p.item];
	const InlineMetrics &pm = get_metrics(b(p.box).parent);
	const ComputedStyle &as = st(p.box);
	float A = it.asc + ruby_ex_top[pi];
	float D = it.h - it.asc + ruby_ex_bot[pi];
	float ann_ext = 0.0f; // how far the column's annotation reaches from the baseline, on its side
	float base_up = 0.0f, base_down = 0.0f;
	if (ab_ruby(p.box)) {
		// A ruby annotation reaches past the base's line box. The line box is the base's; what the annotation needs beyond it is the
		// line's overflow (settled below, once the line's own extent is known).
		const Box &col = b(p.box);
		A -= col.rare().ruby_top + ruby_ex_top[pi];
		D -= col.rare().ruby_bottom + ruby_ex_bot[pi];
		if (col.rare().ruby_two) {
			ann_ext = col.rare().ruby_ann_ext;
			base_up = col.rare().ruby_base_up;
			base_down = col.rare().ruby_base_down;
		}
	}
	const bool lr = ifc.frame == FRAME_LR; // (see get_metrics: the over side is the frame's bottom there)
	const float over = lr ? D : A, under = lr ? A : D;
	const float p_over = lr ? pm.font_desc : pm.font_asc, p_under = lr ? pm.font_asc : pm.font_desc;
	float rel = 0.0f;
	uint8_t kind = 0;
	switch (as.vertical_align.kind) {
		case VerticalAlign::BASELINE:
			break;
		case VerticalAlign::SUB:
			rel = Math::floor((pm.font_size / 5.0f + 1.0f) * 64.0f) / 64.0f;
			break;
		case VerticalAlign::SUPER:
			rel = -Math::floor((pm.font_size / 3.0f + 1.0f) * 64.0f) / 64.0f;
			break;
		case VerticalAlign::TEXT_TOP:
			rel = over - p_over;
			break;
		case VerticalAlign::TEXT_BOTTOM:
			rel = p_under - under;
			break;
		case VerticalAlign::MIDDLE:
			rel = -(pm.style ? measure_x_height(*pm.style) : 0.0f) / 2.0f + (over - under) / 2.0f;
			break;
		case VerticalAlign::BASELINE_MIDDLE:
			rel = (over - under) / 2.0f;
			break;
		case VerticalAlign::LENGTH: {
			FontMetricsPx fm = flow.font_metrics(as);
			rel = -resolve_len(as.vertical_align.length, resolve_line_height(as, fm));
		} break;
		case VerticalAlign::TOP:
			kind = lr ? 2 : 1;
			break;
		case VerticalAlign::BOTTOM:
			kind = lr ? 1 : 2;
			break;
	}
	if (lr) {
		rel = -rel;
	}
	if (kind == 0) {
		float sh = pm.shift + rel;
		atomic_shift[pi] = sh;
		top_rel = MIN(top_rel, sh - A);
		bottom_rel = MAX(bottom_rel, sh + D);
		if (ann_any) {
			if (ab_ruby(p.box) && b(p.box).rare().ruby_two) {
				cont_over = MIN(cont_over, sh - base_up);
				cont_under = MAX(cont_under, sh + base_down);
				if (b(p.box).rare().ruby_before) {
					cont_over = MIN(cont_over, sh - ann_ext);
					ann_over = true;
				} else {
					cont_under = MAX(cont_under, sh + ann_ext);
					ann_under = true;
				}
			} else {
				cont_over = MIN(cont_over, sh - A);
				cont_under = MAX(cont_under, sh + D);
			}
		}
	} else {
		aligned.push_back({ it.h + ruby_ex_top[pi] + ruby_ex_bot[pi], kind, p.box, pi });
	}
}

void InlineRun::measure_pieces() {
	for (int pi = 0; pi < (int)pieces.size(); pi++) {
		atomic_shift[pi] = 0.0f;
		Piece &p = pieces[pi];
		switch (p.kind) {
			case PK_TEXT: {
				measure_text_piece(pi);
			} break;
			case PK_OPEN:
			case PK_CLOSE: {
				mark_chain(p.box);
				if (p.w > 0.0f) {
					has_content = true;
				}
			} break;
			case PK_BREAK: {
				has_content = true;
				mark_chain(b(p.box).parent);
			} break;
			case PK_ATOMIC: {
				measure_atomic_piece(pi);
			} break;
			case PK_OOF:
				break;
		}
	}
}

void InlineRun::settle_line_extent() {
	if (has_content) {
		for (const BoxId active_box : active) {
			if (active_box == p_root || !quirk_counts(active_box)) {
				continue;
			}
			const InlineMetrics &m = get_metrics(active_box);
			if (m.align_kind == 0) {
				top_rel = MIN(top_rel, m.shift - m.asc);
				bottom_rel = MAX(bottom_rel, m.shift + m.desc);
			} else {
				aligned.push_back({ m.asc + m.desc, m.align_kind, active_box, -1 });
			}
		}
		if (top_rel > bottom_rel) {
			top_rel = bottom_rel = 0.0f; // nothing but top or bottom aligned boxes
		}
		for (const AlignedBox &ab : aligned) {
			if (ab.kind == 1) {
				bottom_rel = MAX(bottom_rel, top_rel + ab.height);
			} else {
				top_rel = MIN(top_rel, bottom_rel - ab.height);
			}
		}
	}
	if (top_rel > bottom_rel) {
		top_rel = bottom_rel = 0.0f;
	}
	if (first_line && has_content && st(p_root).display == DISPLAY_LIST_ITEM) {
		// An outside marker that is an image sits in the item's first line (Blink puts the marker in the line box with a negative
		// margin), so the line is at least as tall above the baseline as the image: a marker of text is the line's own strut.
		for (BoxId mc = b(p_root).first_child; mc != INVALID_BOX; mc = b(mc).next_sibling) {
			const Box &mb = b(mc);
			if (mb.pseudo == PSEUDO_ELEMENT_MARKER && mb.type == BOX_BLOCK_CONTAINER && !mb.inline_level && mb.first_child != INVALID_BOX) {
				const Box &img = b(mb.first_child);
				if (img.type == BOX_REPLACED && img.style && !img.style->generated_image_url.is_empty()) {
					top_rel = MIN(top_rel, -img.intrinsic_size.y);
					bottom_rel = MAX(bottom_rel, 0.0f);
				}
			}
		}
	}
	if (forced_end) {
		has_content = true; // A line that ends with a preserved newline or <br> is never empty.
	}
}

void InlineRun::settle_annotation_overflow() {
	// The room around the line's annotations (Blink, ComputeAnnotationOverflow() and SetAnnotationOverflow()): the content's and the annotations'
	// extent against the line box give how far they overflow it and how much of it they leave. The overflow on the block-start side borrows the
	// previous line's spare room and moves the line down by the rest; the overflow on the block-end side grows the line, and the next line,
	// if it has room at its start, moves up into it.
	ann_shift_up = 0.0f; // how far this line moves back up into the previous line's overflow
	ann_grow_top = 0.0f;
	ann_grow_bottom = 0.0f; // how far the annotations' overflow made the line taller: the line box proper, which top and bottom aligned boxes meet, is inside
	if (ann_any && has_content) {
		const float line_over = top_rel, line_under = bottom_rel;
		float c_over = cont_over, c_under = cont_under;
		const float fsize = st(p_root).font_size;
		if (c_under - c_over < fsize) {
			// Probably an empty line: it secures the font size's room.
			const float half = MAX(0.0f, (line_under - line_over - fsize) / 2.0f);
			c_over = line_over + half;
			c_under = line_under - half;
		}
		if (c_over < line_over && !ann_over) {
			c_over = line_over;
		}
		if (c_under > line_under && !ann_under) {
			c_under = line_under;
		}
		const float o_over = MAX(0.0f, line_over - c_over), o_under = MAX(0.0f, c_under - line_under);
		const float s_over = MAX(0.0f, c_over - line_over), s_under = MAX(0.0f, line_under - c_under);
		float shift = o_over;
		if (ann_prev_overflow > 0.0f && s_over > 0.0f) {
			shift = -MIN(s_over, ann_prev_overflow);
		}
		if (o_over > 0.0f && ann_prev_overflow <= 0.0f && ann_prev_space > 0.0f) {
			shift = MAX(0.0f, o_over - ann_prev_space);
		}
		if (shift > 0.0f) {
			top_rel -= shift;
			ann_grow_top = shift;
		} else {
			ann_shift_up = -shift;
		}
		float grow = o_under;
		if (is_last_line) {
			grow = MAX(0.0f, o_under - (b(p_root).padding.bottom + b(p_root).border.bottom));
		}
		bottom_rel += grow;
		ann_grow_bottom = grow;
		ann_prev_overflow = is_last_line ? 0.0f : o_under;
		ann_prev_space = o_under > 0.0f ? 0.0f : s_under;
	}
}

void InlineRun::settle_line_box() {
	// A line with nothing in it is not a line box (CSS 2 section 9.4.2).
	empty_line = !has_content;
	line_h = empty_line ? 0.0f : snap_lu(bottom_rel - top_rel);
	float baseline_rel = -top_rel; // from the line top
	y_cursor -= ann_shift_up;
	line_top = y_cursor;
	baseline_y = line_top + baseline_rel;
	line_bottom = line_top + line_h;
}

void InlineRun::measure_line() {
	begin_vertical_metrics();
	start_line_strut();
	measure_ruby_levels();
	measure_pieces();
	settle_line_extent();
	settle_annotation_overflow();
	settle_line_box();
}

void InlineRun::collect_visual_fragments() {
	// The pieces are in visual order, so a box's fragment is the hull of its content and its edges.
	struct Ext {
		float x0 = INFINITY;
		float x1 = -INFINITY;
		bool has_open = false;
		bool has_close = false;
	};
	LocalVector<BoxId> order;
	HashMap<BoxId, Ext> ext;
	auto extend = [&](BoxId p_from, float p_x0, float p_x1, int p_edge) {
		for (BoxId a = p_from; a != INVALID_BOX && a != p_root; a = b(a).parent) {
			Ext *ex = ext.getptr(a);
			if (!ex) {
				order.push_back(a);
				ex = &ext.insert(a, Ext())->value;
			}
			ex->x0 = MIN(ex->x0, p_x0);
			ex->x1 = MAX(ex->x1, p_x1);
			if (a == p_from && p_edge == 1) {
				ex->has_open = true;
			} else if (a == p_from && p_edge == 2) {
				ex->has_close = true;
			}
		}
	};
	for (const Piece &p : pieces) {
		if (p.kind == PK_TEXT || p.kind == PK_ATOMIC) {
			extend(b(p.box).parent, p.x, p.x + p.w, 0);
		} else if (p.kind == PK_OPEN) {
			extend(p.box, p.x, p.x + p.w, 1);
		} else if (p.kind == PK_CLOSE) {
			extend(p.box, p.x, p.x + p.w, 2);
		}
	}
	for (BoxId a : order) {
		const Ext &ex = ext[a];
		LineFragmentRec fr = { a, ex.x0, ex.x1, ex.has_open, ex.has_close };
		const bool ltr = st(a).direction != DIRECTION_RTL;
		fr.left_edge = ltr ? (ex.has_open && !b(a).no_start_edge) : (ex.has_close && !b(a).no_end_edge);
		fr.right_edge = ltr ? (ex.has_close && !b(a).no_end_edge) : (ex.has_open && !b(a).no_start_edge);
		frag_recs.push_back(fr);
	}
}

float InlineRun::box_baseline(BoxId p_box) {
	const InlineMetrics &m = get_metrics(p_box);
	if (m.align_kind == 1) {
		return line_top + ann_grow_top + m.asc;
	}
	if (m.align_kind == 2) {
		return line_bottom - ann_grow_bottom - m.desc;
	}
	return baseline_y + m.shift;
}

void InlineRun::place_open_piece(int pi) {
	Piece &p = pieces[pi];
	if (visual) {
		return; // the stack and the fragments were settled with the order
	}
	if (p.synthetic) {
		// A cloned box that was already open: it starts again here, with its start edge.
		for (OpenRec &orc : open_recs) {
			if (orc.box == p.box) {
				orc.x0 = p.x;
				orc.first = true;
			}
		}
		return;
	}
	open_stack.push_back(p.box);
	open_recs.push_back({ p.box, p.x, true });
}

void InlineRun::place_close_piece(int pi) {
	Piece &p = pieces[pi];
	if (visual) {
		return;
	}
	if (p.synthetic) {
		// A cloned box that goes on: its fragment ends here, with its end edge, and the box stays open.
		for (int k = (int)open_recs.size() - 1; k >= 0; k--) {
			if (open_recs[k].box == p.box) {
				frag_recs.push_back({ p.box, open_recs[k].x0, p.x + p.w, open_recs[k].first, true });
				open_recs.remove_at(k);
				break;
			}
		}
		return;
	}
	// Pop the box from the stack (it is the innermost open one in well-formed content).
	for (int k = (int)open_recs.size() - 1; k >= 0; k--) {
		if (open_recs[k].box == p.box) {
			frag_recs.push_back({ p.box, open_recs[k].x0, p.x + p.w, open_recs[k].first, true });
			open_recs.remove_at(k);
			break;
		}
	}
	for (int k = (int)open_stack.size() - 1; k >= 0; k--) {
		if (open_stack[k] == p.box) {
			open_stack.remove_at(k);
			break;
		}
	}
}

void InlineRun::place_text_piece(int pi) {
	Piece &p = pieces[pi];
	Box &tb = b(p.box);
	const Item &it = ifc.items[p.item];
	const InlineMetrics &m = get_metrics(tb.parent);
	float by = box_baseline(tb.parent);
	// Chrome reports (Range.getClientRects) a pre-wrap line's leading spaces, the spaces that hang at its end and
	// a preserved newline as fragments of their own.
	if (p.hidden) {
		// Cut away by the ellipsis: where it would be, for the geometry, and nothing to draw.
		Box::HiddenText ht;
		ht.after = tb.text_fragments.size();
		ht.rect = Rect2(phys_x(p.x, p.w), by - m.font_asc, ceil_lu(p.w), m.font_asc + m.font_desc);
		tb.hidden_text.push_back(ht);
		return;
	}
	// A fragment is cut from the paragraph as a line of its own, and the Unicode bidirectional algorithm gives the white space at the
	// end of a line the direction of the paragraph (rule L1): in a right-to-left paragraph "Short " in the middle of a line, between
	// two left-to-right words, would draw its space before the word. Chrome keeps the direction the space has among its neighbours,
	// so a fragment's trailing spaces that stand between two strong characters of one direction other than the paragraph's are
	// left out of the shaped text (they draw nothing; the fragment's rectangle keeps their width).
	auto strong_dir = [&](char32_t c) {
		if ((c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF)) {
			return 1; // right to left
		}
		return ts->is_valid_letter(c) ? 2 : 0; // left to right, or neutral
	};
	auto shaped_end = [&](int p_lo, int p_hi) {
		int end_at = p_hi;
		while (end_at > p_lo && ifc.text[end_at - 1] == 0x20) {
			end_at--;
		}
		if (end_at == p_hi || end_at == p_lo || ifc.plaintext) {
			return p_hi;
		}
		int before = 0;
		for (int i = end_at - 1; i >= 0 && before == 0; i--) {
			before = strong_dir(ifc.text[i]);
		}
		int after = 0;
		for (int i = p_hi; i < ifc.text.length() && after == 0; i++) {
			after = strong_dir(ifc.text[i]);
		}
		const int para = ifc.rtl ? 1 : 2;
		return (before != 0 && before == after && before != para) ? end_at : p_hi;
	};
	auto emit = [&](int p_lo, int p_hi, float p_x, float p_w, bool p_ellipsis) {
		TextFragment f;
		const ComputedStyle &fs = it.style ? *it.style : st(p.box);
		if (p_lo == 0 && p_hi == ifc.text.length() && p.extra <= 0.0f && b(p_root).ruby == 0 && shaped_end(p_lo, p_hi) == p_hi) {
			f.shaped = whole_line_text(ts.ptr(), ifc, fs);
		} else if (p.extra <= 0.0f && fs.letter_spacing == 0.0f && fs.inherited_text().word_spacing == 0.0f) {
			// A line that is only drawn is cut from the paragraph once, whoever lays it out: a layout at another width that breaks where this one
			// did, and every row with the same text, has the same object. (A line that is stretched, or spaced by the painter, is its own.)
			f.shaped = paragraph_cache_line(ifc.para, p_lo, shaped_end(p_lo, p_hi) - p_lo);
		} else {
			text_work().line_substrs++;
			f.shaped = ts->shaped_text_substr(ifc.para, p_lo, shaped_end(p_lo, p_hi) - p_lo);
		}
		if (p.extra > 0.0f && f.shaped.is_valid() && p_lo == p.lo && p_hi == p.hi) {
			float natural = p.w - p.extra;
			ts->shaped_text_fit_to_width(f.shaped, natural + p.extra, TextServer::JUSTIFICATION_WORD_BOUND);
		}
		float fx = phys_x(p_x, p_w);
		f.rect = Rect2(fx, by - m.font_asc, ceil_lu(p_w), m.font_asc + m.font_desc);
		f.baseline = by;
		set_vertical_fields(f, by, it.style ? *it.style : st(p.box));
		f.text_start = p_lo - it.start + it.box_offset;
		f.text_end = p_hi - it.start + it.box_offset;
		f.set_style(it.style);
		f.ellipsis = p_ellipsis;
		f.ellipsis_leading = p_ellipsis && p.ell_leading;
		if (it.combine) {
			f.combined = true;
			f.set_combine_scale(combine_scale_of(it));
		}
		f.clamped = clamp_lines > 0 && li >= clamp_lines;
		f.set_unclipped_width(p_ellipsis && p.full_w > 0.0f ? MAX(p.full_w, ceil_lu(p_w)) : 0.0f); // only a cut line has a clipped part to report (a clamped line that fits its ellipsis is cut by nothing)
		tb.text_fragments.push_back(f);
		Rect2 *u = text_union.getptr(p.box);
		if (u) {
			*u = u->merge(f.rect);
		} else {
			text_union[p.box] = f.rect;
		}
	};
	auto sum_adv = [&](int p_a, int p_b) {
		float w = 0.0f;
		for (int i = p_a; i < p_b; i++) {
			w += ifc.adv[i];
		}
		return w;
	};
	int main_lo = p.lo;
	float main_x = p.x;
	float main_w = p.w - p.hyphen_w;
	if (p.line_start && !p.ellipsis && p.extra <= 0.0f && ctx_pre_wrap(tb.style) && (tb.style->white_space_collapse == WS_PRESERVE || li == 0)) {
		int a = p.lo;
		while (a < p.hi && ifc.text[a] == 0x20) {
			a++;
		}
		if (a > p.lo && a < p.hi) {
			float lw = sum_adv(p.lo, a);
			emit(p.lo, a, p.x, lw, false);
			main_lo = a;
			main_x = p.x + lw;
			main_w = p.w - lw;
		}
	}
	int main_hi = p.hi;
	int tail_from = p.hi;
	float tail_x = p.x + p.w;
	if (!p.ellipsis && p.tail_hi > p.hi && (p.last_line || p.tail_hi == it.end)) {
		// The last line's trailing preserved spaces do not hang: they belong to the text fragment. Neither do those that end their
		// text node (Chrome: `Lead ` in its own node is one rectangle, wherever the line breaks after it).
		int h = p.hi;
		while (h < p.tail_hi && (ifc.flags[h] & F_HANG) && !(ifc.flags[h] & F_NL)) {
			h++;
		}
		if (h > p.hi) {
			main_w += sum_adv(p.hi, h);
			main_hi = tail_from = h;
			tail_x += sum_adv(p.hi, h);
		}
	}
	if (!p.tail_only || main_hi > main_lo) {
		emit(main_lo, main_hi, main_x, main_w, p.ellipsis);
	}
	if (p.hyphen_w > 0.0f && !p.ellipsis) {
		// The hyphen of a line that ends at a soft hyphen: its own fragment after the text.
		const FontMetricsPx hfm = flow.font_metrics(it.style ? *it.style : st(p.box));
		if (hfm.font.is_valid()) {
			tree.keep_font(hfm.font);
			TextFragment hf;
			hf.shaped = ts->create_shaped_text();
			ts->shaped_text_add_string(hf.shaped, hyphen_text(it.style ? *it.style : st(p.box), hfm.font), hfm.font->get_rids(), hfm.size, parse_features(it.style ? *it.style : st(p.box)), String());
			const float hx = phys_x(main_x + main_w, p.hyphen_w);
			hf.rect = Rect2(hx, by - m.font_asc, ceil_lu(p.hyphen_w), m.font_asc + m.font_desc);
			hf.baseline = by;
			set_vertical_fields(hf, by, it.style ? *it.style : st(p.box));
			hf.text_start = main_hi - it.start + it.box_offset;
			hf.text_end = main_hi - it.start + it.box_offset;
			hf.set_style(it.style);
			hf.clamped = clamp_lines > 0 && li >= clamp_lines;
			tb.text_fragments.push_back(hf);
			Rect2 *hu = text_union.getptr(p.box);
			if (hu) {
				*hu = hu->merge(hf.rect);
			}
		}
	}
	if (!p.ellipsis && p.tail_hi > tail_from) {
		int a = tail_from;
		float tx = tail_x;
		int h = a;
		while (h < p.tail_hi && (ifc.flags[h] & F_HANG) && !p.last_line && !(ifc.flags[h] & F_NL)) {
			h++;
		}
		if (h > a) {
			float hw = sum_adv(a, h);
			emit(a, h, tx, hw, false);
			tx += hw;
		}
		if (h < p.tail_hi && (ifc.flags[h] & F_NL)) {
			emit(h, h + 1, tx, 0.0f, false);
		}
	}
	if (p.ellipsis) {
		ellipsis_placed = true;
	}
}

void InlineRun::place_atomic_piece(int pi) {
	Piece &p = pieces[pi];
	const Item &it = ifc.items[p.item];
	Box &ab = b(p.box);
	ab.position_hidden = p.hidden; // cut away by the ellipsis: placed where it would be, never painted or hit
	const InlineMetrics &pm = get_metrics(ab.parent);
	(void)pm;
	float base_y = 0.0f;
	bool aligned_top = false;
	bool aligned_bottom = false;
	for (const AlignedBox &abx : aligned) {
		if (abx.piece == pi) {
			aligned_top = abx.kind == 1;
			aligned_bottom = abx.kind == 2;
		}
	}
	float margin_top_y = 0.0f;
	if (aligned_top) {
		margin_top_y = line_top + (ab_ruby(p.box) ? 0.0f : ann_grow_top);
	} else if (aligned_bottom) {
		margin_top_y = line_bottom - (ab_ruby(p.box) ? 0.0f : ann_grow_bottom) - (it.h + ruby_ex_top[pi] + ruby_ex_bot[pi]);
	} else {
		base_y = baseline_y + atomic_shift[pi];
		margin_top_y = base_y - (it.asc + ruby_ex_top[pi]);
	}
	float fx = phys_x(p.x, p.w);
	Vector2 target(fx + ab.margin.left, margin_top_y + ab.margin.top);
	eng.move_box(p.box, target - ab.border_rect.position);
	if (p.oh_start != 0.0f || p.oh_end != 0.0f) {
		// A column with an annotation over the text beside it: the box is the room it takes, what is in it reaches out.
		const float shift = (rtl && !visual ? 1.0f : -1.0f) * p.oh_start;
		for (BoxId c = ab.first_child; c != INVALID_BOX; c = b(c).next_sibling) {
			flow.shift_subtree(c, Vector2(shift, 0.0f), false);
		}
		b(p.box).border_rect.size.x -= p.oh_start + p.oh_end;
	}
}

void InlineRun::place_break_piece(int pi) {
	Piece &p = pieces[pi];
	Box &bb = b(p.box);
	float fx = phys_x(p.x, 0.0f);
	bb.border_rect = Rect2(fx, line_top, 0, line_h);
}

void InlineRun::place_oof_piece(int pi) {
	Piece &p = pieces[pi];
	Box &ob = b(p.box);
	float fx = phys_x(p.x, 0.0f);
	float fy = line_top;
	if (ob.style && !ob.style->display_was_inline) {
		// A box that was block-level before it was positioned has the static position of a block: the start edge of the
		// content, and below the line the box is in when something came before it on the line.
		bool content_before = false;
		for (int k = 0; k < pi && !content_before; k++) {
			content_before = (pieces[k].kind == PK_TEXT && pieces[k].hi > pieces[k].lo) || pieces[k].kind == PK_ATOMIC;
		}
		fx = rtl ? content_left + p_content_width : content_left;
		fy = content_before ? line_bottom : line_top;
	}
	ob.border_rect = Rect2(fx, fy, 0, 0);
}

void InlineRun::place_pieces() {
	// ---- Place the pieces: fragments, atomics, static positions.
	frag_recs.clear();
	open_recs.clear();
	for (BoxId ob : open_stack) {
		open_recs.push_back({ ob, 0.0f, false });
	}
	const float mid_x = 0.0f;
	(void)mid_x;
	ellipsis_placed = false;
	if (visual) {
		collect_visual_fragments();
	}

	for (int pi = 0; pi < (int)pieces.size(); pi++) {
		Piece &p = pieces[pi];
		switch (p.kind) {
			case PK_OPEN:
				place_open_piece(pi);
				break;
			case PK_CLOSE:
				place_close_piece(pi);
				break;
			case PK_TEXT:
				place_text_piece(pi);
				break;
			case PK_ATOMIC:
				place_atomic_piece(pi);
				break;
			case PK_BREAK:
				place_break_piece(pi);
				break;
			case PK_OOF:
				place_oof_piece(pi);
				break;
		}
	}
	emit_inline_fragments();
}

void InlineRun::emit_inline_fragments() {
	// A box inside a cloned one that goes on: its fragment lies between the cloned box's repeated edges.
	auto inside_clone_edges = [&](BoxId p_box, bool p_open) {
		float w = 0.0f;
		for (const Piece &p : pieces) {
			if (!p.synthetic || p.kind != (p_open ? PK_OPEN : PK_CLOSE) || p.box == p_box) {
				continue;
			}
			for (BoxId a = b(p_box).parent; a != INVALID_BOX; a = b(a).parent) {
				if (a == p.box) {
					w += p.w;
					break;
				}
			}
		}
		return w;
	};
	// Boxes still open at the end of the line continue on the next one.
	for (const OpenRec &orc : open_recs) {
		if (!visual) {
			// (on a clamped line the box goes on to a line that is not shown: its fragment reaches where the cut text ends, not the ellipsis)
			frag_recs.push_back({ orc.box, orc.x0, (ellipsized && !rtl ? natural_x : used) - inside_clone_edges(orc.box, false), orc.first, false });
		}
	}
	if (ellipsized && !ellipsis_placed) {
		// Nothing to attach the ellipsis to; ignore.
	}
	// Boxes that were open when the line started and had no OPEN piece on it start at the line start.
	for (LineFragmentRec &fr : frag_recs) {
		if (visual) {
			break;
		}
		bool opened_here = false;
		for (const Piece &p : pieces) {
			if (p.kind == PK_OPEN && p.box == fr.box) {
				opened_here = true;
				break;
			}
		}
		if (!opened_here) {
			fr.x0 = inside_clone_edges(fr.box, true);
			fr.first = false;
		}
	}
	for (const LineFragmentRec &fr : frag_recs) {
		if (!active.has(fr.box) && !(fr.x1 > fr.x0)) {
			continue;
		}
		Box &ib = b(fr.box);
		const InlineMetrics &m = get_metrics(fr.box);
		float by = box_baseline(fr.box);
		float l_edge = rtl ? ib.margin.right : ib.margin.left;
		float r_edge = rtl ? ib.margin.left : ib.margin.right;
		float x0 = fr.x0 + (fr.first && !ib.no_start_edge ? l_edge : 0.0f);
		float x1 = fr.x1 - (fr.last && !ib.no_end_edge ? r_edge : 0.0f);
		if (visual) {
			x0 = fr.x0 + (fr.left_edge ? ib.margin.left : 0.0f);
			x1 = fr.x1 - (fr.right_edge ? ib.margin.right : 0.0f);
		}
		if (x1 < x0) {
			x1 = x0;
		}
		float pt = ib.padding.top + ib.border.top;
		float pb = ib.padding.bottom + ib.border.bottom;
		float px0, px1;
		if (!rtl || visual) {
			px0 = x_start + x0;
			px1 = x_start + x1;
		} else {
			px0 = x_start + (used - x1);
			px1 = x_start + (used - x0);
		}
		InlineFragment inf;
		inf.border_rect = Rect2(px0, by - m.font_asc - pt, px1 - px0, m.font_asc + m.font_desc + pt + pb);
		if (empty_line) {
			inf.border_rect = Rect2(px0, line_top, px1 - px0, 0.0f); // no line box: the box has no height either
		}
		inf.first = fr.first && !ib.no_start_edge;
		inf.last = fr.last && !ib.no_end_edge;
		ib.inline_fragments.push_back(inf);
		Rect2 *u = inline_union.getptr(fr.box);
		if (u) {
			*u = u->merge(inf.border_rect);
		} else {
			inline_union[fr.box] = inf.border_rect;
		}
	}
}

void InlineRun::emit_first_line_background() {
	if (fl_mode && first_line_plan.decor && !empty_line && used > 0.0f) {
		// The first line's background: the line's content, the height of the ::first-line's own font (an inline box around the line).
		const InlineMetrics &rm = get_metrics(p_root);
		InlineFragment inf;
		inf.border_rect = Rect2(x_start, baseline_y - rm.font_asc, used, rm.font_asc + rm.font_desc);
		b(p_root).inline_fragments.push_back(inf);
		b(p_root).first_line_style = first_line_plan.decor;
	}
}

void InlineRun::record_line() {
	if (!empty_line) {
		LineBox lb;
		lb.rect = Rect2(content_left, line_top, p_content_width, line_h);
		lb.baseline = baseline_y;
		lines_out.push_back(lb);
		y_cursor += line_h;
		if (li == 0) {
			keep_used = used;
			keep_offset = offset;
			keep_gap = line_top - content_top;
			keep_avail = line_width_avail;
		}
		if (e < n) {
			keep_ends.push_back(e);
		}
		if (ellipsized || justify) {
			keep_ok = false;
		}
	} else {
		keep_ok = false;
	}
}

void InlineRun::clear_past_floats() {
	// A <br clear> (a break with `clear`): the next line starts below the floats it names.
	if (forced_end && fc && !fc->floats.is_empty()) {
		for (const Item &bi : ifc.items) {
			if (bi.kind == ITEM_BREAK && bi.start == e - 1 && st(bi.box).clear != 0) {
				const float clear_to = fc->clear_bottom(st(bi.box).clear) - flo.y;
				if (clear_to > y_cursor) {
					if (e >= n && !lines_out.is_empty()) {
						lines_out.write[lines_out.size() - 1].rect.size.y += clear_to - y_cursor; // the last line: the block ends below the floats
					}
					y_cursor = clear_to;
				}
				break;
			}
		}
	}
}

void InlineRun::store_results() {
	Box &root = b(p_root);
	if (clamp_lines > 0 && lines_out.size() > clamp_lines) {
		lines_out.resize(clamp_lines); // The box is as tall as the lines it shows; the rest are laid out (Chrome reports their boxes) but not painted.
	}
	root.lines = lines_out;
	if (lines_out.size() == 1 && root.ruby == 0 && !floats_active && clamp_lines == 0) {
		// One simple line: keep what it measured, so that another text as wide can take its place (patch_text()).
		const int item = simple_text_item(ifc);
		if (item >= 0) {
			Box &tb = b(ifc.items[item].box);
			if (tb.text_fragments.size() == 1 && tb.hidden_text.is_empty() && tb.ruby == 0) {
				TextFragment &f = tb.text_fragments.write[0];
				if (!f.ellipsis && !f.combined && f.flow == 0 && f.text_start == 0 && f.text_end == n && f.rect.size.x == ceil_lu(text_advance(ifc))) {
					f.line_min = ifc_min_width(ifc);
					f.line_max = line_width(ifc, 0, n);
				}
			}
		}
	}
	for (const KeyValue<BoxId, Rect2> &kv : text_union) {
		b(kv.key).border_rect = kv.value;
	}
	for (const KeyValue<BoxId, Rect2> &kv : inline_union) {
		b(kv.key).border_rect = kv.value;
	}
	// Out-of-flow boxes with no line to sit on: the start of the content box.
	for (const Item &it : ifc.items) {
		if (it.kind == ITEM_OOF && b(it.box).border_rect.size == Vector2() && b(it.box).border_rect.position == Vector2()) {
			b(it.box).border_rect.position = Vector2(content_left, content_top);
		}
	}
	// Positioned inline boxes are containing blocks for their absolutely positioned descendants.
	for (const KeyValue<BoxId, Rect2> &kv : inline_union) {
		if (flow.establishes_positioned_cb(kv.key) && tree.positioned_children.has(kv.key)) {
			flow.layout_positioned(kv.key);
		}
	}
}

void InlineRun::record_paragraph_keep() {
	// The note the next layout of this paragraph reads (keep_paragraph()): made only for a paragraph whose lines depend on the width and on
	// nothing else that changes with it, and that every line of fits in.
	if (keep_ok && n > 0 && !lines_out.is_empty() && (int)keep_ends.size() + 1 == (int)lines_out.size() && !first_line_plan.active() && !floats_active && keep_floats_free(flow) && clamp_lines == 0 && !rtl && !ifc.vertical && ifc.frame == 0 && !ifc.has_bidi && !ifc.plaintext && b(p_root).ruby == 0 && b(p_root).mc_cut == 0 && !keep_in_columns(flow, p_root) && rs.text_wrap_style == 0 && rs.text_align_last == TEXT_ALIGN_START && !(rs.inherited_text().text_indent.kind == Length::FIXED && rs.inherited_text().text_indent.has_percent()) && b(p_root).text_fragments.is_empty() && b(p_root).inline_fragments.is_empty() && b(p_root).hidden_text.is_empty()) {
		const bool one_line = lines_out.size() == 1;
		const uint8_t align = one_line ? keep_effective_align(rs) : (uint8_t)rs.text_align;
		bool ok = one_line ? Math::abs(keep_align_offset(align, keep_avail, keep_used) - keep_offset) < 0.0001f : (align == TEXT_ALIGN_START || align == TEXT_ALIGN_LEFT || align == TEXT_ALIGN_WEBKIT_LEFT);
		int fragments = 0;
		for (const Item &it : ifc.items) {
			if (!ok) {
				break;
			}
			if (it.kind == ITEM_TEXT) {
				fragments += (int)b(it.box).text_fragments.size();
			} else if (it.kind == ITEM_OPEN) {
				const ComputedStyle &os = st(it.box);
				fragments += (int)b(it.box).inline_fragments.size();
				for (int k = 0; k < 4; k++) {
					ok = ok && !os.margin[k].has_percent() && !os.padding[k].has_percent();
				}
				ok = ok && os.position == POSITION_STATIC && b(it.box).ruby == 0;
			} else if (it.kind != ITEM_CLOSE && it.kind != ITEM_BREAK) {
				ok = false; // (atomic inlines, floats, positioned boxes and bidi controls are laid out with the paragraph and moved by it)
			}
		}
		if (ok) {
			// Every line has to fit where it is (an overflowing one is cut, aligned or broken by what the width says).
			const float full = keep_line_width(flow, content_left, p_content_width);
			int ls = 0;
			for (int i = 0; ok && i < (int)lines_out.size(); i++) {
				const int le = i < (int)keep_ends.size() ? keep_ends[i] : n;
				ok = line_width(ifc, ls, le) <= MAX(0.0f, full - (i == 0 ? indent : 0.0f)) + 1.0f / 64.0f;
				ls = le;
			}
		}
		if (ok) {
			ParagraphKeep &rec = tree.paragraph_keeps[p_root];
			rec.signature = ifc_signature(flow, ifc);
			rec.style = b(p_root).style;
			rec.ends = keep_ends;
			rec.line_count = (int)lines_out.size();
			rec.fragments = fragments;
			rec.top_gap = keep_gap;
			rec.offset = keep_offset;
			rec.used = keep_used;
			rec.align = align;
		}
	}
}

void InlineRun::lay_out_line() {
	find_line_break();
	rebuild_for_first_line();
	begin_line();
	cut_line_pieces();
	hang_soft_hyphen();
	repeat_cloned_edges();
	apply_text_overflow();
	shrink_for_ruby_overhang();
	align_line();
	justify_line();
	position_pieces();
	measure_line();
	place_pieces();
	emit_first_line_background();
	record_line();
	clear_past_floats();
}

void InlineRun::lay_out_lines() {
	for (int line_index = 0; !lines_done; line_index++) {
		li = line_index;
		lay_out_line();
	}
}

void InlineRun::settle_results() {
	store_results();
	record_paragraph_keep();
}

} // namespace

void FlowCtx::layout_inline(BoxId p_root, float p_content_width, float p_content_height) {
	Ref<TextServer> ts = TextServerManager::get_singleton()->get_primary_interface();
	FirstLinePlan first_line_plan;
	IfcLease ifc_lease(eng);
	Ifc &ifc = *ifc_lease.ifc;
	LineLease line_lease(eng);
	LineScratch &scratch = *line_lease.scratch;
	ifc.root = p_root;
	InlineBuilder builder(*this, ifc, BUILD_LAYOUT);
	bool built = false;
	if (ts.is_valid() && keep_candidate(*this, p_root)) {
		// A paragraph that was laid out before and may still break into the same lines (TXT-7): built first, its results still there.
		build_first_line_plan(*this, p_root, first_line_plan);
		if (!first_line_plan.active()) {
			builder.build(p_content_width, p_content_height);
			built = true;
			if (keep_paragraph(*this, p_root, ifc, p_content_width)) {
				return;
			}
		}
	}
	free_ifc_results(p_root);
	if (!tree.paragraph_keeps.is_empty()) {
		tree.paragraph_keeps.erase(p_root);
	}
	if (ts.is_null()) {
		return;
	}
	if (!built) {
		build_first_line_plan(*this, p_root, first_line_plan);
		if (first_line_plan.active()) {
			// The first line is broken with the first line's styles on all of the text; once its end is known the paragraph is built again
			// with those styles on the text before it only (see the line loop).
			ifc.plan = &first_line_plan;
			ifc.fl_limit = INT32_MAX;
		}
		builder.build(p_content_width, p_content_height);
	}
	b(p_root).paragraph = ifc.para;
	text_work().paragraphs_broken++;
	InlineRun run(*this, p_root, p_content_width, p_content_height, ts, first_line_plan, ifc, scratch, builder);
	run.begin_paragraph();
	run.lay_out_lines();
	run.settle_results();
}

void LayoutEngine::layout_inline_content(BoxId p_ifc_root, float p_content_width, float p_content_height) {
	if (UpdateBudget::exceeded()) {
		return;
	}
	FlowCtx ctx(*this);
	ctx.layout_inline(p_ifc_root, p_content_width, p_content_height);
}

} // namespace HtmlUI
