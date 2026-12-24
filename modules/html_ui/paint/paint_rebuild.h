/**************************************************************************/
/*  paint_rebuild.h                                                       */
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

#include "core/typedefs.h"

namespace HtmlUI {

// Why a build of the display list started over instead of patching the list the last build made (task 620). Every way out of the
// incremental build is one of these, and PaintCache counts them, so a page that falls back to a whole build can be told why:
// HtmlView.get_paint_stats() reports the counts as "rebuild_reasons" and the last one as "last_rebuild_reason".
// The names are the keys of that dictionary; a new bail-out is a new entry here, in paint_rebuild_reason_name() and in the class XML.
enum PaintRebuildReason : uint8_t {
	PAINT_REBUILD_NONE, // the build patched the last list: no reason
	PAINT_REBUILD_NO_LIST, // there is no list to patch: the first build, or one that was cleared
	PAINT_REBUILD_CACHE_OFF, // the paint cache is off (tests) or the view has no DOM
	PAINT_REBUILD_FULL_DAMAGE, // layout ran in full: every box may have moved
	PAINT_REBUILD_EPOCH_CHANGED, // something the cache keys cannot see changed (text mode, scale, base path, forms, style boxes), or the view dropped it
	PAINT_REBUILD_FONT_SIZE_ANIMATING, // a font-size is animating: text is shaped again each frame
	PAINT_REBUILD_SHADER_PICTURES, // the list holds shader() pictures, which are rendered with the list
	PAINT_REBUILD_ROOT_CHANGED, // another element is the root
	PAINT_REBUILD_TOP_LAYER_CHANGED, // a dialog or popover entered or left the top layer, or the stack changed
	PAINT_REBUILD_LAYER_ACTIVE_CHANGED, // the page went from having a top layer to not having one, or the other way
	PAINT_REBUILD_CULL_CHANGED, // culling of off-screen boxes switched on or off
	PAINT_REBUILD_ROOT_DAMAGED, // layout rebuilt the root's whole subtree
	PAINT_REBUILD_DAMAGE_TOO_LARGE, // a laid-out subtree of more than 2,048 boxes: not walked
	PAINT_REBUILD_SHADER_PICTURE_NEEDED, // a chunk to be built again needs a shader() picture rendered
	PAINT_REBUILD_ENV_UNKNOWN, // a chunk to be built again was kept for another environment than the one the chunks above it hold now
	PAINT_REBUILD_3D_CONTEXT_CHANGED, // an element became, or stopped being, a 3D rendering context or a part of one
	PAINT_REBUILD_3D_CONTEXT_DETACHED, // the 3D context of a changed element has no chunk of its own
	PAINT_REBUILD_FIXED_CHANGED, // an element with a chunk became fixed or top layer, or stopped being it
	PAINT_REBUILD_FIXED_APPEARED, // an element without a chunk became fixed or top layer
	PAINT_REBUILD_FIXED_DESCENDANT, // a chunk to be built again holds a fixed element
	PAINT_REBUILD_FOLLOW_UP_UNSETTLED, // the chunks that follow a change up the tree were still moving after the last round
	PAINT_REBUILD_COUNT
};

// The key of a reason in HtmlView.get_paint_stats() ("patched" for PAINT_REBUILD_NONE).
const char *paint_rebuild_reason_name(PaintRebuildReason p_reason);

// How the painter turned a display list into canvas items (task 620): the two ways that leave the canvas as it was or set the changed chunks in
// place, and why it took the long way (the specs of the whole list made again and matched against the canvas items, or the items made again).
// CanvasPainter counts them, and HtmlView.get_paint_stats() reports the counts as "replay_reasons" and the last one as "last_replay_reason".
enum PaintReplayReason : uint8_t {
	PAINT_REPLAY_UNTOUCHED, // nothing in the list changed: no canvas item was touched
	PAINT_REPLAY_FAST_PATH, // only the buckets, clips and layers of the chunks that changed were set in place
	PAINT_REPLAY_NO_CHUNKS, // the list has no chunk tree to patch (the painter tracks repaints, or chunk replay is off)
	PAINT_REPLAY_NOT_READY, // nothing on the canvas to patch yet: the first replay, another parent item, no data texture or no map of the chunks
	PAINT_REPLAY_REGROUP, // the chunks are grouped into buckets again (the bucket size changed, or a chunk that wants a bucket of its own)
	PAINT_REPLAY_STRUCTURE_CHANGED, // chunks came or went, or changed places
	PAINT_REPLAY_SWAP_FAILED, // a chunk was swapped for another that does not fit its bucket
	PAINT_REPLAY_CHUNK_UNMAPPED, // a chunk that changed is not in the map of the canvas
	PAINT_REPLAY_CONTAINER_UNHASHED, // a chunk that holds others changed, and what it drew before is not known
	PAINT_REPLAY_LAYER_NOT_PATCHABLE, // a chunk that holds others changed more than its layer's transform or opacity
	PAINT_REPLAY_CLIP_NOT_UPDATABLE, // the clip of a chunk could not be changed in place
	PAINT_REPLAY_BUCKET_NOT_UPDATABLE, // the bucket of a chunk could not be changed in place (its ops no longer fit its rows)
	PAINT_REPLAY_FULL_REQUESTED, // the view asked for every canvas item to be made again
	PAINT_REPLAY_FULL_NEW_CANVAS, // there was no root item, or its parent changed, or the data texture was gone
	PAINT_REPLAY_FULL_OUT_OF_ROWS, // the reconcile ran out of rows in the data texture: every item is made again
	PAINT_REPLAY_COUNT
};

const char *paint_replay_reason_name(PaintReplayReason p_reason);

} // namespace HtmlUI
