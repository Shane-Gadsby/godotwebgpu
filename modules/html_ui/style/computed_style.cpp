#include "computed_style.h"

#include "css_values.h"

namespace HtmlUI {

float Length::resolve(float p_basis) const {
	if (kind != FIXED) {
		return 0.0f;
	}
	if (calc.is_valid()) {
		return Object::cast_to<CalcNode>(calc.ptr())->eval(p_basis);
	}
	float r = px;
	if (p_basis >= 0.0f && percent != 0.0f) {
		r += percent * p_basis / 100.0f;
	}
	return r;
}

bool Length::operator==(const Length &p_other) const {
	if (kind != p_other.kind || px != p_other.px || percent != p_other.percent) {
		return false;
	}
	if (calc.is_valid() != p_other.calc.is_valid()) {
		return false;
	}
	if (calc.is_valid()) {
		return CalcNode::equal(Object::cast_to<CalcNode>(calc.ptr()), Object::cast_to<CalcNode>(p_other.calc.ptr()));
	}
	return true;
}

float ComputedStyle::computed_line_height() const {
	switch (line_height.kind) {
		case LineHeight::LENGTH:
			return line_height.value;
		case LineHeight::NUMBER:
			return line_height.value * font_size;
		default: {
			FontMetrics m = css_get_font_metrics(*this);
			return m.ascent + m.descent + m.line_gap;
		}
	}
}

const ComputedStyle *StyleResult::get(const Dom &p_dom, NodeId p_node) const {
	NodeId id = p_node;
	while (id != INVALID_NODE && p_dom.is_alive(id)) {
		const Node &n = p_dom.get(id);
		if (n.type == NODE_ELEMENT) {
			return n.style_index >= 0 && n.style_index < styles.size() ? &styles[n.style_index] : nullptr;
		}
		id = n.parent;
	}
	return nullptr;
}

const ComputedStyle *StyleResult::get_pseudo(NodeId p_element, PseudoElement p_which) const {
	const int32_t *idx = pseudo_index.getptr((uint64_t(p_element) << 8) | uint64_t(p_which));
	if (!idx || *idx < 0 || *idx >= pseudo_styles.size()) {
		return nullptr;
	}
	int32_t s = pseudo_styles[*idx].style_index;
	return s >= 0 && s < styles.size() ? &styles[s] : nullptr;
}

} // namespace HtmlUI
