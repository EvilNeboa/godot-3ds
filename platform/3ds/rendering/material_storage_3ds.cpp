/**************************************************************************/
/*  material_storage_3ds.cpp                                              */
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

#include "material_storage_3ds.h"

MaterialStorage3DS *MaterialStorage3DS::singleton_3ds = nullptr;

MaterialStorage3DS::MaterialStorage3DS() {
	singleton_3ds = this;
}

MaterialStorage3DS::~MaterialStorage3DS() {
	singleton_3ds = nullptr;
}

void MaterialStorage3DS::_parse_shader_modes(const String &p_code, ShaderInfo3DS &r_info) const {
	r_info = ShaderInfo3DS();

	int pos = p_code.find("render_mode");
	if (pos >= 0) {
		int semi = p_code.find_char(';', pos);
		if (semi > pos) {
			String modes = p_code.substr(pos, semi - pos);
			if (modes.contains("cull_disabled")) {
				r_info.cull_mode = RSE::CULL_MODE_DISABLED;
			} else if (modes.contains("cull_front")) {
				r_info.cull_mode = RSE::CULL_MODE_FRONT;
			} else {
				r_info.cull_mode = RSE::CULL_MODE_BACK;
			}

			if (modes.contains("unshaded")) {
				r_info.unshaded = true;
			}
			if (modes.contains("blend_add")) {
				r_info.blend_mode = BLEND_MODE_ADD;
				r_info.uses_alpha = true;
			} else if (modes.contains("blend_sub")) {
				r_info.blend_mode = BLEND_MODE_SUB;
				r_info.uses_alpha = true;
			} else if (modes.contains("blend_mul")) {
				r_info.blend_mode = BLEND_MODE_MUL;
				r_info.uses_alpha = true;
			}
			if (modes.contains("depth_draw_never")) {
				r_info.depth_draw_never = true;
			}
			if (modes.contains("depth_draw_always")) {
				r_info.depth_draw_always = true;
			}
			if (modes.contains("depth_test_disabled")) {
				r_info.depth_test_disabled = true;
			}
			if (modes.contains("fog_disabled")) {
				r_info.fog_disabled = true;
			}
		}
	}

	if (p_code.contains("ALPHA_SCISSOR_THRESHOLD")) {
		r_info.uses_alpha_scissor = true;
	}
	if (p_code.contains("ALPHA *=") || p_code.contains("ALPHA =")) {
		r_info.uses_alpha = true;
	}
	if (p_code.contains("EMISSION +=") || p_code.contains("EMISSION =")) {
		r_info.uses_emission = true;
	}
}

const MaterialStorage3DS::ShaderInfo3DS *MaterialStorage3DS::get_shader_info(RID p_shader) const {
	return shader_infos.getptr(p_shader);
}

const MaterialStorage3DS::MaterialInfo3DS *MaterialStorage3DS::get_material_info(RID p_material) const {
	return material_infos.getptr(p_material);
}

void MaterialStorage3DS::shader_initialize(RID p_rid, bool p_embedded) {
	RendererDummy::MaterialStorage::shader_initialize(p_rid, p_embedded);
	shader_infos[p_rid] = ShaderInfo3DS();
}

void MaterialStorage3DS::shader_free(RID p_rid) {
	shader_infos.erase(p_rid);
	RendererDummy::MaterialStorage::shader_free(p_rid);
}

void MaterialStorage3DS::shader_set_code(RID p_shader, const String &p_code) {
	RendererDummy::MaterialStorage::shader_set_code(p_shader, p_code);
	ShaderInfo3DS info;
	if (!p_code.is_empty()) {
		_parse_shader_modes(p_code, info);
	}
	shader_infos[p_shader] = info;
}

void MaterialStorage3DS::material_initialize(RID p_rid) {
	RendererDummy::MaterialStorage::material_initialize(p_rid);
	material_infos[p_rid] = MaterialInfo3DS();
}

void MaterialStorage3DS::material_free(RID p_rid) {
	material_infos.erase(p_rid);
	RendererDummy::MaterialStorage::material_free(p_rid);
}

void MaterialStorage3DS::material_set_render_priority(RID p_material, int p_priority) {
	MaterialInfo3DS *info = material_infos.getptr(p_material);
	if (info) {
		info->render_priority = p_priority;
	}
}

void MaterialStorage3DS::material_set_shader(RID p_shader_material, RID p_shader) {
	RendererDummy::MaterialStorage::material_set_shader(p_shader_material, p_shader);
	MaterialInfo3DS *info = material_infos.getptr(p_shader_material);
	if (info) {
		info->shader = p_shader;
	}
}

void MaterialStorage3DS::material_set_param(RID p_material, const StringName &p_param, const Variant &p_value) {
	MaterialInfo3DS *info = material_infos.getptr(p_material);
	if (!info) {
		return;
	}

	if (p_value.get_type() == Variant::NIL) {
		info->params.erase(p_param);
	} else {
		info->params[p_param] = p_value;
	}

	static const StringName s_albedo("albedo");
	static const StringName s_texture_albedo("texture_albedo");
	static const StringName s_roughness("roughness");
	static const StringName s_specular("specular");
	static const StringName s_metallic("metallic");
	static const StringName s_emission("emission");
	static const StringName s_emission_energy("emission_energy");
	static const StringName s_uv1_scale("uv1_scale");
	static const StringName s_uv1_offset("uv1_offset");
	static const StringName s_alpha_scissor("alpha_scissor_threshold");

	if (p_param == s_albedo) {
		info->albedo_color = (p_value.get_type() == Variant::COLOR) ? (Color)p_value : Color(1.0f, 1.0f, 1.0f, 1.0f);
	} else if (p_param == s_texture_albedo) {
		info->albedo_texture = (p_value.get_type() == Variant::RID) ? (RID)p_value : RID();
	} else if (p_param == s_roughness) {
		info->roughness = (p_value.get_type() == Variant::FLOAT || p_value.get_type() == Variant::INT) ? (float)p_value : 1.0f;
	} else if (p_param == s_specular) {
		info->specular = (p_value.get_type() == Variant::FLOAT || p_value.get_type() == Variant::INT) ? (float)p_value : 0.5f;
	} else if (p_param == s_metallic) {
		info->metallic = (p_value.get_type() == Variant::FLOAT || p_value.get_type() == Variant::INT) ? (float)p_value : 0.0f;
	} else if (p_param == s_emission) {
		info->emission_color = (p_value.get_type() == Variant::COLOR) ? (Color)p_value : Color(0.0f, 0.0f, 0.0f, 1.0f);
	} else if (p_param == s_emission_energy) {
		info->emission_energy = (p_value.get_type() == Variant::FLOAT || p_value.get_type() == Variant::INT) ? (float)p_value : 1.0f;
	} else if (p_param == s_uv1_scale) {
		if (p_value.get_type() == Variant::VECTOR3) {
			info->uv1_scale = p_value;
		} else if (p_value.get_type() == Variant::VECTOR2) {
			Vector2 v = p_value;
			info->uv1_scale = Vector3(v.x, v.y, 1.0f);
		} else {
			info->uv1_scale = Vector3(1.0f, 1.0f, 1.0f);
		}
	} else if (p_param == s_uv1_offset) {
		if (p_value.get_type() == Variant::VECTOR3) {
			info->uv1_offset = p_value;
		} else if (p_value.get_type() == Variant::VECTOR2) {
			Vector2 v = p_value;
			info->uv1_offset = Vector3(v.x, v.y, 0.0f);
		} else {
			info->uv1_offset = Vector3(0.0f, 0.0f, 0.0f);
		}
	} else if (p_param == s_alpha_scissor) {
		info->alpha_scissor_threshold = (p_value.get_type() == Variant::FLOAT || p_value.get_type() == Variant::INT) ? (float)p_value : 0.5f;
	}
}

Variant MaterialStorage3DS::material_get_param(RID p_material, const StringName &p_param) const {
	const MaterialInfo3DS *info = material_infos.getptr(p_material);
	if (!info) {
		return Variant();
	}
	const Variant *v = info->params.getptr(p_param);
	return v ? *v : Variant();
}

void MaterialStorage3DS::material_set_next_pass(RID p_material, RID p_next_material) {
	RendererDummy::MaterialStorage::material_set_next_pass(p_material, p_next_material);
	MaterialInfo3DS *info = material_infos.getptr(p_material);
	if (info) {
		info->next_pass = p_next_material;
	}
}

RSE::CullMode MaterialStorage3DS::material_get_cull_mode(RID p_material) const {
	const MaterialInfo3DS *info = material_infos.getptr(p_material);
	if (info && info->shader.is_valid()) {
		const ShaderInfo3DS *si = shader_infos.getptr(info->shader);
		if (si) {
			return si->cull_mode;
		}
	}
	return RSE::CULL_MODE_BACK;
}
