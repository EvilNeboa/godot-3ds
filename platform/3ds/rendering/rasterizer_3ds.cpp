/**************************************************************************/
/*  rasterizer_3ds.cpp                                                    */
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

#include "rasterizer_3ds.h"

#include "display_server_3ds.h"
#include "light_storage_3ds.h"
#include "material_storage_3ds.h"
#include "mesh_storage_3ds.h"
#include "rasterizer_canvas_3ds.h"
#include "rasterizer_scene_3ds.h"
#include "texture_storage_3ds.h"
#include "utilities_3ds.h"

#include "servers/display/display_server.h"
#include "servers/rendering/dummy/environment/fog.h"
#include "servers/rendering/dummy/environment/gi.h"
#include "servers/rendering/dummy/storage/particles_storage.h"

#include <cstdio>

Rasterizer3DS *Rasterizer3DS::singleton_3ds = nullptr;

namespace {
bool _null_console_print(void *p_con, int p_c) {
	return true;
}

inline u32 _color_to_c2d_opaque(const Color &p_cc) {
	return C2D_Color32(
			(uint8_t)CLAMP(p_cc.r * 255.0f, 0.0f, 255.0f),
			(uint8_t)CLAMP(p_cc.g * 255.0f, 0.0f, 255.0f),
			(uint8_t)CLAMP(p_cc.b * 255.0f, 0.0f, 255.0f),
			255);
}

inline u32 _color_to_c2d_alpha(const Color &p_cc) {
	return C2D_Color32(
			(uint8_t)CLAMP(p_cc.r * 255.0f, 0.0f, 255.0f),
			(uint8_t)CLAMP(p_cc.g * 255.0f, 0.0f, 255.0f),
			(uint8_t)CLAMP(p_cc.b * 255.0f, 0.0f, 255.0f),
			(uint8_t)CLAMP(p_cc.a * 255.0f, 0.0f, 255.0f));
}

inline u32 _color_to_c3d_clear(const Color &p_cc, bool p_keep_alpha = false) {
	const u32 r = (uint8_t)CLAMP(p_cc.r * 255.0f, 0.0f, 255.0f);
	const u32 g = (uint8_t)CLAMP(p_cc.g * 255.0f, 0.0f, 255.0f);
	const u32 b = (uint8_t)CLAMP(p_cc.b * 255.0f, 0.0f, 255.0f);
	const u32 a = p_keep_alpha ? (uint8_t)CLAMP(p_cc.a * 255.0f, 0.0f, 255.0f) : 0xFFu;
	return (r << 24) | (g << 16) | (b << 8) | a;
}
} // namespace

void Rasterizer3DS::_ensure_bottom_target() {
	if (!initialized || !bottom_screen_enabled || bottom_target) {
		return;
	}

	// Silence libctru's bottom-screen text console so it cannot scribble over citro2d's framebuffer,
	// while forwarding stderr debug logs to SVC (visible in Azahar / debugger logs).
	PrintConsole *con = consoleGetDefault();
	if (con) {
		con->PrintChar = _null_console_print;
	}
	consoleDebugInit(debugDevice_SVC);

	gfxSetScreenFormat(GFX_BOTTOM, GSP_BGR8_OES);
	gfxSetDoubleBuffering(GFX_BOTTOM, true);
	bottom_target = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
}

bool Rasterizer3DS::is_top_screen_target(RID p_render_target) const {
	if (!texture_storage) {
		return false;
	}
	return texture_storage->render_target_get_screen_index(p_render_target) == 0;
}

C3D_RenderTarget *Rasterizer3DS::_resolve_target(RID p_render_target, int p_eye, bool p_need_depth, bool &r_is_offscreen, bool &r_needs_clear, Vector2 &r_view_scale) {
	r_is_offscreen = false;
	r_needs_clear = false;
	r_view_scale = Vector2(1.0f, 1.0f);

	if (!frame_active || !texture_storage) {
		return nullptr;
	}

	const int screen = texture_storage->render_target_get_screen_index(p_render_target);
	if (screen == 0) {
		if (p_eye == 1) {
			if (top_right_target && stereo_slider > 0.01f) {
				r_needs_clear = !top_right_cleared;
				return top_right_target;
			}
			return nullptr;
		}
		r_needs_clear = !top_cleared;
		return top_target;
	}
	if (p_eye != 0) {
		return nullptr;
	}
	if (screen == 1 && bottom_screen_enabled && bottom_target) {
		r_needs_clear = !bottom_cleared;
		return bottom_target;
	}
	if (screen == -1) {
		C3D_RenderTarget *off = texture_storage->render_target_ensure_offscreen(p_render_target, p_need_depth, r_view_scale, r_needs_clear, frame);
		if (off) {
			r_is_offscreen = true;
			return off;
		}
	}
	return nullptr;
}

void Rasterizer3DS::set_bottom_screen_enabled(bool p_enabled) {
	bottom_screen_enabled = p_enabled;
	if (p_enabled && !frame_active) {
		_ensure_bottom_target();
	}
}

void Rasterizer3DS::initialize() {
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
	C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
	C2D_Prepare();
	C2D_SetTintMode(C2D_TintMult);

	top_target = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
	top_right_target = C2D_CreateScreenTarget(GFX_TOP, GFX_RIGHT);
	bottom_target = nullptr;
	if (scene) {
		scene->initialize_gpu();
	}
	initialized = true;

	if (bottom_screen_enabled) {
		_ensure_bottom_target();
	}
}

void Rasterizer3DS::begin_frame(double frame_step) {
	frame++;
	delta = frame_step;
	time += frame_step;

	if (!top_target) {
		return;
	}

	if (bottom_screen_enabled && !bottom_target) {
		_ensure_bottom_target();
	}

	stereo_slider = osGet3DSliderState();
	C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
	frame_active = true;
	current_target = nullptr;
	active_pipeline = PIPELINE_NONE;
	top_cleared = false;
	top_right_cleared = false;
	bottom_cleared = false;
}

bool Rasterizer3DS::begin_render_target(RID p_render_target, int p_eye) {
	bool is_offscreen = false;
	bool needs_clear = false;
	Vector2 view_scale(1.0f, 1.0f);
	C3D_RenderTarget *target = _resolve_target(p_render_target, p_eye, false, is_offscreen, needs_clear, view_scale);
	if (!target) {
		return false;
	}

	if (active_pipeline == PIPELINE_2D && current_target != nullptr && current_target != target) {
		C2D_Flush();
	}

	if (needs_clear) {
		Color cc = texture_storage->render_target_get_clear_color(p_render_target);
		const bool keep_alpha = is_offscreen && texture_storage->render_target_get_transparent(p_render_target);
		C2D_TargetClear(target, keep_alpha ? _color_to_c2d_alpha(cc) : _color_to_c2d_opaque(cc));
		if (is_offscreen) {
			texture_storage->render_target_mark_cleared(p_render_target, frame);
		} else {
			if (target == top_target) {
				top_cleared = true;
			} else if (target == top_right_target) {
				top_right_cleared = true;
			} else if (target == bottom_target) {
				bottom_cleared = true;
			}
			texture_storage->render_target_disable_clear_request(p_render_target);
		}
	}

	if (active_pipeline != PIPELINE_2D) {
		C2D_Prepare();
		C2D_SetTintMode(C2D_TintMult);
		// Ensure 2D HUD/canvas draws cleanly over any 3D depth buffer, shadow mode, or fog written earlier in this frame.
		C3D_FragOpMode(GPU_FRAGOPMODE_GL);
		C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
		C3D_AlphaTest(false, GPU_ALWAYS, 0);
		C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
		C3D_FrameDrawOn(target);
		C2D_SceneTarget(target);
		current_target = target;
		active_pipeline = PIPELINE_2D;
	} else if (current_target != target) {
		C2D_SceneBegin(target);
		current_target = target;
	}

	C2D_ViewReset();
	if (!Math::is_equal_approx(view_scale.x, 1.0f) || !Math::is_equal_approx(view_scale.y, 1.0f)) {
		C2D_ViewScale(view_scale.x, view_scale.y);
	}

	return true;
}

bool Rasterizer3DS::begin_render_target_3d(RID p_render_target, const Color *p_override_clear_color, int p_eye) {
	bool is_offscreen = false;
	bool needs_clear = false;
	Vector2 view_scale(1.0f, 1.0f);
	C3D_RenderTarget *target = _resolve_target(p_render_target, p_eye, true, is_offscreen, needs_clear, view_scale);
	if (!target) {
		return false;
	}

	if (active_pipeline == PIPELINE_2D) {
		C2D_Flush();
	}

	if (needs_clear) {
		Color cc = p_override_clear_color ? *p_override_clear_color : texture_storage->render_target_get_clear_color(p_render_target);
		const bool keep_alpha = is_offscreen && texture_storage->render_target_get_transparent(p_render_target);
		C3D_RenderTargetClear(target, C3D_CLEAR_ALL, _color_to_c3d_clear(cc, keep_alpha), 0);
		if (is_offscreen) {
			texture_storage->render_target_mark_cleared(p_render_target, frame);
		} else {
			if (target == top_target) {
				top_cleared = true;
			} else if (target == top_right_target) {
				top_right_cleared = true;
			} else if (target == bottom_target) {
				bottom_cleared = true;
			}
			texture_storage->render_target_disable_clear_request(p_render_target);
		}
	}

	C3D_FrameDrawOn(target);
	current_target = target;
	active_pipeline = PIPELINE_3D;
	return true;
}

void Rasterizer3DS::begin_custom_target_3d(C3D_RenderTarget *p_target) {
	if (!p_target) {
		return;
	}
	if (active_pipeline == PIPELINE_2D) {
		C2D_Flush();
	}
	C3D_FrameDrawOn(p_target);
	current_target = p_target;
	active_pipeline = PIPELINE_3D;
}

void Rasterizer3DS::blit_render_targets_to_screen(DisplayServerEnums::WindowID p_screen, const RenderingServerTypes::BlitToScreen *p_render_targets, int p_amount) {
	if (!texture_storage || !p_render_targets) {
		return;
	}
	const int screen_idx = (p_screen == DisplayServer3DS::BOTTOM_WINDOW_ID) ? 1 : 0;
	for (int i = 0; i < p_amount; i++) {
		texture_storage->render_target_set_screen_index(p_render_targets[i].render_target, screen_idx);
	}
}

void Rasterizer3DS::end_frame(bool p_present) {
	if (frame_active) {
		if (active_pipeline == PIPELINE_2D) {
			C2D_Flush();
		}
		if (top_target && !top_cleared) {
			C3D_RenderTargetClear(top_target, C3D_CLEAR_ALL, _color_to_c3d_clear(texture_storage->get_last_clear_color()), 0);
			C3D_FrameDrawOn(top_target);
			top_cleared = true;
			current_target = top_target;
		}
		if (stereo_slider > 0.01f && top_right_target && !top_right_cleared) {
			C3D_RenderTargetClear(top_right_target, C3D_CLEAR_ALL, _color_to_c3d_clear(texture_storage->get_last_clear_color()), 0);
			C3D_FrameDrawOn(top_right_target);
			top_right_cleared = true;
			current_target = top_right_target;
		}
		if (bottom_screen_enabled && bottom_target && !bottom_cleared) {
			C3D_RenderTargetClear(bottom_target, C3D_CLEAR_ALL, 0x000000FFu, 0);
			C3D_FrameDrawOn(bottom_target);
			bottom_cleared = true;
			current_target = bottom_target;
		}
		C3D_FrameEnd(0);
		frame_active = false;
		current_target = nullptr;
		active_pipeline = PIPELINE_NONE;
		if (texture_storage) {
			texture_storage->flush_deferred_deletes();
		}
	}

	if (p_present && DisplayServer::get_singleton()) {
		DisplayServer::get_singleton()->swap_buffers();
	}
}

void Rasterizer3DS::finalize() {
	if (frame_active) {
		C3D_FrameEnd(0);
		frame_active = false;
	}
	if (texture_storage) {
		texture_storage->flush_deferred_deletes();
	}
	if (scene) {
		scene->finalize_gpu();
	}
	C2D_Fini();
	C3D_Fini();
	top_target = nullptr;
	top_right_target = nullptr;
	bottom_target = nullptr;
	current_target = nullptr;
	active_pipeline = PIPELINE_NONE;
	initialized = false;
}

RendererCanvasRender *Rasterizer3DS::get_canvas() {
	return canvas;
}

RendererSceneRender *Rasterizer3DS::get_scene() {
	return scene;
}

RendererFog *Rasterizer3DS::get_fog() {
	return fog;
}

RendererGI *Rasterizer3DS::get_gi() {
	return gi;
}

RendererLightStorage *Rasterizer3DS::get_light_storage() {
	return light_storage;
}

RendererMaterialStorage *Rasterizer3DS::get_material_storage() {
	return material_storage;
}

RendererMeshStorage *Rasterizer3DS::get_mesh_storage() {
	return mesh_storage;
}

RendererParticlesStorage *Rasterizer3DS::get_particles_storage() {
	return particles_storage;
}

RendererTextureStorage *Rasterizer3DS::get_texture_storage() {
	return texture_storage;
}

RendererUtilities *Rasterizer3DS::get_utilities() {
	return utilities;
}

Rasterizer3DS::Rasterizer3DS() {
	singleton_3ds = this;
	texture_storage = memnew(TextureStorage3DS);
	mesh_storage = memnew(MeshStorage3DS);
	material_storage = memnew(MaterialStorage3DS);
	light_storage = memnew(LightStorage3DS);
	utilities = memnew(Utilities3DS);
	canvas = memnew(RasterizerCanvas3DS(texture_storage));
	scene = memnew(RasterizerScene3DS(mesh_storage, material_storage, texture_storage, light_storage));

	fog = memnew(RendererDummy::Fog);
	gi = memnew(RendererDummy::GI);
	particles_storage = memnew(RendererDummy::ParticlesStorage);
}

Rasterizer3DS::~Rasterizer3DS() {
	singleton_3ds = nullptr;
	memdelete(canvas);
	memdelete(scene);

	memdelete(fog);
	memdelete(gi);
	memdelete(light_storage);
	memdelete(material_storage);
	memdelete(mesh_storage);
	memdelete(particles_storage);
	memdelete(texture_storage);
	memdelete(utilities);
}
