/**************************************************************************/
/*  audio_driver_3ds.h                                                    */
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

#include "core/os/mutex.h"
#include "servers/audio/audio_driver.h"

#include "n3ds_ctru.h"

class AudioDriver3DS : public AudioDriver {
	static constexpr int MIX_RATE_3DS = 32728;
	static constexpr int BUFFER_FRAMES = 512; // ~15.6 ms per block @ 32728 Hz
	static constexpr int CHANNELS = 2;
	static constexpr int WAVE_BUF_COUNT = 4; // ~62.5 ms total ring buffer

	Mutex mutex;
	bool active = false;
	bool ndsp_initialized = false;

	ndspWaveBuf wave_bufs[WAVE_BUF_COUNT] = {};
	int16_t *pcm_buffers[WAVE_BUF_COUNT] = {};
	int32_t *mix_buffer = nullptr;

	void _fill_wave_buf(ndspWaveBuf *p_buf);

public:
	virtual const char *get_name() const override { return "3DS NDSP"; }

	virtual Error init() override;
	virtual void start() override;
	virtual int get_mix_rate() const override;
	virtual SpeakerMode get_speaker_mode() const override;
	virtual void lock() override;
	virtual void unlock() override;
	virtual void finish() override;

	// Polled on the main thread each frame so audio mixing stays safe under threads=no builds.
	void update();

	AudioDriver3DS() = default;
	virtual ~AudioDriver3DS() = default;
};
