/**************************************************************************/
/*  light_storage_3ds.cpp                                                 */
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

#include "light_storage_3ds.h"

#include "core/math/math_funcs.h"

LightStorage3DS *LightStorage3DS::singleton_3ds = nullptr;

LightStorage3DS::LightStorage3DS() {
	singleton_3ds = this;
}

LightStorage3DS::~LightStorage3DS() {
	singleton_3ds = nullptr;
}

void LightStorage3DS::_init_light(RID p_rid, RSE::LightType p_type) {
	Light3DS *light = light_owner.get_or_null(p_rid);
	ERR_FAIL_NULL(light);
	light->type = p_type;
	light->color = Color(1.0f, 1.0f, 1.0f, 1.0f);
	light->param[RSE::LIGHT_PARAM_ENERGY] = 1.0f;
	light->param[RSE::LIGHT_PARAM_INDIRECT_ENERGY] = 1.0f;
	light->param[RSE::LIGHT_PARAM_VOLUMETRIC_FOG_ENERGY] = 1.0f;
	light->param[RSE::LIGHT_PARAM_SPECULAR] = 0.5f;
	light->param[RSE::LIGHT_PARAM_RANGE] = 5.0f;
	light->param[RSE::LIGHT_PARAM_SIZE] = 0.0f;
	light->param[RSE::LIGHT_PARAM_ATTENUATION] = 1.0f;
	light->param[RSE::LIGHT_PARAM_SPOT_ANGLE] = 45.0f;
	light->param[RSE::LIGHT_PARAM_SPOT_ATTENUATION] = 1.0f;
	light->param[RSE::LIGHT_PARAM_SHADOW_MAX_DISTANCE] = 100.0f;
	light->param[RSE::LIGHT_PARAM_SHADOW_BIAS] = 0.1f;
	light->param[RSE::LIGHT_PARAM_SHADOW_OPACITY] = 1.0f;
	light->param[RSE::LIGHT_PARAM_INTENSITY] = (p_type == RSE::LIGHT_DIRECTIONAL) ? 100000.0f : 1000.0f;
}

bool LightStorage3DS::free_3ds(RID p_rid) {
	if (light_owner.owns(p_rid)) {
		light_free(p_rid);
		return true;
	}
	if (light_instance_owner.owns(p_rid)) {
		light_instance_free(p_rid);
		return true;
	}
	return RendererDummy::LightStorage::free(p_rid);
}

RID LightStorage3DS::directional_light_allocate() {
	return light_owner.make_rid(memnew(Light3DS));
}

void LightStorage3DS::directional_light_initialize(RID p_rid) {
	_init_light(p_rid, RSE::LIGHT_DIRECTIONAL);
}

RID LightStorage3DS::omni_light_allocate() {
	return light_owner.make_rid(memnew(Light3DS));
}

void LightStorage3DS::omni_light_initialize(RID p_rid) {
	_init_light(p_rid, RSE::LIGHT_OMNI);
}

RID LightStorage3DS::spot_light_allocate() {
	return light_owner.make_rid(memnew(Light3DS));
}

void LightStorage3DS::spot_light_initialize(RID p_rid) {
	_init_light(p_rid, RSE::LIGHT_SPOT);
}

RID LightStorage3DS::area_light_allocate() {
	return light_owner.make_rid(memnew(Light3DS));
}

void LightStorage3DS::area_light_initialize(RID p_rid) {
	_init_light(p_rid, RSE::LIGHT_AREA);
}

void LightStorage3DS::light_free(RID p_rid) {
	Light3DS *light = light_owner.get_or_null(p_rid);
	ERR_FAIL_NULL(light);
	light->dependency.deleted_notify(p_rid);
	light_owner.free(p_rid);
	memdelete(light);
}

void LightStorage3DS::light_set_color(RID p_light, const Color &p_color) {
	Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL(light);
	light->color = p_color;
}

void LightStorage3DS::light_set_param(RID p_light, RSE::LightParam p_param, float p_value) {
	Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL(light);
	ERR_FAIL_INDEX(p_param, RSE::LIGHT_PARAM_MAX);
	if (light->param[p_param] == p_value) {
		return;
	}
	light->param[p_param] = p_value;
	if (p_param == RSE::LIGHT_PARAM_RANGE || p_param == RSE::LIGHT_PARAM_SPOT_ANGLE) {
		light->version++;
		light->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_LIGHT);
	}
}

void LightStorage3DS::light_set_shadow(RID p_light, bool p_enabled) {
	Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL(light);
	light->shadow = p_enabled;
}

void LightStorage3DS::light_set_negative(RID p_light, bool p_enable) {
	Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL(light);
	light->negative = p_enable;
}

void LightStorage3DS::light_set_cull_mask(RID p_light, uint32_t p_mask) {
	Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL(light);
	light->cull_mask = p_mask;
	light->version++;
	light->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_CULL_MASK);
}

void LightStorage3DS::light_set_reverse_cull_face_mode(RID p_light, bool p_enabled) {
	Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL(light);
	light->reverse_cull = p_enabled;
}

void LightStorage3DS::light_set_bake_mode(RID p_light, RSE::LightBakeMode p_bake_mode) {
	Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL(light);
	light->bake_mode = p_bake_mode;
}

void LightStorage3DS::light_directional_set_sky_mode(RID p_light, RSE::LightDirectionalSkyMode p_mode) {
	Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL(light);
	light->directional_sky_mode = p_mode;
}

RSE::LightDirectionalSkyMode LightStorage3DS::light_directional_get_sky_mode(RID p_light) const {
	const Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL_V(light, RSE::LIGHT_DIRECTIONAL_SKY_MODE_LIGHT_AND_SKY);
	return light->directional_sky_mode;
}

bool LightStorage3DS::light_has_shadow(RID p_light) const {
	const Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL_V(light, false);
	return light->shadow;
}

RSE::LightType LightStorage3DS::light_get_type(RID p_light) const {
	const Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL_V(light, RSE::LIGHT_OMNI);
	return light->type;
}

AABB LightStorage3DS::light_get_aabb(RID p_light) const {
	const Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL_V(light, AABB());

	switch (light->type) {
		case RSE::LIGHT_SPOT: {
			float len = light->param[RSE::LIGHT_PARAM_RANGE];
			float size = Math::tan(Math::deg_to_rad(CLAMP(light->param[RSE::LIGHT_PARAM_SPOT_ANGLE], 0.1f, 89.0f))) * len;
			return AABB(Vector3(-size, -size, -len), Vector3(size * 2.0f, size * 2.0f, len));
		}
		case RSE::LIGHT_OMNI:
		case RSE::LIGHT_AREA: {
			float r = light->param[RSE::LIGHT_PARAM_RANGE];
			return AABB(Vector3(-r, -r, -r), Vector3(r * 2.0f, r * 2.0f, r * 2.0f));
		}
		case RSE::LIGHT_DIRECTIONAL:
		default:
			return AABB();
	}
}

float LightStorage3DS::light_get_param(RID p_light, RSE::LightParam p_param) {
	const Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL_V(light, 0.0f);
	ERR_FAIL_INDEX_V(p_param, RSE::LIGHT_PARAM_MAX, 0.0f);
	return light->param[p_param];
}

Color LightStorage3DS::light_get_color(RID p_light) {
	const Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL_V(light, Color(1.0f, 1.0f, 1.0f, 1.0f));
	return light->color;
}

bool LightStorage3DS::light_get_reverse_cull_face_mode(RID p_light) const {
	const Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL_V(light, false);
	return light->reverse_cull;
}

RSE::LightBakeMode LightStorage3DS::light_get_bake_mode(RID p_light) {
	const Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL_V(light, RSE::LIGHT_BAKE_DISABLED);
	return light->bake_mode;
}

uint64_t LightStorage3DS::light_get_version(RID p_light) const {
	const Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL_V(light, 0);
	return light->version;
}

uint32_t LightStorage3DS::light_get_cull_mask(RID p_light) const {
	const Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL_V(light, 0);
	return light->cull_mask;
}

RID LightStorage3DS::light_instance_create(RID p_light) {
	Light3DS *light = light_owner.get_or_null(p_light);
	ERR_FAIL_NULL_V(light, RID());
	LightInstance3DS *li = memnew(LightInstance3DS);
	li->light = p_light;
	li->light_type = light->type;
	RID rid = light_instance_owner.make_rid(li);
	li->self = rid;
	return rid;
}

void LightStorage3DS::light_instance_free(RID p_light_instance) {
	LightInstance3DS *li = light_instance_owner.get_or_null(p_light_instance);
	ERR_FAIL_NULL(li);
	light_instance_owner.free(p_light_instance);
	memdelete(li);
}

void LightStorage3DS::light_instance_set_transform(RID p_light_instance, const Transform3D &p_transform) {
	LightInstance3DS *li = light_instance_owner.get_or_null(p_light_instance);
	ERR_FAIL_NULL(li);
	li->transform = p_transform;
}

void LightStorage3DS::light_instance_set_aabb(RID p_light_instance, const AABB &p_aabb) {
	LightInstance3DS *li = light_instance_owner.get_or_null(p_light_instance);
	ERR_FAIL_NULL(li);
	li->aabb = p_aabb;
}
