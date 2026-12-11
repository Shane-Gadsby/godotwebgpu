#pragma once

#include "../css/css_types.h"

#include "core/io/resource.h"

// A `.css` file as a text resource. The parsed CssStyleSheetData is kept next to the source and rebuilt whenever the
// source changes; `changed` is emitted afterwards so every HtmlView using the sheet re-applies it.
class CssStyleSheet : public Resource {
	GDCLASS(CssStyleSheet, Resource);

	String source;
	mutable HtmlUI::CssStyleSheetData data;
	mutable bool data_valid = false;

	void _parse() const;

protected:
	static void _bind_methods();

public:
	void set_source(const String &p_source);
	String get_source() const { return source; }

	// The parsed sheet. The reference stays valid until the source changes (the engine is told through `changed`).
	const HtmlUI::CssStyleSheetData &get_data() const;
	PackedStringArray get_errors() const;
};
