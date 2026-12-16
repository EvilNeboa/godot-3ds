/**************************************************************************/
/*  n3ds_main.cpp                                                         */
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

#include "core/version.h"
#include "main/main.h"

#include "n3ds_ctru.h"

#include <cstdio>
#include <cstring>
#include <vector>

// Godot 4 requires far more than libctru's default 32 KiB main thread stack.
u32 __stacksize__ = 2 * 1024 * 1024;

static bool _romfs_has_game_pck() {
	FILE *f = fopen("romfs:/game.pck", "rb");
	if (f) {
		fclose(f);
		return true;
	}
	return false;
}

static void _wait_for_exit_on_error(const char *p_msg, int p_code) {
#ifndef DEBUG_ENABLED
	consoleInit(GFX_BOTTOM, nullptr);
#endif
	char final_line[128];
	snprintf(final_line, sizeof(final_line), "[Godot 3DS] %s (code=%d)", p_msg, p_code);
	OS_3DS::push_console_log(final_line);

	const Vector<String> &lines = OS_3DS::get_console_log_lines();
	const int total = lines.size();
	const int visible_rows = 27;
	int scroll = MAX(0, total - visible_rows);
	// Jump to the first ERROR line if present so the root cause is immediately visible.
	for (int i = 0; i < total; i++) {
		if (lines[i].begins_with("ERROR:") || lines[i].begins_with("SCRIPT ERROR:")) {
			scroll = MAX(0, i - 1);
			break;
		}
	}
	int max_scroll = MAX(0, total - visible_rows);
	if (scroll > max_scroll) {
		scroll = max_scroll;
	}

	auto redraw = [&]() {
		printf("\x1b[2J\x1b[1;1H");
		int end = MIN(total, scroll + visible_rows);
		for (int i = scroll; i < end; i++) {
			printf("%s\n", lines[i].utf8().get_data());
		}
		printf("\x1b[29;1H---------------------------------------");
		printf("\x1b[30;1HUP/DN:%d-%d/%d L/R:pg START:exit", total > 0 ? scroll + 1 : 0, end, total);
	};

	if (total > 0) {
		redraw();
	} else {
		printf("\n%s\nPress START to exit.\n", final_line);
	}

	int repeat_timer = 0;
	while (aptMainLoop()) {
		hidScanInput();
		u32 kdown = hidKeysDown();
		u32 kheld = hidKeysHeld();
		if (kdown & KEY_START) {
			break;
		}
		int delta = 0;
		if (kdown & KEY_UP) {
			delta = -1;
			repeat_timer = 18;
		} else if (kdown & KEY_DOWN) {
			delta = 1;
			repeat_timer = 18;
		} else if (kdown & KEY_L) {
			delta = -visible_rows;
		} else if (kdown & KEY_R) {
			delta = visible_rows;
		} else if (kheld & (KEY_UP | KEY_DOWN)) {
			if (--repeat_timer <= 0) {
				delta = (kheld & KEY_UP) ? -1 : 1;
				repeat_timer = 3;
			}
		}
		if (delta != 0 && total > 0) {
			int next_scroll = CLAMP(scroll + delta, 0, max_scroll);
			if (next_scroll != scroll) {
				scroll = next_scroll;
				redraw();
			}
		}
		gfxFlushBuffers();
		gfxSwapBuffers();
		gspWaitForVBlank();
	}
}

int main(int argc, char *argv[]) {
	gfxInitDefault();
	gfxSet3D(true);
#ifdef DEBUG_ENABLED
	// Keep bottom screen as a live debug console while top screen renders citro2d (until a native bottom Window opens).
	consoleInit(GFX_BOTTOM, nullptr);
#endif

	Result romfs_res = romfsInit();
	printf("[Godot 3DS] Booting Godot %s...\n", GODOT_VERSION_FULL_CONFIG);
	printf("[Godot 3DS] romfsInit: 0x%08lx\n", (unsigned long)romfs_res);
	{
		char mem_line[96];
		snprintf(mem_line, sizeof(mem_line), "[Godot 3DS] AppRAM:%lu/%luK Linear:%luK",
				(unsigned long)(osGetMemRegionFree(MEMREGION_APPLICATION) / 1024),
				(unsigned long)(osGetMemRegionSize(MEMREGION_APPLICATION) / 1024),
				(unsigned long)(linearSpaceFree() / 1024));
		printf("%s\n", mem_line);
		OS_3DS::push_console_log(mem_line);
	}

	OS_3DS os;

	std::vector<char *> args;
	for (int i = 1; i < argc; i++) {
		args.push_back(argv[i]);
	}

	const char *exec_path = (argc > 0 && argv[0]) ? argv[0] : "sdmc:/3ds/godot/godot.3dsx";
	if (R_SUCCEEDED(romfs_res) && _romfs_has_game_pck()) {
		printf("[Godot 3DS] Found romfs:/game.pck\n");
		// Godot automatically loads <exec_basename>.pck next to exec_path, so pointing exec_path
		// at romfs:/game.3dsx loads romfs:/game.pck without requiring --main-pack overrides.
		exec_path = "romfs:/game.3dsx";
	} else {
		printf("[Godot 3DS] romfs:/game.pck not found; checking sdmc:/...\n");
	}

	os.set_executable_path(exec_path);
	Error err = Main::setup(exec_path, (int)args.size(), args.empty() ? nullptr : args.data());
	if (err != OK) {
		_wait_for_exit_on_error("Main::setup failed", (int)err);
		if (R_SUCCEEDED(romfs_res)) {
			romfsExit();
		}
		gfxExit();
		return err == ERR_HELP ? 0 : 1;
	}

	printf("[Godot 3DS] Main::setup OK, starting...\n");
	int start_res = Main::start();
	if (start_res == EXIT_SUCCESS) {
		printf("[Godot 3DS] Entering main loop.\n");
		os.main_loop_begin();
		while (aptMainLoop()) {
			if (os.main_loop_iterate()) {
				break;
			}
		}
		os.main_loop_end();
	} else {
		_wait_for_exit_on_error("Main::start failed", start_res);
	}

	Main::cleanup();

	if (R_SUCCEEDED(romfs_res)) {
		romfsExit();
	}
	gfxExit();

	return os.get_exit_code();
}
