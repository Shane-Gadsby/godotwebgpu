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
void cdp_register_resources(CdpMethodTable &r_methods); // Page.getResourceTree and getResourceContent, CSS.getPlatformFontsForNode (cdp_resources.cpp).
void cdp_register_console(CdpMethodTable &r_methods); // Runtime, Log: the console, and the queries of Runtime.evaluate (cdp_console.cpp).
void cdp_register_browser(CdpMethodTable &r_methods); // Browser, Target, Page, Runtime, Inspector, Log and the domains the frontend only switches on (cdp_browser.cpp).
void cdp_register_dom(CdpMethodTable &r_methods); // DOM (cdp_dom.cpp).
void cdp_register_overlay(CdpMethodTable &r_methods); // Overlay (cdp_overlay.cpp).
void cdp_register_css(CdpMethodTable &r_methods); // CSS (cdp_css.cpp).
void cdp_register_dom_edit(CdpMethodTable &r_methods); // DOM, the commands that change the page (cdp_dom_edit.cpp).
void cdp_register_emulation(CdpMethodTable &r_methods); // Emulation (cdp_emulation.cpp).

} // namespace HtmlUI
