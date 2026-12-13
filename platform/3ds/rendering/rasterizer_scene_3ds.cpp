/**************************************************************************/
/*  rasterizer_scene_3ds.cpp                                              */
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

#include "rasterizer_scene_3ds.h"

#include "light_storage_3ds.h"
#include "material_storage_3ds.h"
#include "mesh_storage_3ds.h"
#include "rasterizer_3ds.h"
#include "scene3d_shbin.gen.h"
#include "texture_storage_3ds.h"

#include "core/templates/sort_array.h"
#include "servers/rendering/rendering_server_globals.h"

#include <cmath>
#include <cstdio>

namespace {

inline C3D_Mtx _transform3d_to_c3d_mtx(const Transform3D &p_xf) {
	C3D_Mtx m;
	m.r[0] = FVec4_New(p_xf.basis.rows[0][0], p_xf.basis.rows[0][1], p_xf.basis.rows[0][2], p_xf.origin.x);
	m.r[1] = FVec4_New(p_xf.basis.rows[1][0], p_xf.basis.rows[1][1], p_xf.basis.rows[1][2], p_xf.origin.y);
	m.r[2] = FVec4_New(p_xf.basis.rows[2][0], p_xf.basis.rows[2][1], p_xf.basis.rows[2][2], p_xf.origin.z);
	m.r[3] = FVec4_New(0.0f, 0.0f, 0.0f, 1.0f);
	return m;
}

inline C3D_Mtx _basis_to_normal_c3d_mtx(const Basis &p_basis) {
	Basis n = p_basis;
	if (Math::abs(n.determinant()) > CMP_EPSILON) {
		n = n.inverse().transposed();
	} else {
		n = Basis();
	}
	C3D_Mtx m;
	m.r[0] = FVec4_New(n.rows[0][0], n.rows[0][1], n.rows[0][2], 0.0f);
	m.r[1] = FVec4_New(n.rows[1][0], n.rows[1][1], n.rows[1][2], 0.0f);
	m.r[2] = FVec4_New(n.rows[2][0], n.rows[2][1], n.rows[2][2], 0.0f);
	m.r[3] = FVec4_New(0.0f, 0.0f, 0.0f, 1.0f);
	return m;
}

// Converts Godot's OpenGL-convention Projection (column-major, Z in [-1, 1] with -1=near, +1=far)
// into a PICA200 row-major C3D_Mtx (Z in [-1, 0] with -1=near, 0=far).
// Screen targets (p_tilted=true) apply the 90 deg CCW 3DS display tilt; offscreen texture targets do not.
inline C3D_Mtx _godot_projection_to_c3d(const Projection &p_proj, bool p_tilted) {
	auto row = [&](int r, int c) -> float {
		return p_proj.columns[c][r];
	};

	C3D_Mtx m;
	if (p_tilted) {
		m.r[0] = FVec4_New(row(1, 0), row(1, 1), row(1, 2), row(1, 3));
		m.r[1] = FVec4_New(-row(0, 0), -row(0, 1), -row(0, 2), -row(0, 3));
	} else {
		m.r[0] = FVec4_New(row(0, 0), row(0, 1), row(0, 2), row(0, 3));
		m.r[1] = FVec4_New(row(1, 0), row(1, 1), row(1, 2), row(1, 3));
	}
	m.r[2] = FVec4_New(
			0.5f * (row(2, 0) - row(3, 0)),
			0.5f * (row(2, 1) - row(3, 1)),
			0.5f * (row(2, 2) - row(3, 2)),
			0.5f * (row(2, 3) - row(3, 3)));
	m.r[3] = FVec4_New(row(3, 0), row(3, 1), row(3, 2), row(3, 3));
	return m;
}

// Non-tilted PICA200 shadow projections using standard [0 = near, -1 = far] clip Z
// so C3D_DepthMap(true, -1.0f, 0.0f) writes 0 = near, 1 = far into the RGBA8 shadow buffer.
inline C3D_Mtx _ortho_shadow_proj_c3d(float p_radius, float p_near, float p_far) {
	const float inv_r = 1.0f / MAX(0.01f, p_radius);
	const float inv_dz = 1.0f / MAX(0.01f, p_far - p_near);
	C3D_Mtx m;
	m.r[0] = FVec4_New(inv_r, 0.0f, 0.0f, 0.0f);
	m.r[1] = FVec4_New(0.0f, inv_r, 0.0f, 0.0f);
	m.r[2] = FVec4_New(0.0f, 0.0f, inv_dz, p_near * inv_dz);
	m.r[3] = FVec4_New(0.0f, 0.0f, 0.0f, 1.0f);
	return m;
}

inline C3D_Mtx _ortho_shadow_uvz_c3d(float p_radius, float p_near, float p_far) {
	const float inv_2r = 0.5f / MAX(0.01f, p_radius);
	const float inv_dz = 1.0f / MAX(0.01f, p_far - p_near);
	C3D_Mtx m;
	m.r[0] = FVec4_New(inv_2r, 0.0f, 0.0f, 0.5f);
	m.r[1] = FVec4_New(0.0f, inv_2r, 0.0f, 0.5f);
	m.r[2] = FVec4_New(0.0f, 0.0f, -inv_dz, -p_near * inv_dz);
	m.r[3] = FVec4_New(0.0f, 0.0f, 0.0f, 1.0f);
	return m;
}

// Non-tilted PICA200 perspective shadow projection for SpotLight3D (paired with W-buffer depth = -z_ls / z_far).
inline C3D_Mtx _persp_shadow_proj_c3d(float p_f, float p_near, float p_far) {
	const float inv_dz = 1.0f / MAX(0.01f, p_far - p_near);
	C3D_Mtx m;
	m.r[0] = FVec4_New(p_f, 0.0f, 0.0f, 0.0f);
	m.r[1] = FVec4_New(0.0f, p_f, 0.0f, 0.0f);
	m.r[2] = FVec4_New(0.0f, 0.0f, p_far * inv_dz, p_near * p_far * inv_dz);
	m.r[3] = FVec4_New(0.0f, 0.0f, -1.0f, 0.0f);
	return m;
}

inline C3D_Mtx _persp_shadow_uvz_c3d(float p_f, float p_far) {
	const float inv_far = 1.0f / MAX(0.01f, p_far);
	C3D_Mtx m;
	m.r[0] = FVec4_New(0.5f * p_f * inv_far, 0.0f, -0.5f * inv_far, 0.0f);
	m.r[1] = FVec4_New(0.0f, 0.5f * p_f * inv_far, -0.5f * inv_far, 0.0f);
	m.r[2] = FVec4_New(0.0f, 0.0f, -inv_far, 0.0f);
	m.r[3] = FVec4_New(0.0f, 0.0f, 0.0f, 1.0f);
	return m;
}

inline GPU_CULLMODE _resolve_cull_mode(RSE::CullMode p_mode, bool p_mirror) {
	if (p_mode == RSE::CULL_MODE_DISABLED) {
		return GPU_CULL_NONE;
	}
	bool cull_back = (p_mode == RSE::CULL_MODE_BACK);
	if (p_mirror) {
		cull_back = !cull_back;
	}
	return cull_back ? GPU_CULL_FRONT_CCW : GPU_CULL_BACK_CCW;
}

inline u32 _color_to_tev_rgba(const Color &p_c) {
	u32 r = (uint8_t)CLAMP(p_c.r * 255.0f, 0.0f, 255.0f);
	u32 g = (uint8_t)CLAMP(p_c.g * 255.0f, 0.0f, 255.0f);
	u32 b = (uint8_t)CLAMP(p_c.b * 255.0f, 0.0f, 255.0f);
	u32 a = (uint8_t)CLAMP(p_c.a * 255.0f, 0.0f, 255.0f);
	return r | (g << 8) | (b << 16) | (a << 24);
}

float _godot_dist_attn_lut(float p_dist, float p_range, float p_atten) {
	if (p_range <= 0.001f) {
		return 0.0f;
	}
	float f = CLAMP(1.0f - (p_dist / p_range), 0.0f, 1.0f);
	return powf(f, MAX(0.01f, p_atten));
}

float _godot_spot_attn_lut(float p_cos_angle, float p_cos_cutoff) {
	if (p_cos_angle <= p_cos_cutoff) {
		return 0.0f;
	}
	float denom = MAX(0.0001f, 1.0f - p_cos_cutoff);
	return CLAMP((p_cos_angle - p_cos_cutoff) / denom, 0.0f, 1.0f);
}

} // namespace

RasterizerScene3DS::RasterizerScene3DS(MeshStorage3DS *p_mesh_storage, MaterialStorage3DS *p_material_storage, TextureStorage3DS *p_texture_storage, LightStorage3DS *p_light_storage) :
		mesh_storage(p_mesh_storage),
		material_storage(p_material_storage),
		texture_storage(p_texture_storage),
		light_storage(p_light_storage) {
}

RasterizerScene3DS::~RasterizerScene3DS() {
	finalize_gpu();
}

void RasterizerScene3DS::initialize_gpu() {
	if (gpu_initialized) {
		return;
	}

	vshader_dvlb = DVLB_ParseFile((u32 *)const_cast<uint8_t *>(scene3d_shbin), (u32)scene3d_shbin_size);
	if (!vshader_dvlb) {
		ERR_PRINT("3DS: Failed to parse scene3d PICA200 shader binary.");
		return;
	}

	shaderProgramInit(&program);
	shaderProgramSetVsh(&program, &vshader_dvlb->DVLE[0]);

	u_projection = shaderInstanceGetUniformLocation(program.vertexShader, "projection");
	u_model_view = shaderInstanceGetUniformLocation(program.vertexShader, "modelView");
	u_normal_mtx = shaderInstanceGetUniformLocation(program.vertexShader, "normalMtx");
	u_shadow_mtx = shaderInstanceGetUniformLocation(program.vertexShader, "shadowMtx");
	u_albedo_color = shaderInstanceGetUniformLocation(program.vertexShader, "albedoColor");
	u_uv_transform = shaderInstanceGetUniformLocation(program.vertexShader, "uvTransform");

	AttrInfo_Init(&attr_info);
	AttrInfo_AddLoader(&attr_info, 0, GPU_FLOAT, 3); // v0: position
	AttrInfo_AddLoader(&attr_info, 1, GPU_FLOAT, 3); // v1: normal
	AttrInfo_AddLoader(&attr_info, 2, GPU_FLOAT, 2); // v2: uv
	AttrInfo_AddLoader(&attr_info, 3, GPU_UNSIGNED_BYTE, 4); // v3: color

	// Initialize PICA200 hardware fragment lighting environment + 8 light slots.
	C3D_LightEnvInit(&light_env);
	LightLut_Phong(&lut_spec, 24.0f);
	C3D_LightEnvLut(&light_env, GPU_LUT_D0, GPU_LUTINPUT_NH, false, &lut_spec);
	C3D_LightEnvClampHighlights(&light_env, true);

	for (int i = 0; i < MAX_HW_LIGHTS; i++) {
		C3D_LightInit(&hw_lights[i], &light_env);
		C3D_LightEnable(&hw_lights[i], false);
		cached_da_range[i] = -1.0f;
		cached_da_atten[i] = -1.0f;
		cached_spot_cutoff[i] = -2.0f;
	}

	_init_sky_mesh();

	gpu_initialized = true;
}

void RasterizerScene3DS::finalize_gpu() {
	if (!gpu_initialized) {
		return;
	}
	_free_shadow_map();
	_free_sky_mesh();
	C3D_FragOpMode(GPU_FRAGOPMODE_GL);
	C3D_TexBind(0, nullptr);
	C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
	C3D_LightEnvShadowMode(&light_env, 0);
	C3D_LightEnvBind(nullptr);
	shaderProgramFree(&program);
	if (vshader_dvlb) {
		DVLB_Free(vshader_dvlb);
		vshader_dvlb = nullptr;
	}
	gpu_initialized = false;
}

RID RasterizerScene3DS::sky_allocate() {
	return sky_owner.make_rid(memnew(Sky3DS));
}

void RasterizerScene3DS::sky_initialize(RID p_rid) {
	// Already initialized on allocation.
}

void RasterizerScene3DS::sky_set_mode(RID p_sky, RSE::SkyMode p_samples) {
	Sky3DS *sky = sky_owner.get_or_null(p_sky);
	if (sky) {
		sky->mode = p_samples;
	}
}

void RasterizerScene3DS::sky_set_material(RID p_sky, RID p_material) {
	Sky3DS *sky = sky_owner.get_or_null(p_sky);
	if (sky) {
		sky->material = p_material;
	}
}

bool RasterizerScene3DS::free(RID p_rid) {
	if (sky_owner.owns(p_rid)) {
		Sky3DS *sky = sky_owner.get_or_null(p_rid);
		sky_owner.free(p_rid);
		memdelete(sky);
		return true;
	}
	return RasterizerSceneDummy::free(p_rid);
}

void RasterizerScene3DS::_init_sky_mesh() {
	_free_sky_mesh();

	// Latitudes from +90 deg (zenith) to -90 deg (nadir), with two tightly spaced rings around
	// the horizon (+0.001 and -0.001) so sky_horizon_color and ground_horizon_color meet sharply.
	static const float ring_latitudes[] = {
		1.5707963f, // +90 deg
		1.2217305f, // +70 deg
		0.8726646f, // +50 deg
		0.5235988f, // +30 deg
		0.2617994f, // +15 deg
		0.0872665f, // +5 deg
		0.0010000f, // horizon (sky side)
		-0.0010000f, // horizon (ground side)
		-0.0872665f, // -5 deg
		-0.2617994f, // -15 deg
		-0.5235988f, // -30 deg
		-0.8726646f, // -50 deg
		-1.2217305f, // -70 deg
		-1.5707963f, // -90 deg
	};
	constexpr int RINGS = (int)(sizeof(ring_latitudes) / sizeof(ring_latitudes[0]));
	constexpr int SEGS = 24;

	const uint32_t vcount = (uint32_t)(RINGS * (SEGS + 1));
	const uint32_t icount = (uint32_t)((RINGS - 1) * SEGS * 6);

	sky_vertices = static_cast<MeshStorage3DS::Vertex3DS *>(linearAlloc(sizeof(MeshStorage3DS::Vertex3DS) * vcount));
	sky_indices = static_cast<uint16_t *>(linearAlloc(sizeof(uint16_t) * icount));
	if (!sky_vertices || !sky_indices) {
		_free_sky_mesh();
		return;
	}

	uint32_t vi = 0;
	for (int r = 0; r < RINGS; r++) {
		const float lat = ring_latitudes[r];
		const float y = sinf(lat);
		const float cos_lat = cosf(lat);
		const float v_coord = 0.5f - (lat / (float)Math::PI);

		for (int s = 0; s <= SEGS; s++) {
			const float u_coord = (float)s / (float)SEGS;
			const float lon = u_coord * (float)Math::TAU;
			const float x = cos_lat * sinf(lon);
			const float z = -cos_lat * cosf(lon);

			MeshStorage3DS::Vertex3DS &v = sky_vertices[vi++];
			v.pos[0] = x;
			v.pos[1] = y;
			v.pos[2] = z;
			v.normal[0] = 0.0f;
			v.normal[1] = 1.0f;
			v.normal[2] = 0.0f;
			v.uv[0] = u_coord;
			v.uv[1] = v_coord;
			v.color[0] = 255;
			v.color[1] = 255;
			v.color[2] = 255;
			v.color[3] = 255;
		}
	}

	uint32_t ii = 0;
	for (int r = 0; r < RINGS - 1; r++) {
		for (int s = 0; s < SEGS; s++) {
			uint16_t a = (uint16_t)(r * (SEGS + 1) + s);
			uint16_t b = (uint16_t)(a + 1);
			uint16_t c = (uint16_t)((r + 1) * (SEGS + 1) + s);
			uint16_t d = (uint16_t)(c + 1);
			sky_indices[ii++] = a;
			sky_indices[ii++] = c;
			sky_indices[ii++] = b;
			sky_indices[ii++] = b;
			sky_indices[ii++] = c;
			sky_indices[ii++] = d;
		}
	}

	sky_vertex_count = vcount;
	sky_index_count = icount;
	GSPGPU_FlushDataCache(sky_vertices, sizeof(MeshStorage3DS::Vertex3DS) * sky_vertex_count);
	GSPGPU_FlushDataCache(sky_indices, sizeof(uint16_t) * sky_index_count);

	BufInfo_Init(&sky_buf_info);
	BufInfo_Add(&sky_buf_info, sky_vertices, sizeof(MeshStorage3DS::Vertex3DS), 4, 0x3210);
	sky_mesh_ready = true;
}

void RasterizerScene3DS::_free_sky_mesh() {
	if (sky_vertices) {
		linearFree(sky_vertices);
		sky_vertices = nullptr;
	}
	if (sky_indices) {
		linearFree(sky_indices);
		sky_indices = nullptr;
	}
	sky_vertex_count = 0;
	sky_index_count = 0;
	sky_mesh_ready = false;
}

Color RasterizerScene3DS::_compute_sky_ambient(RID p_sky_rid) const {
	if (!p_sky_rid.is_valid() || !material_storage) {
		return Color(0.41f, 0.55f, 0.68f, 1.0f);
	}
	const Sky3DS *sky = sky_owner.get_or_null(p_sky_rid);
	if (!sky || !sky->material.is_valid()) {
		return Color(0.41f, 0.55f, 0.68f, 1.0f);
	}

	auto get_color = [&](const char *p_name, const Color &p_default) -> Color {
		Variant v = material_storage->material_get_param(sky->material, StringName(p_name));
		return (v.get_type() == Variant::COLOR) ? (Color)v : p_default;
	};
	auto get_float = [&](const char *p_name, float p_default) -> float {
		Variant v = material_storage->material_get_param(sky->material, StringName(p_name));
		return (v.get_type() == Variant::FLOAT || v.get_type() == Variant::INT) ? (float)v : p_default;
	};

	Color sky_top = get_color("sky_top_color", Color(0.385f, 0.454f, 0.55f, 1.0f));
	Color sky_hor = get_color("sky_horizon_color", Color(0.646f, 0.656f, 0.67f, 1.0f));
	Color gnd_bot = get_color("ground_bottom_color", Color(0.2f, 0.169f, 0.133f, 1.0f));
	float exp = get_float("exposure", 1.0f);

	Color avg(
			(sky_top.r * 0.4f + sky_hor.r * 0.4f + gnd_bot.r * 0.2f) * exp,
			(sky_top.g * 0.4f + sky_hor.g * 0.4f + gnd_bot.g * 0.2f) * exp,
			(sky_top.b * 0.4f + sky_hor.b * 0.4f + gnd_bot.b * 0.2f) * exp,
			1.0f);
	return avg;
}

void RasterizerScene3DS::_prepare_fog(RID p_environment, const CameraData *p_camera_data, bool &r_fog_enabled, u32 &r_fog_color_abgr) {
	r_fog_enabled = false;
	r_fog_color_abgr = 0;

	if (!p_environment.is_valid() || !is_environment(p_environment) || !environment_get_fog_enabled(p_environment)) {
		return;
	}

	const float density = MAX(0.0f, environment_get_fog_density(p_environment));
	if (density <= 0.00001f) {
		return;
	}

	const RSE::EnvironmentFogMode mode = environment_get_fog_mode(p_environment);
	const float z_near = MAX(0.001f, p_camera_data->main_projection.get_z_near());
	const float z_far = MAX(z_near + 0.01f, p_camera_data->main_projection.get_z_far());
	const float depth_begin = MAX(0.0f, environment_get_fog_depth_begin(p_environment));
	const float raw_depth_end = environment_get_fog_depth_end(p_environment);
	const float depth_end = (raw_depth_end > 0.0001f) ? MAX(depth_begin + 0.001f, raw_depth_end) : z_far;
	const float depth_curve = MAX(0.001f, environment_get_fog_depth_curve(p_environment));

	const bool dirty = !fog_lut_valid ||
			cached_fog_mode != (int)mode ||
			!Math::is_equal_approx(cached_fog_density, density) ||
			!Math::is_equal_approx(cached_fog_near, z_near) ||
			!Math::is_equal_approx(cached_fog_far, z_far) ||
			(mode == RSE::ENV_FOG_MODE_DEPTH && (
					!Math::is_equal_approx(cached_fog_depth_begin, depth_begin) ||
					!Math::is_equal_approx(cached_fog_depth_end, depth_end) ||
					!Math::is_equal_approx(cached_fog_depth_curve, depth_curve)));

	if (dirty) {
		float values[129];
		for (int i = 0; i <= 128; i++) {
			const float depth = (float)i / 128.0f;
			const float z = FogLut_CalcZ(depth, z_near, z_far);
			float fog_amount = 0.0f;
			if (mode == RSE::ENV_FOG_MODE_DEPTH) {
				float fog_z = Math::smoothstep(depth_begin, depth_end, z);
				fog_amount = CLAMP(powf(fog_z, depth_curve) * density, 0.0f, 1.0f);
			} else {
				fog_amount = 1.0f - expf(MIN(0.0f, -z * density));
			}
			// PICA200 fog LUT stores visibility (1.0 = clear, 0.0 = full fog).
			values[i] = CLAMP(1.0f - fog_amount, 0.0f, 1.0f);
		}

		float lut_data[256];
		for (int i = 0; i < 128; i++) {
			lut_data[i] = values[i];
			lut_data[128 + i] = values[i + 1] - values[i];
		}
		FogLut_FromArray(&fog_lut, lut_data);

		cached_fog_mode = (int)mode;
		cached_fog_density = density;
		cached_fog_near = z_near;
		cached_fog_far = z_far;
		cached_fog_depth_begin = depth_begin;
		cached_fog_depth_end = depth_end;
		cached_fog_depth_curve = depth_curve;
		fog_lut_valid = true;
	}

	Color fc = environment_get_fog_light_color(p_environment);
	const float fe = MAX(0.0f, environment_get_fog_light_energy(p_environment));
	fc = Color(CLAMP(fc.r * fe, 0.0f, 1.0f), CLAMP(fc.g * fe, 0.0f, 1.0f), CLAMP(fc.b * fe, 0.0f, 1.0f), 1.0f);
	r_fog_color_abgr = _color_to_tev_rgba(fc) & 0x00FFFFFFu;
	r_fog_enabled = true;
}

bool RasterizerScene3DS::_ensure_shadow_map() {
	if (shadow_map_ready) {
		return true;
	}
	if (shadow_map_failed) {
		return false;
	}

	if (!C3D_TexInitShadow(&shadow_tex, SHADOW_MAP_SIZE, SHADOW_MAP_SIZE)) {
		WARN_PRINT("3DS: Failed to allocate 256x256 VRAM shadow map texture.");
		shadow_map_failed = true;
		return false;
	}

	C3D_TexSetFilter(&shadow_tex, GPU_LINEAR, GPU_LINEAR);
	C3D_TexSetWrap(&shadow_tex, GPU_CLAMP_TO_BORDER, GPU_CLAMP_TO_BORDER);
	shadow_tex.border = 0xFFFFFFFFu;

	shadow_target = C3D_RenderTargetCreateFromTex(&shadow_tex, GPU_TEXFACE_2D, 0, -1);
	if (!shadow_target) {
		C3D_TexDelete(&shadow_tex);
		WARN_PRINT("3DS: Failed to create render target for 256x256 shadow map.");
		shadow_map_failed = true;
		return false;
	}

	shadow_map_ready = true;
	return true;
}

void RasterizerScene3DS::_free_shadow_map() {
	if (shadow_target) {
		C3D_RenderTargetDelete(shadow_target);
		shadow_target = nullptr;
	}
	if (shadow_map_ready) {
		C3D_TexDelete(&shadow_tex);
		shadow_map_ready = false;
	}
	shadow_map_failed = false;
}

void RasterizerScene3DS::_render_shadow_map(const PagedArray<RID> &p_lights, const CameraData *p_camera_data, ShadowPassState &r_state) {
	r_state = ShadowPassState();
	if (!light_storage || !p_camera_data || (opaque_list.is_empty() && transparent_list.is_empty())) {
		return;
	}

	Rasterizer3DS *rasterizer = Rasterizer3DS::get_3ds_singleton();
	if (!rasterizer) {
		return;
	}

	// Select primary shadow-casting light (prefer DirectionalLight3D, fall back to SpotLight3D).
	RID chosen_li_rid;
	const LightStorage3DS::LightInstance3DS *chosen_li = nullptr;
	const LightStorage3DS::Light3DS *chosen_light = nullptr;

	for (int pass = 0; pass < 2 && !chosen_light; pass++) {
		for (uint32_t i = 0; i < p_lights.size(); i++) {
			const LightStorage3DS::LightInstance3DS *li = light_storage->get_light_instance(p_lights[i]);
			if (!li) {
				continue;
			}
			const LightStorage3DS::Light3DS *l = light_storage->get_light(li->light);
			if (!l || !l->shadow || l->negative) {
				continue;
			}
			if (l->param[RSE::LIGHT_PARAM_ENERGY] <= 0.0001f) {
				continue;
			}
			if (pass == 0 && l->type != RSE::LIGHT_DIRECTIONAL) {
				continue;
			}
			if (pass == 1 && l->type != RSE::LIGHT_SPOT) {
				continue;
			}
			chosen_li_rid = p_lights[i];
			chosen_li = li;
			chosen_light = l;
			break;
		}
	}

	if (!chosen_light || !_ensure_shadow_map()) {
		return;
	}

	C3D_Mtx light_proj;
	float z_far = 48.0f;

	if (chosen_light->type == RSE::LIGHT_DIRECTIONAL) {
		const float max_dist = MAX(4.0f, chosen_light->param[RSE::LIGHT_PARAM_SHADOW_MAX_DISTANCE]);
		// Keep a crisp 256x256 single-cascade shadow frustum around the camera (~11 cm/texel at default 100m).
		const float shadow_radius = CLAMP(max_dist * 0.12f, 6.0f, 14.0f);
		const float z_near = 0.5f;
		z_far = shadow_radius * 4.0f;

		const Basis light_basis = chosen_li->transform.basis.orthonormalized();
		const Vector3 toward_light = light_basis.get_column(2).normalized();
		const Vector3 cam_pos = p_camera_data->main_transform.origin;
		const Vector3 cam_fwd = (-p_camera_data->main_transform.basis.get_column(2)).normalized();
		Vector3 focus = cam_pos + cam_fwd * (shadow_radius * 0.5f);

		// Snap focus to shadow-map texel grid in light space to eliminate shadow swimming.
		const float texel_size = (2.0f * shadow_radius) / (float)SHADOW_MAP_SIZE;
		Vector3 focus_ls = light_basis.xform_inv(focus);
		focus_ls.x = floorf(focus_ls.x / texel_size) * texel_size;
		focus_ls.y = floorf(focus_ls.y / texel_size) * texel_size;
		focus = light_basis.xform(focus_ls);

		const Transform3D light_xform(light_basis, focus + toward_light * (shadow_radius * 2.0f));
		r_state.light_view = light_xform.affine_inverse();
		r_state.is_perspective = false;
		r_state.uvz_mtx = _ortho_shadow_uvz_c3d(shadow_radius, z_near, z_far);
		light_proj = _ortho_shadow_proj_c3d(shadow_radius, z_near, z_far);
	} else {
		const float range = MAX(0.5f, chosen_light->param[RSE::LIGHT_PARAM_RANGE]);
		const float angle_rad = Math::deg_to_rad(CLAMP(chosen_light->param[RSE::LIGHT_PARAM_SPOT_ANGLE], 5.0f, 80.0f));
		const float f = 1.0f / MAX(0.05f, tanf(angle_rad));
		const float z_near = MIN(0.2f, range * 0.05f);
		z_far = range;

		const Transform3D light_xform(chosen_li->transform.basis.orthonormalized(), chosen_li->transform.origin);
		r_state.light_view = light_xform.affine_inverse();
		r_state.is_perspective = true;
		r_state.uvz_mtx = _persp_shadow_uvz_c3d(f, z_far);
		light_proj = _persp_shadow_proj_c3d(f, z_near, z_far);
	}

	const float godot_bias = MAX(0.0f, chosen_light->param[RSE::LIGHT_PARAM_SHADOW_BIAS]);
	r_state.bias = CLAMP(0.0015f + godot_bias * 0.015f, 0.0015f, 0.015f);
	r_state.opacity = CLAMP(chosen_light->param[RSE::LIGHT_PARAM_SHADOW_OPACITY], 0.0f, 1.0f);
	r_state.light_instance = chosen_li_rid;
	r_state.active = true;

	// Clear shadow map to max depth (0xFFFFFF) and full transmittance (0xFF).
	C3D_RenderTargetClear(shadow_target, C3D_CLEAR_COLOR, 0xFFFFFFFFu, 0);
	rasterizer->begin_custom_target_3d(shadow_target);

	C3D_BindProgram(&program);
	C3D_SetAttrInfo(&attr_info);
	C3D_LightEnvBind(nullptr);
	light_env_bound = false;
	C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
	fog_hw_enabled = false;
	C3D_TexBind(0, nullptr);

	C3D_FragOpMode(GPU_FRAGOPMODE_SHADOW);
	C3D_FragOpShadow(0.0f, 1.0f);
	if (r_state.is_perspective) {
		// PICA200 W-buffering computes depth = (z_over_w * scale + offset) * clip_w.
		// With scale = 0 and offset = 1/z_far, depth = clip_w / z_far = -z_ls / z_far.
		C3D_DepthMap(false, 0.0f, 1.0f / z_far);
	} else {
		C3D_DepthMap(true, -1.0f, 0.0f);
	}
	// Enable both color and depth write bits in GPUREG_DEPTHCOLOR_MASK for hardware/emulator GPU_FRAGOPMODE_SHADOW compatibility.
	C3D_DepthTest(true, GPU_ALWAYS, GPU_WRITE_ALL);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);

	for (int i = 1; i <= 5; i++) {
		C3D_TexEnvInit(C3D_GetTexEnv(i));
	}

	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, u_projection, &light_proj);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, u_albedo_color, 1.0f, 1.0f, 1.0f, 1.0f);

	auto draw_shadow_caster = [&](const DrawItem3DS &p_item) {
		const MeshStorage3DS::Surface3DS *surf = p_item.surf;
		if (!surf || !surf->valid || surf->vertex_count == 0) {
			return;
		}

		const MaterialStorage3DS::MaterialInfo3DS *mat_info = p_item.mat_info;
		const MaterialStorage3DS::ShaderInfo3DS *sh_info = p_item.sh_info;
		const bool use_alpha_scissor = sh_info && sh_info->uses_alpha_scissor;

		// Disable culling in the shadow depth pass so both closed solids and single-sided meshes reliably write their closest depth.
		C3D_CullFace(GPU_CULL_NONE);

		C3D_TexEnv *env0 = C3D_GetTexEnv(0);
		C3D_TexEnvInit(env0);
		// CRITICAL PICA200 HARDWARE RULE: in GPU_FRAGOPMODE_SHADOW, UpdateShadow only writes the 24-bit depth
		// (ref.x = d) when combiner_output.g == 0 (s == 0); non-zero green only attenuates ref.y without updating depth!
		C3D_TexEnvColor(env0, 0xFF000000u);

		if (use_alpha_scissor && mat_info && mat_info->albedo_texture.is_valid() && texture_storage) {
			const TextureStorage3DS::Texture3DS *tex = texture_storage->get_texture_3ds(mat_info->albedo_texture);
			if (tex && tex->initialized) {
				C3D_Tex *c3d_tex = const_cast<C3D_Tex *>(&tex->c3d_tex);
				const bool is_pot = (tex->width == tex->tex_width) && (tex->height == tex->tex_height);
				C3D_TexSetWrap(c3d_tex, is_pot ? GPU_REPEAT : GPU_CLAMP_TO_EDGE, is_pot ? GPU_REPEAT : GPU_CLAMP_TO_EDGE);
				C3D_TexBind(1, c3d_tex);

				Vector3 uv_scale = mat_info->uv1_scale;
				Vector3 uv_offset = mat_info->uv1_offset;
				const float u_ratio = (float)tex->width / (float)tex->tex_width;
				const float v_ratio = (float)tex->height / (float)tex->tex_height;
				C3D_FVUnifSet(GPU_VERTEX_SHADER, u_uv_transform, uv_scale.x * u_ratio, -uv_scale.y * v_ratio, uv_offset.x * u_ratio, 1.0f - uv_offset.y * v_ratio);

				C3D_TexEnvSrc(env0, C3D_RGB, GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
				C3D_TexEnvFunc(env0, C3D_RGB, GPU_REPLACE);
				C3D_TexEnvSrc(env0, C3D_Alpha, GPU_TEXTURE1, GPU_CONSTANT, GPU_CONSTANT);
				C3D_TexEnvFunc(env0, C3D_Alpha, GPU_REPLACE);

				int ref_alpha = (int)CLAMP(mat_info->alpha_scissor_threshold * 255.0f, 0.0f, 255.0f);
				C3D_AlphaTest(true, GPU_GEQUAL, ref_alpha);
			} else {
				C3D_TexEnvSrc(env0, C3D_Both, GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
				C3D_TexEnvFunc(env0, C3D_Both, GPU_REPLACE);
				C3D_AlphaTest(false, GPU_ALWAYS, 0);
			}
		} else {
			C3D_TexEnvSrc(env0, C3D_Both, GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
			C3D_TexEnvFunc(env0, C3D_Both, GPU_REPLACE);
			C3D_AlphaTest(false, GPU_ALWAYS, 0);
		}

		const Transform3D lmv = r_state.light_view * p_item.world_transform;
		C3D_Mtx lmv_mtx = _transform3d_to_c3d_mtx(lmv);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, u_model_view, &lmv_mtx);

		C3D_SetBufInfo(const_cast<C3D_BufInfo *>(p_item.buf_info ? p_item.buf_info : &surf->buf_info));
		if (surf->indices && surf->index_count > 0) {
			C3D_DrawElements(surf->gpu_primitive, (int)surf->index_count, C3D_UNSIGNED_SHORT, surf->indices);
		} else {
			C3D_DrawArrays(surf->gpu_primitive, 0, (int)surf->vertex_count);
		}
	};

	for (uint32_t i = 0; i < opaque_list.size(); i++) {
		draw_shadow_caster(opaque_list[i]);
	}
	for (uint32_t i = 0; i < transparent_list.size(); i++) {
		const DrawItem3DS &item = transparent_list[i];
		const float alpha = (item.mat_info ? item.mat_info->albedo_color.a : 1.0f) * item.instance_color.a;
		if (alpha >= 0.25f) {
			draw_shadow_caster(item);
		}
	}

	C3D_AlphaTest(false, GPU_ALWAYS, 0);
	C3D_FragOpMode(GPU_FRAGOPMODE_GL);
}

void RasterizerScene3DS::_render_sky(RID p_environment, const CameraData *p_camera_data, const Transform3D &p_view_xform, const PagedArray<RID> &p_lights) {
	if (!sky_mesh_ready || !material_storage) {
		return;
	}
	RID sky_rid = environment_get_sky(p_environment);
	if (!sky_rid.is_valid()) {
		return;
	}
	const Sky3DS *sky = sky_owner.get_or_null(sky_rid);
	if (!sky || !sky->material.is_valid()) {
		return;
	}

	const RID mat_rid = sky->material;
	auto get_color = [&](const char *p_name, const Color &p_default) -> Color {
		Variant v = material_storage->material_get_param(mat_rid, StringName(p_name));
		return (v.get_type() == Variant::COLOR) ? (Color)v : p_default;
	};
	auto get_float = [&](const char *p_name, float p_default) -> float {
		Variant v = material_storage->material_get_param(mat_rid, StringName(p_name));
		return (v.get_type() == Variant::FLOAT || v.get_type() == Variant::INT) ? (float)v : p_default;
	};

	const float bg_energy = MAX(0.0f, environment_get_bg_energy_multiplier(p_environment));
	const float exposure = MAX(0.0f, get_float("exposure", 1.0f)) * bg_energy;

	// Optional fog tint on sky dome matching WorldEnvironment fog_sky_affect.
	float sky_fog_blend = 0.0f;
	Color sky_fog_color;
	if (environment_get_fog_enabled(p_environment)) {
		float sky_affect = CLAMP(environment_get_fog_sky_affect(p_environment), 0.0f, 1.0f);
		float fd = MAX(0.0f, environment_get_fog_density(p_environment));
		if (sky_affect > 0.001f && fd > 0.00001f) {
			Color fc = environment_get_fog_light_color(p_environment);
			float fe = MAX(0.0f, environment_get_fog_light_energy(p_environment));
			sky_fog_color = Color(CLAMP(fc.r * fe, 0.0f, 1.0f), CLAMP(fc.g * fe, 0.0f, 1.0f), CLAMP(fc.b * fe, 0.0f, 1.0f), 1.0f);
			if (environment_get_fog_mode(p_environment) == RSE::ENV_FOG_MODE_DEPTH) {
				sky_fog_blend = CLAMP(sky_affect * CLAMP(fd, 0.0f, 1.0f), 0.0f, 1.0f);
			} else {
				sky_fog_blend = CLAMP(sky_affect * (1.0f - expf(-fd * 50.0f)), 0.0f, 1.0f);
			}
		}
	}

	// Check if this is a PanoramaSkyMaterial (has source_panorama texture).
	Variant pano_var = material_storage->material_get_param(mat_rid, StringName("source_panorama"));
	const TextureStorage3DS::Texture3DS *pano_tex = nullptr;
	if (pano_var.get_type() == Variant::RID && texture_storage) {
		RID pano_rid = pano_var;
		if (pano_rid.is_valid()) {
			pano_tex = texture_storage->get_texture_3ds(pano_rid);
		}
	}

	if (pano_tex && pano_tex->initialized) {
		for (uint32_t i = 0; i < sky_vertex_count; i++) {
			sky_vertices[i].color[0] = 255;
			sky_vertices[i].color[1] = 255;
			sky_vertices[i].color[2] = 255;
			sky_vertices[i].color[3] = 255;
		}
	} else {
		// ProceduralSkyMaterial evaluation (matches Godot's sky_material.cpp formula).
		const Color sky_top = get_color("sky_top_color", Color(0.385f, 0.454f, 0.55f, 1.0f));
		const Color sky_hor = get_color("sky_horizon_color", Color(0.646f, 0.656f, 0.67f, 1.0f));
		const float inv_sky_curve = MAX(0.01f, get_float("inv_sky_curve", 4.0f));

		const Color gnd_bot = get_color("ground_bottom_color", Color(0.2f, 0.169f, 0.133f, 1.0f));
		const Color gnd_hor = get_color("ground_horizon_color", Color(0.646f, 0.656f, 0.67f, 1.0f));
		const float inv_gnd_curve = MAX(0.01f, get_float("inv_ground_curve", 30.0f));

		const float sun_angle_max = get_float("sun_angle_max", 0.877f);
		const float inv_sun_curve = MAX(0.01f, get_float("inv_sun_curve", 22.78f));

		// Collect primary directional light (if any) for sun disk/glow in sky.
		bool has_sun = false;
		Vector3 sun_dir;
		Color sun_col(1.0f, 1.0f, 1.0f, 1.0f);
		float sun_size_cos = cosf(Math::deg_to_rad(1.0f));
		if (light_storage) {
			const Basis sky_orient_inv = environment_get_sky_orientation(p_environment).transposed();
			for (uint32_t i = 0; i < p_lights.size(); i++) {
				const LightStorage3DS::LightInstance3DS *li = light_storage->get_light_instance(p_lights[i]);
				if (!li) {
					continue;
				}
				const LightStorage3DS::Light3DS *l = light_storage->get_light(li->light);
				if (!l || l->type != RSE::LIGHT_DIRECTIONAL || l->directional_sky_mode == RSE::LIGHT_DIRECTIONAL_SKY_MODE_LIGHT_ONLY) {
					continue;
				}
				sun_dir = sky_orient_inv.xform(li->transform.basis.get_column(2).normalized()).normalized();
				float e = MAX(0.0f, l->param[RSE::LIGHT_PARAM_ENERGY]);
				sun_col = Color(l->color.r * e, l->color.g * e, l->color.b * e, 1.0f);
				float ang_deg = MAX(1.0f, l->param[RSE::LIGHT_PARAM_SIZE]);
				sun_size_cos = cosf(Math::deg_to_rad(ang_deg));
				has_sun = true;
				break;
			}
		}

		for (uint32_t i = 0; i < sky_vertex_count; i++) {
			const Vector3 dir(sky_vertices[i].pos[0], sky_vertices[i].pos[1], sky_vertices[i].pos[2]);
			Color col;
			if (dir.y >= 0.0f) {
				float t = CLAMP(powf(CLAMP(1.0f - dir.y, 0.0f, 1.0f), inv_sky_curve), 0.0f, 1.0f);
				col = sky_top.lerp(sky_hor, t);
				if (has_sun) {
					float sun_dot = dir.dot(sun_dir);
					if (sun_dot > sun_size_cos) {
						col = sun_col;
					} else if (sun_dot > sun_angle_max) {
						float denom = MAX(0.0001f, sun_size_cos - sun_angle_max);
						float c2 = (sun_size_cos - sun_dot) / denom;
						float s_blend = CLAMP(powf(CLAMP(1.0f - c2, 0.0f, 1.0f), inv_sun_curve), 0.0f, 1.0f);
						col = col.lerp(sun_col, s_blend);
					}
				}
			} else {
				float t = CLAMP(powf(CLAMP(1.0f + dir.y, 0.0f, 1.0f), inv_gnd_curve), 0.0f, 1.0f);
				col = gnd_bot.lerp(gnd_hor, t);
			}

			col.r *= exposure;
			col.g *= exposure;
			col.b *= exposure;
			if (sky_fog_blend > 0.001f) {
				col = col.lerp(sky_fog_color, sky_fog_blend);
			}

			sky_vertices[i].color[0] = (uint8_t)CLAMP(col.r * 255.0f + 0.5f, 0.0f, 255.0f);
			sky_vertices[i].color[1] = (uint8_t)CLAMP(col.g * 255.0f + 0.5f, 0.0f, 255.0f);
			sky_vertices[i].color[2] = (uint8_t)CLAMP(col.b * 255.0f + 0.5f, 0.0f, 255.0f);
			sky_vertices[i].color[3] = 255;
		}
	}

	GSPGPU_FlushDataCache(sky_vertices, sizeof(MeshStorage3DS::Vertex3DS) * sky_vertex_count);

	// Choose a sky sphere radius strictly inside the camera's [near, far] range.
	float z_near = p_camera_data->main_projection.get_z_near();
	float z_far = p_camera_data->main_projection.get_z_far();
	float radius = 1.0f;
	if (z_far > z_near && z_near > 0.0f) {
		radius = CLAMP(z_near * 4.0f, z_near * 1.5f, z_far * 0.5f);
	}

	Basis sky_rot = p_view_xform.basis * environment_get_sky_orientation(p_environment);
	sky_rot.scale(Vector3(radius, radius, radius));
	Transform3D sky_mv(sky_rot, Vector3(0.0f, 0.0f, 0.0f));
	C3D_Mtx mv_mtx = _transform3d_to_c3d_mtx(sky_mv);
	C3D_Mtx nrm_mtx = _basis_to_normal_c3d_mtx(sky_rot);

	C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
	fog_hw_enabled = false;
	C3D_LightEnvBind(nullptr);
	light_env_bound = false;
	C3D_CullFace(GPU_CULL_NONE);
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	C3D_AlphaTest(false, GPU_ALWAYS, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);

	C3D_TexEnv *env0 = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env0);
	for (int i = 1; i <= 3; i++) {
		C3D_TexEnvInit(C3D_GetTexEnv(i));
	}

	float sx = 1.0f;
	float sy = -1.0f;
	float ox = 0.0f;
	float oy = 1.0f;
	Color tint(1.0f, 1.0f, 1.0f, 1.0f);

	if (pano_tex && pano_tex->initialized) {
		C3D_Tex *c3d_tex = const_cast<C3D_Tex *>(&pano_tex->c3d_tex);
		C3D_TexSetWrap(c3d_tex, GPU_REPEAT, GPU_CLAMP_TO_EDGE);
		C3D_TexBind(0, nullptr);
		C3D_TexBind(1, c3d_tex);
		sx = (float)pano_tex->width / (float)pano_tex->tex_width;
		sy = -(float)pano_tex->height / (float)pano_tex->tex_height;
		tint = Color(CLAMP(exposure, 0.0f, 1.0f), CLAMP(exposure, 0.0f, 1.0f), CLAMP(exposure, 0.0f, 1.0f), 1.0f);
		C3D_TexEnvSrc(env0, C3D_Both, GPU_TEXTURE1, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
		C3D_TexEnvFunc(env0, C3D_Both, GPU_MODULATE);
	} else {
		C3D_TexBind(0, nullptr);
		C3D_TexEnvSrc(env0, C3D_Both, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
		C3D_TexEnvFunc(env0, C3D_Both, GPU_REPLACE);
	}

	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, u_model_view, &mv_mtx);
	C3D_FVUnifMtx3x4(GPU_VERTEX_SHADER, u_normal_mtx, &nrm_mtx);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, u_albedo_color, tint.r, tint.g, tint.b, tint.a);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, u_uv_transform, sx, sy, ox, oy);

	C3D_SetBufInfo(&sky_buf_info);
	C3D_DrawElements(GPU_TRIANGLES, (int)sky_index_count, C3D_UNSIGNED_SHORT, sky_indices);
}

void RasterizerScene3DS::_update_instance_skinning(GeometryInstance3DS *p_inst, const MeshStorage3DS::Mesh3DS *p_mesh) {
	if (!p_inst || !p_mesh || !mesh_storage || !p_inst->skeleton.is_valid()) {
		return;
	}
	const MeshStorage3DS::Skeleton3DS *skel = mesh_storage->get_skeleton(p_inst->skeleton);
	if (!skel || skel->use_2d || skel->bone_count <= 0 || skel->bones_3d.is_empty()) {
		return;
	}

	bool any_skinned = false;
	for (int s = 0; s < p_mesh->surfaces.size(); s++) {
		if (p_mesh->surfaces[s].valid && p_mesh->surfaces[s].skin_data != nullptr) {
			any_skinned = true;
			break;
		}
	}
	if (!any_skinned) {
		return;
	}

	if (p_inst->last_skinned_mesh == p_inst->base &&
			p_inst->last_skeleton_version == skel->version &&
			p_inst->skinned_surfaces.size() == p_mesh->surfaces.size()) {
		return;
	}

	if (p_inst->last_skinned_mesh != p_inst->base || p_inst->skinned_surfaces.size() != p_mesh->surfaces.size()) {
		p_inst->free_skinned_surfaces();
		p_inst->skinned_surfaces.resize(p_mesh->surfaces.size());
	}

	const Transform3D *bones = skel->bones_3d.ptr();
	const int bone_count = skel->bones_3d.size();

	for (int s = 0; s < p_mesh->surfaces.size(); s++) {
		const MeshStorage3DS::Surface3DS &surf = p_mesh->surfaces[s];
		SkinnedSurface3DS &sk_surf = p_inst->skinned_surfaces.write[s];
		if (!surf.valid || !surf.skin_data || surf.vertex_count == 0) {
			continue;
		}

		if (!sk_surf.vertices || sk_surf.vertex_count != surf.vertex_count) {
			if (sk_surf.vertices) {
				linearFree(sk_surf.vertices);
				sk_surf.vertices = nullptr;
			}
			sk_surf.vertices = static_cast<MeshStorage3DS::Vertex3DS *>(linearAlloc(sizeof(MeshStorage3DS::Vertex3DS) * surf.vertex_count));
			if (!sk_surf.vertices) {
				sk_surf.vertex_count = 0;
				continue;
			}
			sk_surf.vertex_count = surf.vertex_count;
			BufInfo_Init(&sk_surf.buf_info);
			BufInfo_Add(&sk_surf.buf_info, sk_surf.vertices, sizeof(MeshStorage3DS::Vertex3DS), 4, 0x3210);
		}

		const MeshStorage3DS::Vertex3DS *src = surf.vertices;
		const MeshStorage3DS::SkinVertex3DS *skin = surf.skin_data;
		MeshStorage3DS::Vertex3DS *dst = sk_surf.vertices;
		const uint32_t vcount = surf.vertex_count;

		for (uint32_t i = 0; i < vcount; i++) {
			const Vector3 p_in(src[i].pos[0], src[i].pos[1], src[i].pos[2]);
			const Vector3 n_in(src[i].normal[0], src[i].normal[1], src[i].normal[2]);
			Vector3 p_out(0.0f, 0.0f, 0.0f);
			Vector3 n_out(0.0f, 0.0f, 0.0f);
			float w_sum = 0.0f;

			for (int k = 0; k < 4; k++) {
				const float w = skin[i].weights[k];
				if (w <= 0.0001f) {
					continue;
				}
				const int b = MIN((int)skin[i].bones[k], bone_count - 1);
				const Transform3D &bt = bones[b];
				p_out += bt.xform(p_in) * w;
				n_out += bt.basis.xform(n_in) * w;
				w_sum += w;
			}

			if (w_sum <= 0.0001f) {
				p_out = p_in;
				n_out = n_in;
			} else {
				float nlen2 = n_out.length_squared();
				if (nlen2 > 0.000001f) {
					n_out /= sqrtf(nlen2);
				} else {
					n_out = n_in;
				}
			}

			dst[i].pos[0] = p_out.x;
			dst[i].pos[1] = p_out.y;
			dst[i].pos[2] = p_out.z;
			dst[i].normal[0] = n_out.x;
			dst[i].normal[1] = n_out.y;
			dst[i].normal[2] = n_out.z;
			dst[i].uv[0] = src[i].uv[0];
			dst[i].uv[1] = src[i].uv[1];
			dst[i].color[0] = src[i].color[0];
			dst[i].color[1] = src[i].color[1];
			dst[i].color[2] = src[i].color[2];
			dst[i].color[3] = src[i].color[3];
		}

		GSPGPU_FlushDataCache(dst, sizeof(MeshStorage3DS::Vertex3DS) * vcount);
	}

	p_inst->last_skinned_mesh = p_inst->base;
	p_inst->last_skeleton_version = skel->version;
}

void RasterizerScene3DS::_collect_mesh_draws(RID p_mesh_rid, GeometryInstance3DS *p_skin_inst, const Transform3D &p_world_xform, const Transform3D &p_base_view, bool p_mirror, bool p_cast_double_sided_shadows, float p_sorting_offset, bool p_use_aabb_center, const Vector<RID> &p_surface_materials, RID p_material_override, const Color &p_instance_color) {
	if (!mesh_storage) {
		return;
	}
	const MeshStorage3DS::Mesh3DS *mesh = mesh_storage->get_mesh(p_mesh_rid);
	if (!mesh || mesh->surfaces.is_empty()) {
		return;
	}

	if (p_skin_inst && p_skin_inst->skeleton.is_valid()) {
		_update_instance_skinning(p_skin_inst, mesh);
	}

	for (int s = 0; s < mesh->surfaces.size(); s++) {
		const MeshStorage3DS::Surface3DS &surf = mesh->surfaces[s];
		if (!surf.valid || surf.vertex_count == 0) {
			continue;
		}

		RID mat_rid = p_material_override;
		if (!mat_rid.is_valid() && s < p_surface_materials.size()) {
			mat_rid = p_surface_materials[s];
		}
		if (!mat_rid.is_valid()) {
			mat_rid = surf.material;
		}

		const MaterialStorage3DS::MaterialInfo3DS *mat_info = (mat_rid.is_valid() && material_storage) ? material_storage->get_material_info(mat_rid) : nullptr;
		const MaterialStorage3DS::ShaderInfo3DS *sh_info = (mat_info && mat_info->shader.is_valid() && material_storage) ? material_storage->get_shader_info(mat_info->shader) : nullptr;

		Color albedo = (mat_info ? mat_info->albedo_color : Color(1.0f, 1.0f, 1.0f, 1.0f)) * p_instance_color;
		bool use_alpha_scissor = sh_info && sh_info->uses_alpha_scissor;
		bool use_blend = (sh_info && sh_info->uses_alpha) || albedo.a < 0.999f;
		bool is_transparent = use_blend && !use_alpha_scissor;

		Vector3 ref_local = p_use_aabb_center ? surf.aabb.get_center() : Vector3(0.0f, 0.0f, 0.0f);
		Vector3 ref_view = p_base_view.xform(p_world_xform.xform(ref_local));
		float depth = -ref_view.z - p_sorting_offset;

		const C3D_BufInfo *buf = &surf.buf_info;
		if (p_skin_inst && s < p_skin_inst->skinned_surfaces.size() && p_skin_inst->skinned_surfaces[s].vertices != nullptr) {
			buf = &p_skin_inst->skinned_surfaces[s].buf_info;
		}

		DrawItem3DS item;
		item.surf = &surf;
		item.buf_info = buf;
		item.mat_info = mat_info;
		item.sh_info = sh_info;
		item.world_transform = p_world_xform;
		item.instance_color = p_instance_color;
		item.depth = depth;
		item.render_priority = mat_info ? mat_info->render_priority : 0;
		item.mirror = p_mirror;
		item.is_transparent = is_transparent;
		item.cast_double_sided_shadows = p_cast_double_sided_shadows;

		if (is_transparent) {
			transparent_list.push_back(item);
		} else {
			opaque_list.push_back(item);
		}
	}
}

RenderGeometryInstance *RasterizerScene3DS::geometry_instance_create(RID p_base) {
	RSE::InstanceType type = RSG::utilities->get_base_type(p_base);
	ERR_FAIL_COND_V(!((1 << type) & RSE::INSTANCE_GEOMETRY_MASK), nullptr);

	GeometryInstance3DS *ginstance = geometry_instance_alloc_3ds.alloc();
	ginstance->base = p_base;
	ginstance->base_type = type;
	return ginstance;
}

void RasterizerScene3DS::geometry_instance_free(RenderGeometryInstance *p_geometry_instance) {
	GeometryInstance3DS *ginstance = static_cast<GeometryInstance3DS *>(p_geometry_instance);
	ERR_FAIL_NULL(ginstance);
	ginstance->free_skinned_surfaces();
	geometry_instance_alloc_3ds.free(ginstance);
}

Ref<RenderSceneBuffers> RasterizerScene3DS::render_buffers_create() {
	Ref<RenderSceneBuffers3DS> rb;
	rb.instantiate();
	return rb;
}

int RasterizerScene3DS::_setup_hw_lights(const PagedArray<RID> &p_lights, const Transform3D &p_view_xform, const Color &p_ambient_color, const ShadowPassState &p_shadow) {
	int slot = 0;

	if (light_storage) {
		// Pass 0: Directional lights first (always highest priority); Pass 1: Omni & Spot lights.
		for (int pass = 0; pass < 2 && slot < MAX_HW_LIGHTS; pass++) {
			for (uint32_t i = 0; i < p_lights.size() && slot < MAX_HW_LIGHTS; i++) {
				const LightStorage3DS::LightInstance3DS *li = light_storage->get_light_instance(p_lights[i]);
				if (!li) {
					continue;
				}
				const LightStorage3DS::Light3DS *light = light_storage->get_light(li->light);
				if (!light || light->negative) {
					continue;
				}
				const bool is_dir = (light->type == RSE::LIGHT_DIRECTIONAL);
				if ((pass == 0 && !is_dir) || (pass == 1 && is_dir)) {
					continue;
				}

				const float energy = MAX(0.0f, light->param[RSE::LIGHT_PARAM_ENERGY]);
				if (energy <= 0.0001f) {
					continue;
				}
				const float spec_mul = MAX(0.0f, light->param[RSE::LIGHT_PARAM_SPECULAR]);

				const bool is_shadow_light = p_shadow.active && (p_lights[i] == p_shadow.light_instance);
				const bool split_opacity = is_shadow_light && (p_shadow.opacity < 0.99f) && (slot + 1 < MAX_HW_LIGHTS);
				const float main_scale = split_opacity ? p_shadow.opacity : 1.0f;

				auto configure_slot = [&](int p_slot, float p_scale, float p_spec_scale, bool p_enable_shadow) {
					const float dr = CLAMP(light->color.r * energy * p_scale, 0.0f, 1.0f);
					const float dg = CLAMP(light->color.g * energy * p_scale, 0.0f, 1.0f);
					const float db = CLAMP(light->color.b * energy * p_scale, 0.0f, 1.0f);

					C3D_Light *hw = &hw_lights[p_slot];
					C3D_LightEnable(hw, true);
					C3D_LightShadowEnable(hw, p_enable_shadow);
					C3D_LightAmbient(hw, 0.0f, 0.0f, 0.0f);
					C3D_LightDiffuse(hw, dr, dg, db);
					C3D_LightSpecular0(hw, CLAMP(dr * p_spec_scale, 0.0f, 1.0f), CLAMP(dg * p_spec_scale, 0.0f, 1.0f), CLAMP(db * p_spec_scale, 0.0f, 1.0f));
					C3D_LightSpecular1(hw, 0.0f, 0.0f, 0.0f);
					C3D_LightTwoSideDiffuse(hw, false);

					if (is_dir) {
						// Godot directional light shines along -Z; PICA200 expects vector pointing TOWARD the light (+Z) with w=0.
						Vector3 dir_world = li->transform.basis.get_column(2).normalized();
						Vector3 dir_view = p_view_xform.basis.xform(dir_world).normalized();
						C3D_FVec pos = FVec4_New(dir_view.x, dir_view.y, dir_view.z, 0.0f);
						C3D_LightPosition(hw, &pos);
						C3D_LightDistAttnEnable(hw, false);
						C3D_LightSpotEnable(hw, false);
					} else {
						Vector3 pos_view = p_view_xform.xform(li->transform.origin);
						C3D_FVec pos = FVec4_New(pos_view.x, pos_view.y, pos_view.z, 1.0f);
						C3D_LightPosition(hw, &pos);

						const float range = MAX(0.05f, light->param[RSE::LIGHT_PARAM_RANGE]);
						const float atten = CLAMP(light->param[RSE::LIGHT_PARAM_ATTENUATION], 0.01f, 16.0f);
						if (!Math::is_equal_approx(cached_da_range[p_slot], range) || !Math::is_equal_approx(cached_da_atten[p_slot], atten)) {
							LightLutDA_Create(&da_luts[p_slot], _godot_dist_attn_lut, 0.0f, range, range, atten);
							cached_da_range[p_slot] = range;
							cached_da_atten[p_slot] = atten;
						}
						C3D_LightDistAttn(hw, &da_luts[p_slot]);
						C3D_LightDistAttnEnable(hw, true);

						if (light->type == RSE::LIGHT_SPOT) {
							Vector3 spot_world = (-li->transform.basis.get_column(2)).normalized();
							Vector3 spot_view = p_view_xform.basis.xform(spot_world).normalized();
							C3D_LightSpotDir(hw, spot_view.x, spot_view.y, spot_view.z);

							float angle_rad = Math::deg_to_rad(CLAMP(light->param[RSE::LIGHT_PARAM_SPOT_ANGLE], 1.0f, 89.0f));
							float cos_cutoff = cosf(angle_rad);
							if (!Math::is_equal_approx(cached_spot_cutoff[p_slot], cos_cutoff)) {
								LightLut_FromFunc(&spot_luts[p_slot], _godot_spot_attn_lut, cos_cutoff, true);
								cached_spot_cutoff[p_slot] = cos_cutoff;
							}
							C3D_LightSpotLut(hw, &spot_luts[p_slot]);
							C3D_LightSpotEnable(hw, true);
						} else {
							C3D_LightSpotEnable(hw, false);
						}
					}
				};

				configure_slot(slot, main_scale, spec_mul, is_shadow_light);
				slot++;

				// Respect Godot's shadow_opacity by putting the unshadowed portion into an adjacent fill slot.
				if (split_opacity && (1.0f - p_shadow.opacity) > 0.01f) {
					configure_slot(slot, 1.0f - p_shadow.opacity, 0.0f, false);
					slot++;
				}
			}
		}
	}

	for (int i = slot; i < MAX_HW_LIGHTS; i++) {
		C3D_LightEnable(&hw_lights[i], false);
		C3D_LightShadowEnable(&hw_lights[i], false);
	}

	C3D_LightEnvAmbient(&light_env,
			CLAMP(p_ambient_color.r, 0.0f, 1.0f),
			CLAMP(p_ambient_color.g, 0.0f, 1.0f),
			CLAMP(p_ambient_color.b, 0.0f, 1.0f));

	return slot;
}

void RasterizerScene3DS::_draw_item(const DrawItem3DS &p_item, const Transform3D &p_view_xform, bool p_scene_fog_enabled, const ShadowPassState &p_shadow) {
	const MeshStorage3DS::Surface3DS *surf = p_item.surf;
	if (!surf || !surf->valid || surf->vertex_count == 0) {
		return;
	}

	const MaterialStorage3DS::MaterialInfo3DS *mat_info = p_item.mat_info;
	const MaterialStorage3DS::ShaderInfo3DS *sh_info = p_item.sh_info;

	const Transform3D mv = p_view_xform * p_item.world_transform;
	C3D_Mtx mv_mtx = _transform3d_to_c3d_mtx(mv);
	C3D_Mtx nrm_mtx = _basis_to_normal_c3d_mtx(mv.basis);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, u_model_view, &mv_mtx);
	C3D_FVUnifMtx3x4(GPU_VERTEX_SHADER, u_normal_mtx, &nrm_mtx);

	if (p_shadow.active && u_shadow_mtx >= 0) {
		const Transform3D light_mv = p_shadow.light_view * p_item.world_transform;
		C3D_Mtx light_mv_mtx = _transform3d_to_c3d_mtx(light_mv);
		C3D_Mtx sh_mtx;
		Mtx_Multiply(&sh_mtx, &p_shadow.uvz_mtx, &light_mv_mtx);
		C3D_FVUnifMtx3x4(GPU_VERTEX_SHADER, u_shadow_mtx, &sh_mtx);
	}

	Color albedo = (mat_info ? mat_info->albedo_color : Color(1.0f, 1.0f, 1.0f, 1.0f)) * p_item.instance_color;
	Vector3 uv_scale = mat_info ? mat_info->uv1_scale : Vector3(1.0f, 1.0f, 1.0f);
	Vector3 uv_offset = mat_info ? mat_info->uv1_offset : Vector3(0.0f, 0.0f, 0.0f);
	RSE::CullMode cull_mode = sh_info ? sh_info->cull_mode : RSE::CULL_MODE_BACK;
	bool unshaded = sh_info ? sh_info->unshaded : false;
	bool depth_test = !(sh_info && sh_info->depth_test_disabled);
	bool use_alpha_scissor = sh_info && sh_info->uses_alpha_scissor;
	bool depth_write = false;
	if (p_item.is_transparent) {
		depth_write = (sh_info && sh_info->depth_draw_always) && !(sh_info && sh_info->depth_draw_never);
	} else {
		depth_write = !(sh_info && sh_info->depth_draw_never);
	}

	const bool want_fog = p_scene_fog_enabled && !(sh_info && sh_info->fog_disabled);
	if (want_fog != fog_hw_enabled) {
		C3D_FogGasMode(want_fog ? GPU_FOG : GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
		fog_hw_enabled = want_fog;
	}

	const TextureStorage3DS::Texture3DS *tex = nullptr;
	if (mat_info && mat_info->albedo_texture.is_valid() && texture_storage) {
		tex = texture_storage->get_texture_3ds(mat_info->albedo_texture);
	}

	// Configure depth and culling.
	C3D_CullFace(_resolve_cull_mode(cull_mode, p_item.mirror));
	C3D_DepthTest(depth_test, GPU_GREATER, depth_write ? GPU_WRITE_ALL : GPU_WRITE_COLOR);

	// Configure alpha scissor / blending.
	if (use_alpha_scissor) {
		int ref_alpha = (int)CLAMP((mat_info ? mat_info->alpha_scissor_threshold : 0.5f) * 255.0f, 0.0f, 255.0f);
		C3D_AlphaTest(true, GPU_GEQUAL, ref_alpha);
	} else {
		C3D_AlphaTest(false, GPU_ALWAYS, 0);
	}

	if (p_item.is_transparent) {
		MaterialStorage3DS::BlendMode3DS bm = sh_info ? sh_info->blend_mode : MaterialStorage3DS::BLEND_MODE_MIX;
		switch (bm) {
			case MaterialStorage3DS::BLEND_MODE_ADD:
				C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_SRC_ALPHA, GPU_ONE);
				break;
			case MaterialStorage3DS::BLEND_MODE_SUB:
				C3D_AlphaBlend(GPU_BLEND_REVERSE_SUBTRACT, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_SRC_ALPHA, GPU_ONE);
				break;
			case MaterialStorage3DS::BLEND_MODE_MUL:
				C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ZERO, GPU_DST_ALPHA, GPU_ZERO);
				break;
			case MaterialStorage3DS::BLEND_MODE_MIX:
			default:
				C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
				break;
		}
	} else {
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
	}

	// Stage 0: Base color (Texture1 * PrimaryColor, or PrimaryColor); TEXUNIT0 is reserved for hardware shadow map.
	C3D_TexEnv *env0 = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env0);
	float sx = uv_scale.x;
	float sy = -uv_scale.y;
	float ox = uv_offset.x;
	float oy = 1.0f - uv_offset.y;

	if (tex && tex->initialized) {
		C3D_Tex *c3d_tex = const_cast<C3D_Tex *>(&tex->c3d_tex);
		const bool is_pot = (tex->width == tex->tex_width) && (tex->height == tex->tex_height);
		C3D_TexSetWrap(c3d_tex, is_pot ? GPU_REPEAT : GPU_CLAMP_TO_EDGE, is_pot ? GPU_REPEAT : GPU_CLAMP_TO_EDGE);
		C3D_TexBind(1, c3d_tex);

		const float u_ratio = (float)tex->width / (float)tex->tex_width;
		const float v_ratio = (float)tex->height / (float)tex->tex_height;
		sx = uv_scale.x * u_ratio;
		sy = -uv_scale.y * v_ratio;
		ox = uv_offset.x * u_ratio;
		oy = 1.0f - uv_offset.y * v_ratio;

		C3D_TexEnvSrc(env0, C3D_Both, GPU_TEXTURE1, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
		C3D_TexEnvFunc(env0, C3D_Both, GPU_MODULATE);
	} else {
		C3D_TexEnvSrc(env0, C3D_Both, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
		C3D_TexEnvFunc(env0, C3D_Both, GPU_REPLACE);
	}

	// Stages 1..3: PICA200 per-pixel lighting (diffuse + ambient + specular + optional emission).
	C3D_TexEnv *env1 = C3D_GetTexEnv(1);
	C3D_TexEnv *env2 = C3D_GetTexEnv(2);
	C3D_TexEnv *env3 = C3D_GetTexEnv(3);
	C3D_TexEnvInit(env1);
	C3D_TexEnvInit(env2);
	C3D_TexEnvInit(env3);

	if (unshaded) {
		if (light_env_bound) {
			C3D_LightEnvBind(nullptr);
			light_env_bound = false;
		}
	} else {
		float roughness = mat_info ? CLAMP(mat_info->roughness, 0.0f, 1.0f) : 0.8f;
		float specular = mat_info ? CLAMP(mat_info->specular, 0.0f, 1.0f) : 0.5f;
		float spec_strength = (1.0f - roughness) * specular;

		C3D_Material c3d_mat = {
			{ 1.0f, 1.0f, 1.0f }, // ambient (scaled by C3D_LightEnvAmbient)
			{ 1.0f, 1.0f, 1.0f }, // diffuse (modulated by albedo in TEV stage 1)
			{ spec_strength, spec_strength, spec_strength }, // specular0
			{ 0.0f, 0.0f, 0.0f }, // specular1
			{ 0.0f, 0.0f, 0.0f }, // emission (added in TEV stage 3 so it isn't multiplied by albedo)
		};
		C3D_LightEnvMaterial(&light_env, &c3d_mat);
		if (!light_env_bound) {
			C3D_LightEnvBind(&light_env);
			light_env_bound = true;
		}

		// Stage 1: RGB = BaseColor * FragmentPrimary (diffuse + ambient), Alpha = BaseAlpha.
		C3D_TexEnvSrc(env1, C3D_RGB, GPU_PREVIOUS, GPU_FRAGMENT_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
		C3D_TexEnvFunc(env1, C3D_RGB, GPU_MODULATE);
		C3D_TexEnvSrc(env1, C3D_Alpha, GPU_PREVIOUS, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
		C3D_TexEnvFunc(env1, C3D_Alpha, GPU_REPLACE);

		// Stage 2: RGB = LitColor + FragmentSecondary (specular highlight), Alpha = BaseAlpha.
		if (spec_strength > 0.005f) {
			C3D_TexEnvSrc(env2, C3D_RGB, GPU_PREVIOUS, GPU_FRAGMENT_SECONDARY_COLOR, GPU_PRIMARY_COLOR);
			C3D_TexEnvFunc(env2, C3D_RGB, GPU_ADD);
			C3D_TexEnvSrc(env2, C3D_Alpha, GPU_PREVIOUS, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
			C3D_TexEnvFunc(env2, C3D_Alpha, GPU_REPLACE);
		}

		// Stage 3: Optional additive emission.
		if (mat_info && sh_info && sh_info->uses_emission) {
			Color em(
					CLAMP(mat_info->emission_color.r * mat_info->emission_energy, 0.0f, 1.0f),
					CLAMP(mat_info->emission_color.g * mat_info->emission_energy, 0.0f, 1.0f),
					CLAMP(mat_info->emission_color.b * mat_info->emission_energy, 0.0f, 1.0f),
					1.0f);
			if (em.r > 0.001f || em.g > 0.001f || em.b > 0.001f) {
				C3D_TexEnvColor(env3, _color_to_tev_rgba(em));
				C3D_TexEnvSrc(env3, C3D_RGB, GPU_PREVIOUS, GPU_CONSTANT, GPU_PRIMARY_COLOR);
				C3D_TexEnvFunc(env3, C3D_RGB, GPU_ADD);
				C3D_TexEnvSrc(env3, C3D_Alpha, GPU_PREVIOUS, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
				C3D_TexEnvFunc(env3, C3D_Alpha, GPU_REPLACE);
			}
		}
	}

	// Upload per-surface uniforms.
	C3D_FVUnifSet(GPU_VERTEX_SHADER, u_albedo_color, albedo.r, albedo.g, albedo.b, albedo.a);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, u_uv_transform, sx, sy, ox, oy);

	// Bind VBO (static or CPU-skinned) and draw.
	C3D_SetBufInfo(const_cast<C3D_BufInfo *>(p_item.buf_info ? p_item.buf_info : &surf->buf_info));
	if (surf->indices && surf->index_count > 0) {
		C3D_DrawElements(surf->gpu_primitive, (int)surf->index_count, C3D_UNSIGNED_SHORT, surf->indices);
	} else {
		C3D_DrawArrays(surf->gpu_primitive, 0, (int)surf->vertex_count);
	}
}

void RasterizerScene3DS::render_scene(const Ref<RenderSceneBuffers> &p_render_buffers, const CameraData *p_camera_data, const CameraData *p_prev_camera_data, const PagedArray<RenderGeometryInstance *> &p_instances, const PagedArray<RID> &p_lights, const PagedArray<RID> &p_reflection_probes, const PagedArray<RID> &p_voxel_gi_instances, const PagedArray<RID> &p_decals, const PagedArray<RID> &p_lightmaps, const PagedArray<RID> &p_fog_volumes, RID p_environment, RID p_camera_attributes, RID p_compositor, RID p_shadow_atlas, RID p_occluder_debug_tex, RID p_reflection_atlas, RID p_reflection_probe, int p_reflection_probe_pass, float p_screen_mesh_lod_threshold, const RenderShadowData *p_render_shadows, int p_render_shadow_count, const RenderSDFGIData *p_render_sdfgi_regions, int p_render_sdfgi_region_count, float p_window_output_max_value, const RenderSDFGIUpdateData *p_sdfgi_update_data, RenderingServerTypes::RenderInfo *r_render_info) {
	if (!gpu_initialized || !p_camera_data) {
		return;
	}

	Ref<RenderSceneBuffers3DS> rb = p_render_buffers;
	if (rb.is_null()) {
		return;
	}

	Rasterizer3DS *rasterizer = Rasterizer3DS::get_3ds_singleton();
	if (!rasterizer) {
		return;
	}

	// Resolve WorldEnvironment background, ambient light, and hardware fog.
	Color bg_override;
	const Color *bg_ptr = nullptr;
	Color effective_bg = texture_storage ? texture_storage->render_target_get_clear_color(rb->get_render_target()) : Color(0.15f, 0.15f, 0.18f, 1.0f);
	Color ambient_color(0.22f, 0.22f, 0.25f, 1.0f);
	bool has_env = (p_environment.is_valid() && is_environment(p_environment));
	bool draw_sky = false;

	if (has_env) {
		const float bg_energy = MAX(0.0f, environment_get_bg_energy_multiplier(p_environment));
		RSE::EnvironmentBG bg_mode = environment_get_background(p_environment);
		if (bg_mode == RSE::ENV_BG_COLOR) {
			Color c = environment_get_bg_color(p_environment);
			bg_override = Color(CLAMP(c.r * bg_energy, 0.0f, 1.0f), CLAMP(c.g * bg_energy, 0.0f, 1.0f), CLAMP(c.b * bg_energy, 0.0f, 1.0f), 1.0f);
			bg_ptr = &bg_override;
			effective_bg = bg_override;
		} else if (bg_mode == RSE::ENV_BG_SKY) {
			Color sky_avg = _compute_sky_ambient(environment_get_sky(p_environment));
			bg_override = Color(CLAMP(sky_avg.r * bg_energy, 0.0f, 1.0f), CLAMP(sky_avg.g * bg_energy, 0.0f, 1.0f), CLAMP(sky_avg.b * bg_energy, 0.0f, 1.0f), 1.0f);
			bg_ptr = &bg_override;
			effective_bg = bg_override;
			draw_sky = environment_get_sky(p_environment).is_valid();
		}

		const float amb_energy = MAX(0.0f, environment_get_ambient_light_energy(p_environment));
		RSE::EnvironmentAmbientSource amb_src = environment_get_ambient_source(p_environment);
		if (amb_src == RSE::ENV_AMBIENT_SOURCE_DISABLED) {
			ambient_color = Color(0.0f, 0.0f, 0.0f, 1.0f);
		} else if (amb_src == RSE::ENV_AMBIENT_SOURCE_COLOR) {
			Color amb = environment_get_ambient_light(p_environment);
			// Scale ambient to preserve direct-vs-shadow contrast in PICA200's LDR [0, 1] lighting range (no HDR tonemapper).
			ambient_color = Color(amb.r * amb_energy * 0.42f, amb.g * amb_energy * 0.42f, amb.b * amb_energy * 0.42f, 1.0f);
		} else {
			ambient_color = Color(effective_bg.r * amb_energy * 0.42f, effective_bg.g * amb_energy * 0.42f, effective_bg.b * amb_energy * 0.42f, 1.0f);
		}
	}

	bool scene_fog_enabled = false;
	u32 scene_fog_color = 0;
	if (has_env) {
		_prepare_fog(p_environment, p_camera_data, scene_fog_enabled, scene_fog_color);
	}

	// Collect, skin, and sort opaque (front-to-back) and transparent (back-to-front) draws ONCE per frame.
	const Transform3D base_view = p_camera_data->main_transform.affine_inverse();
	opaque_list.clear();
	transparent_list.clear();

	for (uint32_t i = 0; i < p_instances.size(); i++) {
		GeometryInstance3DS *inst = static_cast<GeometryInstance3DS *>(p_instances[i]);
		if (!inst || !(inst->layer_mask & p_camera_data->visible_layers)) {
			continue;
		}
		const float alpha_mult = CLAMP(1.0f - inst->transparency, 0.0f, 1.0f);
		if (alpha_mult <= 0.001f) {
			continue;
		}

		if (inst->base_type == RSE::INSTANCE_MESH) {
			_collect_mesh_draws(inst->base, inst, inst->transform, base_view, inst->mirror, inst->cast_double_sided_shadows, inst->sorting_offset, inst->use_aabb_center, inst->surface_materials, inst->material_override, Color(1.0f, 1.0f, 1.0f, alpha_mult));
		} else if (inst->base_type == RSE::INSTANCE_MULTIMESH && mesh_storage) {
			const MeshStorage3DS::MultiMesh3DS *mm = mesh_storage->get_multimesh(inst->base);
			if (!mm || !mm->mesh.is_valid() || mm->instances <= 0 || mm->xform_format != RSE::MULTIMESH_TRANSFORM_3D) {
				continue;
			}
			const int count = (mm->visible_instances >= 0) ? MIN(mm->visible_instances, mm->instances) : mm->instances;
			for (int m = 0; m < count; m++) {
				Transform3D inst_xf = inst->transform * mesh_storage->_multimesh_instance_get_transform(inst->base, m);
				bool mirror = inst_xf.basis.determinant() < 0.0f;
				Color col = mesh_storage->_multimesh_instance_get_color(inst->base, m);
				col.a *= alpha_mult;
				_collect_mesh_draws(mm->mesh, nullptr, inst_xf, base_view, mirror, inst->cast_double_sided_shadows, inst->sorting_offset, inst->use_aabb_center, inst->surface_materials, inst->material_override, col);
			}
		}
	}

	struct OpaqueSort {
		_FORCE_INLINE_ bool operator()(const DrawItem3DS &p_a, const DrawItem3DS &p_b) const {
			if (p_a.render_priority != p_b.render_priority) {
				return p_a.render_priority < p_b.render_priority;
			}
			return p_a.depth < p_b.depth;
		}
	};
	struct TransparentSort {
		_FORCE_INLINE_ bool operator()(const DrawItem3DS &p_a, const DrawItem3DS &p_b) const {
			if (p_a.render_priority != p_b.render_priority) {
				return p_a.render_priority < p_b.render_priority;
			}
			return p_a.depth > p_b.depth;
		}
	};

	if (opaque_list.size() > 1) {
		SortArray<DrawItem3DS, OpaqueSort> sorter;
		sorter.sort(opaque_list.ptr(), (int)opaque_list.size());
	}
	if (transparent_list.size() > 1) {
		SortArray<DrawItem3DS, TransparentSort> sorter;
		sorter.sort(transparent_list.ptr(), (int)transparent_list.size());
	}

	// Pass 0 (once per frame, shared by both stereo eyes): 256x256 PICA200 hardware shadow map.
	ShadowPassState shadow_state;
	_render_shadow_map(p_lights, p_camera_data, shadow_state);

	// Render mono (eye 0) or native stereoscopic 3D (eye 0 = GFX_LEFT, eye 1 = GFX_RIGHT) on top screen.
	const float slider = CLAMP(rasterizer->get_stereo_slider(), 0.0f, 1.0f);
	const bool do_stereo = rasterizer->is_top_screen_target(rb->get_render_target()) && (slider > 0.01f);
	const int eye_count = do_stereo ? 2 : 1;

	for (int eye = 0; eye < eye_count; eye++) {
		if (!rasterizer->begin_render_target_3d(rb->get_render_target(), bg_ptr, eye)) {
			continue;
		}

		Transform3D eye_view = base_view;
		Projection eye_proj = p_camera_data->main_projection;
		if (do_stereo) {
			const float sign = (eye == 0) ? -1.0f : 1.0f;
			const float half_iod = slider * 0.08f;
			eye_view.origin.x -= sign * half_iod;
			if (!eye_proj.is_orthogonal()) {
				const float z_near = MAX(0.01f, eye_proj.get_z_near());
				const float focal_dist = MAX(z_near * 10.0f, 4.0f);
				eye_proj.columns[2][0] -= eye_proj.columns[0][0] * (sign * half_iod) / focal_dist;
			}
		}

		// Bind 3D shader program and baseline GPU state.
		C3D_BindProgram(&program);
		C3D_SetAttrInfo(&attr_info);
		C3D_FragOpMode(GPU_FRAGOPMODE_GL);
		C3D_TexBind(0, nullptr);
		C3D_DepthMap(true, -1.0f, 0.0f);
		C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
		C3D_AlphaTest(false, GPU_ALWAYS, 0);
		C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
		fog_hw_enabled = false;

		// Clear upper TEV stages 4..5.
		C3D_TexEnvInit(C3D_GetTexEnv(4));
		C3D_TexEnvInit(C3D_GetTexEnv(5));

		C3D_Mtx proj_mtx = _godot_projection_to_c3d(eye_proj, rasterizer->is_current_target_tilted());
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, u_projection, &proj_mtx);

		// Render sky dome first (without writing depth or hardware fog).
		if (draw_sky) {
			_render_sky(p_environment, p_camera_data, eye_view, p_lights);
		}

		// Bind hardware shadow map on TEXUNIT0 if active for this frame.
		if (shadow_state.active && shadow_map_ready) {
			C3D_TexBind(0, &shadow_tex);
			C3D_TexShadowParams(shadow_state.is_perspective, shadow_state.bias);
			C3D_LightEnvShadowSel(&light_env, 0);
			C3D_LightEnvShadowMode(&light_env, GPU_SHADOW_PRIMARY | GPU_SHADOW_SECONDARY);
		} else {
			C3D_TexBind(0, nullptr);
			C3D_LightEnvShadowMode(&light_env, 0);
		}

		// Bind hardware fog LUT and color once for this eye pass (per-material toggle happens in _draw_item).
		if (scene_fog_enabled) {
			C3D_FogColor(scene_fog_color);
			C3D_FogLutBind(&fog_lut);
		}

		// Configure up to 8 PICA200 hardware lights for this eye's view space.
		int active_lights = _setup_hw_lights(p_lights, eye_view, ambient_color, shadow_state);
		if (active_lights == 0) {
			C3D_Light *hw = &hw_lights[0];
			C3D_FVec dir = FVec4_New(0.0f, 1.0f, 0.0f, 0.0f);
			C3D_LightEnable(hw, true);
			C3D_LightShadowEnable(hw, false);
			C3D_LightAmbient(hw, 0.0f, 0.0f, 0.0f);
			C3D_LightDiffuse(hw, 0.0f, 0.0f, 0.0f);
			C3D_LightSpecular0(hw, 0.0f, 0.0f, 0.0f);
			C3D_LightSpecular1(hw, 0.0f, 0.0f, 0.0f);
			C3D_LightPosition(hw, &dir);
			C3D_LightDistAttnEnable(hw, false);
			C3D_LightSpotEnable(hw, false);
			if (!has_env) {
				C3D_LightEnvAmbient(&light_env, 0.38f, 0.38f, 0.42f);
			}
		}
		light_env_bound = false;

		// Pass 1: Opaque & alpha-scissored surfaces (front-to-back).
		for (uint32_t i = 0; i < opaque_list.size(); i++) {
			_draw_item(opaque_list[i], eye_view, scene_fog_enabled, shadow_state);
		}

		// Pass 2: Transparent surfaces (back-to-front).
		for (uint32_t i = 0; i < transparent_list.size(); i++) {
			_draw_item(transparent_list[i], eye_view, scene_fog_enabled, shadow_state);
		}

		// Reset fog, shadow, and lighting bindings cleanly after each eye pass.
		C3D_FragOpMode(GPU_FRAGOPMODE_GL);
		C3D_TexBind(0, nullptr);
		C3D_LightEnvShadowMode(&light_env, 0);
		if (fog_hw_enabled) {
			C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
			fog_hw_enabled = false;
		}
		if (light_env_bound) {
			C3D_LightEnvBind(nullptr);
			light_env_bound = false;
		}
	}
}
