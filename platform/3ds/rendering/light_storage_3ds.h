/**************************************************************************/
/*  light_storage_3ds.h                                                   */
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
#include "servers/rendering/dummy/storage/light_storage.h"
#include "servers/rendering/storage/utilities.h"

class LightStorage3DS : public RendererDummy::LightStorage {
public:
	struct Light3DS {
		RSE::LightType type = RSE::LIGHT_OMNI;
		Color color = Color(1.0f, 1.0f, 1.0f, 1.0f);
		float param[RSE::LIGHT_PARAM_MAX] = {};
		bool shadow = false;
		bool negative = false;
		bool reverse_cull = false;
		uint32_t cull_mask = 0xFFFFFFFF;
		RSE::LightBakeMode bake_mode = RSE::LIGHT_BAKE_DYNAMIC;
		RSE::LightDirectionalSkyMode directional_sky_mode = RSE::LIGHT_DIRECTIONAL_SKY_MODE_LIGHT_AND_SKY;
		uint64_t version = 0;
		Dependency dependency;
	};

	struct LightInstance3DS {
		RID self;
		RID light;
		RSE::LightType light_type = RSE::LIGHT_OMNI;
		Transform3D transform;
		AABB aabb;
	};

private:
	static LightStorage3DS *singleton_3ds;

	mutable RID_PtrOwner<Light3DS, true> light_owner;
	mutable RID_PtrOwner<LightInstance3DS, true> light_instance_owner;

	void _init_light(RID p_rid, RSE::LightType p_type);

public:
	static LightStorage3DS *get_3ds_singleton() { return singleton_3ds; }

	LightStorage3DS();
	virtual ~LightStorage3DS();

	bool owns_light(RID p_rid) const { return light_owner.owns(p_rid); }
	Light3DS *get_light(RID p_rid) { return light_owner.get_or_null(p_rid); }
	const Light3DS *get_light(RID p_rid) const { return light_owner.get_or_null(p_rid); }

	bool owns_light_instance(RID p_rid) const { return light_instance_owner.owns(p_rid); }
	const LightInstance3DS *get_light_instance(RID p_rid) const { return light_instance_owner.get_or_null(p_rid); }

	bool free_3ds(RID p_rid);

	/* Light API */
	virtual RID directional_light_allocate() override;
	virtual void directional_light_initialize(RID p_rid) override;
	virtual RID omni_light_allocate() override;
	virtual void omni_light_initialize(RID p_rid) override;
	virtual RID spot_light_allocate() override;
	virtual void spot_light_initialize(RID p_rid) override;
	virtual RID area_light_allocate() override;
	virtual void area_light_initialize(RID p_rid) override;

	virtual void light_free(RID p_rid) override;

	virtual void light_set_color(RID p_light, const Color &p_color) override;
	virtual void light_set_param(RID p_light, RSE::LightParam p_param, float p_value) override;
	virtual void light_set_shadow(RID p_light, bool p_enabled) override;
	virtual void light_set_negative(RID p_light, bool p_enable) override;
	virtual void light_set_cull_mask(RID p_light, uint32_t p_mask) override;
	virtual void light_set_reverse_cull_face_mode(RID p_light, bool p_enabled) override;
	virtual void light_set_bake_mode(RID p_light, RSE::LightBakeMode p_bake_mode) override;
	virtual void light_directional_set_sky_mode(RID p_light, RSE::LightDirectionalSkyMode p_mode) override;
	virtual RSE::LightDirectionalSkyMode light_directional_get_sky_mode(RID p_light) const override;

	virtual bool light_has_shadow(RID p_light) const override;
	virtual RSE::LightType light_get_type(RID p_light) const override;
	virtual AABB light_get_aabb(RID p_light) const override;
	virtual float light_get_param(RID p_light, RSE::LightParam p_param) override;
	virtual Color light_get_color(RID p_light) override;
	virtual bool light_get_reverse_cull_face_mode(RID p_light) const override;
	virtual RSE::LightBakeMode light_get_bake_mode(RID p_light) override;
	virtual uint64_t light_get_version(RID p_light) const override;
	virtual uint32_t light_get_cull_mask(RID p_light) const override;

	/* Light Instance API */
	virtual RID light_instance_create(RID p_light) override;
	virtual void light_instance_free(RID p_light_instance) override;
	virtual void light_instance_set_transform(RID p_light_instance, const Transform3D &p_transform) override;
	virtual void light_instance_set_aabb(RID p_light_instance, const AABB &p_aabb) override;
};
