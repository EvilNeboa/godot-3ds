/**************************************************************************/
/*  utilities_3ds.cpp                                                     */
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

#include "utilities_3ds.h"

#include "light_storage_3ds.h"
#include "material_storage_3ds.h"
#include "mesh_storage_3ds.h"
#include "texture_storage_3ds.h"

RSE::InstanceType Utilities3DS::get_base_type(RID p_rid) const {
	MeshStorage3DS *ms = MeshStorage3DS::get_3ds_singleton();
	if (ms) {
		if (ms->owns_mesh(p_rid)) {
			return RSE::INSTANCE_MESH;
		}
		if (ms->owns_multimesh(p_rid)) {
			return RSE::INSTANCE_MULTIMESH;
		}
	}
	LightStorage3DS *ls = LightStorage3DS::get_3ds_singleton();
	if (ls) {
		if (ls->owns_light(p_rid)) {
			return RSE::INSTANCE_LIGHT;
		}
		if (ls->owns_lightmap(p_rid)) {
			return RSE::INSTANCE_LIGHTMAP;
		}
	}
	return RSE::INSTANCE_NONE;
}

bool Utilities3DS::free(RID p_rid) {
	LightStorage3DS *ls = LightStorage3DS::get_3ds_singleton();
	if (ls && ls->free_3ds(p_rid)) {
		return true;
	}

	TextureStorage3DS *ts = TextureStorage3DS::get_3ds_singleton();
	if (ts) {
		if (ts->owns_texture_3ds(p_rid)) {
			ts->texture_free(p_rid);
			return true;
		}
		if (ts->owns_canvas_texture_3ds(p_rid)) {
			ts->canvas_texture_free(p_rid);
			return true;
		}
	}

	MeshStorage3DS *ms = MeshStorage3DS::get_3ds_singleton();
	if (ms) {
		if (ms->owns_mesh(p_rid)) {
			ms->mesh_free(p_rid);
			return true;
		}
		if (ms->owns_multimesh(p_rid)) {
			ms->multimesh_free(p_rid);
			return true;
		}
		if (ms->owns_skeleton(p_rid)) {
			ms->skeleton_free(p_rid);
			return true;
		}
	}

	MaterialStorage3DS *mats = MaterialStorage3DS::get_3ds_singleton();
	if (mats) {
		if (mats->owns_shader(p_rid)) {
			mats->shader_free(p_rid);
			return true;
		}
		if (mats->owns_material(p_rid)) {
			mats->material_free(p_rid);
			return true;
		}
	}

	return false;
}

void Utilities3DS::base_update_dependency(RID p_base, DependencyTracker *p_instance) {
	MeshStorage3DS *ms = MeshStorage3DS::get_3ds_singleton();
	if (!ms) {
		return;
	}
	if (ms->owns_mesh(p_base)) {
		MeshStorage3DS::Mesh3DS *mesh = ms->get_mesh(p_base);
		if (mesh) {
			p_instance->update_dependency(&mesh->dependency);
		}
	} else if (ms->owns_multimesh(p_base)) {
		MeshStorage3DS::MultiMesh3DS *mm = ms->get_multimesh(p_base);
		if (mm) {
			p_instance->update_dependency(&mm->dependency);
		}
	}

	LightStorage3DS *ls = LightStorage3DS::get_3ds_singleton();
	if (ls && ls->owns_light(p_base)) {
		LightStorage3DS::Light3DS *light = ls->get_light(p_base);
		if (light) {
			p_instance->update_dependency(&light->dependency);
		}
	}
}
