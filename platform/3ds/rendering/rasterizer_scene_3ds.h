/**************************************************************************/
/*  rasterizer_scene_3ds.h                                                */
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

#include "core/templates/local_vector.h"
#include "core/templates/paged_allocator.h"
#include "core/templates/rid_owner.h"
#include "servers/rendering/dummy/rasterizer_scene_dummy.h"

#include "material_storage_3ds.h"
#include "mesh_storage_3ds.h"
#include "n3ds_ctru.h"

class LightStorage3DS;
class TextureStorage3DS;

class RenderSceneBuffers3DS : public RenderSceneBuffers {
	GDSOFTCLASS(RenderSceneBuffers3DS, RenderSceneBuffers);

private:
	RID render_target;
	Size2i internal_size = Size2i(400, 240);
	Size2i target_size = Size2i(400, 240);

public:
	RID get_render_target() const { return render_target; }
	Size2i get_internal_size() const { return internal_size; }
	Size2i get_target_size() const { return target_size; }

	virtual void configure(const RenderSceneBuffersConfiguration *p_config) override {
		if (!p_config) {
			return;
		}
		render_target = p_config->get_render_target();
		internal_size = p_config->get_internal_size();
		target_size = p_config->get_target_size();
	}

	virtual void set_fsr_sharpness(float p_fsr_sharpness) override {}
	virtual void set_texture_mipmap_bias(float p_texture_mipmap_bias) override {}
	virtual void set_anisotropic_filtering_level(RSE::ViewportAnisotropicFiltering p_anisotropic_filtering_level) override {}
	virtual void set_use_debanding(bool p_use_debanding) override {}
};

class RasterizerScene3DS : public RasterizerSceneDummy {
public:
	static constexpr int MAX_HW_LIGHTS = 8;
	static constexpr uint16_t SHADOW_MAP_SIZE = 256;

	struct SkinnedSurface3DS {
		MeshStorage3DS::Vertex3DS *vertices = nullptr;
		uint32_t vertex_count = 0;
		C3D_BufInfo buf_info = {};
	};

	class GeometryInstance3DS : public RenderGeometryInstance {
	public:
		RID base;
		RSE::InstanceType base_type = RSE::INSTANCE_NONE;
		RID skeleton;
		RID material_override;
		RID material_overlay;
		Vector<RID> surface_materials;
		Transform3D transform;
		AABB aabb;
		AABB transformed_aabb;
		uint32_t layer_mask = 1;
		float transparency = 0.0f;
		float sorting_offset = 0.0f;
		bool use_aabb_center = true;
		bool mirror = false;
		bool cast_double_sided_shadows = false;

		Vector<SkinnedSurface3DS> skinned_surfaces;
		uint64_t last_skeleton_version = 0;
		RID last_skinned_mesh;

		void free_skinned_surfaces() {
			for (int i = 0; i < skinned_surfaces.size(); i++) {
				if (skinned_surfaces[i].vertices) {
					linearFree(skinned_surfaces[i].vertices);
				}
			}
			skinned_surfaces.clear();
			last_skeleton_version = 0;
			last_skinned_mesh = RID();
		}

		virtual ~GeometryInstance3DS() {
			free_skinned_surfaces();
		}

		virtual void _mark_dirty() override {}

		virtual void set_skeleton(RID p_skeleton) override {
			if (skeleton != p_skeleton) {
				skeleton = p_skeleton;
				last_skeleton_version = 0;
			}
		}
		virtual void set_material_override(RID p_override) override { material_override = p_override; }
		virtual void set_material_overlay(RID p_overlay) override { material_overlay = p_overlay; }
		virtual void set_surface_materials(const Vector<RID> &p_materials) override { surface_materials = p_materials; }
		virtual void set_mesh_instance(RID p_mesh_instance) override {}
		virtual void set_transform(const Transform3D &p_transform, const AABB &p_aabb, const AABB &p_transformed_aabb) override {
			transform = p_transform;
			aabb = p_aabb;
			transformed_aabb = p_transformed_aabb;
			mirror = p_transform.basis.determinant() < 0.0f;
		}
		virtual void reset_motion_vectors() override {}
		virtual void set_pivot_data(float p_sorting_offset, bool p_use_aabb_center) override {
			sorting_offset = p_sorting_offset;
			use_aabb_center = p_use_aabb_center;
		}
		virtual void set_lod_bias(float p_lod_bias) override {}
		virtual void set_layer_mask(uint32_t p_layer_mask) override { layer_mask = p_layer_mask; }
		virtual void set_fade_range(bool p_enable_near, float p_near_begin, float p_near_end, bool p_enable_far, float p_far_begin, float p_far_end) override {}
		virtual void set_parent_fade_alpha(float p_alpha) override {}
		virtual void set_transparency(float p_transparency) override { transparency = p_transparency; }
		virtual void set_use_baked_light(bool p_enable) override {}
		virtual void set_use_dynamic_gi(bool p_enable) override {}
		virtual void set_use_lightmap(RID p_lightmap_instance, const Rect2 &p_lightmap_uv_scale, int p_lightmap_slice_index) override {}
		virtual void set_lightmap_capture(const Color *p_sh9) override {}
		virtual void set_instance_shader_uniforms_offset(int32_t p_offset) override {}
		virtual void set_cast_double_sided_shadows(bool p_enable) override { cast_double_sided_shadows = p_enable; }

		virtual Transform3D get_transform() override { return transform; }
		virtual AABB get_aabb() override { return aabb; }

		virtual void clear_light_instances() override {}
		virtual void pair_light_instance(const RID p_light_instance, RSE::LightType light_type, uint32_t placement_idx) override {}
		virtual void pair_reflection_probe_instances(const RID *p_reflection_probe_instances, uint32_t p_reflection_probe_instance_count) override {}
		virtual void pair_decal_instances(const RID *p_decal_instances, uint32_t p_decal_instance_count) override {}
		virtual void pair_voxel_gi_instances(const RID *p_voxel_gi_instances, uint32_t p_voxel_gi_instance_count) override {}
		virtual void set_softshadow_projector_pairing(bool p_softshadow, bool p_projector) override {}
	};

private:
	struct DrawItem3DS {
		const MeshStorage3DS::Surface3DS *surf = nullptr;
		const C3D_BufInfo *buf_info = nullptr;
		const MaterialStorage3DS::MaterialInfo3DS *mat_info = nullptr;
		const MaterialStorage3DS::ShaderInfo3DS *sh_info = nullptr;
		Transform3D world_transform;
		Color instance_color;
		float depth = 0.0f;
		int render_priority = 0;
		bool mirror = false;
		bool is_transparent = false;
		bool cast_double_sided_shadows = false;
	};

	MeshStorage3DS *mesh_storage = nullptr;
	MaterialStorage3DS *material_storage = nullptr;
	TextureStorage3DS *texture_storage = nullptr;
	LightStorage3DS *light_storage = nullptr;

	PagedAllocator<GeometryInstance3DS> geometry_instance_alloc_3ds;

	DVLB_s *vshader_dvlb = nullptr;
	shaderProgram_s program = {};
	C3D_AttrInfo attr_info = {};
	bool gpu_initialized = false;

	int u_projection = -1;
	int u_model_view = -1;
	int u_normal_mtx = -1;
	int u_shadow_mtx = -1;
	int u_albedo_color = -1;
	int u_uv_transform = -1;

	// PICA200 256x256 hardware shadow map state (allocated lazily when a shadow light is active).
	C3D_Tex shadow_tex = {};
	C3D_RenderTarget *shadow_target = nullptr;
	bool shadow_map_ready = false;
	bool shadow_map_failed = false;

	struct ShadowPassState {
		bool active = false;
		bool is_perspective = false;
		RID light_instance;
		Transform3D light_view;
		C3D_Mtx uvz_mtx = {};
		float bias = 0.004f;
		float opacity = 1.0f;
	};

	// PICA200 hardware fragment lighting state (up to 8 lights).
	C3D_LightEnv light_env = {};
	C3D_Light hw_lights[MAX_HW_LIGHTS] = {};
	C3D_LightLut lut_spec = {};
	C3D_LightLutDA da_luts[MAX_HW_LIGHTS] = {};
	C3D_LightLut spot_luts[MAX_HW_LIGHTS] = {};
	float cached_da_range[MAX_HW_LIGHTS] = {};
	float cached_da_atten[MAX_HW_LIGHTS] = {};
	float cached_spot_cutoff[MAX_HW_LIGHTS] = {};
	bool light_env_bound = false;

	// PICA200 hardware fog state (cached LUT rebuilt only when parameters change).
	C3D_FogLut fog_lut = {};
	bool fog_lut_valid = false;
	bool fog_hw_enabled = false;
	int cached_fog_mode = -1;
	float cached_fog_density = -1.0f;
	float cached_fog_near = -1.0f;
	float cached_fog_far = -1.0f;
	float cached_fog_depth_begin = -1.0f;
	float cached_fog_depth_end = -1.0f;
	float cached_fog_depth_curve = -1.0f;

	// Reusable per-frame sorted draw lists (shared across left/right stereo passes).
	LocalVector<DrawItem3DS> opaque_list;
	LocalVector<DrawItem3DS> transparent_list;

	// Skybox API + procedural/panorama sky dome geometry.
	struct Sky3DS {
		RID material;
		RSE::SkyMode mode = RSE::SKY_MODE_AUTOMATIC;
	};
	mutable RID_PtrOwner<Sky3DS, true> sky_owner;

	MeshStorage3DS::Vertex3DS *sky_vertices = nullptr;
	uint16_t *sky_indices = nullptr;
	uint32_t sky_vertex_count = 0;
	uint32_t sky_index_count = 0;
	C3D_BufInfo sky_buf_info = {};
	bool sky_mesh_ready = false;

	void _init_sky_mesh();
	void _free_sky_mesh();
	Color _compute_sky_ambient(RID p_sky_rid) const;
	void _render_sky(RID p_environment, const CameraData *p_camera_data, const Transform3D &p_view_xform, const PagedArray<RID> &p_lights);

	void _prepare_fog(RID p_environment, const CameraData *p_camera_data, bool &r_fog_enabled, u32 &r_fog_color_abgr);
	bool _ensure_shadow_map();
	void _free_shadow_map();
	void _render_shadow_map(const PagedArray<RID> &p_lights, const CameraData *p_camera_data, ShadowPassState &r_state);
	void _update_instance_skinning(GeometryInstance3DS *p_inst, const MeshStorage3DS::Mesh3DS *p_mesh);
	void _collect_mesh_draws(RID p_mesh_rid, GeometryInstance3DS *p_skin_inst, const Transform3D &p_world_xform, const Transform3D &p_base_view, bool p_mirror, bool p_cast_double_sided_shadows, float p_sorting_offset, bool p_use_aabb_center, const Vector<RID> &p_surface_materials, RID p_material_override, const Color &p_instance_color);

	int _setup_hw_lights(const PagedArray<RID> &p_lights, const Transform3D &p_view_xform, const Color &p_ambient_color, const ShadowPassState &p_shadow);
	void _draw_item(const DrawItem3DS &p_item, const Transform3D &p_view_xform, bool p_scene_fog_enabled, const ShadowPassState &p_shadow);

public:
	RasterizerScene3DS(MeshStorage3DS *p_mesh_storage, MaterialStorage3DS *p_material_storage, TextureStorage3DS *p_texture_storage, LightStorage3DS *p_light_storage);
	virtual ~RasterizerScene3DS();

	void initialize_gpu();
	void finalize_gpu();

	virtual uint32_t get_max_lights_total() override { return MAX_HW_LIGHTS; }
	virtual uint32_t get_max_lights_per_mesh() override { return MAX_HW_LIGHTS; }

	/* SKY API */
	virtual RID sky_allocate() override;
	virtual void sky_initialize(RID p_rid) override;
	virtual void sky_set_mode(RID p_sky, RSE::SkyMode p_samples) override;
	virtual void sky_set_material(RID p_sky, RID p_material) override;
	virtual bool free(RID p_rid) override;

	virtual RenderGeometryInstance *geometry_instance_create(RID p_base) override;
	virtual void geometry_instance_free(RenderGeometryInstance *p_geometry_instance) override;
	virtual Ref<RenderSceneBuffers> render_buffers_create() override;

	virtual void render_scene(const Ref<RenderSceneBuffers> &p_render_buffers, const CameraData *p_camera_data, const CameraData *p_prev_camera_data, const PagedArray<RenderGeometryInstance *> &p_instances, const PagedArray<RID> &p_lights, const PagedArray<RID> &p_reflection_probes, const PagedArray<RID> &p_voxel_gi_instances, const PagedArray<RID> &p_decals, const PagedArray<RID> &p_lightmaps, const PagedArray<RID> &p_fog_volumes, RID p_environment, RID p_camera_attributes, RID p_compositor, RID p_shadow_atlas, RID p_occluder_debug_tex, RID p_reflection_atlas, RID p_reflection_probe, int p_reflection_probe_pass, float p_screen_mesh_lod_threshold, const RenderShadowData *p_render_shadows, int p_render_shadow_count, const RenderSDFGIData *p_render_sdfgi_regions, int p_render_sdfgi_region_count, float p_window_output_max_value = 1.0, const RenderSDFGIUpdateData *p_sdfgi_update_data = nullptr, RenderingServerTypes::RenderInfo *r_render_info = nullptr) override;
};
