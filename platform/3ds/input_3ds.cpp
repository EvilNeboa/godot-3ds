/**************************************************************************/
/*  input_3ds.cpp                                                         */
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

#include "input_3ds.h"

#include "core/input/input.h"
#include "core/input/input_event.h"

#include "n3ds_ctru.h"

#include <cmath>

namespace {
struct KeyButtonMap {
	u32 hid_bit;
	JoyButton godot_button;
};

constexpr KeyButtonMap N3DS_BUTTON_MAP[] = {
	{ KEY_A, JoyButton::B }, // Nintendo East -> Godot B (physical East)
	{ KEY_B, JoyButton::A }, // Nintendo South -> Godot A (physical South)
	{ KEY_X, JoyButton::Y }, // Nintendo North -> Godot Y (physical North)
	{ KEY_Y, JoyButton::X }, // Nintendo West -> Godot X (physical West)
	{ KEY_L, JoyButton::LEFT_SHOULDER },
	{ KEY_R, JoyButton::RIGHT_SHOULDER },
	{ KEY_START, JoyButton::START },
	{ KEY_SELECT, JoyButton::BACK },
	{ KEY_DUP, JoyButton::DPAD_UP },
	{ KEY_DDOWN, JoyButton::DPAD_DOWN },
	{ KEY_DLEFT, JoyButton::DPAD_LEFT },
	{ KEY_DRIGHT, JoyButton::DPAD_RIGHT },
};

constexpr float STICK_DEADZONE = 0.08f;
constexpr float STICK_EPSILON = 0.01f;

inline float _apply_deadzone(float p_val) {
	return std::fabs(p_val) < STICK_DEADZONE ? 0.0f : p_val;
}

void _emit_axis(JoyAxis p_axis, float p_value) {
	Ref<InputEventJoypadMotion> ev;
	ev.instantiate();
	ev->set_device(0);
	ev->set_axis(p_axis);
	ev->set_axis_value(p_value);
	Input::get_singleton()->parse_input_event(ev);
}
} // namespace

void Input3DS::initialize() {
	if (initialized) {
		return;
	}
	initialized = true;
	if (Input::get_singleton()) {
		Input::get_singleton()->joy_connection_changed(0, true, "Nintendo 3DS", "nintendo_3ds");
	}
}

void Input3DS::_poll_buttons() {
	u32 k_down = hidKeysDown();
	u32 k_up = hidKeysUp();

	for (const KeyButtonMap &m : N3DS_BUTTON_MAP) {
		if (k_down & m.hid_bit) {
			Ref<InputEventJoypadButton> ev;
			ev.instantiate();
			ev->set_device(0);
			ev->set_button_index(m.godot_button);
			ev->set_pressed(true);
			Input::get_singleton()->parse_input_event(ev);
		}
		if (k_up & m.hid_bit) {
			Ref<InputEventJoypadButton> ev;
			ev.instantiate();
			ev->set_device(0);
			ev->set_button_index(m.godot_button);
			ev->set_pressed(false);
			Input::get_singleton()->parse_input_event(ev);
		}
	}

	// New 3DS ZL / ZR digital triggers -> Godot L2 / R2 analog axes.
	if (k_down & KEY_ZL) {
		_emit_axis(JoyAxis::TRIGGER_LEFT, 1.0f);
	}
	if (k_up & KEY_ZL) {
		_emit_axis(JoyAxis::TRIGGER_LEFT, 0.0f);
	}
	if (k_down & KEY_ZR) {
		_emit_axis(JoyAxis::TRIGGER_RIGHT, 1.0f);
	}
	if (k_up & KEY_ZR) {
		_emit_axis(JoyAxis::TRIGGER_RIGHT, 0.0f);
	}
}

void Input3DS::_poll_circle_pad() {
	circlePosition pos = {};
	hidCircleRead(&pos);

	// Circle pad range is roughly [-156, +156]. Godot +Y is down.
	float norm_x = _apply_deadzone(CLAMP((float)pos.dx / 156.0f, -1.0f, 1.0f));
	float norm_y = _apply_deadzone(CLAMP(-(float)pos.dy / 156.0f, -1.0f, 1.0f));

	if (std::fabs(norm_x - last_circle_x) > STICK_EPSILON) {
		last_circle_x = norm_x;
		_emit_axis(JoyAxis::LEFT_X, norm_x);
	}
	if (std::fabs(norm_y - last_circle_y) > STICK_EPSILON) {
		last_circle_y = norm_y;
		_emit_axis(JoyAxis::LEFT_Y, norm_y);
	}
}

void Input3DS::_poll_cstick() {
	circlePosition pos = {};
	hidCstickRead(&pos);

	float norm_x = _apply_deadzone(CLAMP((float)pos.dx / 146.0f, -1.0f, 1.0f));
	float norm_y = _apply_deadzone(CLAMP(-(float)pos.dy / 146.0f, -1.0f, 1.0f));

	if (std::fabs(norm_x - last_cstick_x) > STICK_EPSILON) {
		last_cstick_x = norm_x;
		_emit_axis(JoyAxis::RIGHT_X, norm_x);
	}
	if (std::fabs(norm_y - last_cstick_y) > STICK_EPSILON) {
		last_cstick_y = norm_y;
		_emit_axis(JoyAxis::RIGHT_Y, norm_y);
	}
}

void Input3DS::_poll_touchscreen(DisplayServerEnums::WindowID p_target_window) {
	u32 k_held = hidKeysHeld();
	u32 k_down = hidKeysDown();
	u32 k_up = hidKeysUp();

	touchPosition touch = {};
	if (k_held & KEY_TOUCH) {
		hidTouchRead(&touch);
		Point2i pos(touch.px, touch.py);

		if (k_down & KEY_TOUCH) {
			touch_pressed = true;
			touch_window_id = p_target_window;
			last_touch_pos = pos;
			Ref<InputEventScreenTouch> ev;
			ev.instantiate();
			ev->set_window_id(touch_window_id);
			ev->set_index(0);
			ev->set_position(pos);
			ev->set_pressed(true);
			Input::get_singleton()->parse_input_event(ev);
		} else if (touch_pressed && pos != last_touch_pos) {
			Ref<InputEventScreenDrag> ev;
			ev.instantiate();
			ev->set_window_id(touch_window_id);
			ev->set_index(0);
			ev->set_position(pos);
			ev->set_relative(pos - last_touch_pos);
			last_touch_pos = pos;
			Input::get_singleton()->parse_input_event(ev);
		}
	} else if ((k_up & KEY_TOUCH) && touch_pressed) {
		touch_pressed = false;
		Ref<InputEventScreenTouch> ev;
		ev.instantiate();
		ev->set_window_id(touch_window_id);
		ev->set_index(0);
		ev->set_position(last_touch_pos);
		ev->set_pressed(false);
		Input::get_singleton()->parse_input_event(ev);
	}
}

void Input3DS::poll(DisplayServerEnums::WindowID p_touch_window) {
	if (!initialized) {
		initialize();
	}

	hidScanInput();
	_poll_buttons();
	_poll_circle_pad();
	_poll_cstick();
	_poll_touchscreen(p_touch_window);

	Input::get_singleton()->flush_buffered_events();
}
