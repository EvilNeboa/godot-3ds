/**************************************************************************/
/*  mesh_storage_3ds.cpp                                                  */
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

#include "mesh_storage_3ds.h"

#include "servers/rendering/rendering_server.h"

#include <cstring>

MeshStorage3DS *MeshStorage3DS::singleton_3ds = nullptr;

namespace {
inline uint8_t _float_to_u8(float p_v) {
	return (uint8_t)CLAMP(p_v * 255.0f + 0.5f, 0.0f, 255.0f);
}

bool _map_primitive(RSE::PrimitiveType p_prim, GPU_Primitive_t &r_gpu) {
	switch (p_prim) {
		case RSE::PRIMITIVE_TRIANGLES:
			r_gpu = GPU_TRIANGLES;
			return true;
		case RSE::PRIMITIVE_TRIANGLE_STRIP:
			r_gpu = GPU_TRIANGLE_STRIP;
			return true;
		default:
			return false;
	}
}
} // namespace

MeshStorage3DS::MeshStorage3DS() {
	singleton_3ds = this;
}

MeshStorage3DS::~MeshStorage3DS() {
	singleton_3ds = nullptr;
}

void MeshStorage3DS::_free_surface(Surface3DS &p_surface) {
	if (p_surface.vertices) {
		linearFree(p_surface.vertices);
		p_surface.vertices = nullptr;
	}
	if (p_surface.skin_data) {
		memfree(p_surface.skin_data);
		p_surface.skin_data = nullptr;
	}
	if (p_surface.indices) {
		linearFree(p_surface.indices);
		p_surface.indices = nullptr;
	}
	p_surface.vertex_count = 0;
	p_surface.index_count = 0;
	p_surface.valid = false;
}

void MeshStorage3DS::_build_surface_gpu_data(Surface3DS &p_surface, const RenderingServerTypes::SurfaceData &p_data) {
	_free_surface(p_surface);

	p_surface.raw_data = p_data;
	p_surface.primitive = p_data.primitive;
	p_surface.material = p_data.material;
	p_surface.aabb = p_data.aabb;

	if (!_map_primitive(p_data.primitive, p_surface.gpu_primitive)) {
		return;
	}
	if (p_data.vertex_count == 0 || !RenderingServer::get_singleton()) {
		return;
	}

	Array arrays = RenderingServer::get_singleton()->mesh_create_arrays_from_surface_data(p_data);
	if (arrays.size() != RSE::ARRAY_MAX) {
		return;
	}

	Vector<Vector3> positions;
	if (arrays[RSE::ARRAY_VERTEX].get_type() == Variant::PACKED_VECTOR3_ARRAY) {
		positions = arrays[RSE::ARRAY_VERTEX];
	} else if (arrays[RSE::ARRAY_VERTEX].get_type() == Variant::PACKED_VECTOR2_ARRAY) {
		PackedVector2Array v2 = arrays[RSE::ARRAY_VERTEX];
		positions.resize(v2.size());
		Vector3 *pw = positions.ptrw();
		for (int i = 0; i < v2.size(); i++) {
			pw[i] = Vector3(v2[i].x, v2[i].y, 0.0f);
		}
	} else {
		return;
	}

	const uint32_t vcount = (uint32_t)positions.size();
	if (vcount == 0) {
		return;
	}

	if (p_surface.aabb == AABB()) {
		AABB computed(positions[0], Vector3());
		for (uint32_t i = 1; i < vcount; i++) {
			computed.expand_to(positions[i]);
		}
		p_surface.aabb = computed;
	}

	PackedVector3Array normals;
	if (arrays[RSE::ARRAY_NORMAL].get_type() == Variant::PACKED_VECTOR3_ARRAY) {
		normals = arrays[RSE::ARRAY_NORMAL];
	}
	PackedVector2Array uvs;
	if (arrays[RSE::ARRAY_TEX_UV].get_type() == Variant::PACKED_VECTOR2_ARRAY) {
		uvs = arrays[RSE::ARRAY_TEX_UV];
	}
	PackedColorArray colors;
	if (arrays[RSE::ARRAY_COLOR].get_type() == Variant::PACKED_COLOR_ARRAY) {
		colors = arrays[RSE::ARRAY_COLOR];
	}
	PackedInt32Array raw_indices;
	if (arrays[RSE::ARRAY_INDEX].get_type() == Variant::PACKED_INT32_ARRAY) {
		raw_indices = arrays[RSE::ARRAY_INDEX];
	}
	PackedInt32Array raw_bones;
	if (arrays[RSE::ARRAY_BONES].get_type() == Variant::PACKED_INT32_ARRAY) {
		raw_bones = arrays[RSE::ARRAY_BONES];
	}
	PackedFloat32Array raw_weights;
	if (arrays[RSE::ARRAY_WEIGHTS].get_type() == Variant::PACKED_FLOAT32_ARRAY) {
		raw_weights = arrays[RSE::ARRAY_WEIGHTS];
	} else if (arrays[RSE::ARRAY_WEIGHTS].get_type() == Variant::PACKED_FLOAT64_ARRAY) {
		PackedFloat64Array w64 = arrays[RSE::ARRAY_WEIGHTS];
		raw_weights.resize(w64.size());
		float *ww = raw_weights.ptrw();
		for (int i = 0; i < w64.size(); i++) {
			ww[i] = (float)w64[i];
		}
	}

	const bool has_normals = (uint32_t)normals.size() == vcount;
	const bool has_uvs = (uint32_t)uvs.size() == vcount;
	const bool has_colors = (uint32_t)colors.size() == vcount;
	int bones_per_vertex = 0;
	if (!raw_bones.is_empty() && raw_bones.size() == raw_weights.size() && (uint32_t)raw_bones.size() >= vcount * 4) {
		bones_per_vertex = (int)(raw_bones.size() / vcount);
		if (bones_per_vertex != 4 && bones_per_vertex != 8) {
			bones_per_vertex = 0;
		}
	}

	auto fill_skin = [&](SkinVertex3DS &dst, uint32_t idx) {
		for (int k = 0; k < 4; k++) {
			dst.bones[k] = 0;
			dst.weights[k] = 0.0f;
		}
		const uint32_t base = idx * (uint32_t)bones_per_vertex;
		if (bones_per_vertex == 4) {
			float sum = 0.0f;
			for (int k = 0; k < 4; k++) {
				dst.bones[k] = (uint16_t)MAX(0, raw_bones[base + k]);
				dst.weights[k] = MAX(0.0f, raw_weights[base + k]);
				sum += dst.weights[k];
			}
			if (sum > 0.0001f) {
				float inv = 1.0f / sum;
				for (int k = 0; k < 4; k++) {
					dst.weights[k] *= inv;
				}
			} else {
				dst.weights[0] = 1.0f;
			}
		} else if (bones_per_vertex == 8) {
			// Pick the 4 strongest bone influences and renormalize.
			uint16_t b8[8];
			float w8[8];
			for (int k = 0; k < 8; k++) {
				b8[k] = (uint16_t)MAX(0, raw_bones[base + k]);
				w8[k] = MAX(0.0f, raw_weights[base + k]);
			}
			float sum = 0.0f;
			for (int out = 0; out < 4; out++) {
				int best = out;
				for (int j = out + 1; j < 8; j++) {
					if (w8[j] > w8[best]) {
						best = j;
					}
				}
				SWAP(b8[out], b8[best]);
				SWAP(w8[out], w8[best]);
				dst.bones[out] = b8[out];
				dst.weights[out] = w8[out];
				sum += w8[out];
			}
			if (sum > 0.0001f) {
				float inv = 1.0f / sum;
				for (int k = 0; k < 4; k++) {
					dst.weights[k] *= inv;
				}
			} else {
				dst.weights[0] = 1.0f;
			}
		}
	};

	auto fill_vertex = [&](Vertex3DS &dst, uint32_t idx) {
		const Vector3 &p = positions[idx];
		dst.pos[0] = p.x;
		dst.pos[1] = p.y;
		dst.pos[2] = p.z;

		if (has_normals) {
			const Vector3 &n = normals[idx];
			dst.normal[0] = n.x;
			dst.normal[1] = n.y;
			dst.normal[2] = n.z;
		} else {
			dst.normal[0] = 0.0f;
			dst.normal[1] = 1.0f;
			dst.normal[2] = 0.0f;
		}

		if (has_uvs) {
			const Vector2 &uv = uvs[idx];
			dst.uv[0] = uv.x;
			dst.uv[1] = uv.y;
		} else {
			dst.uv[0] = 0.0f;
			dst.uv[1] = 0.0f;
		}

		if (has_colors) {
			const Color &c = colors[idx];
			dst.color[0] = _float_to_u8(c.r);
			dst.color[1] = _float_to_u8(c.g);
			dst.color[2] = _float_to_u8(c.b);
			dst.color[3] = _float_to_u8(c.a);
		} else {
			dst.color[0] = 255;
			dst.color[1] = 255;
			dst.color[2] = 255;
			dst.color[3] = 255;
		}
	};

	const uint32_t icount = (uint32_t)raw_indices.size();
	bool can_use_u16_indices = (icount > 0 && vcount <= 65535);

	if (icount > 0 && !can_use_u16_indices && p_data.primitive == RSE::PRIMITIVE_TRIANGLES) {
		// Expand large (>65535 vertices) indexed triangle meshes into non-indexed vertices.
		p_surface.vertices = static_cast<Vertex3DS *>(linearAlloc(sizeof(Vertex3DS) * icount));
		if (!p_surface.vertices) {
			WARN_PRINT("3DS: Out of linear memory allocating expanded 3D mesh vertices.");
			return;
		}
		if (bones_per_vertex > 0) {
			p_surface.skin_data = static_cast<SkinVertex3DS *>(memalloc(sizeof(SkinVertex3DS) * icount));
		}
		for (uint32_t i = 0; i < icount; i++) {
			uint32_t idx = (uint32_t)CLAMP(raw_indices[i], 0, (int32_t)vcount - 1);
			fill_vertex(p_surface.vertices[i], idx);
			if (p_surface.skin_data) {
				fill_skin(p_surface.skin_data[i], idx);
			}
		}
		p_surface.vertex_count = icount;
		p_surface.index_count = 0;
	} else {
		p_surface.vertices = static_cast<Vertex3DS *>(linearAlloc(sizeof(Vertex3DS) * vcount));
		if (!p_surface.vertices) {
			WARN_PRINT("3DS: Out of linear memory allocating 3D mesh vertices.");
			return;
		}
		if (bones_per_vertex > 0) {
			p_surface.skin_data = static_cast<SkinVertex3DS *>(memalloc(sizeof(SkinVertex3DS) * vcount));
		}
		for (uint32_t i = 0; i < vcount; i++) {
			fill_vertex(p_surface.vertices[i], i);
			if (p_surface.skin_data) {
				fill_skin(p_surface.skin_data[i], i);
			}
		}
		p_surface.vertex_count = vcount;

		if (can_use_u16_indices) {
			p_surface.indices = static_cast<uint16_t *>(linearAlloc(sizeof(uint16_t) * icount));
			if (!p_surface.indices) {
				WARN_PRINT("3DS: Out of linear memory allocating 3D mesh indices.");
				_free_surface(p_surface);
				return;
			}
			for (uint32_t i = 0; i < icount; i++) {
				p_surface.indices[i] = (uint16_t)CLAMP(raw_indices[i], 0, (int32_t)vcount - 1);
			}
			p_surface.index_count = icount;
			GSPGPU_FlushDataCache(p_surface.indices, sizeof(uint16_t) * icount);
		}
	}

	GSPGPU_FlushDataCache(p_surface.vertices, sizeof(Vertex3DS) * p_surface.vertex_count);

	BufInfo_Init(&p_surface.buf_info);
	// Attributes: v0 (pos), v1 (normal), v2 (uv), v3 (color) -> permutation 0x3210.
	BufInfo_Add(&p_surface.buf_info, p_surface.vertices, sizeof(Vertex3DS), 4, 0x3210);
	p_surface.valid = true;
}

void MeshStorage3DS::_recompute_mesh_aabb(Mesh3DS *p_mesh) {
	AABB aabb;
	for (int i = 0; i < p_mesh->surfaces.size(); i++) {
		if (i == 0) {
			aabb = p_mesh->surfaces[i].aabb;
		} else {
			aabb.merge_with(p_mesh->surfaces[i].aabb);
		}
	}
	p_mesh->aabb = aabb;
}

RID MeshStorage3DS::mesh_allocate() {
	Mesh3DS *m = memnew(Mesh3DS);
	return mesh_owner.make_rid(m);
}

void MeshStorage3DS::mesh_initialize(RID p_rid) {
	// Already initialized on allocation.
}

void MeshStorage3DS::mesh_free(RID p_rid) {
	Mesh3DS *m = mesh_owner.get_or_null(p_rid);
	ERR_FAIL_NULL(m);
	for (int i = 0; i < m->surfaces.size(); i++) {
		_free_surface(m->surfaces.write[i]);
	}
	m->surfaces.clear();
	m->dependency.deleted_notify(p_rid);
	mesh_owner.free(p_rid);
	memdelete(m);
}

void MeshStorage3DS::mesh_set_blend_shape_count(RID p_mesh, int p_blend_shape_count) {
	Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(m);
	m->blend_shape_count = p_blend_shape_count;
}

void MeshStorage3DS::mesh_add_surface(RID p_mesh, const RenderingServerTypes::SurfaceData &p_surface) {
	Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(m);
	m->surfaces.push_back(Surface3DS());
	Surface3DS &s = m->surfaces.write[m->surfaces.size() - 1];
	_build_surface_gpu_data(s, p_surface);
	_recompute_mesh_aabb(m);
	m->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
	m->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

int MeshStorage3DS::mesh_get_blend_shape_count(RID p_mesh) const {
	const Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(m, 0);
	return m->blend_shape_count;
}

void MeshStorage3DS::mesh_set_blend_shape_mode(RID p_mesh, RSE::BlendShapeMode p_mode) {
	Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(m);
	m->blend_shape_mode = p_mode;
}

RSE::BlendShapeMode MeshStorage3DS::mesh_get_blend_shape_mode(RID p_mesh) const {
	const Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(m, RSE::BLEND_SHAPE_MODE_NORMALIZED);
	return m->blend_shape_mode;
}

void MeshStorage3DS::mesh_surface_set_material(RID p_mesh, int p_surface, RID p_material) {
	Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(m);
	ERR_FAIL_INDEX(p_surface, m->surfaces.size());
	m->surfaces.write[p_surface].material = p_material;
	m->surfaces.write[p_surface].raw_data.material = p_material;
	m->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MATERIAL);
}

RID MeshStorage3DS::mesh_surface_get_material(RID p_mesh, int p_surface) const {
	const Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(m, RID());
	ERR_FAIL_INDEX_V(p_surface, m->surfaces.size(), RID());
	return m->surfaces[p_surface].material;
}

RenderingServerTypes::SurfaceData MeshStorage3DS::mesh_get_surface(RID p_mesh, int p_surface) const {
	const Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(m, RenderingServerTypes::SurfaceData());
	ERR_FAIL_INDEX_V(p_surface, m->surfaces.size(), RenderingServerTypes::SurfaceData());
	return m->surfaces[p_surface].raw_data;
}

int MeshStorage3DS::mesh_get_surface_count(RID p_mesh) const {
	const Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(m, 0);
	return m->surfaces.size();
}

void MeshStorage3DS::mesh_set_custom_aabb(RID p_mesh, const AABB &p_aabb) {
	Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(m);
	m->custom_aabb = p_aabb;
	m->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

AABB MeshStorage3DS::mesh_get_custom_aabb(RID p_mesh) const {
	const Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(m, AABB());
	return m->custom_aabb;
}

AABB MeshStorage3DS::mesh_get_aabb(RID p_mesh, RID p_skeleton) {
	Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(m, AABB());
	if (m->custom_aabb != AABB()) {
		return m->custom_aabb;
	}
	return m->aabb;
}

void MeshStorage3DS::mesh_set_path(RID p_mesh, const String &p_path) {
	Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(m);
	m->path = p_path;
}

String MeshStorage3DS::mesh_get_path(RID p_mesh) const {
	const Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(m, String());
	return m->path;
}

void MeshStorage3DS::mesh_surface_remove(RID p_mesh, int p_surface) {
	Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(m);
	ERR_FAIL_INDEX(p_surface, m->surfaces.size());
	_free_surface(m->surfaces.write[p_surface]);
	m->surfaces.remove_at(p_surface);
	_recompute_mesh_aabb(m);
	m->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
	m->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

void MeshStorage3DS::mesh_clear(RID p_mesh) {
	Mesh3DS *m = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(m);
	for (int i = 0; i < m->surfaces.size(); i++) {
		_free_surface(m->surfaces.write[i]);
	}
	m->surfaces.clear();
	m->aabb = AABB();
	m->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
	m->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

/* MULTIMESH API */

RID MeshStorage3DS::_multimesh_allocate() {
	MultiMesh3DS *mm = memnew(MultiMesh3DS);
	return multimesh_owner.make_rid(mm);
}

void MeshStorage3DS::_multimesh_initialize(RID p_rid) {
}

void MeshStorage3DS::_multimesh_free(RID p_rid) {
	MultiMesh3DS *mm = multimesh_owner.get_or_null(p_rid);
	ERR_FAIL_NULL(mm);
	mm->dependency.deleted_notify(p_rid);
	multimesh_owner.free(p_rid);
	memdelete(mm);
}

void MeshStorage3DS::_multimesh_allocate_data(RID p_multimesh, int p_instances, RSE::MultimeshTransformFormat p_transform_format, bool p_use_colors, bool p_use_custom_data, bool p_use_indirect) {
	MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(mm);
	mm->instances = p_instances;
	mm->xform_format = p_transform_format;
	mm->uses_colors = p_use_colors;
	mm->uses_custom_data = p_use_custom_data;
	int xf_floats = (p_transform_format == RSE::MULTIMESH_TRANSFORM_2D) ? 8 : 12;
	mm->stride = xf_floats + (p_use_colors ? 4 : 0) + (p_use_custom_data ? 4 : 0);
	mm->buffer.resize_initialized(p_instances * mm->stride);
	mm->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH);
}

int MeshStorage3DS::_multimesh_get_instance_count(RID p_multimesh) const {
	const MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(mm, 0);
	return mm->instances;
}

void MeshStorage3DS::_multimesh_set_mesh(RID p_multimesh, RID p_mesh) {
	MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(mm);
	mm->mesh = p_mesh;
	mm->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
}

void MeshStorage3DS::_multimesh_instance_set_transform(RID p_multimesh, int p_index, const Transform3D &p_transform) {
	MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(mm);
	ERR_FAIL_INDEX(p_index, mm->instances);
	ERR_FAIL_COND(mm->xform_format != RSE::MULTIMESH_TRANSFORM_3D);
	float *ptr = mm->buffer.ptrw() + p_index * mm->stride;
	ptr[0] = p_transform.basis.rows[0][0];
	ptr[1] = p_transform.basis.rows[0][1];
	ptr[2] = p_transform.basis.rows[0][2];
	ptr[3] = p_transform.origin.x;
	ptr[4] = p_transform.basis.rows[1][0];
	ptr[5] = p_transform.basis.rows[1][1];
	ptr[6] = p_transform.basis.rows[1][2];
	ptr[7] = p_transform.origin.y;
	ptr[8] = p_transform.basis.rows[2][0];
	ptr[9] = p_transform.basis.rows[2][1];
	ptr[10] = p_transform.basis.rows[2][2];
	ptr[11] = p_transform.origin.z;
}

void MeshStorage3DS::_multimesh_instance_set_color(RID p_multimesh, int p_index, const Color &p_color) {
	MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(mm);
	ERR_FAIL_INDEX(p_index, mm->instances);
	ERR_FAIL_COND(!mm->uses_colors);
	int xf_floats = (mm->xform_format == RSE::MULTIMESH_TRANSFORM_2D) ? 8 : 12;
	float *ptr = mm->buffer.ptrw() + p_index * mm->stride + xf_floats;
	ptr[0] = p_color.r;
	ptr[1] = p_color.g;
	ptr[2] = p_color.b;
	ptr[3] = p_color.a;
}

void MeshStorage3DS::_multimesh_set_custom_aabb(RID p_multimesh, const AABB &p_aabb) {
	MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(mm);
	mm->custom_aabb = p_aabb;
	mm->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

AABB MeshStorage3DS::_multimesh_get_custom_aabb(RID p_multimesh) const {
	const MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(mm, AABB());
	return mm->custom_aabb;
}

RID MeshStorage3DS::_multimesh_get_mesh(RID p_multimesh) const {
	const MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(mm, RID());
	return mm->mesh;
}

AABB MeshStorage3DS::_multimesh_get_aabb(RID p_multimesh) {
	MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(mm, AABB());
	if (mm->custom_aabb != AABB()) {
		return mm->custom_aabb;
	}
	if (mm->mesh.is_valid() && mm->instances > 0 && mm->xform_format == RSE::MULTIMESH_TRANSFORM_3D) {
		AABB mesh_aabb = mesh_get_aabb(mm->mesh);
		AABB total;
		for (int i = 0; i < mm->instances; i++) {
			AABB xformed = _multimesh_instance_get_transform(p_multimesh, i).xform(mesh_aabb);
			if (i == 0) {
				total = xformed;
			} else {
				total.merge_with(xformed);
			}
		}
		mm->aabb = total;
		return total;
	}
	return mm->aabb;
}

Transform3D MeshStorage3DS::_multimesh_instance_get_transform(RID p_multimesh, int p_index) const {
	const MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(mm, Transform3D());
	ERR_FAIL_INDEX_V(p_index, mm->instances, Transform3D());
	ERR_FAIL_COND_V(mm->xform_format != RSE::MULTIMESH_TRANSFORM_3D, Transform3D());
	const float *ptr = mm->buffer.ptr() + p_index * mm->stride;
	Transform3D t;
	t.basis.rows[0][0] = ptr[0];
	t.basis.rows[0][1] = ptr[1];
	t.basis.rows[0][2] = ptr[2];
	t.origin.x = ptr[3];
	t.basis.rows[1][0] = ptr[4];
	t.basis.rows[1][1] = ptr[5];
	t.basis.rows[1][2] = ptr[6];
	t.origin.y = ptr[7];
	t.basis.rows[2][0] = ptr[8];
	t.basis.rows[2][1] = ptr[9];
	t.basis.rows[2][2] = ptr[10];
	t.origin.z = ptr[11];
	return t;
}

Color MeshStorage3DS::_multimesh_instance_get_color(RID p_multimesh, int p_index) const {
	const MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(mm, Color(1, 1, 1, 1));
	ERR_FAIL_INDEX_V(p_index, mm->instances, Color(1, 1, 1, 1));
	if (!mm->uses_colors) {
		return Color(1, 1, 1, 1);
	}
	int xf_floats = (mm->xform_format == RSE::MULTIMESH_TRANSFORM_2D) ? 8 : 12;
	const float *ptr = mm->buffer.ptr() + p_index * mm->stride + xf_floats;
	return Color(ptr[0], ptr[1], ptr[2], ptr[3]);
}

void MeshStorage3DS::_multimesh_set_buffer(RID p_multimesh, const Vector<float> &p_buffer) {
	MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(mm);
	mm->buffer = p_buffer;
}

Vector<float> MeshStorage3DS::_multimesh_get_buffer(RID p_multimesh) const {
	const MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(mm, Vector<float>());
	return mm->buffer;
}

void MeshStorage3DS::_multimesh_set_visible_instances(RID p_multimesh, int p_visible) {
	MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(mm);
	mm->visible_instances = p_visible;
}

int MeshStorage3DS::_multimesh_get_visible_instances(RID p_multimesh) const {
	const MultiMesh3DS *mm = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(mm, 0);
	return mm->visible_instances;
}

/* SKELETON API */

RID MeshStorage3DS::skeleton_allocate() {
	return skeleton_owner.make_rid(memnew(Skeleton3DS));
}

void MeshStorage3DS::skeleton_initialize(RID p_rid) {
	// Already initialized on allocation.
}

void MeshStorage3DS::skeleton_free(RID p_rid) {
	Skeleton3DS *s = skeleton_owner.get_or_null(p_rid);
	ERR_FAIL_NULL(s);
	s->dependency.deleted_notify(p_rid);
	skeleton_owner.free(p_rid);
	memdelete(s);
}

void MeshStorage3DS::skeleton_allocate_data(RID p_skeleton, int p_bones, bool p_2d_skeleton) {
	Skeleton3DS *s = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL(s);
	ERR_FAIL_COND(p_bones < 0);

	s->use_2d = p_2d_skeleton;
	s->bone_count = p_bones;
	if (p_2d_skeleton) {
		s->bones_3d.clear();
		s->bones_2d.resize(p_bones);
		for (int i = 0; i < p_bones; i++) {
			s->bones_2d.write[i] = Transform2D();
		}
	} else {
		s->bones_2d.clear();
		s->bones_3d.resize(p_bones);
		for (int i = 0; i < p_bones; i++) {
			s->bones_3d.write[i] = Transform3D();
		}
	}
	s->version++;
	s->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_SKELETON_DATA);
}

void MeshStorage3DS::skeleton_set_base_transform_2d(RID p_skeleton, const Transform2D &p_base_transform) {
	Skeleton3DS *s = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL(s);
	s->base_transform_2d = p_base_transform;
	s->version++;
}

int MeshStorage3DS::skeleton_get_bone_count(RID p_skeleton) const {
	const Skeleton3DS *s = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL_V(s, 0);
	return s->bone_count;
}

void MeshStorage3DS::skeleton_bone_set_transform(RID p_skeleton, int p_bone, const Transform3D &p_transform) {
	Skeleton3DS *s = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL(s);
	ERR_FAIL_COND(s->use_2d);
	ERR_FAIL_INDEX(p_bone, s->bones_3d.size());
	s->bones_3d.write[p_bone] = p_transform;
	s->version++;
}

Transform3D MeshStorage3DS::skeleton_bone_get_transform(RID p_skeleton, int p_bone) const {
	const Skeleton3DS *s = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL_V(s, Transform3D());
	ERR_FAIL_COND_V(s->use_2d, Transform3D());
	ERR_FAIL_INDEX_V(p_bone, s->bones_3d.size(), Transform3D());
	return s->bones_3d[p_bone];
}

void MeshStorage3DS::skeleton_bone_set_transform_2d(RID p_skeleton, int p_bone, const Transform2D &p_transform) {
	Skeleton3DS *s = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL(s);
	ERR_FAIL_COND(!s->use_2d);
	ERR_FAIL_INDEX(p_bone, s->bones_2d.size());
	s->bones_2d.write[p_bone] = p_transform;
	s->version++;
}

Transform2D MeshStorage3DS::skeleton_bone_get_transform_2d(RID p_skeleton, int p_bone) const {
	const Skeleton3DS *s = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL_V(s, Transform2D());
	ERR_FAIL_COND_V(!s->use_2d, Transform2D());
	ERR_FAIL_INDEX_V(p_bone, s->bones_2d.size(), Transform2D());
	return s->bones_2d[p_bone];
}

void MeshStorage3DS::skeleton_update_dependency(RID p_base, DependencyTracker *p_instance) {
	Skeleton3DS *s = skeleton_owner.get_or_null(p_base);
	if (s && p_instance) {
		p_instance->update_dependency(&s->dependency);
	}
}
