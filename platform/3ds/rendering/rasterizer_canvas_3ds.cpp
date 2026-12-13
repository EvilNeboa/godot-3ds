/**************************************************************************/
/*  rasterizer_canvas_3ds.cpp                                             */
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

#include "rasterizer_canvas_3ds.h"

#include "rasterizer_3ds.h"
#include "texture_storage_3ds.h"

#include "n3ds_ctru.h"

namespace {
inline u32 _color_to_c2d(const Color &p_color) {
	uint8_t r = (uint8_t)CLAMP(p_color.r * 255.0f, 0.0f, 255.0f);
	uint8_t g = (uint8_t)CLAMP(p_color.g * 255.0f, 0.0f, 255.0f);
	uint8_t b = (uint8_t)CLAMP(p_color.b * 255.0f, 0.0f, 255.0f);
	uint8_t a = (uint8_t)CLAMP(p_color.a * 255.0f, 0.0f, 255.0f);
	return C2D_Color32(r, g, b, a);
}
} // namespace

RasterizerCanvas3DS::RasterizerCanvas3DS(TextureStorage3DS *p_texture_storage) :
		texture_storage(p_texture_storage) {
}

RendererCanvasRender::PolygonID RasterizerCanvas3DS::request_polygon(const Vector<int> &p_indices, const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs, const Vector<int> &p_bones, const Vector<float> &p_weights, int p_count) {
	if (p_points.is_empty()) {
		return 0;
	}
	PolygonID id = next_polygon_id++;
	Polygon3DS poly;
	poly.points = p_points;
	poly.colors = p_colors;
	if (!p_indices.is_empty()) {
		int count = (p_count >= 0) ? MIN(p_count, p_indices.size()) : p_indices.size();
		poly.indices.resize(count);
		for (int i = 0; i < count; i++) {
			poly.indices.write[i] = p_indices[i];
		}
	}
	polygons[id] = poly;
	return id;
}

void RasterizerCanvas3DS::free_polygon(PolygonID p_polygon) {
	polygons.erase(p_polygon);
}

void RasterizerCanvas3DS::_draw_polygon_cmd(const Item::CommandPolygon *p_cmd, const Transform2D &p_xform, const Color &p_modulate) {
	if (p_modulate.a <= 0.0f) {
		return;
	}
	const Polygon3DS *poly = polygons.getptr(p_cmd->polygon.polygon_id);
	if (!poly || poly->points.is_empty()) {
		return;
	}

	const int pcount = poly->points.size();
	const int ccount = poly->colors.size();
	auto get_color = [&](int idx) -> u32 {
		Color c(1.0f, 1.0f, 1.0f, 1.0f);
		if (ccount == 1) {
			c = poly->colors[0];
		} else if (idx >= 0 && idx < ccount) {
			c = poly->colors[idx];
		}
		return _color_to_c2d(c * p_modulate);
	};

	const bool indexed = !poly->indices.is_empty();
	const int count = indexed ? poly->indices.size() : pcount;
	auto get_idx = [&](int k) -> int {
		return indexed ? poly->indices[k] : k;
	};

	if (p_cmd->primitive == RSE::PRIMITIVE_TRIANGLES) {
		for (int i = 0; i + 2 < count; i += 3) {
			int i0 = get_idx(i);
			int i1 = get_idx(i + 1);
			int i2 = get_idx(i + 2);
			if (i0 < 0 || i0 >= pcount || i1 < 0 || i1 >= pcount || i2 < 0 || i2 >= pcount) {
				continue;
			}
			Vector2 v0 = p_xform.xform(poly->points[i0]);
			Vector2 v1 = p_xform.xform(poly->points[i1]);
			Vector2 v2 = p_xform.xform(poly->points[i2]);
			C2D_DrawTriangle(v0.x, v0.y, get_color(i0), v1.x, v1.y, get_color(i1), v2.x, v2.y, get_color(i2), 0.5f);
		}
	} else if (p_cmd->primitive == RSE::PRIMITIVE_TRIANGLE_STRIP) {
		for (int i = 0; i + 2 < count; i++) {
			int i0 = get_idx(i);
			int i1 = get_idx(i + 1);
			int i2 = get_idx(i + 2);
			if (i0 < 0 || i0 >= pcount || i1 < 0 || i1 >= pcount || i2 < 0 || i2 >= pcount) {
				continue;
			}
			Vector2 v0 = p_xform.xform(poly->points[i0]);
			Vector2 v1 = p_xform.xform(poly->points[i1]);
			Vector2 v2 = p_xform.xform(poly->points[i2]);
			C2D_DrawTriangle(v0.x, v0.y, get_color(i0), v1.x, v1.y, get_color(i1), v2.x, v2.y, get_color(i2), 0.5f);
		}
	}
}

void RasterizerCanvas3DS::_draw_rect_cmd(const Item::CommandRect *p_cmd, const Transform2D &p_xform, const Color &p_modulate) {
	const Color final_color = p_cmd->modulate * p_modulate;
	if (final_color.a <= 0.0f) {
		return;
	}

	const Rect2 &r = p_cmd->rect;
	const TextureStorage3DS::Texture3DS *tex = nullptr;
	if (p_cmd->texture.is_valid() && texture_storage) {
		if (p_cmd->flags & CANVAS_RECT_MSDF) {
			tex = texture_storage->get_texture_3ds_msdf(p_cmd->texture);
		} else {
			tex = texture_storage->get_texture_3ds(p_cmd->texture);
		}
	}

	if (tex && tex->initialized) {
		Vector2 origin = p_xform.xform(r.position);
		Vector2 scale = p_xform.get_scale();
		float rot = p_xform.get_rotation();

		Tex3DS_SubTexture subtex = tex->subtex;
		if ((p_cmd->flags & CANVAS_RECT_REGION) && p_cmd->source.size.x > 0.0f && p_cmd->source.size.y > 0.0f && tex->tex_width > 0 && tex->tex_height > 0) {
			const Rect2 &src = p_cmd->source;
			subtex.left = src.position.x / (float)tex->tex_width;
			subtex.right = (src.position.x + src.size.x) / (float)tex->tex_width;
			subtex.top = 1.0f - (src.position.y / (float)tex->tex_height);
			subtex.bottom = 1.0f - ((src.position.y + src.size.y) / (float)tex->tex_height);
			subtex.width = (u16)MAX(1.0f, Math::round(src.size.x));
			subtex.height = (u16)MAX(1.0f, Math::round(src.size.y));
		}

		if (p_cmd->flags & CANVAS_RECT_FLIP_H) {
			SWAP(subtex.left, subtex.right);
		}
		if (p_cmd->flags & CANVAS_RECT_FLIP_V) {
			SWAP(subtex.top, subtex.bottom);
		}

		C2D_Image img;
		img.tex = const_cast<C3D_Tex *>(&tex->c3d_tex);
		img.subtex = &subtex;

		C2D_DrawParams params;
		params.pos.x = origin.x;
		params.pos.y = origin.y;
		params.pos.w = r.size.x * scale.x;
		params.pos.h = r.size.y * scale.y;
		params.center.x = 0.0f;
		params.center.y = 0.0f;
		params.depth = 0.5f;
		params.angle = rot;

		const bool is_white = Math::is_equal_approx(final_color.r, 1.0f) &&
				Math::is_equal_approx(final_color.g, 1.0f) &&
				Math::is_equal_approx(final_color.b, 1.0f) &&
				Math::is_equal_approx(final_color.a, 1.0f);

		C2D_ImageTint tint;
		const C2D_ImageTint *tint_ptr = nullptr;
		if (!is_white) {
			C2D_PlainImageTint(&tint, _color_to_c2d(final_color), 1.0f);
			tint_ptr = &tint;
		}

		C2D_DrawImage(img, &params, tint_ptr);
		return;
	}

	// Solid quad using transformed corners so rotation/scale also work.
	Vector2 p0 = p_xform.xform(r.position);
	Vector2 p1 = p_xform.xform(r.position + Vector2(r.size.x, 0.0f));
	Vector2 p2 = p_xform.xform(r.position + r.size);
	Vector2 p3 = p_xform.xform(r.position + Vector2(0.0f, r.size.y));
	u32 c = _color_to_c2d(final_color);

	C2D_DrawTriangle(p0.x, p0.y, c, p1.x, p1.y, c, p2.x, p2.y, c, 0.5f);
	C2D_DrawTriangle(p0.x, p0.y, c, p2.x, p2.y, c, p3.x, p3.y, c, 0.5f);
}

void RasterizerCanvas3DS::_draw_primitive_cmd(const Item::CommandPrimitive *p_cmd, const Transform2D &p_xform, const Color &p_modulate) {
	if (p_cmd->point_count == 2) {
		Vector2 a = p_xform.xform(p_cmd->points[0]);
		Vector2 b = p_xform.xform(p_cmd->points[1]);
		u32 ca = _color_to_c2d(p_cmd->colors[0] * p_modulate);
		C2D_DrawLine(a.x, a.y, ca, b.x, b.y, ca, 1.0f, 0.5f);
	} else if (p_cmd->point_count >= 3) {
		Vector2 p0 = p_xform.xform(p_cmd->points[0]);
		Vector2 p1 = p_xform.xform(p_cmd->points[1]);
		Vector2 p2 = p_xform.xform(p_cmd->points[2]);
		u32 c0 = _color_to_c2d(p_cmd->colors[0] * p_modulate);
		u32 c1 = _color_to_c2d(p_cmd->colors[1] * p_modulate);
		u32 c2 = _color_to_c2d(p_cmd->colors[2] * p_modulate);
		C2D_DrawTriangle(p0.x, p0.y, c0, p1.x, p1.y, c1, p2.x, p2.y, c2, 0.5f);

		if (p_cmd->point_count == 4) {
			Vector2 p3 = p_xform.xform(p_cmd->points[3]);
			u32 c3 = _color_to_c2d(p_cmd->colors[3] * p_modulate);
			C2D_DrawTriangle(p0.x, p0.y, c0, p2.x, p2.y, c2, p3.x, p3.y, c3, 0.5f);
		}
	}
}

void RasterizerCanvas3DS::_render_items_to_current_target(Item *p_item_list) {
	for (Item *ci = p_item_list; ci != nullptr; ci = ci->next) {
		if (!ci->visible) {
			continue;
		}

		// RendererCanvasCull already bakes p_canvas_transform and p_modulate into final_transform/final_modulate.
		Transform2D base_xform = ci->final_transform;
		Transform2D local_xform;
		Color modulate = ci->final_modulate;

		for (Item::Command *cmd = ci->commands; cmd != nullptr; cmd = cmd->next) {
			switch (cmd->type) {
				case Item::Command::TYPE_TRANSFORM: {
					const Item::CommandTransform *tx = static_cast<const Item::CommandTransform *>(cmd);
					local_xform = tx->xform;
				} break;

				case Item::Command::TYPE_RECT: {
					const Item::CommandRect *rc = static_cast<const Item::CommandRect *>(cmd);
					_draw_rect_cmd(rc, base_xform * local_xform, modulate);
				} break;

				case Item::Command::TYPE_PRIMITIVE: {
					const Item::CommandPrimitive *pr = static_cast<const Item::CommandPrimitive *>(cmd);
					_draw_primitive_cmd(pr, base_xform * local_xform, modulate);
				} break;

				case Item::Command::TYPE_POLYGON: {
					const Item::CommandPolygon *pg = static_cast<const Item::CommandPolygon *>(cmd);
					_draw_polygon_cmd(pg, base_xform * local_xform, modulate);
				} break;

				case Item::Command::TYPE_NINEPATCH: {
					const Item::CommandNinePatch *np = static_cast<const Item::CommandNinePatch *>(cmd);
					Item::CommandRect fallback;
					fallback.rect = np->rect;
					fallback.modulate = np->color;
					fallback.source = np->source;
					fallback.texture = np->texture;
					_draw_rect_cmd(&fallback, base_xform * local_xform, modulate);
				} break;

				default:
					break;
			}
		}
	}
}

void RasterizerCanvas3DS::canvas_render_items(RID p_to_render_target, Item *p_item_list, const Color &p_modulate, Light *p_light_list, Light *p_directional_list, const Transform2D &p_canvas_transform, RSE::CanvasItemTextureFilter p_default_filter, RSE::CanvasItemTextureRepeat p_default_repeat, bool p_snap_2d_vertices_to_pixel, bool &r_sdf_used, RenderingServerTypes::RenderInfo *r_render_info) {
	r_sdf_used = false;

	Rasterizer3DS *rasterizer = Rasterizer3DS::get_3ds_singleton();
	if (!rasterizer || !rasterizer->begin_render_target(p_to_render_target, 0)) {
		return;
	}

	_render_items_to_current_target(p_item_list);

	// Mirror 2D HUD / 2D games onto the right eye when the 3DS stereoscopic 3D slider is up.
	if (rasterizer->is_top_screen_target(p_to_render_target) && rasterizer->get_stereo_slider() > 0.01f) {
		if (rasterizer->begin_render_target(p_to_render_target, 1)) {
			_render_items_to_current_target(p_item_list);
		}
	}
}
