#include "css_style_sheet.h"

void CssStyleSheet::_parse() const {
	data = HtmlUI::CssStyleSheetData();
	data.source = source;
	HtmlUI::css_parse_stylesheet(source, data);
	data.source_path = get_path();
	data_valid = true;
}

void CssStyleSheet::set_source(const String &p_source) {
	if (source == p_source && data_valid) {
		return;
	}
	source = p_source;
	_parse();
	emit_changed();
}

const HtmlUI::CssStyleSheetData &CssStyleSheet::get_data() const {
	if (!data_valid) {
		_parse();
	}
	if (data.source_path != get_path()) {
		data.source_path = get_path();
	}
	return data;
}

PackedStringArray CssStyleSheet::get_errors() const {
	PackedStringArray errors;
	for (const String &e : get_data().errors) {
		errors.push_back(e);
	}
	return errors;
}

void CssStyleSheet::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_source", "source"), &CssStyleSheet::set_source);
	ClassDB::bind_method(D_METHOD("get_source"), &CssStyleSheet::get_source);
	ClassDB::bind_method(D_METHOD("get_errors"), &CssStyleSheet::get_errors);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "source", PROPERTY_HINT_MULTILINE_TEXT), "set_source", "get_source");
}
