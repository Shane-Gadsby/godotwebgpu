#pragma once

#include "../dom/html_dom.h"

// STAND-IN until parse lands: the real declarations live in `dom/html_parser.h`. At merge, replace this file's body with
// `#include "../dom/html_parser.h"` (the prototypes below are exactly the ones the lead specified).

namespace HtmlUI {

// Parses a whole document into p_dom (which the caller has cleared): <html><head/><body/></html> are always created.
Error html_parse_document(const String &p_source, Dom &r_dom, Vector<String> *r_errors = nullptr);
// Parses p_source as the children of p_context_element (innerHTML) and returns the new, detached nodes.
Error html_parse_fragment(const String &p_source, Dom &r_dom, NodeId p_context_element, Vector<NodeId> &r_new_children);

} // namespace HtmlUI
