/**************************************************************************/
/*  display_server_3ds.cpp                                                */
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

#include "display_server_3ds.h"

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/os/os.h"
#include "servers/display/native_menu.h"
#include "servers/rendering/dummy/rasterizer_dummy.h"

#ifdef CITRO2D_ENABLED
#include "rendering/rasterizer_3ds.h"
#endif

#include "n3ds_ctru.h"

DisplayServer3DS *DisplayServer3DS::get_singleton() {
	return static_cast<DisplayServer3DS *>(DisplayServer::get_singleton());
}

DisplayServer3DS::WindowData *DisplayServer3DS::_get_window(DisplayServerEnums::WindowID p_window) {
	if (p_window == DisplayServerEnums::MAIN_WINDOW_ID) {
		return &windows[0];
	}
	if (p_window == BOTTOM_WINDOW_ID && windows[1].active) {
		return &windows[1];
	}
	return nullptr;
}

const DisplayServer3DS::WindowData *DisplayServer3DS::_get_window(DisplayServerEnums::WindowID p_window) const {
	if (p_window == DisplayServerEnums::MAIN_WINDOW_ID) {
		return &windows[0];
	}
	if (p_window == BOTTOM_WINDOW_ID && windows[1].active) {
		return &windows[1];
	}
	return nullptr;
}

Vector<String> DisplayServer3DS::get_rendering_drivers_func() {
	Vector<String> drivers;
#ifdef CITRO2D_ENABLED
	drivers.push_back("citro2d");
#endif
	drivers.push_back("dummy");
	return drivers;
}

DisplayServer *DisplayServer3DS::create_func(const String &p_rendering_driver, DisplayServerEnums::WindowMode p_mode, DisplayServerEnums::VSyncMode p_vsync_mode, uint32_t p_flags, const Vector2i *p_position, const Vector2i &p_resolution, int p_screen, DisplayServerEnums::Context p_context, int64_t p_parent_window, Error &r_error) {
	return memnew(DisplayServer3DS(p_rendering_driver, p_vsync_mode, r_error));
}

void DisplayServer3DS::register_3ds_driver() {
	register_create_function("3ds", create_func, get_rendering_drivers_func);
}

void DisplayServer3DS::_dispatch_input_events(const Ref<InputEvent> &p_event) {
	DisplayServer3DS *ds = get_singleton();
	if (ds) {
		ds->_dispatch_input_event(p_event);
	}
}

void DisplayServer3DS::_dispatch_input_event(const Ref<InputEvent> &p_event) {
	Ref<InputEventFromWindow> win_ev = p_event;
	if (win_ev.is_valid() && win_ev->get_window_id() == BOTTOM_WINDOW_ID && windows[1].active && windows[1].input_event_callback.is_valid()) {
		windows[1].input_event_callback.call(p_event);
		return;
	}
	if (windows[0].input_event_callback.is_valid()) {
		windows[0].input_event_callback.call(p_event);
	}
}

bool DisplayServer3DS::has_feature(DisplayServerEnums::Feature p_feature) const {
	switch (p_feature) {
		case DisplayServerEnums::FEATURE_SUBWINDOWS:
		case DisplayServerEnums::FEATURE_TOUCHSCREEN:
		case DisplayServerEnums::FEATURE_SWAP_BUFFERS:
			return true;
		default:
			return false;
	}
}

Point2i DisplayServer3DS::screen_get_position(int p_screen) const {
	if (p_screen == 1) {
		return Point2i(40, TOP_SCREEN_HEIGHT);
	}
	return Point2i(0, 0);
}

Size2i DisplayServer3DS::screen_get_size(int p_screen) const {
	if (p_screen == 1) {
		return Size2i(BOTTOM_SCREEN_WIDTH, BOTTOM_SCREEN_HEIGHT);
	}
	return Size2i(TOP_SCREEN_WIDTH, TOP_SCREEN_HEIGHT);
}

Rect2i DisplayServer3DS::screen_get_usable_rect(int p_screen) const {
	return Rect2i(Point2i(), screen_get_size(p_screen));
}

int DisplayServer3DS::screen_get_dpi(int p_screen) const {
	// 3DS top screen ~136 DPI, bottom ~128 DPI.
	return p_screen == 1 ? 128 : 136;
}

Vector<DisplayServerEnums::WindowID> DisplayServer3DS::get_window_list() const {
	Vector<DisplayServerEnums::WindowID> list;
	list.push_back(DisplayServerEnums::MAIN_WINDOW_ID);
	if (windows[1].active) {
		list.push_back(BOTTOM_WINDOW_ID);
	}
	return list;
}

DisplayServerEnums::WindowID DisplayServer3DS::create_sub_window(DisplayServerEnums::WindowMode p_mode, DisplayServerEnums::VSyncMode p_vsync_mode, uint32_t p_flags, const Rect2i &p_rect, bool p_exclusive, DisplayServerEnums::WindowID p_transient_parent) {
	if (windows[1].active) {
		WARN_PRINT("3DS: Only one secondary native Window (the bottom screen) is supported.");
		return DisplayServerEnums::INVALID_WINDOW_ID;
	}

	windows[1] = WindowData();
	windows[1].active = true;
	windows[1].visible = false;
	windows[1].screen = 1;
	windows[1].position = screen_get_position(1);
	windows[1].size = Size2i(BOTTOM_SCREEN_WIDTH, BOTTOM_SCREEN_HEIGHT);

#ifdef CITRO2D_ENABLED
	if (Rasterizer3DS *r = Rasterizer3DS::get_3ds_singleton()) {
		r->set_bottom_screen_enabled(true);
	}
#endif

	return BOTTOM_WINDOW_ID;
}

void DisplayServer3DS::show_window(DisplayServerEnums::WindowID p_id) {
	WindowData *wd = _get_window(p_id);
	if (!wd) {
		return;
	}

	wd->visible = true;
	if (p_id == BOTTOM_WINDOW_ID) {
#ifdef CITRO2D_ENABLED
		if (Rasterizer3DS *r = Rasterizer3DS::get_3ds_singleton()) {
			r->set_bottom_screen_enabled(true);
		}
#endif
		if (wd->rect_changed_callback.is_valid()) {
			wd->rect_changed_callback.call(Rect2i(wd->position, wd->size));
		}
	}
}

void DisplayServer3DS::delete_sub_window(DisplayServerEnums::WindowID p_id) {
	if (p_id != BOTTOM_WINDOW_ID || !windows[1].active) {
		return;
	}

	windows[1] = WindowData();
#ifdef CITRO2D_ENABLED
	if (Rasterizer3DS *r = Rasterizer3DS::get_3ds_singleton()) {
		r->set_bottom_screen_enabled(false);
	}
#endif
}

DisplayServerEnums::WindowID DisplayServer3DS::get_window_at_screen_position(const Point2i &p_position) const {
	if (windows[1].active && windows[1].visible && p_position.y >= TOP_SCREEN_HEIGHT) {
		return BOTTOM_WINDOW_ID;
	}
	return DisplayServerEnums::MAIN_WINDOW_ID;
}

void DisplayServer3DS::window_attach_instance_id(ObjectID p_instance, DisplayServerEnums::WindowID p_window) {
	if (WindowData *wd = _get_window(p_window)) {
		wd->attached_instance_id = p_instance;
	}
}

ObjectID DisplayServer3DS::window_get_attached_instance_id(DisplayServerEnums::WindowID p_window) const {
	const WindowData *wd = _get_window(p_window);
	return wd ? wd->attached_instance_id : ObjectID();
}

void DisplayServer3DS::window_set_rect_changed_callback(const Callable &p_callable, DisplayServerEnums::WindowID p_window) {
	if (WindowData *wd = _get_window(p_window)) {
		wd->rect_changed_callback = p_callable;
	}
}

void DisplayServer3DS::window_set_window_event_callback(const Callable &p_callable, DisplayServerEnums::WindowID p_window) {
	if (WindowData *wd = _get_window(p_window)) {
		wd->window_event_callback = p_callable;
	}
}

void DisplayServer3DS::window_set_input_event_callback(const Callable &p_callable, DisplayServerEnums::WindowID p_window) {
	if (WindowData *wd = _get_window(p_window)) {
		wd->input_event_callback = p_callable;
	}
}

void DisplayServer3DS::window_set_input_text_callback(const Callable &p_callable, DisplayServerEnums::WindowID p_window) {
	if (WindowData *wd = _get_window(p_window)) {
		wd->input_text_callback = p_callable;
	}
}

void DisplayServer3DS::window_set_drop_files_callback(const Callable &p_callable, DisplayServerEnums::WindowID p_window) {
	if (WindowData *wd = _get_window(p_window)) {
		wd->drop_files_callback = p_callable;
	}
}

int DisplayServer3DS::window_get_current_screen(DisplayServerEnums::WindowID p_window) const {
	const WindowData *wd = _get_window(p_window);
	return wd ? wd->screen : 0;
}

Point2i DisplayServer3DS::window_get_position(DisplayServerEnums::WindowID p_window) const {
	const WindowData *wd = _get_window(p_window);
	return wd ? wd->position : Point2i();
}

Point2i DisplayServer3DS::window_get_position_with_decorations(DisplayServerEnums::WindowID p_window) const {
	return window_get_position(p_window);
}

Size2i DisplayServer3DS::window_get_max_size(DisplayServerEnums::WindowID p_window) const {
	const WindowData *wd = _get_window(p_window);
	return wd ? wd->size : Size2i(TOP_SCREEN_WIDTH, TOP_SCREEN_HEIGHT);
}

Size2i DisplayServer3DS::window_get_min_size(DisplayServerEnums::WindowID p_window) const {
	const WindowData *wd = _get_window(p_window);
	return wd ? wd->size : Size2i(TOP_SCREEN_WIDTH, TOP_SCREEN_HEIGHT);
}

Size2i DisplayServer3DS::window_get_size(DisplayServerEnums::WindowID p_window) const {
	const WindowData *wd = _get_window(p_window);
	return wd ? wd->size : Size2i(TOP_SCREEN_WIDTH, TOP_SCREEN_HEIGHT);
}

Size2i DisplayServer3DS::window_get_size_with_decorations(DisplayServerEnums::WindowID p_window) const {
	return window_get_size(p_window);
}

bool DisplayServer3DS::window_is_focused(DisplayServerEnums::WindowID p_window) const {
	const WindowData *wd = _get_window(p_window);
	return wd && wd->active && wd->visible;
}

bool DisplayServer3DS::window_can_draw(DisplayServerEnums::WindowID p_window) const {
	const WindowData *wd = _get_window(p_window);
	return wd && wd->active && wd->visible;
}

void DisplayServer3DS::process_events() {
	DisplayServerEnums::WindowID touch_target = is_bottom_window_active() ? BOTTOM_WINDOW_ID : DisplayServerEnums::MAIN_WINDOW_ID;
	input_3ds.poll(touch_target);
}

void DisplayServer3DS::swap_buffers() {
#ifdef CITRO2D_ENABLED
	// C3D_FrameBegin(C3D_FRAME_SYNCDRAW) / C3D_FrameEnd(0) handles presentation and VSync.
#else
	gfxFlushBuffers();
	gfxSwapBuffers();
	if (vsync_mode != DisplayServerEnums::VSYNC_DISABLED) {
		gspWaitForVBlank();
	}
#endif
}

DisplayServer3DS::DisplayServer3DS(const String &p_rendering_driver, DisplayServerEnums::VSyncMode p_vsync_mode, Error &r_error) {
	r_error = OK;
	vsync_mode = p_vsync_mode;

	windows[0].active = true;
	windows[0].visible = true;
	windows[0].screen = 0;
	windows[0].position = Point2i(0, 0);
	windows[0].size = Size2i(TOP_SCREEN_WIDTH, TOP_SCREEN_HEIGHT);

	native_menu = memnew(NativeMenu);
	Input::get_singleton()->set_event_dispatch_function(_dispatch_input_events);
	input_3ds.initialize();

#ifdef CITRO2D_ENABLED
	OS::get_singleton()->set_current_rendering_driver_name("citro2d", OS::RenderingSource::RENDERING_SOURCE_DEFAULT);
	Rasterizer3DS::make_current();
#else
	RasterizerDummy::make_current();
#endif
}

DisplayServer3DS::~DisplayServer3DS() {
	if (native_menu) {
		memdelete(native_menu);
		native_menu = nullptr;
	}
}
