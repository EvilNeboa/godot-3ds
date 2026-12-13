/**************************************************************************/
/*  texture_storage_3ds.cpp                                               */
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

#include "texture_storage_3ds.h"

#include "display_server_3ds.h"
#include "rasterizer_3ds.h"

#include "core/math/math_funcs.h"

#include "n3ds_ctru.h"

#include <cstdio>
#include <cstring>

TextureStorage3DS *TextureStorage3DS::singleton_3ds = nullptr;

namespace {
uint16_t _next_pow2_clamped(int p_val) {
	uint32_t v = (uint32_t)MAX(8, p_val);
	uint32_t p = Math::next_power_of_2(v);
	return (uint16_t)MIN(1024u, p);
}

// Morton Z-order offset within an 8x8 PICA200 tile.
inline uint32_t _morton_interleave(uint32_t x, uint32_t y) {
	static const uint8_t xlut[8] = { 0x00, 0x01, 0x04, 0x05, 0x10, 0x11, 0x14, 0x15 };
	static const uint8_t ylut[8] = { 0x00, 0x02, 0x08, 0x0a, 0x20, 0x22, 0x28, 0x2a };
	return xlut[x & 7] | ylut[y & 7];
}
} // namespace

TextureStorage3DS::TextureStorage3DS() {
	singleton_3ds = this;
}

TextureStorage3DS::~TextureStorage3DS() {
	singleton_3ds = nullptr;
}

void TextureStorage3DS::_free_c3d_tex(Texture3DS *p_tex) {
	if (p_tex && p_tex->initialized) {
		C3D_TexDelete(&p_tex->c3d_tex);
		p_tex->initialized = false;
	}
}

void TextureStorage3DS::_upload_image_to_c3d(Texture3DS *p_tex, const Ref<Image> &p_image) {
	ERR_FAIL_COND(p_image.is_null() || p_image->is_empty());

	_free_c3d_tex(p_tex);

	Ref<Image> rgba = p_image;
	bool own_copy = false;
	auto ensure_copy = [&]() {
		if (!own_copy) {
			rgba = p_image->duplicate();
			own_copy = true;
		}
	};

	if (rgba->is_compressed()) {
		ensure_copy();
		if (rgba->decompress() != OK) {
			WARN_PRINT("3DS: Texture image is VRAM-compressed and cannot be decompressed. Re-import as Lossless.");
			return;
		}
	}
	if (rgba->get_format() != Image::FORMAT_RGBA8) {
		ensure_copy();
		rgba->convert(Image::FORMAT_RGBA8);
	}

	// Proportionally downscale textures larger than PICA200's 1024x1024 hardware limit instead of cropping.
	if (rgba->get_width() > 1024 || rgba->get_height() > 1024) {
		ensure_copy();
		int cur_w = rgba->get_width();
		int cur_h = rgba->get_height();
		float scale = 1024.0f / (float)MAX(cur_w, cur_h);
		int new_w = MAX(8, (int)Math::round(cur_w * scale));
		int new_h = MAX(8, (int)Math::round(cur_h * scale));
		rgba->resize(new_w, new_h, Image::INTERPOLATE_BILINEAR);
	}

	uint16_t w = (uint16_t)MIN(1024, rgba->get_width());
	uint16_t h = (uint16_t)MIN(1024, rgba->get_height());
	uint16_t tex_w = _next_pow2_clamped(w);
	uint16_t tex_h = _next_pow2_clamped(h);

	// If linear FCRAM is tight, gracefully halve texture dimensions until C3D_TexInit succeeds.
	while (!C3D_TexInit(&p_tex->c3d_tex, tex_w, tex_h, GPU_RGBA8)) {
		if (w <= 64 && h <= 64) {
			WARN_PRINT("3DS: C3D_TexInit failed (out of linear memory).");
			return;
		}
		ensure_copy();
		int new_w = MAX(8, (int)w / 2);
		int new_h = MAX(8, (int)h / 2);
		rgba->resize(new_w, new_h, Image::INTERPOLATE_BILINEAR);
		w = (uint16_t)rgba->get_width();
		h = (uint16_t)rgba->get_height();
		tex_w = _next_pow2_clamped(w);
		tex_h = _next_pow2_clamped(h);
	}

	C3D_TexSetFilter(&p_tex->c3d_tex, p_tex->is_msdf ? GPU_LINEAR : GPU_NEAREST, p_tex->is_msdf ? GPU_LINEAR : GPU_NEAREST);
	C3D_TexSetWrap(&p_tex->c3d_tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

	const uint8_t *src = rgba->get_data().ptr();
	const int src_stride = rgba->get_width();
	uint32_t *dst = static_cast<uint32_t *>(p_tex->c3d_tex.data);
	memset(dst, 0, (size_t)tex_w * tex_h * 4);

	// PICA200 textures are tiled in 8x8 Morton blocks, ABGR byte order in GPU_RGBA8.
	// PICA200 maps V=1.0 to tile row 0 (same layout as tex3ds/citro2d), so rows are stored top-down.
	for (uint16_t y = 0; y < h; y++) {
		for (uint16_t x = 0; x < w; x++) {
			const uint32_t src_idx = ((uint32_t)y * src_stride + x) * 4;
			uint32_t r = src[src_idx + 0];
			uint32_t g = src[src_idx + 1];
			uint32_t b = src[src_idx + 2];
			uint32_t a = src[src_idx + 3];
			if (p_tex->is_msdf) {
				// Decode MSDF multichannel distance (median of R,G,B) into crisp white+alpha for citro2d.
				uint32_t med = MAX(MIN(r, g), MIN(MAX(r, g), b));
				float d = (float)med / 255.0f;
				float alpha = CLAMP((d - 0.42f) / 0.16f, 0.0f, 1.0f);
				r = 255;
				g = 255;
				b = 255;
				a = (uint32_t)(alpha * 255.0f + 0.5f);
			}
			const uint32_t pica_px = (r << 24) | (g << 16) | (b << 8) | a;

			const uint32_t coarse_y = y >> 3;
			const uint32_t coarse_x = x >> 3;
			const uint32_t tile_idx = coarse_y * (tex_w >> 3) + coarse_x;
			const uint32_t dst_idx = (tile_idx << 6) + _morton_interleave(x, y);
			dst[dst_idx] = pica_px;
		}
	}

	C3D_TexFlush(&p_tex->c3d_tex);

	p_tex->image = rgba;
	p_tex->width = w;
	p_tex->height = h;
	p_tex->tex_width = tex_w;
	p_tex->tex_height = tex_h;

	p_tex->subtex.width = w;
	p_tex->subtex.height = h;
	p_tex->subtex.left = 0.0f;
	p_tex->subtex.top = 1.0f;
	p_tex->subtex.right = (float)w / (float)tex_w;
	p_tex->subtex.bottom = 1.0f - ((float)h / (float)tex_h);

	p_tex->c2d_img.tex = &p_tex->c3d_tex;
	p_tex->c2d_img.subtex = &p_tex->subtex;
	p_tex->initialized = true;
}

const TextureStorage3DS::Texture3DS *TextureStorage3DS::get_texture_3ds(RID p_rid) const {
	RID tex_rid = p_rid;
	for (int depth = 0; depth < 8 && tex_rid.is_valid(); depth++) {
		if (canvas_tex_owner.owns(tex_rid)) {
			CanvasTexture3DS *ct = canvas_tex_owner.get_or_null(tex_rid);
			if (!ct) {
				return nullptr;
			}
			tex_rid = ct->diffuse;
			continue;
		}
		Texture3DS *t = tex_owner.get_or_null(tex_rid);
		if (!t) {
			return nullptr;
		}
		if (t->proxy_to.is_valid()) {
			tex_rid = t->proxy_to;
			continue;
		}
		return t;
	}
	return nullptr;
}

const TextureStorage3DS::Texture3DS *TextureStorage3DS::get_texture_3ds_msdf(RID p_rid) {
	Texture3DS *t = const_cast<Texture3DS *>(get_texture_3ds(p_rid));
	if (t && !t->is_msdf && t->image.is_valid() && !t->image->is_empty()) {
		t->is_msdf = true;
		Ref<Image> src_img = t->image;
		_upload_image_to_c3d(t, src_img);
	}
	return t;
}

RID TextureStorage3DS::canvas_texture_allocate() {
	CanvasTexture3DS *ct = memnew(CanvasTexture3DS);
	return canvas_tex_owner.make_rid(ct);
}

void TextureStorage3DS::canvas_texture_initialize(RID p_rid) {
	// Already initialized on allocation.
}

void TextureStorage3DS::canvas_texture_free(RID p_rid) {
	CanvasTexture3DS *ct = canvas_tex_owner.get_or_null(p_rid);
	if (ct) {
		canvas_tex_owner.free(p_rid);
		memdelete(ct);
	}
}

void TextureStorage3DS::canvas_texture_set_channel(RID p_canvas_texture, RSE::CanvasTextureChannel p_channel, RID p_texture) {
	CanvasTexture3DS *ct = canvas_tex_owner.get_or_null(p_canvas_texture);
	if (ct && p_channel == RSE::CANVAS_TEXTURE_CHANNEL_DIFFUSE) {
		ct->diffuse = p_texture;
	}
}

RID TextureStorage3DS::texture_allocate() {
	Texture3DS *texture = memnew(Texture3DS);
	ERR_FAIL_NULL_V(texture, RID());
	return tex_owner.make_rid(texture);
}

void TextureStorage3DS::texture_free(RID p_rid) {
	Texture3DS *texture = tex_owner.get_or_null(p_rid);
	ERR_FAIL_NULL(texture);
	_free_c3d_tex(texture);
	tex_owner.free(p_rid);
	memdelete(texture);
}

void TextureStorage3DS::texture_2d_initialize(RID p_texture, const Ref<Image> &p_image) {
	Texture3DS *t = tex_owner.get_or_null(p_texture);
	ERR_FAIL_NULL(t);
	_upload_image_to_c3d(t, p_image);
}

void TextureStorage3DS::texture_2d_update(RID p_texture, const Ref<Image> &p_image, int p_layer) {
	Texture3DS *t = tex_owner.get_or_null(p_texture);
	ERR_FAIL_NULL(t);
	_upload_image_to_c3d(t, p_image);
}

void TextureStorage3DS::texture_proxy_initialize(RID p_texture, RID p_base) {
	Texture3DS *t = tex_owner.get_or_null(p_texture);
	ERR_FAIL_NULL(t);
	t->proxy_to = p_base;
}

void TextureStorage3DS::texture_proxy_update(RID p_proxy, RID p_base) {
	Texture3DS *t = tex_owner.get_or_null(p_proxy);
	ERR_FAIL_NULL(t);
	t->proxy_to = p_base;
}

Ref<Image> TextureStorage3DS::texture_2d_get(RID p_texture) const {
	Texture3DS *t = tex_owner.get_or_null(p_texture);
	ERR_FAIL_NULL_V(t, Ref<Image>());
	return t->image;
}

void TextureStorage3DS::texture_replace(RID p_texture, RID p_by_texture) {
	Texture3DS *dst = tex_owner.get_or_null(p_texture);
	Texture3DS *src = tex_owner.get_or_null(p_by_texture);
	if (dst && src && dst != src) {
		_free_c3d_tex(dst);
		dst->image = src->image;
		dst->c3d_tex = src->c3d_tex;
		dst->subtex = src->subtex;
		dst->c2d_img.tex = &dst->c3d_tex;
		dst->c2d_img.subtex = &dst->subtex;
		dst->width = src->width;
		dst->height = src->height;
		dst->tex_width = src->tex_width;
		dst->tex_height = src->tex_height;
		dst->is_msdf = src->is_msdf;
		dst->proxy_to = src->proxy_to;
		dst->initialized = src->initialized;
		src->initialized = false;
	}
	texture_free(p_by_texture);
}

void TextureStorage3DS::texture_replace_compatible(RID p_texture, RID p_by_texture) {
	texture_replace(p_texture, p_by_texture);
}

Image::Format TextureStorage3DS::texture_get_format(RID p_texture) const {
	const Texture3DS *t = get_texture_3ds(p_texture);
	if (t && t->image.is_valid()) {
		return t->image->get_format();
	}
	return Image::FORMAT_MAX;
}

Size2 TextureStorage3DS::texture_size_with_proxy(RID p_proxy) {
	const Texture3DS *t = get_texture_3ds(p_proxy);
	if (t && (t->initialized || (t->width > 0 && t->height > 0))) {
		return Size2(t->width, t->height);
	}
	return Size2();
}

void TextureStorage3DS::_free_render_target_offscreen(RenderTarget3DS *p_rt) {
	if (!p_rt) {
		return;
	}
	const bool in_frame = Rasterizer3DS::get_3ds_singleton() && Rasterizer3DS::get_3ds_singleton()->is_frame_active();
	if (p_rt->offscreen_target) {
		if (in_frame) {
			deferred_delete_targets.push_back(p_rt->offscreen_target);
		} else {
			C3D_RenderTargetDelete(p_rt->offscreen_target);
		}
		p_rt->offscreen_target = nullptr;
		p_rt->has_depth = false;
	}
	if (p_rt->texture.is_valid()) {
		Texture3DS *t = tex_owner.get_or_null(p_rt->texture);
		if (t && t->initialized) {
			if (in_frame) {
				deferred_delete_textures.push_back(t->c3d_tex);
				t->c3d_tex = {};
				t->initialized = false;
			} else {
				_free_c3d_tex(t);
			}
		}
	}
}

void TextureStorage3DS::flush_deferred_deletes() {
	for (int i = 0; i < deferred_delete_targets.size(); i++) {
		if (deferred_delete_targets[i]) {
			C3D_RenderTargetDelete(deferred_delete_targets[i]);
		}
	}
	deferred_delete_targets.clear();

	for (int i = 0; i < deferred_delete_textures.size(); i++) {
		C3D_TexDelete(&deferred_delete_textures.write[i]);
	}
	deferred_delete_textures.clear();
}

RID TextureStorage3DS::render_target_create() {
	RenderTarget3DS *rt = memnew(RenderTarget3DS);
	return render_target_owner.make_rid(rt);
}

void TextureStorage3DS::render_target_free(RID p_rid) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_rid);
	if (rt) {
		_free_render_target_offscreen(rt);
		if (rt->texture.is_valid()) {
			Texture3DS *t = tex_owner.get_or_null(rt->texture);
			if (t) {
				tex_owner.free(rt->texture);
				memdelete(t);
			}
			rt->texture = RID();
		}
		render_target_owner.free(p_rid);
		memdelete(rt);
	}
}

void TextureStorage3DS::render_target_set_position(RID p_render_target, int p_x, int p_y) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	if (rt) {
		rt->position = Point2i(p_x, p_y);
	}
}

Point2i TextureStorage3DS::render_target_get_position(RID p_render_target) const {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	return rt ? rt->position : Point2i();
}

void TextureStorage3DS::render_target_set_size(RID p_render_target, int p_width, int p_height, uint32_t p_view_count) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	if (rt) {
		rt->size = Size2i(p_width, p_height);
		if (rt->texture.is_valid()) {
			Texture3DS *t = tex_owner.get_or_null(rt->texture);
			if (t && !t->initialized) {
				t->width = (uint16_t)CLAMP(p_width, 0, 1024);
				t->height = (uint16_t)CLAMP(p_height, 0, 1024);
			}
		}
	}
}

Size2i TextureStorage3DS::render_target_get_size(RID p_render_target) const {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	return rt ? rt->size : Size2i();
}

void TextureStorage3DS::render_target_set_transparent(RID p_render_target, bool p_is_transparent) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	if (rt) {
		rt->transparent = p_is_transparent;
	}
}

bool TextureStorage3DS::render_target_get_transparent(RID p_render_target) const {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	return rt ? rt->transparent : false;
}

bool TextureStorage3DS::render_target_was_used(RID p_render_target) const {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	return rt ? rt->was_used : false;
}

void TextureStorage3DS::render_target_set_as_unused(RID p_render_target) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	if (rt) {
		rt->was_used = false;
	}
}

RID TextureStorage3DS::render_target_get_texture(RID p_render_target) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	ERR_FAIL_NULL_V(rt, RID());
	if (rt->screen_index < 0) {
		rt->is_offscreen = true;
	}
	if (!rt->texture.is_valid()) {
		Texture3DS *t = memnew(Texture3DS);
		t->width = (uint16_t)CLAMP(rt->size.x, 0, 1024);
		t->height = (uint16_t)CLAMP(rt->size.y, 0, 1024);
		rt->texture = tex_owner.make_rid(t);
	}
	return rt->texture;
}

C3D_RenderTarget *TextureStorage3DS::render_target_ensure_offscreen(RID p_render_target, bool p_need_depth, Vector2 &r_view_scale, bool &r_needs_clear, uint64_t p_frame) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	if (!rt || rt->screen_index >= 0 || rt->size.x <= 0 || rt->size.y <= 0) {
		return nullptr;
	}

	rt->is_offscreen = true;
	if (!rt->texture.is_valid()) {
		render_target_get_texture(p_render_target);
	}
	Texture3DS *t = tex_owner.get_or_null(rt->texture);
	if (!t) {
		return nullptr;
	}

	// Keep offscreen SubViewport textures within 512x512 to stay friendly with 3DS VRAM (6 MB total),
	// preserving aspect ratio when a SubViewport requests larger desktop sizes.
	int req_w = rt->size.x;
	int req_h = rt->size.y;
	int max_dim = MAX(req_w, req_h);
	uint16_t w = (uint16_t)req_w;
	uint16_t h = (uint16_t)req_h;
	if (max_dim > 512) {
		float ratio = 512.0f / (float)max_dim;
		w = (uint16_t)MAX(8, (int)Math::round(req_w * ratio));
		h = (uint16_t)MAX(8, (int)Math::round(req_h * ratio));
	}
	w = (uint16_t)CLAMP((int)w, 8, 512);
	h = (uint16_t)CLAMP((int)h, 8, 512);
	uint16_t tex_w = _next_pow2_clamped(w);
	uint16_t tex_h = _next_pow2_clamped(h);

	bool need_recreate = (!rt->offscreen_target || !t->initialized || t->tex_width != tex_w || t->tex_height != tex_h || (p_need_depth && !rt->has_depth));
	if (need_recreate) {
		_free_render_target_offscreen(rt);

		bool tex_ok = C3D_TexInitVRAM(&t->c3d_tex, tex_w, tex_h, GPU_RGBA8);
		if (!tex_ok) {
			tex_ok = C3D_TexInit(&t->c3d_tex, tex_w, tex_h, GPU_RGBA8);
		}
		if (!tex_ok) {
			WARN_PRINT("3DS: Failed to allocate offscreen SubViewport texture.");
			return nullptr;
		}

		C3D_TexSetFilter(&t->c3d_tex, GPU_LINEAR, GPU_LINEAR);
		C3D_TexSetWrap(&t->c3d_tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

		C3D_RenderTarget *target = nullptr;
		bool depth_allocated = false;
		if (p_need_depth) {
			target = C3D_RenderTargetCreateFromTex(&t->c3d_tex, GPU_TEXFACE_2D, 0, GPU_RB_DEPTH16);
			depth_allocated = (target != nullptr);
		}
		if (!target) {
			target = C3D_RenderTargetCreateFromTex(&t->c3d_tex, GPU_TEXFACE_2D, 0, -1);
			depth_allocated = false;
		}
		if (!target) {
			_free_c3d_tex(t);
			WARN_PRINT("3DS: C3D_RenderTargetCreateFromTex failed for SubViewport.");
			return nullptr;
		}

		rt->offscreen_target = target;
		rt->has_depth = depth_allocated;
		rt->last_cleared_frame = 0;
		t->tex_width = tex_w;
		t->tex_height = tex_h;
		t->initialized = true;
	}

	t->width = w;
	t->height = h;
	t->subtex.width = w;
	t->subtex.height = h;
	t->subtex.left = 0.0f;
	t->subtex.top = 1.0f;
	t->subtex.right = (float)w / (float)tex_w;
	t->subtex.bottom = 1.0f - ((float)h / (float)tex_h);
	t->c2d_img.tex = &t->c3d_tex;
	t->c2d_img.subtex = &t->subtex;

	r_view_scale = Vector2((float)w / (float)req_w, (float)h / (float)req_h);
	r_needs_clear = (rt->last_cleared_frame != p_frame) || rt->clear_requested;
	rt->was_used = true;
	return rt->offscreen_target;
}

void TextureStorage3DS::render_target_mark_cleared(RID p_render_target, uint64_t p_frame) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	if (rt) {
		rt->last_cleared_frame = p_frame;
		rt->clear_requested = false;
	}
}

void TextureStorage3DS::render_target_set_screen_index(RID p_render_target, int p_screen_index) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	if (rt) {
		rt->screen_index = p_screen_index;
		if (p_screen_index >= 0) {
			rt->is_offscreen = false;
			if (rt->offscreen_target) {
				_free_render_target_offscreen(rt);
			}
		}
	}
}

int TextureStorage3DS::render_target_get_screen_index(RID p_render_target) const {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	if (!rt) {
		return -1;
	}
	if (rt->screen_index >= 0) {
		return rt->screen_index;
	}
	if (rt->is_offscreen) {
		return -1;
	}
	// First-frame fallback before blit_render_targets_to_screen binds each screen render target to its WindowID.
	if (rt->size == Size2i(DisplayServer3DS::BOTTOM_SCREEN_WIDTH, DisplayServer3DS::BOTTOM_SCREEN_HEIGHT)) {
		DisplayServer3DS *ds = DisplayServer3DS::get_singleton();
		if (ds && ds->is_bottom_window_active()) {
			return 1;
		}
	}
	if (rt->size == Size2i(DisplayServer3DS::TOP_SCREEN_WIDTH, DisplayServer3DS::TOP_SCREEN_HEIGHT)) {
		return 0;
	}
	return -1;
}

Color TextureStorage3DS::render_target_get_clear_color(RID p_render_target) const {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	return rt ? rt->clear_color : clear_color;
}

void TextureStorage3DS::render_target_request_clear(RID p_render_target, const Color &p_clear_color) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	if (rt) {
		rt->clear_color = p_clear_color;
		rt->clear_requested = true;
		if (render_target_get_screen_index(p_render_target) == 0) {
			clear_color = p_clear_color;
		}
	} else {
		clear_color = p_clear_color;
	}
	clear_requested = true;
}

bool TextureStorage3DS::render_target_is_clear_requested(RID p_render_target) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	return rt ? rt->clear_requested : clear_requested;
}

Color TextureStorage3DS::render_target_get_clear_request_color(RID p_render_target) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	return rt ? rt->clear_color : clear_color;
}

void TextureStorage3DS::render_target_disable_clear_request(RID p_render_target) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	if (rt) {
		rt->clear_requested = false;
	}
	clear_requested = false;
}

void TextureStorage3DS::render_target_do_clear_request(RID p_render_target) {
	RenderTarget3DS *rt = render_target_owner.get_or_null(p_render_target);
	if (rt && rt->clear_requested) {
		if (Rasterizer3DS *r = Rasterizer3DS::get_3ds_singleton()) {
			r->begin_render_target(p_render_target);
		}
		rt->clear_requested = false;
	}
	clear_requested = false;
}
