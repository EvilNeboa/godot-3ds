/**************************************************************************/
/*  rasterizer_canvas_3ds.h                                               */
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

#include "core/templates/hash_map.h"
#include "servers/rendering/renderer_canvas_render.h"

class TextureStorage3DS;

class RasterizerCanvas3DS : public RendererCanvasRender {
	struct Polygon3DS {
		Vector<int> indices;
		Vector<Point2> points;
		Vector<Color> colors;
	};

	TextureStorage3DS *texture_storage = nullptr;
	HashMap<PolygonID, Polygon3DS> polygons;
	PolygonID next_polygon_id = 1;

	void _draw_rect_cmd(const Item::CommandRect *p_cmd, const Transform2D &p_xform, const Color &p_modulate);
	void _draw_primitive_cmd(const Item::CommandPrimitive *p_cmd, const Transform2D &p_xform, const Color &p_modulate);
	void _draw_polygon_cmd(const Item::CommandPolygon *p_cmd, const Transform2D &p_xform, const Color &p_modulate);
	void _render_items_to_current_target(Item *p_item_list);

public:
	virtual PolygonID request_polygon(const Vector<int> &p_indices, const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs = Vector<Point2>(), const Vector<int> &p_bones = Vector<int>(), const Vector<float> &p_weights = Vector<float>(), int p_count = -1) override;
	virtual void free_polygon(PolygonID p_polygon) override;

	virtual void canvas_render_items(RID p_to_render_target, Item *p_item_list, const Color &p_modulate, Light *p_light_list, Light *p_directional_list, const Transform2D &p_canvas_transform, RSE::CanvasItemTextureFilter p_default_filter, RSE::CanvasItemTextureRepeat p_default_repeat, bool p_snap_2d_vertices_to_pixel, bool &r_sdf_used, RenderingServerTypes::RenderInfo *r_render_info = nullptr) override;

	virtual RID light_create() override { return RID(); }
	virtual void light_set_texture(RID p_rid, RID p_texture) override {}
	virtual void light_set_use_shadow(RID p_rid, bool p_enable) override {}
	virtual void light_update_shadow(RID p_rid, int p_shadow_index, const Transform2D &p_light_xform, int p_light_mask, float p_near, float p_far, LightOccluderInstance *p_occluders, const Rect2 &p_light_rect) override {}
	virtual void light_update_directional_shadow(RID p_rid, int p_shadow_index, const Transform2D &p_light_xform, int p_light_mask, float p_cull_distance, const Rect2 &p_clip_rect, LightOccluderInstance *p_occluders) override {}

	virtual void render_sdf(RID p_render_target, LightOccluderInstance *p_occluders) override {}
	virtual RID occluder_polygon_create() override { return RID(); }
	virtual void occluder_polygon_set_shape(RID p_occluder, const Vector<Vector2> &p_points, bool p_closed) override {}
	virtual void occluder_polygon_set_cull_mode(RID p_occluder, RSE::CanvasOccluderPolygonCullMode p_mode) override {}
	virtual void set_shadow_texture_size(int p_size) override {}

	virtual bool free(RID p_rid) override { return true; }
	virtual void update() override {}

	virtual void set_debug_redraw(bool p_enabled, double p_time, const Color &p_color) override {}
	virtual uint32_t get_pipeline_compilations(RSE::PipelineSource p_source) override { return 0; }

	explicit RasterizerCanvas3DS(TextureStorage3DS *p_texture_storage);
	virtual ~RasterizerCanvas3DS() = default;
};
