/**************************************************************************/
/*  texture_storage_3ds.h                                                 */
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

#include "core/templates/rid_owner.h"
#include "servers/rendering/dummy/storage/texture_storage.h"

#include "n3ds_ctru.h"

class TextureStorage3DS : public RendererDummy::TextureStorage {
public:
	struct Texture3DS {
		Ref<Image> image;
		C3D_Tex c3d_tex = {};
		Tex3DS_SubTexture subtex = {};
		C2D_Image c2d_img = {};
		uint16_t width = 0;
		uint16_t height = 0;
		uint16_t tex_width = 0;
		uint16_t tex_height = 0;
		bool is_msdf = false;
		bool initialized = false;
		RID proxy_to;
	};

	struct CanvasTexture3DS {
		RID diffuse;
	};

	struct RenderTarget3DS {
		Size2i size = Size2i(400, 240);
		Point2i position = Point2i(0, 0);
		Color clear_color = Color(0.15f, 0.15f, 0.18f, 1.0f);
		bool clear_requested = false;
		bool transparent = false;
		bool was_used = true;
		bool is_offscreen = false;
		bool has_depth = false;
		int screen_index = -1; // -1 = offscreen/unassigned, 0 = GFX_TOP, 1 = GFX_BOTTOM
		uint64_t last_cleared_frame = 0;
		RID texture;
		C3D_RenderTarget *offscreen_target = nullptr;
	};

private:
	static TextureStorage3DS *singleton_3ds;

	mutable RID_PtrOwner<Texture3DS, true> tex_owner;
	mutable RID_PtrOwner<CanvasTexture3DS, true> canvas_tex_owner;
	mutable RID_PtrOwner<RenderTarget3DS, true> render_target_owner;

	Vector<C3D_RenderTarget *> deferred_delete_targets;
	Vector<C3D_Tex> deferred_delete_textures;

	Color clear_color = Color(0.15f, 0.15f, 0.18f, 1.0f);
	bool clear_requested = false;

	void _upload_image_to_c3d(Texture3DS *p_tex, const Ref<Image> &p_image);
	void _free_c3d_tex(Texture3DS *p_tex);
	void _free_render_target_offscreen(RenderTarget3DS *p_rt);

public:
	static TextureStorage3DS *get_3ds_singleton() { return singleton_3ds; }

	TextureStorage3DS();
	virtual ~TextureStorage3DS();

	const Texture3DS *get_texture_3ds(RID p_rid) const;
	const Texture3DS *get_texture_3ds_msdf(RID p_rid);
	bool owns_texture_3ds(RID p_rid) const { return tex_owner.owns(p_rid); }
	bool owns_canvas_texture_3ds(RID p_rid) const { return canvas_tex_owner.owns(p_rid); }
	Color get_last_clear_color() const { return clear_color; }
	void render_target_set_screen_index(RID p_render_target, int p_screen_index);
	int render_target_get_screen_index(RID p_render_target) const;
	Color render_target_get_clear_color(RID p_render_target) const;
	C3D_RenderTarget *render_target_ensure_offscreen(RID p_render_target, bool p_need_depth, Vector2 &r_view_scale, bool &r_needs_clear, uint64_t p_frame);
	void render_target_mark_cleared(RID p_render_target, uint64_t p_frame);
	void flush_deferred_deletes();

	/* Canvas Texture API */
	virtual RID canvas_texture_allocate() override;
	virtual void canvas_texture_initialize(RID p_rid) override;
	virtual void canvas_texture_free(RID p_rid) override;
	virtual void canvas_texture_set_channel(RID p_canvas_texture, RSE::CanvasTextureChannel p_channel, RID p_texture) override;

	/* Texture API */
	virtual RID texture_allocate() override;
	virtual void texture_free(RID p_rid) override;
	virtual void texture_2d_initialize(RID p_texture, const Ref<Image> &p_image) override;
	virtual void texture_2d_update(RID p_texture, const Ref<Image> &p_image, int p_layer = 0) override;
	virtual void texture_proxy_initialize(RID p_texture, RID p_base) override;
	virtual void texture_proxy_update(RID p_proxy, RID p_base) override;
	virtual Ref<Image> texture_2d_get(RID p_texture) const override;
	virtual void texture_replace(RID p_texture, RID p_by_texture) override;
	virtual void texture_replace_compatible(RID p_texture, RID p_by_texture) override;
	virtual Image::Format texture_get_format(RID p_texture) const override;
	virtual Size2 texture_size_with_proxy(RID p_proxy) override;

	/* Render Target */
	virtual RID render_target_create() override;
	virtual void render_target_free(RID p_rid) override;
	virtual void render_target_set_position(RID p_render_target, int p_x, int p_y) override;
	virtual Point2i render_target_get_position(RID p_render_target) const override;
	virtual void render_target_set_size(RID p_render_target, int p_width, int p_height, uint32_t p_view_count) override;
	virtual Size2i render_target_get_size(RID p_render_target) const override;
	virtual void render_target_set_transparent(RID p_render_target, bool p_is_transparent) override;
	virtual bool render_target_get_transparent(RID p_render_target) const override;
	virtual bool render_target_was_used(RID p_render_target) const override;
	virtual void render_target_set_as_unused(RID p_render_target) override;
	virtual void render_target_request_clear(RID p_render_target, const Color &p_clear_color) override;
	virtual bool render_target_is_clear_requested(RID p_render_target) override;
	virtual Color render_target_get_clear_request_color(RID p_render_target) override;
	virtual void render_target_disable_clear_request(RID p_render_target) override;
	virtual void render_target_do_clear_request(RID p_render_target) override;
	virtual RID render_target_get_texture(RID p_render_target) override;
};
