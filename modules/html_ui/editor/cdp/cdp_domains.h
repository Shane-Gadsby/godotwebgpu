/**************************************************************************/
/*  cdp_domains.h                                                         */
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

#include "cdp_protocol.h"

// One function per CDP domain, each in its own file, registering that domain's commands.

namespace HtmlUI {

class CdpPage;
class CdpServer;

// The element-or-text node a command names (nodeId, backendNodeId or objectId) in the page's document; false with the error filled in.
bool cdp_node_param(CdpSession &p_session, const Dictionary &p_params, NodeId &r_node, CdpResponse &r_response);

// The node as the protocol describes it, p_depth levels of its children with it (-1: all); the session notes the nodes whose children it was
// sent. The page's own events use it to tell a client of a node that is new.
Dictionary cdp_describe_node(CdpSession &p_session, const Dom &p_dom, NodeId p_node, int p_depth);
// Tells the session about every node on the way from the document to the node, so it can name the node.
void cdp_push_node_path(CdpSession &p_session, const Dom &p_dom, NodeId p_node);

// The element or node as a remote object (what Runtime and the console show as a link into the Elements panel); its objectId is the form
// DOM.resolveNode, DOM.requestNode and the other commands that take an objectId read.
Dictionary cdp_node_remote_object(CdpSession &p_session, NodeId p_node);

void cdp_register_accessibility(CdpMethodTable &r_methods); // Accessibility (cdp_accessibility.cpp).
// The page was loaded again: the clients that have the Accessibility domain are given the new root.
void cdp_accessibility_document_reloaded(CdpServer &p_server, CdpPage &p_page);
void cdp_register_animation(CdpMethodTable &r_methods); // The Animation domain (cdp_animation.cpp).
// Tells the clients that enabled the Animation domain which animations began and which ended; costs a loop over the sessions otherwise.
void cdp_animation_deliver(CdpServer &p_server, CdpPage &p_page);
void cdp_animation_deliver_session(CdpSession &p_session, uint64_t p_now);
// Puts back what a client changed of the animations' clock (the last client left, or disabled the domain).
void cdp_animation_reset(CdpPage &p_page);
void cdp_register_performance(CdpMethodTable &r_methods); // Performance, Tracing, the Profiler's recording commands and Overlay.setShowPaintRects (cdp_performance.cpp).
// Reads what the view's updates cost for the clients that enabled Performance or record a trace, and sends a finished trace; costs a loop
// over the sessions otherwise.
void cdp_performance_deliver(CdpServer &p_server, CdpPage &p_page);
void cdp_performance_deliver_session(CdpSession &p_session);
// Puts back what a client changed of the preview's debug drawing (the last client left).
void cdp_performance_reset(CdpPage &p_page);
void cdp_register_events(CdpMethodTable &r_methods); // DOMDebugger.getEventListeners, Debugger's scripts, and what the console lists under an element (cdp_events.cpp).
// The properties the console lists for an element (its listeners, bindings and click), and for the objects they hold (cdp_events.cpp).
void cdp_events_node_properties(CdpSession &p_session, NodeId p_node, Array &r_properties);
// `$0.listeners`, `.bindings` or `.pointer`: the one member as an object the console can open.
Dictionary cdp_events_node_member(CdpSession &p_session, NodeId p_node, const String &p_member);
bool cdp_events_object_properties(CdpSession &p_session, const String &p_object_id, Array &r_properties, Array &r_internal);
// A file as the protocol writes it: file:// and the absolute path.
String cdp_file_url(const String &p_file);
void cdp_register_resources(CdpMethodTable &r_methods); // Page.getResourceTree and getResourceContent, CSS.getPlatformFontsForNode (cdp_resources.cpp).
void cdp_register_console(CdpMethodTable &r_methods); // Runtime, Log: the console, and the queries of Runtime.evaluate (cdp_console.cpp).
void cdp_register_browser(CdpMethodTable &r_methods); // Browser, Target, Page, Runtime, Inspector, Log and the domains the frontend only switches on (cdp_browser.cpp).
void cdp_register_dom(CdpMethodTable &r_methods); // DOM (cdp_dom.cpp).
void cdp_register_overlay(CdpMethodTable &r_methods); // Overlay (cdp_overlay.cpp).
void cdp_register_css(CdpMethodTable &r_methods); // CSS (cdp_css.cpp).
void cdp_register_dom_edit(CdpMethodTable &r_methods); // DOM, the commands that change the page (cdp_dom_edit.cpp).
void cdp_register_emulation(CdpMethodTable &r_methods); // Emulation (cdp_emulation.cpp).

} // namespace HtmlUI
