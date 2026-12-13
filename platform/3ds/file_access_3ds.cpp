/**************************************************************************/
/*  file_access_3ds.cpp                                                   */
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

#include "file_access_3ds.h"

#include "core/os/os.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>

String FileAccess3DS::fix_path(const String &p_path) const {
	// Keep 3DS devoptab prefixes intact (romfs:/, sdmc:/), normalizing any accidental double slash.
	if (p_path.begins_with("romfs://")) {
		return "romfs:/" + p_path.substr(8);
	}
	if (p_path.begins_with("sdmc://")) {
		return "sdmc:/" + p_path.substr(7);
	}
	if (p_path.begins_with("romfs:/") || p_path.begins_with("sdmc:/")) {
		return p_path;
	}
	return FileAccess::fix_path(p_path);
}

void FileAccess3DS::_check_errors(bool p_write) const {
	ERR_FAIL_NULL_MSG(f, "File must be opened before use.");

	last_error = OK;
	if (ferror(f)) {
		last_error = p_write ? ERR_FILE_CANT_WRITE : ERR_FILE_CANT_READ;
	}
	if (!p_write && feof(f)) {
		last_error = ERR_FILE_EOF;
	}
}

void FileAccess3DS::_close() {
	if (!f) {
		return;
	}
	fclose(f);
	f = nullptr;
}

Error FileAccess3DS::open_internal(const String &p_path, int p_mode_flags) {
	_close();

	path_src = p_path;
	path = fix_path(p_path);

	ERR_FAIL_COND_V_MSG(f, ERR_ALREADY_IN_USE, "File is already in use.");

	const char *mode_string = nullptr;
	if (p_mode_flags == READ) {
		mode_string = "rb";
	} else if (p_mode_flags == WRITE) {
		mode_string = "wb";
	} else if (p_mode_flags == READ_WRITE) {
		mode_string = "rb+";
	} else if (p_mode_flags == WRITE_READ) {
		mode_string = "wb+";
	} else {
		return ERR_INVALID_PARAMETER;
	}

	// RomFS is strictly read-only on 3DS.
	if (path.begins_with("romfs:/") && p_mode_flags != READ) {
		last_error = ERR_FILE_NO_PERMISSION;
		return last_error;
	}

	struct stat st = {};
	if (stat(path.utf8().get_data(), &st) == 0 && S_ISDIR(st.st_mode)) {
		last_error = ERR_FILE_CANT_OPEN;
		return last_error;
	}

	f = fopen(path.utf8().get_data(), mode_string);
	if (!f) {
		switch (errno) {
			case ENOENT:
				last_error = ERR_FILE_NOT_FOUND;
				break;
			case EACCES:
			case EROFS:
				last_error = ERR_FILE_NO_PERMISSION;
				break;
			default:
				last_error = ERR_FILE_CANT_OPEN;
				break;
		}
		return last_error;
	}

	flags = p_mode_flags;
	last_error = OK;
	return OK;
}

bool FileAccess3DS::is_open() const {
	return f != nullptr;
}

String FileAccess3DS::get_path() const {
	return path_src;
}

String FileAccess3DS::get_path_absolute() const {
	return path;
}

void FileAccess3DS::seek(uint64_t p_position) {
	ERR_FAIL_NULL_MSG(f, "File must be opened before use.");
	last_error = OK;
	if (fseeko(f, (off_t)p_position, SEEK_SET) != 0) {
		_check_errors();
	}
}

void FileAccess3DS::seek_end(int64_t p_position) {
	ERR_FAIL_NULL_MSG(f, "File must be opened before use.");
	if (fseeko(f, (off_t)p_position, SEEK_END) != 0) {
		_check_errors();
	}
}

uint64_t FileAccess3DS::get_position() const {
	ERR_FAIL_NULL_V_MSG(f, 0, "File must be opened before use.");
	off_t pos = ftello(f);
	if (pos < 0) {
		_check_errors();
		return 0;
	}
	return (uint64_t)pos;
}

uint64_t FileAccess3DS::get_length() const {
	ERR_FAIL_NULL_V_MSG(f, 0, "File must be opened before use.");

	off_t pos = ftello(f);
	if (pos < 0 || fseeko(f, 0, SEEK_END) != 0) {
		_check_errors();
		return 0;
	}
	off_t size = ftello(f);
	fseeko(f, pos, SEEK_SET);
	if (size < 0) {
		_check_errors();
		return 0;
	}
	return (uint64_t)size;
}

bool FileAccess3DS::eof_reached() const {
	return last_error == ERR_FILE_EOF;
}

uint64_t FileAccess3DS::get_buffer(uint8_t *p_dst, uint64_t p_length) const {
	ERR_FAIL_NULL_V_MSG(f, 0, "File must be opened before use.");
	ERR_FAIL_COND_V(!p_dst && p_length > 0, 0);

	if (p_length == 0) {
		return 0;
	}

	uint64_t read = fread(p_dst, 1, p_length, f);
	_check_errors();
	return read;
}

Error FileAccess3DS::get_error() const {
	return last_error;
}

Error FileAccess3DS::resize(int64_t p_length) {
	ERR_FAIL_NULL_V_MSG(f, ERR_UNCONFIGURED, "File must be opened before use.");
	int res = ftruncate(fileno(f), (off_t)p_length);
	return res == 0 ? OK : FAILED;
}

void FileAccess3DS::flush() {
	ERR_FAIL_NULL_MSG(f, "File must be opened before use.");
	fflush(f);
}

bool FileAccess3DS::store_buffer(const uint8_t *p_src, uint64_t p_length) {
	ERR_FAIL_NULL_V_MSG(f, false, "File must be opened before use.");
	ERR_FAIL_COND_V(!p_src && p_length > 0, false);

	if (p_length == 0) {
		return true;
	}

	uint64_t written = fwrite(p_src, 1, p_length, f);
	_check_errors(true);
	return written == p_length;
}

bool FileAccess3DS::file_exists(const String &p_path) {
	String fixed = fix_path(p_path);
	struct stat st = {};
	if (stat(fixed.utf8().get_data(), &st) != 0) {
		return false;
	}
	return !S_ISDIR(st.st_mode);
}

uint64_t FileAccess3DS::_get_modified_time(const String &p_file) {
	String fixed = fix_path(p_file);
	struct stat st = {};
	if (stat(fixed.utf8().get_data(), &st) != 0) {
		return 0;
	}
	return (uint64_t)st.st_mtime;
}

uint64_t FileAccess3DS::_get_access_time(const String &p_file) {
	String fixed = fix_path(p_file);
	struct stat st = {};
	if (stat(fixed.utf8().get_data(), &st) != 0) {
		return 0;
	}
	return (uint64_t)st.st_atime;
}

int64_t FileAccess3DS::_get_size(const String &p_file) {
	String fixed = fix_path(p_file);
	struct stat st = {};
	if (stat(fixed.utf8().get_data(), &st) != 0) {
		return -1;
	}
	return (int64_t)st.st_size;
}

BitField<FileAccess::UnixPermissionFlags> FileAccess3DS::_get_unix_permissions(const String &p_file) {
	return 0;
}

Error FileAccess3DS::_set_unix_permissions(const String &p_file, BitField<FileAccess::UnixPermissionFlags> p_permissions) {
	return ERR_UNAVAILABLE;
}

bool FileAccess3DS::_get_hidden_attribute(const String &p_file) {
	return p_file.get_file().begins_with(".");
}

Error FileAccess3DS::_set_hidden_attribute(const String &p_file, bool p_hidden) {
	return ERR_UNAVAILABLE;
}

bool FileAccess3DS::_get_read_only_attribute(const String &p_file) {
	return fix_path(p_file).begins_with("romfs:/");
}

Error FileAccess3DS::_set_read_only_attribute(const String &p_file, bool p_ro) {
	return ERR_UNAVAILABLE;
}

void FileAccess3DS::close() {
	_close();
}

FileAccess3DS::~FileAccess3DS() {
	_close();
}
