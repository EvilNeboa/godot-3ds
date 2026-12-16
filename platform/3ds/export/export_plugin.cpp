/**************************************************************************/
/*  export_plugin.cpp                                                     */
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

#include "export_plugin.h"

#include "logo_png.h"
#include "logo_svg.gen.h"
#include "run_icon_svg.gen.h"

namespace {
bool _load_3ds_logo_png(Ref<Image> &r_img) {
	if (r_img.is_null()) {
		r_img.instantiate();
	}
	Vector<uint8_t> buf;
	buf.resize(sizeof(_3ds_logo_png));
	memcpy(buf.ptrw(), _3ds_logo_png, sizeof(_3ds_logo_png));
	return r_img->load_png_from_buffer(buf) == OK && !r_img->is_empty();
}
} // namespace

#include "core/config/project_settings.h"
#include "core/crypto/crypto_core.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/file_access_memory.h"
#include "core/io/image_loader.h"
#include "core/os/os.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/export/editor_export.h"
#include "editor/file_system/editor_paths.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/resources/compressed_texture.h"

#include "modules/svg/image_loader_svg.h"

namespace {
static inline uint16_t _read_le16(const uint8_t *p) {
	return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

static inline uint32_t _read_le32(const uint8_t *p) {
	return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

static inline void _write_le16(uint8_t *p, uint16_t v) {
	p[0] = uint8_t(v & 0xFF);
	p[1] = uint8_t((v >> 8) & 0xFF);
}

static inline void _write_le32(uint8_t *p, uint32_t v) {
	p[0] = uint8_t(v & 0xFF);
	p[1] = uint8_t((v >> 8) & 0xFF);
	p[2] = uint8_t((v >> 16) & 0xFF);
	p[3] = uint8_t((v >> 24) & 0xFF);
}

static bool _optimize_ctex_for_3ds(const Vector<uint8_t> &p_data, int p_max_size, Vector<uint8_t> &r_out) {
	if (p_data.size() < 56) {
		return false;
	}
	const uint8_t *ptr = p_data.ptr();
	if (ptr[0] != 'G' || ptr[1] != 'S' || ptr[2] != 'T' || ptr[3] != '2') {
		return false;
	}
	const uint32_t version = _read_le32(ptr + 4);
	if (version > CompressedTexture2D::FORMAT_VERSION) {
		return false;
	}

	const uint32_t hdr_w = _read_le32(ptr + 8);
	const uint32_t hdr_h = _read_le32(ptr + 12);
	const uint32_t hdr_flags = _read_le32(ptr + 16);
	const uint32_t data_format = _read_le32(ptr + 36);
	const uint16_t img_w = _read_le16(ptr + 40);
	const uint16_t img_h = _read_le16(ptr + 42);
	const uint32_t img_fmt = _read_le32(ptr + 48);

	const bool oversized = (p_max_size > 0) && ((int)hdr_w > p_max_size || (int)hdr_h > p_max_size || (int)img_w > p_max_size || (int)img_h > p_max_size);
	const bool vram_compressed = (data_format == CompressedTexture2D::DATA_FORMAT_IMAGE) && (img_fmt >= (uint32_t)Image::FORMAT_DXT1);
	if (!oversized && !vram_compressed) {
		return false;
	}

	Ref<FileAccessMemory> mem_f;
	mem_f.instantiate();
	if (mem_f->open_custom(ptr, p_data.size()) != OK) {
		return false;
	}
	mem_f->seek(36);
	Ref<Image> img = CompressedTexture2D::load_image_from_file(mem_f);
	if (img.is_null() || img->is_empty()) {
		return false;
	}

	if (img->is_compressed()) {
		if (img->decompress() != OK) {
			return false;
		}
	}
	if (img->has_mipmaps()) {
		img->clear_mipmaps();
	}

	if (p_max_size > 0 && (img->get_width() > p_max_size || img->get_height() > p_max_size)) {
		const float scale = (float)p_max_size / (float)MAX(img->get_width(), img->get_height());
		const int new_w = MAX(8, (int)Math::round(img->get_width() * scale));
		const int new_h = MAX(8, (int)Math::round(img->get_height() * scale));
		img->resize(new_w, new_h, Image::INTERPOLATE_BILINEAR);
	}

	const Image::AlphaMode alpha_mode = img->detect_alpha();
	const Image::Format target_fmt = (alpha_mode == Image::ALPHA_NONE) ? Image::FORMAT_RGB8 : Image::FORMAT_RGBA8;
	if (img->get_format() != target_fmt) {
		img->convert(target_fmt);
	}

	uint32_t out_data_fmt = CompressedTexture2D::DATA_FORMAT_WEBP;
	Vector<uint8_t> packed;
	if (Image::webp_lossless_packer) {
		packed = Image::webp_lossless_packer(img);
	}
	if (packed.is_empty() && Image::png_packer) {
		out_data_fmt = CompressedTexture2D::DATA_FORMAT_PNG;
		packed = Image::png_packer(img);
	}
	if (packed.is_empty()) {
		return false;
	}

	r_out.resize(56 + packed.size());
	uint8_t *w = r_out.ptrw();
	w[0] = 'G';
	w[1] = 'S';
	w[2] = 'T';
	w[3] = '2';
	_write_le32(w + 4, CompressedTexture2D::FORMAT_VERSION);
	_write_le32(w + 8, (uint32_t)img->get_width());
	_write_le32(w + 12, (uint32_t)img->get_height());
	_write_le32(w + 16, hdr_flags & ~CompressedTexture2D::FORMAT_BIT_HAS_MIPMAPS);
	_write_le32(w + 20, 0xFFFFFFFFu); // mipmap_limit = -1
	_write_le32(w + 24, 0);
	_write_le32(w + 28, 0);
	_write_le32(w + 32, 0);

	_write_le32(w + 36, out_data_fmt);
	_write_le16(w + 40, (uint16_t)img->get_width());
	_write_le16(w + 42, (uint16_t)img->get_height());
	_write_le32(w + 44, 0); // mipmap_count = 0
	_write_le32(w + 48, (uint32_t)img->get_format());
	_write_le32(w + 52, (uint32_t)packed.size());
	memcpy(w + 56, packed.ptr(), packed.size());
	return true;
}

static bool _optimize_raw_image_for_3ds(const String &p_path, const Vector<uint8_t> &p_data, int p_max_size, Vector<uint8_t> &r_out) {
	if (p_max_size <= 0 || p_data.size() < 24) {
		return false;
	}
	const String ext = p_path.get_extension().to_lower();
	const uint8_t *ptr = p_data.ptr();

	// Fast header check for PNG to avoid decoding small images.
	if (ext == "png") {
		static const uint8_t png_sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
		if (memcmp(ptr, png_sig, 8) != 0) {
			return false;
		}
		const uint32_t pw = (uint32_t(ptr[16]) << 24) | (uint32_t(ptr[17]) << 16) | (uint32_t(ptr[18]) << 8) | uint32_t(ptr[19]);
		const uint32_t ph = (uint32_t(ptr[20]) << 24) | (uint32_t(ptr[21]) << 16) | (uint32_t(ptr[22]) << 8) | uint32_t(ptr[23]);
		if ((int)pw <= p_max_size && (int)ph <= p_max_size) {
			return false;
		}
	}

	Ref<Image> img;
	img.instantiate();
	Error err = ERR_UNAVAILABLE;
	if (ext == "png") {
		err = img->load_png_from_buffer(p_data);
	} else if (ext == "webp") {
		err = img->load_webp_from_buffer(p_data);
	} else if (ext == "jpg" || ext == "jpeg") {
		err = img->load_jpg_from_buffer(p_data);
	} else {
		return false;
	}
	if (err != OK || img->is_empty()) {
		return false;
	}
	if (img->get_width() <= p_max_size && img->get_height() <= p_max_size) {
		return false;
	}

	const float scale = (float)p_max_size / (float)MAX(img->get_width(), img->get_height());
	const int new_w = MAX(8, (int)Math::round(img->get_width() * scale));
	const int new_h = MAX(8, (int)Math::round(img->get_height() * scale));
	img->resize(new_w, new_h, Image::INTERPOLATE_BILINEAR);

	if (ext == "png") {
		r_out = img->save_png_to_buffer();
	} else if (ext == "webp") {
		r_out = img->save_webp_to_buffer();
	} else {
		r_out = img->save_jpg_to_buffer();
	}
	return !r_out.is_empty();
}

static inline int _pck_pad(int p_alignment, int64_t p_n) {
	int rest = (int)(p_n % p_alignment);
	return rest > 0 ? (p_alignment - rest) : 0;
}
} // namespace

String EditorExportPlatform3DS::_get_template_name(const Ref<EditorExportPreset> &p_preset, bool p_debug) const {
	static const char *PROFILE_KEYS[] = { "3d_complete", "3d_simple", "2d_complete", "2d_simple" };
	int idx = 0;
	if (p_preset.is_valid()) {
		idx = CLAMP((int)p_preset->get("binary_format/template_profile"), 0, 3);
	}
	return vformat("3ds_%s_%s.elf", PROFILE_KEYS[idx], p_debug ? "debug" : "release");
}

String EditorExportPlatform3DS::_find_3ds_template(const Ref<EditorExportPreset> &p_preset, bool p_debug, String *r_err) const {
	const String primary_name = _get_template_name(p_preset, p_debug);
	const String legacy_name = p_debug ? "godot.3ds.template_debug.arm32.nothreads.elf" : "godot.3ds.template_release.arm32.nothreads.elf";

	// 1. Standard Godot export templates directory (installed via .tpz / Manage Export Templates).
	String path = find_export_template(primary_name, nullptr);
	if (!path.is_empty() && FileAccess::exists(path)) {
		return path;
	}
	path = find_export_template(legacy_name, nullptr);
	if (!path.is_empty() && FileAccess::exists(path)) {
		return path;
	}

	// 2. Portable fallback: templates/ folder next to the editor executable (or macOS Resources/templates/).
	const String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
	if (!exe_dir.is_empty()) {
		const String candidates[] = {
			exe_dir.path_join("templates").path_join(primary_name),
			exe_dir.path_join("templates").path_join(legacy_name),
#ifdef MACOS_ENABLED
			exe_dir.path_join("../Resources/templates").path_join(primary_name).simplify_path(),
			exe_dir.path_join("../Resources/templates").path_join(legacy_name).simplify_path(),
#endif
		};
		for (const String &c : candidates) {
			if (FileAccess::exists(c)) {
				return c;
			}
		}
	}

	// Populate the standard Godot missing-template diagnostic message pointing to the expected path.
	return find_export_template(primary_name, r_err);
}

String EditorExportPlatform3DS::_find_3dsxtool() const {
#ifdef WINDOWS_ENABLED
	const String exe_suffix = ".exe";
#else
	const String exe_suffix = "";
#endif
	const String tool_name = "3dsxtool" + exe_suffix;

	// 1. Explicit Editor Settings override.
	String configured = EDITOR_GET("export/3ds/3dsxtool_path");
	configured = configured.strip_edges();
	if (!configured.is_empty() && FileAccess::exists(configured)) {
		return configured;
	}

	// 2. Bundled tools next to the editor executable (portable release ZIP / macOS .app bundle).
	const String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
	if (!exe_dir.is_empty()) {
		const String bundled_candidates[] = {
			exe_dir.path_join("tools").path_join(tool_name),
			exe_dir.path_join(tool_name),
#ifdef MACOS_ENABLED
			exe_dir.path_join("../Resources/tools").path_join(tool_name).simplify_path(),
#endif
		};
		for (const String &c : bundled_candidates) {
			if (FileAccess::exists(c)) {
				return c;
			}
		}
	}

	// 3. DEVKITPRO environment variable.
	String dkp = OS::get_singleton()->get_environment("DEVKITPRO");
	if (!dkp.is_empty()) {
		String candidate = dkp.path_join("tools/bin").path_join(tool_name);
		if (FileAccess::exists(candidate)) {
			return candidate;
		}
	}

	// 4. Common default devkitPro install locations.
#ifdef WINDOWS_ENABLED
	if (FileAccess::exists("C:/devkitPro/tools/bin/3dsxtool.exe")) {
		return "C:/devkitPro/tools/bin/3dsxtool.exe";
	}
#else
	if (FileAccess::exists("/opt/devkitpro/tools/bin/3dsxtool")) {
		return "/opt/devkitpro/tools/bin/3dsxtool";
	}
	String home = OS::get_singleton()->get_environment("HOME");
	if (!home.is_empty()) {
		String user_candidate = home.path_join("devkitpro/tools/bin/3dsxtool");
		if (FileAccess::exists(user_candidate)) {
			return user_candidate;
		}
	}
#endif

	return "";
}

void EditorExportPlatform3DS::get_preset_features(const Ref<EditorExportPreset> &p_preset, List<String> *r_features) const {
	r_features->push_back("3ds");
	r_features->push_back("nintendo_3ds");
	r_features->push_back("arm32");
	r_features->push_back("mobile");
	// 3DS templates include bcdec to software-decompress desktop VRAM textures (S3TC/BPTC/RGTC) on upload.
	r_features->push_back("s3tc");
	r_features->push_back("bptc");
	r_features->push_back("rgtc");
}

void EditorExportPlatform3DS::get_export_options(List<ExportOption> *r_options) const {
	r_options->push_back(ExportOption(PropertyInfo(Variant::INT, "binary_format/template_profile", PROPERTY_HINT_ENUM, "3D Complete (Full),3D Simple (Lightweight),2D Complete (Full GUI),2D Simple (Lightweight)"), 0));
	r_options->push_back(ExportOption(PropertyInfo(Variant::STRING, "custom_template/debug", PROPERTY_HINT_GLOBAL_FILE, "*.elf,*.3dsx"), ""));
	r_options->push_back(ExportOption(PropertyInfo(Variant::STRING, "custom_template/release", PROPERTY_HINT_GLOBAL_FILE, "*.elf,*.3dsx"), ""));
	r_options->push_back(ExportOption(PropertyInfo(Variant::BOOL, "binary_format/embed_pck_in_romfs"), true));
	r_options->push_back(ExportOption(PropertyInfo(Variant::STRING, "application/short_title"), "Godot 3DS Game"));
	r_options->push_back(ExportOption(PropertyInfo(Variant::STRING, "application/long_title"), "Godot Engine 3DS Homebrew"));
	r_options->push_back(ExportOption(PropertyInfo(Variant::STRING, "application/publisher"), "Homebrew"));
	r_options->push_back(ExportOption(PropertyInfo(Variant::INT, "textures/max_size", PROPERTY_HINT_ENUM, "256 px:256,512 px (Recommended):512,1024 px (PICA200 Max):1024,Unlimited:0"), 512));
}

Error EditorExportPlatform3DS::_save_pack_file_3ds(const Ref<EditorExportPreset> &p_preset, void *p_userdata, const SaveFileInfo &p_info, const Vector<uint8_t> &p_data) {
	ERR_FAIL_COND_V_MSG(p_info.file_count < 1, ERR_PARAMETER_RANGE_ERROR, "Must select at least one file to export.");

	PackData *pd = static_cast<PackData *>(p_userdata);
	const String simplified_path = simplify_path(p_info.path);

	int max_tex_size = 512;
	if (p_preset.is_valid()) {
		Variant v = p_preset->get("textures/max_size");
		if (v.get_type() == Variant::INT) {
			max_tex_size = int(v);
		}
	}

	Vector<uint8_t> optimized;
	bool was_optimized = false;
	const String lower_path = simplified_path.to_lower();
	if (lower_path.ends_with(".ctex")) {
		was_optimized = _optimize_ctex_for_3ds(p_data, max_tex_size, optimized);
	} else if (lower_path.ends_with(".png") || lower_path.ends_with(".webp") || lower_path.ends_with(".jpg") || lower_path.ends_with(".jpeg")) {
		was_optimized = _optimize_raw_image_for_3ds(simplified_path, p_data, max_tex_size, optimized);
	}

	const Vector<uint8_t> &data_to_write = was_optimized ? optimized : p_data;
	if (was_optimized) {
		print_line(vformat("[Godot 3DS Export] Optimized texture '%s' (%d -> %d bytes, max %d px)", simplified_path, p_data.size(), data_to_write.size(), max_tex_size));
	}

	Ref<FileAccess> ftmp;
	if (pd->use_sparse_pck) {
		ftmp = FileAccess::open(pd->path.get_base_dir().path_join(simplified_path.trim_prefix("res://")), FileAccess::WRITE);
	} else {
		ftmp = pd->f;
	}

	SavedData sd;
	sd.path_utf8 = simplified_path.trim_prefix("res://").utf8();
	sd.ofs = (pd->use_sparse_pck) ? 0 : pd->f->get_position();
	sd.size = data_to_write.size();
	sd.delta = p_info.delta;
	RETURN_IF_ERROR(_encrypt_and_store_data(ftmp, p_preset, simplified_path, data_to_write, sd.encrypted));
	if (!pd->use_sparse_pck) {
		ERR_FAIL_COND_V(pd->f->get_position() - sd.ofs < (uint64_t)data_to_write.size(), ERR_FILE_CANT_WRITE);
	}

	if (!pd->use_sparse_pck) {
		const int pad = _pck_pad(16, pd->f->get_position());
		for (int i = 0; i < pad; i++) {
			pd->f->store_8(0);
		}
	}

	{
		unsigned char hash[16];
		CryptoCore::md5(data_to_write.ptr(), data_to_write.size(), hash);
		sd.md5.resize(16);
		for (int i = 0; i < 16; i++) {
			sd.md5.write[i] = hash[i];
		}
	}

	pd->file_ofs.push_back(sd);

	if (pd->ep && pd->ep->step(vformat(TTR("Storing File: %s"), p_info.path), 2 + p_info.file_index * 100 / p_info.file_count, false)) {
		return ERR_SKIP;
	}

	return OK;
}

bool EditorExportPlatform3DS::get_export_option_visibility(const EditorExportPreset *p_preset, const String &p_option) const {
	return true;
}

String EditorExportPlatform3DS::get_os_name() const {
	return "Nintendo 3DS";
}

String EditorExportPlatform3DS::get_name() const {
	return "Nintendo 3DS";
}

Ref<Texture2D> EditorExportPlatform3DS::get_logo() const {
	return logo;
}

Ref<Texture2D> EditorExportPlatform3DS::get_run_icon() const {
	return run_icon;
}

bool EditorExportPlatform3DS::has_valid_export_configuration(const Ref<EditorExportPreset> &p_preset, String &r_error, bool &r_missing_templates, bool p_debug) const {
	String err;
	String custom_debug = String(p_preset->get("custom_template/debug")).strip_edges();
	String custom_release = String(p_preset->get("custom_template/release")).strip_edges();

	bool dvalid = false;
	bool rvalid = false;

	if (!custom_debug.is_empty()) {
		dvalid = FileAccess::exists(custom_debug);
		if (!dvalid) {
			err += TTR("Custom debug template not found.") + "\n";
		}
	} else {
		dvalid = !_find_3ds_template(p_preset, true, &err).is_empty();
	}

	if (!custom_release.is_empty()) {
		rvalid = FileAccess::exists(custom_release);
		if (!rvalid) {
			err += TTR("Custom release template not found.") + "\n";
		}
	} else {
		rvalid = !_find_3ds_template(p_preset, false, &err).is_empty();
	}

	bool valid = dvalid || rvalid;
	r_missing_templates = !valid;

	const bool embed_romfs = p_preset->get("binary_format/embed_pck_in_romfs");
	if (embed_romfs && _find_3dsxtool().is_empty()) {
		err += TTR("3dsxtool was not found. Place 3dsxtool/smdhtool in the editor's tools/ folder or set export/3ds/3dsxtool_path in Editor Settings.") + "\n";
		valid = false;
	}

	if (!err.is_empty()) {
		r_error = err;
	}
	return valid;
}

bool EditorExportPlatform3DS::has_valid_project_configuration(const Ref<EditorExportPreset> &p_preset, String &r_error) const {
	return true;
}

List<String> EditorExportPlatform3DS::get_binary_extensions(const Ref<EditorExportPreset> &p_preset) const {
	List<String> list;
	list.push_back("3dsx");
	return list;
}

Error EditorExportPlatform3DS::export_project(const Ref<EditorExportPreset> &p_preset, bool p_debug, const String &p_path, BitField<EditorExportPlatform::DebugFlags> p_flags, bool p_notify) {
	ExportNotifier notifier(*this, p_preset, p_debug, p_path, p_flags, p_notify);

	String template_path = String(p_preset->get(p_debug ? "custom_template/debug" : "custom_template/release")).strip_edges();
	if (template_path.is_empty()) {
		template_path = _find_3ds_template(p_preset, p_debug);
	}

	if (template_path.is_empty() || !FileAccess::exists(template_path)) {
		add_message(EXPORT_MESSAGE_ERROR, TTR("Prepare Templates"), vformat(TTR("3DS export template not found: \"%s\"."), template_path));
		return ERR_FILE_NOT_FOUND;
	}

	const bool embed_romfs = p_preset->get("binary_format/embed_pck_in_romfs");
	const String base_dir = p_path.get_base_dir();
	const String base_path = p_path.get_basename();
	const String tmp_romfs_dir = EditorPaths::get_singleton()->get_temp_dir().path_join("3ds_romfs");

	// Embedding RomFS via 3dsxtool requires the .elf input. If the user selected a .3dsx template,
	// automatically resolve the sibling .elf file when available.
	String elf_template_path = template_path;
	if (embed_romfs && template_path.ends_with(".3dsx")) {
		String sibling_elf = template_path.get_basename() + ".elf";
		if (FileAccess::exists(sibling_elf)) {
			elf_template_path = sibling_elf;
		}
	}

	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (embed_romfs && elf_template_path.ends_with(".elf")) {
		if (DirAccess::exists(tmp_romfs_dir)) {
			Ref<DirAccess> tmp_da = DirAccess::open(tmp_romfs_dir);
			if (tmp_da.is_valid()) {
				tmp_da->erase_contents_recursive();
			}
		}
		da->make_dir_recursive(tmp_romfs_dir);

		String pck_path = tmp_romfs_dir.path_join("game.pck");
		Error err = save_pack(p_preset, p_debug, pck_path, nullptr, _save_pack_file_3ds);
		if (err != OK) {
			return err;
		}

		String tool_3dsx = _find_3dsxtool();
		if (tool_3dsx.is_empty()) {
			add_message(EXPORT_MESSAGE_ERROR, TTR("Export"), TTR("3dsxtool was not found. Configure export/3ds/3dsxtool_path in Editor Settings."));
			return ERR_FILE_NOT_FOUND;
		}

		// 3dsxtool requires an SMDH file whenever --romfs is embedded.
#ifdef WINDOWS_ENABLED
		String tool_smdh = tool_3dsx.get_base_dir().path_join("smdhtool.exe");
#else
		String tool_smdh = tool_3dsx.get_base_dir().path_join("smdhtool");
#endif
		if (!FileAccess::exists(tool_smdh)) {
			add_message(EXPORT_MESSAGE_ERROR, TTR("Export"), vformat(TTR("smdhtool was not found next to 3dsxtool (expected \"%s\")."), tool_smdh));
			return ERR_FILE_NOT_FOUND;
		}

		const String tmp_dir = EditorPaths::get_singleton()->get_temp_dir();
		const String icon_path = tmp_dir.path_join("3ds_icon.png");
		const String smdh_path = tmp_dir.path_join("3ds_app.smdh");

		Ref<Image> icon_img;
		String proj_icon = GLOBAL_GET("application/config/icon");
		if (!proj_icon.is_empty() && FileAccess::exists(proj_icon)) {
			Ref<Image> loaded = memnew(Image);
			if (ImageLoader::load_image(proj_icon, loaded) == OK && !loaded->is_empty()) {
				icon_img = loaded;
			}
		}
		if (icon_img.is_null() || icon_img->is_empty()) {
			icon_img.instantiate();
			if (!_load_3ds_logo_png(icon_img)) {
				ImageLoaderSVG::create_image_from_string(icon_img, _3ds_logo_svg, 2.0f, false, HashMap<Color, Color>());
			}
		}
		if (icon_img.is_null() || icon_img->is_empty()) {
			icon_img = Image::create_empty(48, 48, false, Image::FORMAT_RGBA8);
			icon_img->fill(Color(0.28f, 0.55f, 0.75f, 1.0f));
		}
		if (icon_img->is_compressed()) {
			icon_img->decompress();
		}
		if (icon_img->get_format() != Image::FORMAT_RGBA8) {
			icon_img->convert(Image::FORMAT_RGBA8);
		}
		icon_img->resize(48, 48, Image::INTERPOLATE_LANCZOS);
		err = icon_img->save_png(icon_path);
		if (err != OK) {
			add_message(EXPORT_MESSAGE_ERROR, TTR("Export"), vformat(TTR("Could not write temporary 3DS icon \"%s\"."), icon_path));
			return err;
		}

		String short_title = String(p_preset->get("application/short_title")).strip_edges();
		String long_title = String(p_preset->get("application/long_title")).strip_edges();
		String publisher = String(p_preset->get("application/publisher")).strip_edges();
		if (short_title.is_empty()) {
			short_title = "Godot 3DS Game";
		}
		if (long_title.is_empty()) {
			long_title = short_title;
		}
		if (publisher.is_empty()) {
			publisher = "Homebrew";
		}

		List<String> smdh_args;
		smdh_args.push_back("--create");
		smdh_args.push_back(short_title);
		smdh_args.push_back(long_title);
		smdh_args.push_back(publisher);
		smdh_args.push_back(icon_path);
		smdh_args.push_back(smdh_path);

		int smdh_exit = 0;
		String smdh_pipe;
		err = OS::get_singleton()->execute(tool_smdh, smdh_args, &smdh_pipe, &smdh_exit, true);
		if (err != OK || smdh_exit != 0 || !FileAccess::exists(smdh_path)) {
			add_message(EXPORT_MESSAGE_ERROR, TTR("Export"), vformat(TTR("smdhtool failed (exit code %d): %s"), smdh_exit, smdh_pipe));
			return FAILED;
		}

		List<String> args;
		args.push_back(elf_template_path);
		args.push_back(p_path);
		args.push_back("--smdh=" + smdh_path);
		args.push_back("--romfs=" + tmp_romfs_dir);

		int exitcode = 0;
		String pipe;
		err = OS::get_singleton()->execute(tool_3dsx, args, &pipe, &exitcode, true);
		if (err != OK || exitcode != 0) {
			add_message(EXPORT_MESSAGE_ERROR, TTR("Export"), vformat(TTR("3dsxtool failed (exit code %d): %s"), exitcode, pipe));
			return FAILED;
		}
		return OK;
	}

	if (embed_romfs && !elf_template_path.ends_with(".elf")) {
		add_message(EXPORT_MESSAGE_WARNING, TTR("Export"), TTR("Could not embed game.pck into RomFS because no matching .elf template was found. Select the .elf template instead of .3dsx; exporting a sidecar .pck instead."));
	}

	// Fallback: copy prebuilt .3dsx (or package .elf without romfs) and write sidecar .pck.
	String pck_path = base_path + ".pck";
	Error err = save_pack(p_preset, p_debug, pck_path, nullptr, _save_pack_file_3ds);
	if (err != OK) {
		return err;
	}

	if (template_path.ends_with(".3dsx")) {
		err = da->copy(template_path, p_path);
		if (err != OK) {
			add_message(EXPORT_MESSAGE_ERROR, TTR("Export"), vformat(TTR("Could not copy 3DSX template to \"%s\"."), p_path));
		}
		return err;
	}

	String tool_3dsx = _find_3dsxtool();
	if (tool_3dsx.is_empty()) {
		add_message(EXPORT_MESSAGE_ERROR, TTR("Export"), TTR("3dsxtool was not found to convert .elf template into .3dsx."));
		return ERR_FILE_NOT_FOUND;
	}

	List<String> args;
	args.push_back(template_path);
	args.push_back(p_path);
	int exitcode = 0;
	String pipe;
	err = OS::get_singleton()->execute(tool_3dsx, args, &pipe, &exitcode, true);
	if (err != OK || exitcode != 0) {
		add_message(EXPORT_MESSAGE_ERROR, TTR("Export"), vformat(TTR("3dsxtool failed (exit code %d): %s"), exitcode, pipe));
		return FAILED;
	}

	if (!DirAccess::exists(base_dir)) {
		return ERR_FILE_BAD_PATH;
	}
	return OK;
}

void EditorExportPlatform3DS::get_platform_features(List<String> *r_features) const {
	r_features->push_back("3ds");
	r_features->push_back("nintendo_3ds");
	r_features->push_back("arm32");
	r_features->push_back("mobile");
}

void EditorExportPlatform3DS::initialize() {
	if (EditorNode::get_singleton()) {
		Ref<Image> img = memnew(Image);
		const bool upsample = !Math::is_equal_approx(Math::round(EDSCALE), EDSCALE);

		if (_load_3ds_logo_png(img)) {
			const int target_size = MAX(16, (int)Math::round(32.0f * EDSCALE));
			img->resize(target_size, target_size, Image::INTERPOLATE_LANCZOS);
		} else {
			ImageLoaderSVG::create_image_from_string(img, _3ds_logo_svg, EDSCALE, upsample, HashMap<Color, Color>());
		}
		logo = ImageTexture::create_from_image(img);

		Ref<Image> run_img = memnew(Image);
		ImageLoaderSVG::create_image_from_string(run_img, _3ds_run_icon_svg, EDSCALE, upsample, HashMap<Color, Color>());
		run_icon = ImageTexture::create_from_image(run_img);
	}
}
