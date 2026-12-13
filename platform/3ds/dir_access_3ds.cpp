/**************************************************************************/
/*  dir_access_3ds.cpp                                                    */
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

#include "dir_access_3ds.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>

String DirAccess3DS::fix_path(const String &p_path) const {
	if (p_path.begins_with("romfs:/") || p_path.begins_with("sdmc:/")) {
		return p_path;
	}
	return DirAccess::fix_path(p_path);
}

Error DirAccess3DS::list_dir_begin() {
	list_dir_end();
	dir_stream = opendir(current_dir.utf8().get_data());
	if (!dir_stream) {
		return ERR_CANT_OPEN;
	}
	return OK;
}

String DirAccess3DS::get_next() {
	if (!dir_stream) {
		return "";
	}

	struct dirent *entry = readdir(dir_stream);
	if (!entry) {
		_cisdir = false;
		_cishidden = false;
		return "";
	}

	String fname = String::utf8(entry->d_name);
	_cishidden = fname.begins_with(".");

	String full_path = current_dir.path_join(fname);
	struct stat st = {};
	if (stat(full_path.utf8().get_data(), &st) == 0) {
		_cisdir = S_ISDIR(st.st_mode);
	} else {
		_cisdir = false;
	}

	return fname;
}

bool DirAccess3DS::current_is_dir() const {
	return _cisdir;
}

bool DirAccess3DS::current_is_hidden() const {
	return _cishidden;
}

void DirAccess3DS::list_dir_end() {
	if (dir_stream) {
		closedir(dir_stream);
		dir_stream = nullptr;
	}
	_cisdir = false;
	_cishidden = false;
}

int DirAccess3DS::get_drive_count() {
	return 2;
}

String DirAccess3DS::get_drive(int p_drive) {
	switch (p_drive) {
		case 0:
			return "sdmc:/";
		case 1:
			return "romfs:/";
		default:
			return "";
	}
}

Error DirAccess3DS::change_dir(String p_dir) {
	String target = fix_path(p_dir);
	if (target.is_relative_path()) {
		target = current_dir.path_join(target);
	}
	target = target.simplify_path();

	if (!dir_exists(target)) {
		return ERR_INVALID_PARAMETER;
	}

	current_dir = target;
	return OK;
}

String DirAccess3DS::get_current_dir(bool p_include_drive) const {
	if (p_include_drive) {
		return current_dir;
	}
	if (current_dir.begins_with("sdmc:/")) {
		return current_dir.substr(5);
	}
	if (current_dir.begins_with("romfs:/")) {
		return current_dir.substr(6);
	}
	return current_dir;
}

Error DirAccess3DS::make_dir(String p_dir) {
	String target = fix_path(p_dir);
	if (target.is_relative_path()) {
		target = current_dir.path_join(target);
	}

	if (target.begins_with("romfs:/")) {
		return ERR_UNAVAILABLE;
	}

	if (dir_exists(target)) {
		return ERR_ALREADY_EXISTS;
	}

	if (mkdir(target.utf8().get_data(), 0777) != 0) {
		return ERR_CANT_CREATE;
	}
	return OK;
}

bool DirAccess3DS::file_exists(String p_file) {
	String target = fix_path(p_file);
	if (target.is_relative_path()) {
		target = current_dir.path_join(target);
	}
	struct stat st = {};
	if (stat(target.utf8().get_data(), &st) != 0) {
		return false;
	}
	return !S_ISDIR(st.st_mode);
}

bool DirAccess3DS::dir_exists(String p_dir) {
	String target = fix_path(p_dir);
	if (target.is_relative_path()) {
		target = current_dir.path_join(target);
	}
	struct stat st = {};
	if (stat(target.utf8().get_data(), &st) != 0) {
		return false;
	}
	return S_ISDIR(st.st_mode);
}

uint64_t DirAccess3DS::get_space_left() {
	// libctru FSUSER_GetSdmcArchiveResource can populate exact free space later.
	return 0;
}

Error DirAccess3DS::rename(String p_from, String p_to) {
	String from = fix_path(p_from);
	String to = fix_path(p_to);
	if (from.is_relative_path()) {
		from = current_dir.path_join(from);
	}
	if (to.is_relative_path()) {
		to = current_dir.path_join(to);
	}
	return ::rename(from.utf8().get_data(), to.utf8().get_data()) == 0 ? OK : FAILED;
}

Error DirAccess3DS::remove(String p_name) {
	String target = fix_path(p_name);
	if (target.is_relative_path()) {
		target = current_dir.path_join(target);
	}
	if (dir_exists(target)) {
		return rmdir(target.utf8().get_data()) == 0 ? OK : FAILED;
	}
	return ::remove(target.utf8().get_data()) == 0 ? OK : FAILED;
}

bool DirAccess3DS::is_link(String p_file) {
	return false;
}

String DirAccess3DS::read_link(String p_file) {
	return "";
}

Error DirAccess3DS::create_link(String p_source, String p_target) {
	return ERR_UNAVAILABLE;
}

String DirAccess3DS::get_filesystem_type() const {
	if (current_dir.begins_with("romfs:/")) {
		return "RomFS";
	}
	return "FAT32";
}

DirAccess3DS::DirAccess3DS() {
	current_dir = "sdmc:/";
}

DirAccess3DS::~DirAccess3DS() {
	list_dir_end();
}
