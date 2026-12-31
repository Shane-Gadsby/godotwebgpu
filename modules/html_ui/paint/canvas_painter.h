/**************************************************************************/
/*  canvas_painter.h                                                      */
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

#include "display_list.h"
#include "paint_rebuild.h"

#include "core/io/image.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/pair.h"

namespace HtmlUI {

// Replays a DisplayList into RenderingServer canvas items under one parent item (the HtmlView's own).
//
// (There are now two: the full shader below and a simple variant of the same text for runs of plain boxes, text and images, see
// simple_shader_code() in canvas_painter.cpp. Both read the same data texture; a run takes one or the other.)
// Why the shader is "one for everything" (read this before adding another): WebGPU pipeline creation stalls the page, and a
// Godot canvas item can carry only one material. So every box, border, shadow and gradient goes through ONE canvas_item
// shader (shared by all views; one material per painter) and the per-draw parameters travel in a data texture, not in
// material parameters or per-draw materials: each op writes a row of floats (as RGBA8 texels holding the IEEE bits, so the
// texture is filterable on every backend, WebGPU included) and the quad's UV, which the engine derives from the
// *source rectangle in pixels of the draw texture*, carries the row address. Plain draws through the same material (glyphs
// from TextServer, images, decoration rectangles) have UV below 2.0 and fall straight through the shader. A stacking
// context therefore needs one canvas item per run of ops, not one per material switch.
//
// Incremental replay: the display list is cut into a tree of nodes, and a node is only recorded again when its content
// changed. A node is either a run of consecutive draw ops (cut at content-defined boundaries, so an insertion does not
// shift every later cut, and capped in length) with a canvas item of its own, or a clip / layer group whose children are
// nodes in turn. Each node has a 64 bit key made from everything its ops draw (never from positions in the list or box
// ids), the new tree is matched against the previous one by key, matched nodes keep their canvas item and their rows of the
// data texture, and only the others are recorded and uploaded. The rows are handed out by a first-fit allocator over the
// texture, so a kept node's rows stay valid while others come and go. When the texture is too small (or full of holes) the
// painter falls back to the old way: free everything and record the whole list.
class CanvasPainter {
public:
	// What a filter material was last given, by group of uniforms (apply_filter_uniforms()): the next change sends the groups that differ.
	struct FilterSent {
		static constexpr int PARTS = 7;
		RID material;
		uint64_t parts[PARTS] = {};
	};

	struct Level {
		RID item; // The item children attach to.
		RID run; // Item currently receiving draw commands (a child of `item`, or `item` itself for a clip mask).
		bool draws_on_item = false; // clip masks draw their own shape on `item`.
	};

	struct Stats {
		int created = 0; // canvas items recorded by the last replay
		int texts = 0; // texts recorded by the last replay
		int msdf_batched = 0; // MSDF glyphs the last replay had made together, before the first of them was drawn (_make_msdf_glyphs())
		int msdf_batches = 0; // in how many goes: one, unless a text came up that the first did not cover
		int kept = 0; // nodes of the last replay that were matched and not touched
		int freed = 0; // canvas items freed by the last replay
		int simple_runs = 0; // of the nodes recorded by the last replay, the runs drawn by the simple variant of the painter's shader (_simple_eligible())
		int square_clips = 0; // of the nodes recorded by the last replay, the rounded clips drawn as a scissor because their content never reaches a corner (_find_square_clips())
		int fill_runs = 0; // of the nodes recorded by the last replay, the runs of plain rectangles drawn without the painter's shader (_fill_eligible())
		int interior_runs = 0; // of the nodes recorded by the last replay, the runs of box interiors drawn as plain rectangles beside the shader run that draws their rings (_box_interior())
		int rows_rewritten = 0; // runs whose op rows were rewritten in place (same canvas commands, other numbers): no item touched, no server call
		int recycled = 0; // of the nodes recorded by the last replay, the ones that took the item of a node the replay would have freed (canvas_item_clear() and record again)
		int hot_cuts = 0; // runs of the last replay that hold only ops seen changing, cut out of their neighbours (_track_ops())
		int buckets_reused = 0; // buckets a new grouping took over unread: no chunk in them changed
		int run_batches = 0; // of the runs recorded by the last replay, the draws their commands make in the engine (a texture switch starts one), as they were recorded
		int run_batches_paint_order = 0; // the same runs counted as if their commands were in paint order (what run_batches is with _plan_run() off)
		float box_quad_area = 0.0f; // px^2 the boxes recorded by the last replay put on the canvas for the painter's shader (a hoisted interior is not among them)
		float shadow_quad_area = 0.0f; // px^2 the box-shadows recorded by the last replay put on the canvas (each pixel runs the shadow's fragment code)
		int rows = 0; // rows of the data texture in use
		int grown_in_place = 0; // times the data texture grew taller without a full replay (_grow_in_place())
		int filter_params_set = 0; // material_set_param() calls the last replay made for filter uniforms (a changed blur sends its own number, not all of them)
		int viewport_renders_armed = 0; // times a layer's viewport was set to render once (a new layer or size, or a change below it): the others render only when something re-arms them
		int row_scans = 0; // rows of the data texture the last replay looked at while it placed runs (first fit, _alloc_range())
		int chunks_patched = 0; // chunk buckets patched in place on the O(changed_chunks) fast path
		int layer_item_calls = 0; // RenderingServer calls _apply_layer() made for plain layers (transform, group mode, modulate): a changed number sends its own call only
		int layers_patched = 0; // layers whose transform or opacity alone changed, set in place on the fast path (_patch_chunk_layer())
		int shader_clips = 0; // of the nodes recorded by the last replay, the rounded clips drawn by their runs' shader (task 717, PNT-4): no canvas group, no offscreen pass
		int folded_filters = 0; // of the nodes recorded by the last replay, the colour-only filters folded into their runs' shader (task 717, PNT-16): no canvas group
		bool full = false; // the last replay recorded everything
		bool uploaded = false; // the last replay uploaded the data texture
		int uploaded_rows = 0; // rows of the texture it uploaded
		bool untouched = false; // the last replay found the page as it already was and changed no canvas item
		bool chunk_fast_path = false; // the last replay updated only changed chunks without walking the full display list
		Vector<Rect2> repainted; // with set_track_repaints(): the bounds of the ops recorded again by the last replay (a full replay lists everything it records)
		Vector<int> repainted_ops; // the display list op each `repainted` entry belongs to: its rect is in that op's space (paint_map_to_view() takes it to the view)
	};

private:
	// What a run takes from the clip or the colour-only filter it is under when the group is not made (task 717): the uniforms of the two
	// ambient shaders, kept on the node that owns them (a rounded clip's, a folded filter layer's) and sent to the materials its runs use.
	struct Ambient {
		enum Kind : uint8_t {
			CLIP,
			COLOR,
		};
		Kind kind = CLIP;
		bool sent = false; // the materials hold to_clip below (CLIP)
		float shape[12] = {}; // CLIP: the clip's shape in its own space, as the ops texture holds a shape (centre and half size, then the four radii)
		float matrix[16] = {}; // COLOR: three rows and the offset of the filter's colour matrix
		Transform2D to_clip; // CLIP: world space to the clip's space, as last sent
		RID materials[2]; // the full shader's and the simple shader's material (the second also draws the plain rectangles)
	};

	struct Node {
		enum Kind : uint8_t {
			ROOT,
			RUN,
			CLIP,
			LAYER,
			BACKDROP, // backdrop-filter: a leaf of two items (copy the back buffer, then draw the filtered copy over it)
			SHADER, // a shader() image: a leaf whose item draws one rect with the user's shader (DisplayList::materials)
			VIEWPORT, // mix-blend-mode, isolation: its children draw into a viewport of their own, composited by the blend shader
		};
		Kind kind = RUN;
		RID item;
		uint64_t key = 0; // what this node itself draws (a run: its canvas commands; a group: the push op)
		uint64_t loose = 0; // CLIP drawn as a scissor: what it is made of apart from its rectangle (Spec::loose)
		uint64_t rows = 0; // RUN: what its op rows hold (the numbers the quads' UV address), apart from the commands in `key`: a change rewrites the rows in place
		uint64_t cmd_digest = 0; // only with record_digest: the digest of what was recorded apart from the rows
		RID run_material; // RUN: the material its item has now (none for a run of plain rectangles)
		bool nearest = false; // RUN: its item samples with nearest filtering
		uint64_t content = 0; // key and the keys of everything below (and, for a layer, its params)
		uint64_t params = 0; // LAYER: the transform and the exact opacity, which a match updates in place instead of recording again
		Transform2D layer_xform; // LAYER: the transform its item was last given (layer_xform_sent), so a change of the opacity alone does not send it again
		float layer_alpha = 1.0f; // LAYER: the modulate its item was last given (layer_mode 2)
		uint8_t layer_mode = 0; // LAYER: the canvas group mode its item was last given: 0 none yet, 1 a group, 2 a modulate its items inherit
		bool layer_xform_sent = false;
		uint64_t kids = 0; // VIEWPORT: what is drawn into its viewport (the keys of everything below), apart from the node's own spec
		int vp_width = 0; // VIEWPORT, projected: the size its viewport was last given (a new size is a new texture, which is empty)
		int vp_height = 0;
		bool vp_static = false; // its viewport renders once per change (UPDATE_ONCE), not every frame
		bool nested_viewport = false; // VIEWPORT: another VIEWPORT node is below it (then it renders every frame: _set_viewport_update())
		LocalVector<int32_t> run_order; // RUN: the order its ops were drawn in when it is not paint order (_plan_run()), each counted from the first op of the run; empty: paint order
		Rect2 copy_rect; // BACKDROP, VIEWPORT with a blend: the part of the render target its item asks the engine to copy (empty with copy_full: all of it)
		bool copy_full = false;
		uint64_t digest = 0; // only with record_digest: what was recorded
		uint64_t rows_digest = 0; // only with record_digest: the contents of its rows when it was recorded
		int row_start = 0;
		int row_count = 0;
		int index = -1; // draw index among its siblings
		bool in_viewport = false; // somewhere below a VIEWPORT node: what it draws is drawn into that viewport
		RID viewport; // VIEWPORT: the offscreen viewport, the canvas it draws and the item (under that canvas) its children attach to
		RID canvas;
		RID anchor;
		int light_mask = 1; // the light mask its items were last given (set_light_mask())
		bool shared_user = false; // VIEWPORT, a piece of a cut plane that draws another piece's picture (ViewportSpec::share_user): it has no viewport
		uint64_t share_id = 0; // VIEWPORT, a piece of a cut plane (ViewportSpec::share_id)
		RID applied_picture; // a shared_user's: the texture its material samples now
		RID extra_item; // BACKDROP: the item that draws the filtered backdrop (the node's own item copies the back buffer)
		RID material; // LAYER with a -godot-material or a filter, BACKDROP: the material this node made for its item
		RID extra_material; // VIEWPORT with a filter: the material of the item that draws the viewport's picture into the filter's group
		uint64_t material_hash = 0; // the MaterialSpec::params_hash (or FilterSpec::hash) last applied to it
		FilterSent filter_sent; // a filter's own material (not a pooled one): the uniforms it holds
		uint64_t filter_key = 0; // LAYER with a filter: html_ui_filter_material_key() of the pooled material it holds (0: it has none, `material` is its own)
		LocalVector<StringName> material_params; // the uniforms last set on it
		Node *parent = nullptr; // parent in the retained painter tree (null for root)
		Ambient *amb = nullptr; // CLIP drawn by its runs' shader, LAYER with a colour-only filter folded into them (the runs under it use its materials)
		bool is_group = false; // a canvas group: a clip's mask, a filter, a material, a mask or a faded layer (what is in it is not drawn in the world's space)
		LocalVector<Node *> children;
		LocalVector<Node *> chain; // VIEWPORT with stages: the viewports of every step but the last (each with the group of its step in it)
#ifdef HTML_UI_GDEXTENSION
		bool reads_backdrop = false; // its extra_item's shader reads what is behind it (backdrop-filter, a blend)
		bool reads_mipmaps = false; // ... with mip levels (a blur)
		int layer = 1; // the visibility layer its items have: see _refresh_captures()
		RID capture; // the viewport that draws what is behind it, the item that puts that picture into its group, and that item's material
		RID capture_item;
		RID capture_material;
		Vector2i capture_size;
		RID mip_item; // Compatibility: a blurring filter group's first child, which makes the engine bind the mip levels
#endif
	};

	// One node of the new tree, before it is matched against the old one.
	struct Spec {
		Node::Kind kind = Node::RUN;
		uint64_t key = 0;
		uint64_t rows = 0; // RUN: see Node::rows
		uint64_t loose = 0; // CLIP drawn as a scissor: a key without its rectangle, by which a node whose rectangle alone changed is matched (the rectangle is `params`)
		uint64_t content = 0;
		uint64_t params = 0; // LAYER: see Node::params
		uint64_t kids = 0; // groups: the content of what is inside, alone
		uint64_t extra = 0; // groups: what changes the node without changing its key (the uniforms of a -godot-material)
		bool nearest = false; // RUN: its images sample with nearest filtering
		bool square = false; // CLIP: a rounded clip whose content stays out of its corners, drawn as a scissor (_find_square_clips())
		bool simple = false; // RUN: drawn by the simple variant of the shader (_simple_eligible())
		bool fill = false; // RUN: plain rectangles drawn by the default canvas shader, no op rows (_fill_eligible())
		bool in_layer = false; // RUN: inside a layer, where no box is cut into ring and interior (_draw_run_box())
		bool interiors = false; // RUN, with fill: the interiors _build_specs() hoisted out of the shader runs in [op_begin, op_end) (the runs of one span), drawn before the first of them
		int op_begin = 0; // RUN: the ops [op_begin, op_end); groups: op_begin is the push op
		int op_end = 0;
		int first_child = -1;
		int last_child = -1;
		int next = -1;
		int bucket_id = -1; // >= 0: Spec belongs to chunk_buckets[bucket_id]
		int clip_id = -1; // >= 0: the clip of chunk_clips[clip_id]
		int layer_id = -1; // >= 0: the plain layer of chunk_layers[layer_id]
		bool is_bucket_interior = false; // true: hoisted-interiors companion of chunk_buckets[bucket_id]
	};

	// One op reference into a retained DisplayChunk (avoids copying 352-byte PaintOps when replaying chunked DisplayLists).
	struct ChunkOpRef {
		const DisplayChunk *chunk = nullptr;
		uint32_t op_index = 0;
		BoxId chunk_id = INVALID_BOX;
		uint32_t item_idx = 0;
	};

	// What _update_chunk_bucket() works out of an op, kept while the op's chunk is the same (DisplayChunk::version).
	struct OpFacts {
		uint64_t hash = 0; // _hash_op()
		uint64_t commands = 0; // _hash_op_commands() with no interior hoisted
		Rect2 interior; // _box_interior()
		Rect2 ink; // _ink_bounds()
		bool command = false; // the op has a row: its commands and its row are hashed apart
		bool has_interior = false;
		bool splits = false; // drawn as a ring and an interior, hoisted or not (_draw_run_box())
		bool bounded = false;
	};
	// One contiguous slice of ops within a DisplayChunk.
	struct BucketSlice {
		BoxId chunk = INVALID_BOX;
		uint32_t item_idx = 0;
		uint32_t op_begin = 0;
		uint32_t op_end = 0;
		uint64_t version = 0; // the chunk version `facts` and the three flags are of, or 0
		uint64_t drawn = 0; // the chunk version the bucket's items show, or 0 when that cannot be told by the version
		bool nearest = false;
		bool fill = false;
		bool simple = false;
		bool alone = false; // the only slice its bucket can have: no other shares its runs
		bool whole = false; // its boxes are drawn in one piece, not as an interior and a ring (_draws_whole())
		LocalVector<OpFacts> facts;

		BucketSlice() {}
		BucketSlice(BoxId p_chunk, uint32_t p_item_idx, uint32_t p_op_begin, uint32_t p_op_end) :
				chunk(p_chunk), item_idx(p_item_idx), op_begin(p_op_begin), op_end(p_op_end) {}
	};

	// A self-contained bucket of consecutive plain chunk slices sharing one RUN node (and optional hoisted-interiors RUN node).
	// When any chunk in the bucket changes without structural changes, only this bucket is re-hashed and rewritten/re-recorded in place.
	struct ChunkBucket {
		float facts_scale = 0.0f; // the render scale of the slices' facts
		LocalVector<BucketSlice> slices;
		Node *parent = nullptr;
		Node *run_node = nullptr;
		Node *interior_node = nullptr;
		uint64_t wrapper_hash = 0; // nonzero when slices[0] is the body of a single [PUSH_LAYER, ops..., POP_LAYER] leaf chunk
		int layers_open = 0;
		bool wrapped_layer = false;
		bool inside_rounded_clip = false;
		int clip_id = -1; // the one rounded clip around the bucket, when it is in chunk_clips
		enum Part : uint8_t {
			PART_CHUNK, // the slices are whole chunks (or a wrapped layer's body)
			PART_LEAD, // slices[0] is what a clipping box draws before its clip opens
			PART_BODY, // slices[0] is what it draws inside its clip
			PART_PIECE, // slices[0] is some of the ops of a chunk cut in pieces (cut_chunks): the buckets piece_first .. piece_first + pieces - 1
		};
		Part part = PART_CHUNK;
		int piece_first = 0;
		int pieces = 0;
		uint32_t piece_ops = 0; // the ops of the whole chunk
		bool has_prior_ink = false;
		bool nearest = false;
		bool fill = false;
		bool simple = false;
		bool has_interiors = false;
		bool valid = false;
		uint8_t lone_changes = 0; // times it was recorded again for some of its slices while text in another stood still
		LocalVector<uint8_t> hoists; // per op, with interiors: `hoisted`
	};
	// A box that clips what is inside it with a scissor, and draws nothing after that: [its own draws, PUSH_CLIP, what is inside, POP_CLIP],
	// where what is inside is either child chunks or draws of its own (a bar's label). Its
	// rectangle changes in place (a progress bar's fill), as long as a rounded one still needs no mask (_find_square_clips()).
	struct ChunkClip {
		BoxId chunk = INVALID_BOX;
		Node *node = nullptr;
		uint64_t layout = 0; // _clip_chunk_layout() of the chunk
		int body_bucket = -1; // of what it draws itself inside the clip
		bool rounded = false;
	};
	// A bucket is recorded whole when one of its chunks changes, so small ones are cheaper on a page whose boxes stay and change what they
	// show, and large ones on a page that gains and loses boxes (every bucket is walked then) or stands still (fewer draws).
	static constexpr int BUCKET_MAX_CHUNKS = 8;
	static constexpr int BUCKET_MAX_CHUNKS_SMALL = 4;
	static constexpr int STRUCTURE_CHURN_MAX = 64; // a change of structure adds an eighth of it, any other change takes 1 off
	static constexpr int BUCKET_MAX_OPS = 32;
	// A chunk that keeps changing beside text that does not (a slider and its label) gets a bucket of its own: the text is not recorded again
	// with it. Known by box, and only ever a matter of cost, so a box id that is used again does no harm.
	static constexpr int LONE_CHANGES_MIN = 8;
	static constexpr uint32_t LONE_CHUNKS_MAX = 48;
	HashSet<BoxId> lone_chunks;
	// A chunk alone in its bucket that keeps changing one of its texts while others stand still (the lines of a panel) is cut in pieces, a
	// bucket for each text.
	static constexpr int PIECES_MAX = 12;
	HashSet<BoxId> cut_chunks;
	void _cut_chunk(const DisplayChunk *p_chunk, LocalVector<uint32_t> &r_starts) const;
	bool regroup_lone = false; // the next replay makes the buckets again
	bool rejoin_due = false; // the next replay puts what was split off back with its neighbours (rejoin())
	bool _bucket_takes(const ChunkBucket &p_bucket, BoxId p_chunk) const { return lone_chunks.is_empty() || !(lone_chunks.has(p_chunk) || (!p_bucket.slices.is_empty() && lone_chunks.has(p_bucket.slices[p_bucket.slices.size() - 1].chunk))); }
	void _note_lone_change(ChunkBucket &r_bucket, const DisplayList &p_list, bool p_text_still);

	RID ops_texture;
	RID material; // the full shader's, made on first use: _full_material()
	RID simple_material; // the same data texture, the simple variant of the shader (made with the first run that takes it)
	RID mask_material; // rounded clips only: see mask_shader_code()
	// The materials of filter layers, one for each set of uniforms. Layers with the same filter (the 16 icons of a row with one outline)
	// share it, so the engine draws their groups in one batch instead of one draw each (a batch ends where the material changes).
	struct PooledFilter {
		RID material;
		int refs = 0;
	};
	HashMap<uint64_t, PooledFilter> filter_pool;
	void _acquire_filter_material(Node *p_node, const FilterSpec &p_spec);
	void _release_filter_material(Node *p_node);
	int tex_pages = 0;
	int tex_rows = 0; // rows per page
	Vector<uint8_t> ops_bytes; // RGBA8 image data of the whole data texture.
	LocalVector<uint8_t> row_used; // one flag per row of the texture
	int row_hint = 0; // no free row below this one
	static constexpr int FIT_CLASSES = 16; // _alloc_range(): the size classes of the start hints (1 row, 2, ... 15, 16 or more)
	bool fit_hints = true; // tests: _alloc_range() without its start hints
	LocalVector<int> fit_hint; // by size class: no free run of that many rows (or more) starts before this row
	static constexpr uint32_t UPRIGHT_ORIGINS_MAX = 8192;
	int rows_used_count = 0; // maintained incrementally by _alloc_range/_free_range
	int next_row = 0; // rows handed out to the node being recorded (page-major: page = row / tex_rows)
	int row_limit = 0;
	bool rows_dirty = false; // rows were written since the last upload
	LocalVector<Vector2i> dirty_rows; // which ones: (first row of the texture, count), unsorted, until they are uploaded
	bool alloc_failed = false;

	Node *root = nullptr;
	LocalVector<Spec> specs;
	static constexpr uint8_t CLIP_SQUARE = 1; // a rounded PUSH_CLIP drawn as a scissor
	static constexpr uint8_t CLIP_IDLE = 2; // a scissor PUSH_CLIP with nothing reaching past it, and its POP_CLIP: both are left out
	LocalVector<uint8_t> square_clips; // per op of the display list: the CLIP_* bits of a PUSH_CLIP
	LocalVector<uint8_t> hoisted; // per op of the display list: a PAINT_BOX whose interior is drawn by the run of interiors before its run (_box_interior())
	bool split_boxes = true;
	static constexpr float QUAD_UV_BASE = 65536.0f; // (in the shaders too)
	bool quads_on_text = _env_on("GODOT_HTML_UI_TEXT_TEXTURE"); // _draw_quad(): quads draw with the texture of the text beside them, and a box's interior that is not large stays in its run, as a rectangle of one colour
	RID quad_texture; // the texture quads draw with, and the font it is of
	RID quad_font;
	int64_t quad_font_size = 0;
	uint64_t quad_font_serial = 0;
	uint64_t quad_key = QUAD_KEY; // _plan_key() of a quad in the run being recorded: that of the text whose texture it draws with
	static constexpr uint64_t QUAD_KEY = 0xDA7A7E87ULL;
	void _find_quad_texture(const Spec &p_spec);
	bool _drawn_apart(const Rect2 &p_interior) const { return !quads_on_text || p_interior.get_area() >= FILL_MIN_AREA; }
	bool order_by_texture = _env_on("GODOT_HTML_UI_ORDER"); // _plan_run(): a run draws its ops grouped by texture where their ink does not overlap
	bool shadow_rings = _env_on("GODOT_HTML_UI_SHADOW_RING"); // _draw_shadow(): an outer shadow is drawn as the frame around the part of its box that hides it
	bool quiet_layers = _env_on("GODOT_HTML_UI_QUIET_LAYERS"); // _set_viewport_update(): a layer whose content stands still renders once per change, not every frame
	bool idle_clips = _env_on("GODOT_HTML_UI_IDLE_CLIP"); // a scissor that cuts nothing is left off (tasks 933, 1011)

	// What the dropped clips of a chunk's box were, and the chunk without them (_chunk()).
	struct ElidedChunk {
		LocalVector<uint32_t> pushes; // which PUSH_CLIP of the chunk's ops (0 the first)
		LocalVector<RoundedRect> shapes; // their shapes when they were left out
		const DisplayChunk *source = nullptr;
		uint64_t source_version = 0;
		DisplayChunk copy;
		~ElidedChunk() { copy.tables = nullptr; } // the source's
	};
	// What a chunk inside clips that were left out must keep to.
	struct ClipHold {
		Rect2 rect;
		LocalVector<Rect2> corners; // the rounded corners of those clips
	};
	HashMap<BoxId, ElidedChunk *> elided_chunks;
	HashMap<BoxId, ClipHold> clip_holds;
	int elided_clips = 0; // left out by the last grouping

	static bool _hold_admits(const ClipHold &p_hold, const Rect2 &p_ink);
	static ClipHold _hold_inside(const ClipHold *p_hold, const RoundedRect &p_shape);
	const DisplayChunk *_chunk(const DisplayList &p_list, BoxId p_box) const;
	void _filter_chunk(ElidedChunk &r_elided, const DisplayChunk *p_c) const;
	void _clear_elided();
	bool _note_idle_clips();
	bool _check_clips(const DisplayList &p_list, BoxId p_box, const ClipHold *p_hold, bool p_check, bool p_deep);
	bool _left_out_clip_changed(const DisplayList &p_list, BoxId p_box) const;
	bool _idle_clips_still_hold(const DisplayList &p_list);
	bool shader_clips = _env_on("GODOT_HTML_UI_SHADER_CLIP"); // _wants_ambient(): a rounded clip with only runs in it is drawn by their shader, not as a canvas group (PNT-4)
	bool fold_filters = _env_on("GODOT_HTML_UI_FOLD_FILTER"); // _wants_ambient(): a colour-only filter on runs is folded into their shader (PNT-16)
	Transform2D world; // where the view's canvas item is in its canvas: a clip drawn by shader is placed by it (set_world())
	bool world_valid = false; // false for a painter whose parent item is not the view's own (a transition's snapshot, a drag ghost): it draws every clip as a group
	LocalVector<Node *> ambients; // the nodes that have an Ambient
	bool ambient_dirty = false; // a layer moved, or the world: the clips' transforms are worked out again (_refresh_ambients())
	int _wants_ambient(const Node *p_parent, const Spec &p_spec) const; // an Ambient::Kind + 1, or 0
	bool _subtree_is_runs(const Spec &p_spec) const;
	bool _filter_folds(const FilterSpec &p_filter, float r_matrix[16]) const;
	void _setup_ambient(Node *p_node, const Spec &p_spec, int p_kind);
	RID _ambient_material(Node *p_provider, bool p_simple);
	Node *_ambient_of(Node *p_node) const;
	void _send_ambient(const Ambient &p_amb, RID p_material) const;
	void _refresh_ambients();
	void _release_ambient(Node *p_node);
#ifdef HTML_UI_GDEXTENSION
	bool copy_rects = false; // stock Godot's RenderingDevice renderer reads the rectangle of a copy as untransformed pixels: copy the whole target
#else
	bool copy_rects = _env_on("GODOT_HTML_UI_COPY_RECT"); // _record_backdrop(), _apply_viewport(): a backdrop copy is the element's rectangle, not the whole render target
#endif
	// What the painter has seen change, by op (_track_ops()): the runs are cut around ops that changed lately so that one changing text
	// does not record its neighbours again. The key is the op's box, type, fragment and place among the ops of the same three.
	struct OpTrack {
		uint64_t hash = 0;
		uint32_t changed = 0; // the replay number at which the hash last differed
	};
	HashMap<uint64_t, OpTrack> op_track;
	LocalVector<uint32_t> op_hot; // per op of the display list: 0, or the group (the DOM node) of an op that changed in the last HOT_QUIET replays
	uint32_t replay_serial = 0;
	int hot_runs = 0; // runs of the specs just built that hold hot ops only
	bool hot_cuts_enabled = true;
	bool cuts_off = false; // too many ops changing: no cuts (_track_ops())
	HashSet<const ComputedStyle *> msdf_resolved; // the styles whose MSDF fonts this replay has resolved already
	bool rows_only = false; // _rewrite_rows(): the draw functions write their rows and add no canvas command
	LocalVector<Level> stack;
	RID parent_item;
	RID parent_viewport; // the viewport the page is drawn into: the layers' viewports are rendered before it
	float render_scale = 1.0f; // device pixels per layout pixel, for the resolution of the layers' viewports
	const LayoutTree *tree = nullptr;
	const DisplayList *list = nullptr;
	bool using_chunk_ops = false;
	mutable const ChunkTables *active_tables = nullptr;
	LocalVector<ChunkOpRef> chunk_ops;
	LocalVector<ChunkBucket> chunk_buckets;
	int structure_churn = STRUCTURE_CHURN_MAX / 2;
	bool small_buckets = false; // from churn 0 until it is back at half of the maximum, so a page between the two does not swap back and forth
	bool _choose_bucket_size(const DisplayList &p_list);
	// The buckets of the last replay, while a list whose structure changed is grouped again (_build_specs_chunks()).
	LocalVector<ChunkBucket> old_buckets;
	LocalVector<uint8_t> old_unchanged; // by index: every chunk is what the bucket shows
	float buckets_scale = 0.0f; // the render scale and the size the buckets were made at
	bool buckets_small = false;
	int buckets_reused = 0;
	void _note_bucket_drawn(ChunkBucket &r_bucket, int p_begin);
	int _old_bucket_at(int p_op, const DisplayChunk *p_c, int p_layers_open) const;
	// A chunk whose first op is a plain layer (a transform or an opacity, nothing else): when only that transform or opacity changes, the layer's
	// item takes it in place and nothing else is looked at (an element that moves or fades: a transition, an effect).
	struct ChunkLayer {
		BoxId chunk = INVALID_BOX;
		Node *node = nullptr; // bound by _bind_node()
		uint64_t shape = 0; // _hash_chunk_own_ops() of the chunk without the layer's transform and opacity
		bool keeps_pixels = false; // _layer_keeps_pixels() of the op the layer was recorded with: what is below it is drawn by it
	};
	LocalVector<ChunkLayer> chunk_layers;
	LocalVector<int32_t> chunk_to_layer; // by box id: the chunk_layers entry, or -1
	bool _patch_chunk_layer(BoxId p_chunk, const DisplayList &p_list);
	LocalVector<ChunkClip> chunk_clips;
	LocalVector<int32_t> chunk_to_clip; // by box id: the chunk_clips entry, or -1
	void _walk_chunk(const DisplayList &p_list, const DisplayChunk *p_chunk, LocalVector<ChunkOpRef> &r_ops);
	static int _clip_chunk_lead(const DisplayChunk *p_c);
	uint64_t _clip_chunk_layout(const DisplayChunk *p_c, int p_lead) const;
	bool _update_chunk_clip(ChunkClip &r_clip, const DisplayList &p_list);
	LocalVector<int32_t> chunk_to_bucket; // indexed by BoxId (-1 when not in a ChunkBucket)
	LocalVector<uint64_t> non_bucket_chunk_hash; // indexed by BoxId (0 = uncached/must fall back; nonzero = hash of own ops/items of a non-bucket chunk)
	bool chunk_map_valid = false;
	// Replays since the painter was made, by PaintReplayReason (sized by the first one: a painter that never replays holds nothing).
	Vector<uint32_t> replay_counts;
	uint8_t last_replay = PAINT_REPLAY_UNTOUCHED;
	bool chunk_replay_enabled = true;
	const DisplayList *last_list_ptr = nullptr;
	uint64_t last_list_serial = 0;
	Stats stats;

	_FORCE_INLINE_ int _op_count() const {
		return using_chunk_ops ? (int)chunk_ops.size() : list->ops.size();
	}
	_FORCE_INLINE_ const PaintOp &_op_at(int p_i) const {
		return using_chunk_ops ? chunk_ops[p_i].chunk->ops[chunk_ops[p_i].op_index] : list->ops[p_i];
	}
	_FORCE_INLINE_ void _select_tables(int p_i) const {
		if (using_chunk_ops) {
			active_tables = chunk_ops[p_i].chunk->tables;
		}
	}
	_FORCE_INLINE_ const Vector<PolygonSpec> &_polygons() const { return active_tables ? active_tables->polygons : list->polygons; }
	_FORCE_INLINE_ const Vector<MaskSpec> &_masks() const { return active_tables ? active_tables->masks : list->masks; }
	_FORCE_INLINE_ const Vector<Gradient> &_gradients() const { return active_tables ? active_tables->gradients : list->gradients; }
	_FORCE_INLINE_ const Vector<Ref<StyleBox>> &_styleboxes() const { return active_tables ? active_tables->styleboxes : list->styleboxes; }
	_FORCE_INLINE_ const Vector<MaterialSpec> &_materials() const { return active_tables ? active_tables->materials : list->materials; }
	_FORCE_INLINE_ const Vector<FilterSpec> &_filters() const { return active_tables ? active_tables->filters : list->filters; }
	_FORCE_INLINE_ const Vector<ViewportSpec> &_viewports() const { return active_tables ? active_tables->viewports : list->viewports; }
	_FORCE_INLINE_ const Vector<GlyphFx> &_glyph_fx() const { return active_tables ? active_tables->glyph_fx : list->glyph_fx; }

	bool record_digest = false;
	bool track_repaints = false;
	float brightness = 1.0f;
	int default_filter = 0; // set_texture_filter()
	int light_mask = 1; // set_light_mask()
	RID page_material; // set_page_material()
	bool root_group = false; // the page is the picture of a viewport of its own, drawn through page_material (_setup_page_viewport())
	Size2 page_size; // set_page_size()
	Size2 page_applied_size;
	float page_applied_scale = 0.0f;
	uint64_t cur_digest = 0;

	RID _new_item(RID p_parent);
	void _apply_filter(Node *p_node);
	void _apply_light_mask(Node *p_node);
	int _count_stale_light_masks(const Node *p_node) const;
	void _setup_page_viewport(RID p_parent);
	void _apply_page_viewport();
	RID _viewport_parent() const;
	RID _run();
	RID _full_material();
	float *_alloc_rows(int p_count, int &r_row);
	void _ensure_capacity(int p_rows);
	bool _grow_in_place(int p_rows);
	bool grow_in_place = _env_on("GODOT_HTML_UI_GROW"); // _grow_in_place(): the data texture grows taller under the same RID, with nothing recorded again
	void _upload();
	void _draw_quad(RID p_item, const Rect2 &p_rect, int p_row, bool p_solid = false);
	static bool _env_on(const char *p_name); // true unless the environment variable is set to 0
	static int _frame_strips(const Rect2 &p_outer, const Rect2 &p_hole, Rect2 *r_strips);
	bool _shadow_hole(const RoundedRect &p_box, Rect2 &r_hole) const;
	void _plan_run(const Spec &p_spec, LocalVector<int32_t> &r_order, int &r_batches, int &r_batches_paint_order) const;
	bool _plan_key(const PaintOp &p_op, uint64_t &r_key, Rect2 &r_ink, bool &r_bounded) const;
	void _set_copy_rect(Node *p_node, const Rect2 &p_rect, float p_reach);
#ifdef HTML_UI_GDEXTENSION
	// Stock Godot's RenderingDevice renderers give a back buffer copy an alpha of 1 everywhere. Where the target is one of the painter's
	// transparent viewports, a backdrop-filter or blend reads instead a canvas group of its own, filled with the picture of a second
	// viewport that draws the same canvas up to it.
	bool has_backdrop_readers = false;
	void _refresh_captures();
	void _capture_walk(Node *p_node, Node *p_context, int p_layer, int &r_readers, bool p_in_group);
	void _capture_setup(Node *p_node, Node *p_context);
	void _capture_release(Node *p_node);
	void _set_mip_reader(Node *p_node, bool p_wanted);
#endif

	int _alloc_range(int p_count);
	void _free_range(int p_start, int p_count);
	void _begin_record(RID p_item, int p_start, int p_count);
	void _end_record(Node *p_node);
	uint64_t _rows_digest(int p_start, int p_count) const;
	int _count_rows_used() const;

	void _find_square_clips();
	void _build_specs(const LayoutTree &p_tree, const DisplayList &p_list);
	void _build_specs_chunks(const LayoutTree &p_tree, const DisplayList &p_list);
	// _build_specs_chunks() in steps: the state it carries (SpecsFold), and one function for each kind of chunk or op it meets. The ones that
	// return bool say whether they took the op (the next one is tried when not).
	struct SpecsFold;
	struct SpecsKind;
	int _specs_rounded_clip_id(const SpecsFold &s) const;
	bool _specs_last_slice_whole(const SpecsFold &s) const;
	void _specs_flush_run(SpecsFold &s);
	void _specs_close_span(SpecsFold &s);
	void _specs_close_group(SpecsFold &s);
	void _specs_feed_draw_op(SpecsFold &s, int p_i, bool p_nearest, bool p_fill, bool p_simple, uint32_t p_hot_op, bool p_allow_mask_cut, bool p_whole);
	bool _specs_chunk_bucket(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind);
	bool _specs_cut_chunk(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind, int p_len);
	bool _specs_take_old_bucket(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind, int p_len);
	void _specs_open_bucket(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind, int p_len);
	bool _specs_wrapped_layer(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind);
	bool _specs_clip_body(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind);
	bool _specs_clip_lead(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind);
	void _specs_plain_op(SpecsFold &s, int i, const DisplayList &p_list);
	void _count_replay(PaintReplayReason p_reason);
	bool _ops_range_is_bucketable(const DisplayChunk *p_c, uint32_t p_begin, uint32_t p_end, int p_layers_open, bool &r_nearest, bool &r_fill, bool &r_simple) const;
	bool _chunk_slice_is_bucketable(const DisplayChunk *p_c, uint32_t p_item_idx, int p_layers_open, bool &r_nearest, bool &r_fill, bool &r_simple) const;
	bool _chunk_wrapped_layer_is_bucketable(const DisplayChunk *p_c, int p_layers_open, bool &r_nearest, bool &r_fill, bool &r_simple, uint64_t &r_wrapper_hash) const;
	bool _swap_chunk(BoxId p_gone, BoxId p_came, const DisplayList &p_list);
	PaintReplayReason _try_replay_changed_chunks(const LayoutTree &p_tree, const DisplayList &p_list); // PAINT_REPLAY_FAST_PATH, or why the changed chunks were not set in place
	bool _update_chunk_bucket(ChunkBucket &r_bucket, const DisplayList &p_list, bool p_clip_checked = false);
	void _invalidate_ancestors_and_viewports(Node *p_parent);
	// r_with_params: the hash a call with p_layer_params would give, made in the same walk; r_layers: the plain layers pushed in the chunk.
	uint64_t _hash_chunk_own_ops(const DisplayChunk *p_c, bool p_layer_params = true, uint64_t *r_with_params = nullptr, int *r_layers = nullptr) const;
	void _rebuild_chunk_to_bucket(const DisplayList &p_list);
	int _add_spec(int p_parent, const Spec &p_spec);
	uint64_t _hash_op(const PaintOp &p_op) const;
	uint64_t _hash_op_compute(const PaintOp &p_op) const;
	int _run_rows(int p_begin, int p_end) const;
	void _reconcile(Node *p_node, int p_spec);
	void _bind_node(Node *p_node, const Spec &p_spec);
	void _bind_kept(Node *p_node, int p_spec);
	Node *_create_node(Node *p_parent, int p_spec);
	void _record_run(Node *p_node, const Spec &p_spec);
	void _setup_run(Node *p_node, const Spec &p_spec);
	bool _rewrite_rows(Node *p_node, const Spec &p_spec);
	Node *_recycle_run(Node *p_node, const Spec &p_spec);
	void _track_ops();
	uint64_t _hash_op_commands(const PaintOp &p_op, uint64_t p_full, const Rect2 *p_interior) const;
	static constexpr uint32_t HOT_QUIET = 120; // replays an op stays cut out after it last changed
	static constexpr int HOT_OPS_MAX = 48; // more changing ops than this and the replay cuts none (and not again until under half of it)
	bool _fill_eligible(const PaintOp &p_op) const;
	static int _ring_strips(const Rect2 &p_outer, const Rect2 &p_interior, Rect2 *r_strips);
	bool _layer_keeps_pixels(const PaintOp &p_op) const;
	bool _box_interior(const PaintOp &p_op, Rect2 &r_interior) const;
	bool _box_hollow(const PaintOp &p_op, Rect2 &r_inside) const;
	bool _box_inside(const PaintOp &p_op, Rect2 &r_interior) const;
	bool _ink_bounds(const PaintOp &p_op, Rect2 &r_bounds) const;
	bool _clip_ink(const PaintOp &p_op, Rect2 &r_ink, const Rect2 *p_within = nullptr) const;
	static bool _glyph_ink(const TextFragment &p_frag, Rect2 &r_ink);
	// Chunks whose text once grew past a clip that was left out by its glyphs (_glyph_ink()). That records the page again, so a text that
	// goes in and out is held to the bounds of its line from then on, and after a few of them so is every text of the page (task 1008).
	static constexpr uint32_t MAX_GLYPH_CLIP_MISSES = 8;
	HashSet<BoxId> glyph_clip_misses;
	bool _by_glyphs(BoxId p_chunk) const { return glyph_clip_misses.size() < MAX_GLYPH_CLIP_MISSES && !glyph_clip_misses.has(p_chunk); }
	static bool _clip_holds(const Rect2 &p_clip, const Rect2 &p_ink);
	bool _simple_eligible(const PaintOp &p_op) const;
	void _record_fill_run(Node *p_node, const Spec &p_spec);
	static constexpr float FILL_MIN_AREA = 16384.0f; // px^2 of layout: 128 x 128
	// The interiors of a slice alone in its bucket share their run with nothing: below this much of them in all (px^2 of layout), the two
	// draw calls of a run of their own cost more than shading them does.
	static constexpr float LONE_INTERIOR_AREA = 16384.0f;
	bool _draws_whole(const DisplayChunk *p_chunk, uint32_t p_begin, uint32_t p_end) const;
	static constexpr float INTERIOR_MIN_AREA = 256.0f; // px^2 of layout: the least interior worth a rectangle of its own and four strips
	void _record_group(Node *p_node, const Spec &p_spec);
	void _apply_layer(Node *p_node, const PaintOp &p_op);
	bool _clip_is_scissor(const PaintOp &p_op, bool p_square) const;
	void _apply_clip(Node *p_node, const PaintOp &p_op);
	uint64_t _layer_params(const PaintOp &p_op) const;
	void _free_node(Node *p_node);
	void _clear_tree();
	uint64_t _fold_digest(const Node *p_node) const;
	bool _check_node(const Node *p_node, LocalVector<int> &r_owner, int p_depth, String &r_error) const;

	void _draw_box(const PaintOp &p_op, bool p_snap = true, const Rect2 *p_interior = nullptr, bool p_in_place = false);
	void _draw_run_box(const Spec &p_spec, int p_i, const PaintOp &p_op);
	void _draw_shadow(const PaintOp &p_op);
	void _draw_polygon(const PaintOp &p_op);
	bool _write_gradient(float *f, const Gradient &p_gradient, const Rect2 &p_tile, const RoundedRect &p_shape, uint8_t p_repeat_flags, const Color &p_underlay = Color(0, 0, 0, 0), const Vector2 &p_period = Vector2());
	int _mask_rows(const MaskSpec &p_mask) const;
	int _mask_layer_rows(const MaskLayerSpec &p_layer) const;
	void _write_polygon(float *f, const PolygonSpec &p_poly);
	int _layer_rows(const Spec &p_spec) const;
	uint64_t _mask_digest(const PaintOp &p_op, const MaskSpec &p_mask) const;
	void _write_mask(Node *p_node, const MaskSpec &p_mask);
	void _apply_mask(Node *p_node, const PaintOp &p_push, const MaskSpec &p_mask);
	int _clip_rows(const PaintOp &p_op) const;
	void _draw_gradient(const PaintOp &p_op);
	void _draw_image(const PaintOp &p_op);
	void _draw_stylebox(const PaintOp &p_op);
	void _apply_material(Node *p_node, const MaterialSpec &p_spec);
	void _record_shared_plane(Node *p_node, const ViewportSpec &p_spec);
	void _link_shared(Node *p_node);
	void _relink_shared();
	HashMap<uint64_t, Node *> share_owners; // the node with the picture of a cut plane, by ViewportSpec::share_id
	LocalVector<Node *> share_users; // the nodes that draw one of those pictures
	void _apply_filter(Node *p_node, const FilterSpec &p_spec);
	void _set_group_opacity(RID p_item, const PaintOp &p_op);
	void _record_viewport(Node *p_node, const Spec &p_spec);
	void _record_stages(Node *p_node, const ViewportSpec &p_spec);
	void _apply_stages(Node *p_node, const ViewportSpec &p_spec);
	void _apply_viewport(Node *p_node, const ViewportSpec &p_spec);
	void _set_viewport_update(Node *p_node, bool p_static, int p_width, int p_height, bool p_guard_nesting);
	uint64_t _viewport_hash(const ViewportSpec &p_spec) const;
	void _record_backdrop(Node *p_node, const Spec &p_spec);
	void _record_shader(Node *p_node, const Spec &p_spec);
	void _draw_text(const PaintOp &p_op);
	// The text of a fragment laid out in a vertical frame (layout/layout_frame.h): glyphs set sideways are drawn turned a quarter, the
	// ones that stand upright are drawn as they are, each in its cell along the line. p_offset moves the whole of it (a text-shadow).
	void _draw_vertical_text(const Box &p_box, const TextFragment &p_frag, const ComputedStyle *p_style, const RID &p_canvas, const Vector2 &p_offset, const Color &p_color, bool p_msdf, const GlyphFx *p_fx = nullptr, bool p_alpha_only = false);
	// text-emphasis: a mark over (or under, right of, left of) every glyph that is not a space, along the fragment p_frag.
	void _draw_emphasis(const Box &p_box, const TextFragment &p_frag, const ComputedStyle *p_style, const RID &p_canvas, const Color &p_color, const GlyphFx *p_fx = nullptr);
	HashMap<uint64_t, Vector2> upright_origins; // (font, size, glyph) -> where a glyph that stands upright has its origin from the middle of its cell's start
	// What a text with a typewriter or effects is drawn with, glyph by glyph: the GlyphFx of each glyph of the shaped text, and the
	// transform the run is under (a glyph's own turn and scale go on top of it).
	struct GlyphFxDraw {
		const GlyphFx *states = nullptr;
		int count = 0;
		Transform2D base;
		bool alpha_only = false; // a text-shadow takes the effects' opacity, not their colour
		bool all_visible = true; // the whole fragment is shown: its ellipsis and hyphen are too
	};
	void _make_msdf_glyphs(const TextFragment &p_frag, const ComputedStyle *p_style);
	void _draw_glyphs(const RID &p_shaped, const RID &p_canvas, const Vector2 &p_pos, const Color &p_color, bool p_msdf, float p_outline = 0.0f, float p_scale = 1.0f, const GlyphFxDraw *p_fx = nullptr, bool p_union = false, int p_glyph_from = 0, int p_glyph_to = -1);

public:
	// Brings the canvas items under p_parent (Control::get_canvas_item()) in line with the list: records what changed, keeps
	// the rest. p_full records the whole list again (fonts, sheets or the like changed in ways the keys cannot see).
	void replay(const LayoutTree &p_tree, const DisplayList &p_list, RID p_parent, bool p_full = false);
	void clear();
	// Where the page is drawn: the viewport (so the viewports of blend layers are rendered first) and its scale to the screen.
	void set_environment(RID p_parent_viewport, float p_scale);
	// Where the view's canvas item is in its canvas (Control::get_global_transform()), and whether the painter draws straight under it. A rounded
	// clip that is drawn by its runs' shader is placed in that space; with p_valid false every clip is a canvas group. A change of the transform
	// needs no replay: only the clips' uniforms are sent again.
	void set_world(const Transform2D &p_world, bool p_valid);
	// Tests and A/B runs (GODOT_HTML_UI_SHADER_CLIP=0, GODOT_HTML_UI_FOLD_FILTER=0): set them before the first replay.
	void set_shader_clips(bool p_enabled) {
		shader_clips = p_enabled;
		chunk_map_valid = false;
	}
	void set_fold_filters(bool p_enabled) {
		fold_filters = p_enabled;
		chunk_map_valid = false;
	}
	// Canvas groups and viewports the retained tree holds now: each is an offscreen pass in every frame it is drawn (a quiet layer's viewport
	// renders once, so it is counted apart). r_clip_groups: the rounded clips that are groups; r_shader_clips and r_folded_filters: the ones that are not.
	void count_groups(int &r_clip_groups, int &r_filter_groups, int &r_other_groups, int &r_viewports, int &r_shader_clips, int &r_folded_filters) const;
	// The clips drawn as a scissor now, and those left off because nothing inside reaches past them (task 933).
	void count_scissors(int &r_scissors, int &r_idle) const;
	// Scales the colour of everything the page draws (HDR UI brightness, view/html_view_hdr.cpp): the root item's modulate.
	// 1 is the page as authored, and is what an SDR display always gets.
	void set_brightness(float p_brightness);
	float get_brightness() const { return brightness; }
	// The texture filter every item of the page samples with (a RenderingServerEnums::CanvasItemTextureFilter value): the view's effective
	// one, texture_filter as the nodes above it resolve it. The canvas renderer does not inherit a filter from item to item, so every item
	// the painter makes carries it; 0 (DEFAULT) is the project's. A run of `image-rendering: pixelated` images stays Nearest.
	void set_texture_filter(int p_filter);
	int get_texture_filter() const { return default_filter; }
	// The light mask (CanvasItem.light_mask) of the view: every item of the page carries it, because the canvas renderer does not inherit
	// a light mask from item to item. 1 is the default. The pieces drawn into a viewport of their own (mix-blend-mode, isolation, a
	// filter's offscreen pass) are in a canvas that the scene's 2D lights do not reach, with any mask.
	void set_light_mask(int p_mask);
	int get_light_mask() const { return light_mask; }
	// The size of the view, which the page's own viewport has (times the scale of set_environment()) while the view has a material.
	void set_page_size(const Size2 &p_size);
	// The material of the view (CanvasItem.material, or the one it inherits with use_parent_material), or an invalid RID for none. With
	// one, the page is drawn into a viewport of its own and its picture through a canvas group that has the material, as CanvasGroup
	// draws: the material's shader reads the picture as a hint_screen_texture sampler, and a CanvasItemMaterial's blend mode blends the page
	// as a whole. Without a material the page costs no offscreen pass. Returns true when the page became (or stopped being) a picture:
	// the tree was dropped and the view must paint it again.
	bool set_page_material(RID p_material);
	RID get_page_material() const { return page_material; }
	RID get_page_viewport() const { return root ? root->viewport : RID(); } // the viewport of the page while the view has a material
	// For tests: the number of nodes of the retained tree (and the ones with an item) not given the current light mask, and whether the page is the picture of a viewport of its own.
	int count_stale_light_masks() const;
	bool is_root_group() const { return root_group; }
	// Number of canvas items recorded by the last replay (the cost of a repaint), for tests and tuning.
	int get_item_count() const { return stats.created; }
	// Tooling (paint flashing): keep the bounds of what each replay records again in Stats::repainted.
	void set_track_repaints(bool p_enabled) { track_repaints = p_enabled; }
	// For tests: groups chunks the way p_other does now, so that the two record the same items for the same list.
	void match_buckets(const CanvasPainter &p_other) {
		small_buckets = p_other.small_buckets;
		structure_churn = p_other.structure_churn;
		world = p_other.world; // and the clips and filters it draws by shader (task 717)
		world_valid = p_other.world_valid;
		shader_clips = p_other.shader_clips;
		fold_filters = p_other.fold_filters;
		glyph_clip_misses = p_other.glyph_clip_misses; // and which texts it no longer measures by their glyphs (task 1008)
	}
	// What changed often is in canvas items of its own, which cost a draw each in every frame, changed or not. The view asks for them to be
	// joined again when nothing has changed for a while (HtmlView::_sweep_sleepers(), task 1008).
	bool has_split_items() const;
	void rejoin();
	void set_hot_cuts(bool p_enabled) {
		hot_cuts_enabled = p_enabled;
		chunk_map_valid = false;
	} // cut runs around ops that change (_track_ops()); the tests turn it off to compare
	// The three below are for tests and A/B runs (GODOT_HTML_UI_ORDER=0, GODOT_HTML_UI_SHADOW_RING=0 and GODOT_HTML_UI_COPY_RECT=0 turn them
	// off for every painter); set them before the first replay.
	void set_order_by_texture(bool p_enabled) {
		order_by_texture = p_enabled;
		chunk_map_valid = false;
	}
	void set_grow_in_place(bool p_enabled) { grow_in_place = p_enabled; }
	// Tests: the allocator of the data texture's rows on its own (the rows scanned are in get_stats().row_scans).
	void test_reserve_rows(int p_rows) { _ensure_capacity(p_rows); }
	int test_alloc_rows(int p_count) { return _alloc_range(p_count); }
	void test_free_rows(int p_start, int p_count) { _free_range(p_start, p_count); }
	void test_set_fit_hints(bool p_enabled) { fit_hints = p_enabled; }
	void test_set_resend_layers(bool p_enabled) { test_resend_layers = p_enabled; } // tests only: set a layer item's transform, group mode and modulate on every apply, as before task 724
	bool test_resend_layers = false;
	void set_quiet_layers(bool p_enabled) {
		quiet_layers = p_enabled;
		chunk_map_valid = false;
	}
	void set_shadow_rings(bool p_enabled) {
		shadow_rings = p_enabled;
		chunk_map_valid = false;
	}
	void set_copy_rects(bool p_enabled) {
		copy_rects = p_enabled;
		chunk_map_valid = false;
	}
	// The render-target copies the page's backdrop filters and blend layers ask for: how many want the whole target, and the area (px^2, in the
	// space of the layers) of the others.
	void get_backdrop_copies(int &r_full, float &r_area) const;
	void set_quads_on_text(bool p_enabled) { quads_on_text = p_enabled; } // tests: before the first paint
	void set_split_boxes(bool p_enabled) {
		split_boxes = p_enabled;
		chunk_map_valid = false;
	} // draw box interiors as plain rectangles (_box_interior()); the tests turn it off to compare
	void set_chunk_replay(bool p_enabled) {
		chunk_replay_enabled = p_enabled;
		if (!p_enabled) {
			chunk_map_valid = false;
		}
	}
	const Stats &get_stats() const { return stats; }
	const Vector<uint32_t> &get_replay_counts() const { return replay_counts; } // by PaintReplayReason: how each replay went (task 620)
	PaintReplayReason get_last_replay() const { return (PaintReplayReason)last_replay; }
	// Canvas items alive under the view's own (the retained tree's nodes), for profiling.
	int count_items() const;
	// The materials the filter layers hold between them (layers with the same uniforms share one, so the engine draws their groups in one batch).
	int count_filter_materials() const { return (int)filter_pool.size(); }
	// The offscreen viewports of the layers drawn into one (a blend mode, isolation, a projected plane), for profiling: a caller that
	// wants their GPU time asks the server to measure them.
	void get_viewport_rids(LocalVector<RID> &r_rids) const;
	bool is_available() const;

	// Tests: with this on, every recorded node keeps a digest of what was recorded (rects, colours, data rows, glyphs) that
	// does not depend on where the rows or items ended up, so an incrementally kept tree can be compared with a fresh one.
	void set_record_digest(bool p_enabled) { record_digest = p_enabled; }
	uint64_t get_recorded_digest() const;
	// Checks the row ownership (no two nodes share a row, every row inside the texture, a node's rows unchanged since it
	// was recorded). Returns false and fills r_error on the first problem.
	bool check_integrity(String &r_error) const;

	~CanvasPainter() {
		clear();
		free_resources();
	}

	static void free_shared_shader();
	// Whether the full and the simple painter shaders exist now: each is made by the first run that takes it, not with the first painter
	// (six canvas variants in the driver, a few MB of heap each). For tests.
	static bool is_full_shader_made();
	static bool is_simple_shader_made();

	// The name and GLSL-like code of every shader the painter can create (full, simple, mask, mask layer, blend, picture, the two
	// projections and the two filters), exactly the text each is made from. The export baker bakes these (task 203): a shader built
	// from code at run time is not a resource, so the project scan never finds it.
	static void get_shader_codes(Vector<Pair<String, String>> &r_codes);

private:
	void free_resources();
};

// A gradient laid over a box of p_size as a p_px picture (RGBA8, not premultiplied), computed on the CPU; null when it has nothing to draw.
Ref<Image> html_ui_rasterise_gradient(const Gradient &p_gradient, const Vector2 &p_size, const Vector2i &p_px);

} // namespace HtmlUI
