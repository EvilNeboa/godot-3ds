/**************************************************************************/
/*  material_storage_3ds.h                                                */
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
#include "servers/rendering/dummy/storage/material_storage.h"

class MaterialStorage3DS : public RendererDummy::MaterialStorage {
public:
	enum BlendMode3DS {
		BLEND_MODE_MIX,
		BLEND_MODE_ADD,
		BLEND_MODE_SUB,
		BLEND_MODE_MUL,
	};

	struct ShaderInfo3DS {
		RSE::CullMode cull_mode = RSE::CULL_MODE_BACK;
		BlendMode3DS blend_mode = BLEND_MODE_MIX;
		bool unshaded = false;
		bool depth_draw_never = false;
		bool depth_draw_always = false;
		bool depth_test_disabled = false;
		bool fog_disabled = false;
		bool uses_alpha = false;
		bool uses_alpha_scissor = false;
		bool uses_emission = false;
	};

	struct MaterialInfo3DS {
		RID shader;
		RID next_pass;
		int render_priority = 0;

		Color albedo_color = Color(1.0f, 1.0f, 1.0f, 1.0f);
		RID albedo_texture;
		float roughness = 1.0f;
		float specular = 0.5f;
		float metallic = 0.0f;
		Color emission_color = Color(0.0f, 0.0f, 0.0f, 1.0f);
		float emission_energy = 1.0f;
		Vector3 uv1_scale = Vector3(1.0f, 1.0f, 1.0f);
		Vector3 uv1_offset = Vector3(0.0f, 0.0f, 0.0f);
		float alpha_scissor_threshold = 0.5f;

		HashMap<StringName, Variant> params;
	};

private:
	static MaterialStorage3DS *singleton_3ds;

	HashMap<RID, ShaderInfo3DS> shader_infos;
	HashMap<RID, MaterialInfo3DS> material_infos;

	void _parse_shader_modes(const String &p_code, ShaderInfo3DS &r_info) const;

public:
	static MaterialStorage3DS *get_3ds_singleton() { return singleton_3ds; }

	MaterialStorage3DS();
	virtual ~MaterialStorage3DS();

	const ShaderInfo3DS *get_shader_info(RID p_shader) const;
	const MaterialInfo3DS *get_material_info(RID p_material) const;

	virtual void shader_initialize(RID p_rid, bool p_embedded) override;
	virtual void shader_free(RID p_rid) override;
	virtual void shader_set_code(RID p_shader, const String &p_code) override;

	virtual void material_initialize(RID p_rid) override;
	virtual void material_free(RID p_rid) override;
	virtual void material_set_render_priority(RID p_material, int p_priority) override;
	virtual void material_set_shader(RID p_shader_material, RID p_shader) override;
	virtual void material_set_param(RID p_material, const StringName &p_param, const Variant &p_value) override;
	virtual Variant material_get_param(RID p_material, const StringName &p_param) const override;
	virtual void material_set_next_pass(RID p_material, RID p_next_material) override;
	virtual RSE::CullMode material_get_cull_mode(RID p_material) const override;
};
