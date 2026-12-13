/**************************************************************************/
/*  os_3ds.cpp                                                            */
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

#include "os_3ds.h"

#include "dir_access_3ds.h"
#include "display_server_3ds.h"
#include "file_access_3ds.h"
#include "ip_3ds.h"
#include "net_socket_3ds.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/main_loop.h"
#include "main/main.h"
#include "servers/audio/audio_driver.h"
#include "servers/display/display_server.h"

#include "n3ds_ctru.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace {
constexpr int MAX_LOG_LINES_3DS = 400;
constexpr int CONSOLE_COLS_3DS = 39;

static Vector<String> &get_log_lines_storage() {
	static Vector<String> lines;
	return lines;
}

class RingLogger3DS : public Logger {
public:
	virtual void logv(const char *p_format, va_list p_list, bool p_err) override {
		if (!should_log(p_err)) {
			return;
		}
		char buf[1024];
		va_list list_copy;
		va_copy(list_copy, p_list);
		vsnprintf(buf, sizeof(buf), p_format, list_copy);
		va_end(list_copy);
		OS_3DS::push_console_log(buf);
	}
};
} // namespace

void OS_3DS::push_console_log(const char *p_text) {
	if (!p_text || !p_text[0]) {
		return;
	}
	Vector<String> &lines = get_log_lines_storage();
	String text = String::utf8(p_text);
	Vector<String> split = text.split("\n", true);
	for (int i = 0; i < split.size(); i++) {
		String s = split[i].replace("\r", "");
		if (i == split.size() - 1 && s.is_empty()) {
			continue;
		}
		if (s.is_empty()) {
			if (lines.size() < MAX_LOG_LINES_3DS) {
				lines.push_back(String());
			}
			continue;
		}
		int pos = 0;
		while (pos < s.length()) {
			if (lines.size() >= MAX_LOG_LINES_3DS) {
				return;
			}
			int take = MIN(CONSOLE_COLS_3DS, s.length() - pos);
			lines.push_back(s.substr(pos, take));
			pos += take;
		}
	}
}

const Vector<String> &OS_3DS::get_console_log_lines() {
	return get_log_lines_storage();
}

OS_3DS *OS_3DS::get_singleton() {
	return static_cast<OS_3DS *>(OS::get_singleton());
}

void OS_3DS::_initialize_core_drivers() {
	FileAccess::make_default<FileAccess3DS>(FileAccess::ACCESS_RESOURCES);
	FileAccess::make_default<FileAccess3DS>(FileAccess::ACCESS_USERDATA);
	FileAccess::make_default<FileAccess3DS>(FileAccess::ACCESS_FILESYSTEM);

	DirAccess::make_default<DirAccess3DS>(DirAccess::ACCESS_RESOURCES);
	DirAccess::make_default<DirAccess3DS>(DirAccess::ACCESS_USERDATA);
	DirAccess::make_default<DirAccess3DS>(DirAccess::ACCESS_FILESYSTEM);

	IP3DS::make_default();
	NetSocket3DS::make_default();
}

void OS_3DS::initialize() {
	_initialize_core_drivers();

	APT_CheckNew3DS(&is_new_3ds);
	if (is_new_3ds) {
		osSetSpeedupEnable(true);
	}

	DisplayServer3DS::register_3ds_driver();
}

void OS_3DS::initialize_joypads() {
	// 3DS built-in buttons and Circle Pad are polled in DisplayServer3DS::process_events().
}

void OS_3DS::set_main_loop(MainLoop *p_main_loop) {
	main_loop = p_main_loop;
}

MainLoop *OS_3DS::get_main_loop() const {
	return main_loop;
}

void OS_3DS::delete_main_loop() {
	if (main_loop) {
		memdelete(main_loop);
		main_loop = nullptr;
	}
}

void OS_3DS::main_loop_begin() {
	if (main_loop) {
		main_loop->initialize();
	}
}

bool OS_3DS::main_loop_iterate() {
	audio_driver.update();
	if (DisplayServer::get_singleton()) {
		DisplayServer::get_singleton()->process_events();
	}
	bool quit = Main::iteration();
	audio_driver.update();
	return quit;
}

void OS_3DS::main_loop_end() {
	if (main_loop) {
		main_loop->finalize();
	}
}

void OS_3DS::finalize() {
	delete_main_loop();
}

void OS_3DS::finalize_core() {
}

bool OS_3DS::_check_internal_feature_support(const String &p_feature) {
	if (p_feature == "3ds" || p_feature == "nintendo_3ds" || p_feature == "arm32" || p_feature == "mobile") {
		return true;
	}
	if (p_feature == "new_3ds") {
		return is_new_3ds;
	}
	return false;
}

Vector<String> OS_3DS::get_video_adapter_driver_info() const {
	Vector<String> info;
	info.push_back("DMP");
	info.push_back("PICA200 (libctru/citro2d)");
	return info;
}

String OS_3DS::get_stdin_string(int64_t p_buffer_size) {
	return "";
}

PackedByteArray OS_3DS::get_stdin_buffer(int64_t p_buffer_size) {
	return PackedByteArray();
}

Error OS_3DS::get_entropy(uint8_t *r_buffer, int p_bytes) {
	ERR_FAIL_COND_V(p_bytes < 0, ERR_INVALID_PARAMETER);
	if (p_bytes == 0) {
		return OK;
	}

	// Use 3DS hardware/crypto service when available, falling back to tick-seeded PRNG.
	if (R_SUCCEEDED(psInit())) {
		Result res = PS_GenerateRandomBytes(r_buffer, (u32)p_bytes);
		psExit();
		if (R_SUCCEEDED(res)) {
			return OK;
		}
	}

	uint64_t state = svcGetSystemTick() ^ osGetTime();
	for (int i = 0; i < p_bytes; i++) {
		state ^= state << 13;
		state ^= state >> 7;
		state ^= state << 17;
		r_buffer[i] = (uint8_t)(state & 0xFF);
	}
	return OK;
}

Error OS_3DS::execute(const String &p_path, const List<String> &p_arguments, String *r_pipe, int *r_exitcode, bool p_read_stderr, Mutex *p_pipe_mutex, bool p_open_console) {
	return ERR_UNAVAILABLE;
}

Error OS_3DS::create_process(const String &p_path, const List<String> &p_arguments, ProcessID *r_child_id, bool p_open_console) {
	return ERR_UNAVAILABLE;
}

Error OS_3DS::kill(const ProcessID &p_pid) {
	return ERR_UNAVAILABLE;
}

bool OS_3DS::is_process_running(const ProcessID &p_pid) const {
	return false;
}

int OS_3DS::get_process_exit_code(const ProcessID &p_pid) const {
	return -1;
}

bool OS_3DS::has_environment(const String &p_var) const {
	return getenv(p_var.utf8().get_data()) != nullptr;
}

String OS_3DS::get_environment(const String &p_var) const {
	const char *val = getenv(p_var.utf8().get_data());
	return val ? String::utf8(val) : String();
}

void OS_3DS::set_environment(const String &p_var, const String &p_value) const {
	setenv(p_var.utf8().get_data(), p_value.utf8().get_data(), 1);
}

void OS_3DS::unset_environment(const String &p_var) const {
	unsetenv(p_var.utf8().get_data());
}

Error OS_3DS::set_cwd(const String &p_cwd) {
	cwd_path = p_cwd;
	return OK;
}

String OS_3DS::get_cwd() const {
	return cwd_path;
}

String OS_3DS::get_name() const {
	return "Nintendo 3DS";
}

String OS_3DS::get_distribution_name() const {
	return is_new_3ds ? "New Nintendo 3DS" : "Nintendo 3DS";
}

String OS_3DS::get_version() const {
	return "libctru";
}

String OS_3DS::get_model_name() const {
	return is_new_3ds ? "New Nintendo 3DS" : "Nintendo 3DS";
}

String OS_3DS::get_executable_path() const {
	if (!executable_path.is_empty()) {
		return executable_path;
	}
	String exec = OS::get_executable_path();
	if (!exec.is_empty()) {
		return exec;
	}
	return "sdmc:/3ds/godot/godot.3dsx";
}

String OS_3DS::get_data_path() const {
	return "sdmc:/3ds/godot/data";
}

String OS_3DS::get_config_path() const {
	return "sdmc:/3ds/godot/config";
}

String OS_3DS::get_cache_path() const {
	return "sdmc:/3ds/godot/cache";
}

String OS_3DS::get_temp_path() const {
	return "sdmc:/3ds/godot/tmp";
}

String OS_3DS::get_user_data_dir(const String &p_user_dir) const {
	return get_data_path().path_join(p_user_dir);
}

OS::DateTime OS_3DS::get_datetime(bool p_utc) const {
	time_t t = time(nullptr);
	struct tm lt = {};
	if (p_utc) {
		gmtime_r(&t, &lt);
	} else {
		localtime_r(&t, &lt);
	}

	DateTime dt;
	dt.year = 1900 + lt.tm_year;
	dt.month = (Month)(lt.tm_mon + 1);
	dt.day = lt.tm_mday;
	dt.weekday = (Weekday)lt.tm_wday;
	dt.hour = lt.tm_hour;
	dt.minute = lt.tm_min;
	dt.second = lt.tm_sec;
	dt.dst = lt.tm_isdst > 0;
	return dt;
}

OS::TimeZoneInfo OS_3DS::get_time_zone_info() const {
	TimeZoneInfo info;
	info.bias = 0;
	info.name = "UTC";
	return info;
}

double OS_3DS::get_unix_time() const {
	return (double)osGetTime() / 1000.0;
}

void OS_3DS::delay_usec(uint32_t p_usec) const {
	svcSleepThread((s64)p_usec * 1000LL);
}

uint64_t OS_3DS::get_ticks_usec() const {
	uint64_t now = svcGetSystemTick();
	return (now - ticks_start) / CPU_TICKS_PER_USEC;
}

int OS_3DS::get_processor_count() const {
	return is_new_3ds ? 4 : 2;
}

int OS_3DS::get_default_thread_pool_size() const {
	return 1;
}

Dictionary OS_3DS::get_memory_info() const {
	Dictionary info;
	info["physical"] = (uint64_t)osGetMemRegionSize(MEMREGION_APPLICATION);
	info["available"] = (uint64_t)osGetMemRegionFree(MEMREGION_APPLICATION);
	return info;
}

OS_3DS::OS_3DS() {
	ticks_start = svcGetSystemTick();

	AudioDriverManager::add_driver(&audio_driver);

	Vector<Logger *> loggers;
	loggers.push_back(memnew(StdLogger));
	loggers.push_back(memnew(RingLogger3DS));
	_set_logger(memnew(CompositeLogger(loggers)));
}

OS_3DS::~OS_3DS() {
}
