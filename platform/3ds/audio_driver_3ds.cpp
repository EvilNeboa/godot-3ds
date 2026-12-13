/**************************************************************************/
/*  audio_driver_3ds.cpp                                                  */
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

#include "audio_driver_3ds.h"

#include <cstring>

void AudioDriver3DS::_fill_wave_buf(ndspWaveBuf *p_buf) {
	int16_t *out = p_buf->data_pcm16;
	const int sample_count = BUFFER_FRAMES * CHANNELS;

	if (active) {
		lock();
		audio_server_process(BUFFER_FRAMES, mix_buffer);
		unlock();

		for (int i = 0; i < sample_count; i++) {
			out[i] = (int16_t)(mix_buffer[i] >> 16);
		}
	} else {
		memset(out, 0, sample_count * sizeof(int16_t));
	}

	DSP_FlushDataCache(out, sample_count * sizeof(int16_t));
}

Error AudioDriver3DS::init() {
	if (R_FAILED(ndspInit())) {
		// Common in emulators without sdmc:/3ds/dspfirm.cdc; let Godot fall back to dummy audio.
		WARN_PRINT("3DS NDSP initialization failed (missing sdmc:/3ds/dspfirm.cdc?). Falling back to dummy audio.");
		return ERR_UNAVAILABLE;
	}
	ndsp_initialized = true;

	ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	ndspChnReset(0);
	ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
	ndspChnSetRate(0, (float)MIX_RATE_3DS);
	ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);

	float mix[12] = { 0 };
	mix[0] = 1.0f;
	mix[1] = 1.0f;
	ndspChnSetMix(0, mix);

	const size_t buf_bytes = BUFFER_FRAMES * CHANNELS * sizeof(int16_t);
	mix_buffer = memnew_arr(int32_t, BUFFER_FRAMES * CHANNELS);

	for (int i = 0; i < WAVE_BUF_COUNT; i++) {
		pcm_buffers[i] = static_cast<int16_t *>(linearAlloc(buf_bytes));
		if (!pcm_buffers[i]) {
			finish();
			return ERR_OUT_OF_MEMORY;
		}
		memset(pcm_buffers[i], 0, buf_bytes);
		memset(&wave_bufs[i], 0, sizeof(ndspWaveBuf));
		wave_bufs[i].data_pcm16 = pcm_buffers[i];
		wave_bufs[i].nsamples = BUFFER_FRAMES;
	}

	return OK;
}

void AudioDriver3DS::start() {
	if (!ndsp_initialized) {
		return;
	}
	active = true;
	for (int i = 0; i < WAVE_BUF_COUNT; i++) {
		_fill_wave_buf(&wave_bufs[i]);
		ndspChnWaveBufAdd(0, &wave_bufs[i]);
	}
}

void AudioDriver3DS::update() {
	if (!ndsp_initialized || !active) {
		return;
	}

	for (int i = 0; i < WAVE_BUF_COUNT; i++) {
		if (wave_bufs[i].status == NDSP_WBUF_DONE || wave_bufs[i].status == NDSP_WBUF_FREE) {
			_fill_wave_buf(&wave_bufs[i]);
			ndspChnWaveBufAdd(0, &wave_bufs[i]);
		}
	}
}

int AudioDriver3DS::get_mix_rate() const {
	return MIX_RATE_3DS;
}

AudioDriver::SpeakerMode AudioDriver3DS::get_speaker_mode() const {
	return SPEAKER_MODE_STEREO;
}

void AudioDriver3DS::lock() {
	mutex.lock();
}

void AudioDriver3DS::unlock() {
	mutex.unlock();
}

void AudioDriver3DS::finish() {
	active = false;
	if (ndsp_initialized) {
		ndspChnWaveBufClear(0);
		ndspExit();
		ndsp_initialized = false;
	}

	for (int i = 0; i < WAVE_BUF_COUNT; i++) {
		if (pcm_buffers[i]) {
			linearFree(pcm_buffers[i]);
			pcm_buffers[i] = nullptr;
		}
	}

	if (mix_buffer) {
		memdelete_arr(mix_buffer);
		mix_buffer = nullptr;
	}
}
