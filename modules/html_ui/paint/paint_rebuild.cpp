/**************************************************************************/
/*  paint_rebuild.cpp                                                     */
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

#include "paint_rebuild.h"

const char *HtmlUI::paint_rebuild_reason_name(PaintRebuildReason p_reason) {
	switch (p_reason) {
		case PAINT_REBUILD_NONE:
			return "patched";
		case PAINT_REBUILD_NO_LIST:
			return "no_list";
		case PAINT_REBUILD_CACHE_OFF:
			return "cache_off";
		case PAINT_REBUILD_FULL_DAMAGE:
			return "full_damage";
		case PAINT_REBUILD_EPOCH_CHANGED:
			return "epoch_changed";
		case PAINT_REBUILD_FONT_SIZE_ANIMATING:
			return "font_size_animating";
		case PAINT_REBUILD_SHADER_PICTURES:
			return "shader_pictures";
		case PAINT_REBUILD_ROOT_CHANGED:
			return "root_changed";
		case PAINT_REBUILD_TOP_LAYER_CHANGED:
			return "top_layer_changed";
		case PAINT_REBUILD_LAYER_ACTIVE_CHANGED:
			return "layer_active_changed";
		case PAINT_REBUILD_CULL_CHANGED:
			return "cull_changed";
		case PAINT_REBUILD_ROOT_DAMAGED:
			return "root_damaged";
		case PAINT_REBUILD_DAMAGE_TOO_LARGE:
			return "damage_too_large";
		case PAINT_REBUILD_SHADER_PICTURE_NEEDED:
			return "shader_picture_needed";
		case PAINT_REBUILD_ENV_UNKNOWN:
			return "env_unknown";
		case PAINT_REBUILD_3D_CONTEXT_CHANGED:
			return "context_3d_changed";
		case PAINT_REBUILD_3D_CONTEXT_DETACHED:
			return "context_3d_detached";
		case PAINT_REBUILD_FIXED_CHANGED:
			return "fixed_changed";
		case PAINT_REBUILD_FIXED_APPEARED:
			return "fixed_appeared";
		case PAINT_REBUILD_FIXED_DESCENDANT:
			return "fixed_descendant";
		case PAINT_REBUILD_FOLLOW_UP_UNSETTLED:
			return "follow_up_unsettled";
		case PAINT_REBUILD_COUNT:
			break;
	}
	return "";
}

const char *HtmlUI::paint_replay_reason_name(PaintReplayReason p_reason) {
	switch (p_reason) {
		case PAINT_REPLAY_UNTOUCHED:
			return "untouched";
		case PAINT_REPLAY_FAST_PATH:
			return "fast_path";
		case PAINT_REPLAY_NO_CHUNKS:
			return "no_chunks";
		case PAINT_REPLAY_NOT_READY:
			return "not_ready";
		case PAINT_REPLAY_REGROUP:
			return "regroup";
		case PAINT_REPLAY_STRUCTURE_CHANGED:
			return "structure_changed";
		case PAINT_REPLAY_SWAP_FAILED:
			return "swap_failed";
		case PAINT_REPLAY_CHUNK_UNMAPPED:
			return "chunk_unmapped";
		case PAINT_REPLAY_CONTAINER_UNHASHED:
			return "container_unhashed";
		case PAINT_REPLAY_LAYER_NOT_PATCHABLE:
			return "layer_not_patchable";
		case PAINT_REPLAY_CLIP_NOT_UPDATABLE:
			return "clip_not_updatable";
		case PAINT_REPLAY_BUCKET_NOT_UPDATABLE:
			return "bucket_not_updatable";
		case PAINT_REPLAY_FULL_REQUESTED:
			return "full_requested";
		case PAINT_REPLAY_FULL_NEW_CANVAS:
			return "full_new_canvas";
		case PAINT_REPLAY_FULL_OUT_OF_ROWS:
			return "full_out_of_rows";
		case PAINT_REPLAY_COUNT:
			break;
	}
	return "";
}
