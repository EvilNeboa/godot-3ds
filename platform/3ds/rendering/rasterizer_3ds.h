/**************************************************************************/
/*  rasterizer_3ds.h                                                      */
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

#include "servers/rendering/renderer_compositor.h"

#include "n3ds_ctru.h"

class LightStorage3DS;
class MaterialStorage3DS;
class MeshStorage3DS;
class RasterizerCanvas3DS;
class RasterizerScene3DS;
class TextureStorage3DS;
class Utilities3DS;

namespace RendererDummy {
class Fog;
class GI;
class ParticlesStorage;
} // namespace RendererDummy

class Rasterizer3DS : public RendererCompositor {
private:
	enum ActivePipeline {
		PIPELINE_NONE,
		PIPELINE_2D,
		PIPELINE_3D,
	};

	static Rasterizer3DS *singleton_3ds;

	uint64_t frame = 1;
	double delta = 0.0;
	double time = 0.0;

	C3D_RenderTarget *top_target = nullptr;
	C3D_RenderTarget *top_right_target = nullptr;
	C3D_RenderTarget *bottom_target = nullptr;
	C3D_RenderTarget *current_target = nullptr;
	ActivePipeline active_pipeline = PIPELINE_NONE;
	bool frame_active = false;
	bool bottom_screen_enabled = false;
	bool top_cleared = false;
	bool top_right_cleared = false;
	bool bottom_cleared = false;
	bool initialized = false;
	float stereo_slider = 0.0f;

	void _ensure_bottom_target();
	C3D_RenderTarget *_resolve_target(RID p_render_target, int p_eye, bool p_need_depth, bool &r_is_offscreen, bool &r_needs_clear, Vector2 &r_view_scale);

	RasterizerCanvas3DS *canvas = nullptr;
	RasterizerScene3DS *scene = nullptr;

	RendererDummy::Fog *fog = nullptr;
	RendererDummy::GI *gi = nullptr;
	LightStorage3DS *light_storage = nullptr;
	MaterialStorage3DS *material_storage = nullptr;
	MeshStorage3DS *mesh_storage = nullptr;
	RendererDummy::ParticlesStorage *particles_storage = nullptr;
	TextureStorage3DS *texture_storage = nullptr;
	Utilities3DS *utilities = nullptr;

public:
	virtual RendererCanvasRender *get_canvas() override;
	virtual RendererSceneRender *get_scene() override;

	virtual RendererFog *get_fog() override;
	virtual RendererGI *get_gi() override;
	virtual RendererLightStorage *get_light_storage() override;
	virtual RendererMaterialStorage *get_material_storage() override;
	virtual RendererMeshStorage *get_mesh_storage() override;
	virtual RendererParticlesStorage *get_particles_storage() override;
	virtual RendererTextureStorage *get_texture_storage() override;
	virtual RendererUtilities *get_utilities() override;

	virtual void set_boot_image_with_stretch(const Ref<Image> &p_image, const Color &p_color, RSE::SplashStretchMode p_stretch_mode, bool p_use_filter = true) override {}

	static Rasterizer3DS *get_3ds_singleton() { return singleton_3ds; }

	void set_bottom_screen_enabled(bool p_enabled);
	float get_stereo_slider() const { return stereo_slider; }
	bool is_top_screen_target(RID p_render_target) const;
	bool begin_render_target(RID p_render_target, int p_eye = 0);
	bool begin_render_target_3d(RID p_render_target, const Color *p_override_clear_color = nullptr, int p_eye = 0);
	void begin_custom_target_3d(C3D_RenderTarget *p_target);
	bool is_current_target_tilted() const { return current_target ? current_target->linked : true; }
	bool is_frame_active() const { return frame_active; }

	virtual void initialize() override;
	virtual void begin_frame(double frame_step) override;
	virtual void blit_render_targets_to_screen(DisplayServerEnums::WindowID p_screen, const RenderingServerTypes::BlitToScreen *p_render_targets, int p_amount) override;

	virtual bool is_opengl() override { return false; }
	virtual void gl_end_frame(bool p_swap_buffers) override {}
	virtual void end_frame(bool p_present) override;
	virtual void finalize() override;

	virtual uint64_t get_frame_number() const override { return frame; }
	virtual double get_frame_delta_time() const override { return delta; }
	virtual double get_total_time() const override { return time; }
	virtual bool can_create_resources_async() const override { return false; }

	static RendererCompositor *_create_current() {
		return memnew(Rasterizer3DS);
	}

	static void make_current() {
		_create_func = _create_current;
		low_end = true;
	}

	Rasterizer3DS();
	virtual ~Rasterizer3DS();
};
