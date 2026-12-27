#include "sound.h"
#include "audio_core.h"
#include "voice_pipeline.h"

#include <atomic>
#include <driver/i2s_std.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <cstring>

namespace {
using otto::kBlock;
constexpr unsigned kDescriptors = 4;
struct AudioPair {
    uint32_t epoch;
    int16_t mic[kBlock], reference[kBlock];
};

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
i2s_chan_handle_t tx = nullptr, rx = nullptr;
QueueHandle_t pairs = nullptr;
bool speakerOpen = false, micOpen = false, muted = true, paused = true;
uint32_t micEpoch = 0;
otto::SpeakerTap lipTap;
std::atomic<uint8_t> fault{1};
otto::PcmRing<1024, 320, 96, 640> playback;
// AEC can produce up to 512 samples per batch plus a partial NS frame.
otto::PcmRing<2048, 640, 96, 1248> capture;
otto::VoicePipeline voice;

bool allowed() { return micOpen && !paused && !muted && !fault.load(); }

void resetMic() {
    ++micEpoch;
    capture.reset(true);
}

void fatal(uint8_t code) {
    fault = code;
    portENTER_CRITICAL(&lock);
    muted = true;
    resetMic();
    playback.reset();
    lipTap.reset();
    portEXIT_CRITICAL(&lock);
}

void discontinuity() {
    portENTER_CRITICAL(&lock);
    resetMic();
    portEXIT_CRITICAL(&lock);
}

// Decouple DSP timing from I2S and the USB task. The current epoch is checked
// on dequeue AND publication. A mute during aec_process cannot publish audio.
void voiceWorker(void *) {
    AudioPair pair{};
    bool active = false;
    uint32_t epoch = 0;
    for (;;) {
        const bool havePair = xQueueReceive(pairs, &pair, pdMS_TO_TICKS(40)) == pdTRUE;
        portENTER_CRITICAL(&lock);
        const bool listening = allowed();
        const uint32_t now = micEpoch;
        portEXIT_CRITICAL(&lock);
        if (active && (!listening || epoch != now)) {
            voice.clear();
            active = false;
        }
        if (!havePair || !listening || pair.epoch != now) {
            memset(&pair, 0, sizeof(pair));
            continue;
        }
        if (!active) {
            if (!voice.begin()) { fatal(2); continue; }
            epoch = now;
            active = true;
        }
        const bool ok = voice.process(pair.mic, pair.reference, kBlock,
            [epoch](const int16_t *samples, size_t count) {
                portENTER_CRITICAL(&lock);
                if (allowed() && micEpoch == epoch) capture.push(samples, count);
                portEXIT_CRITICAL(&lock);
            });
        memset(&pair, 0, sizeof(pair));
        if (!ok) fatal(2);
    }
}

void audioWorker(void *) {
    AudioPair pair{};
    int32_t words[kBlock];
    uint32_t epoch = 0;
    unsigned settling = 0, failures = 0, overflows = 0;
    bool receiving = false;
    for (;;) {
        portENTER_CRITICAL(&lock);
        const bool listen = allowed();
        const uint32_t requested = micEpoch;
        const uint32_t playEpoch = lipTap.epoch();
        playback.pull(pair.reference, kBlock);
        portEXIT_CRITICAL(&lock);

        // Stop RX when closed. A rapid close/open can span a single DMA wait.
        if (receiving && (!listen || epoch != requested)) {
            if (i2s_channel_disable(rx) != ESP_OK) { fatal(1); vTaskDelay(1); continue; }
            receiving = false;
            memset(pair.mic, 0, sizeof(pair.mic));
        }
        if (listen && !receiving) {
            if (i2s_channel_enable(rx) != ESP_OK) { fatal(1); continue; }
            receiving = true;
            epoch = requested;
            settling = kDescriptors + 1;  // discard any pre-transition DMA data
        }
        for (size_t i = 0; i < kBlock; ++i) {
            const int32_t v = pair.reference[i];
            words[i] = v * 65536; // PCM16 into high half of a signed 32-bit left slot
        }

        size_t bytes = 0;
        const bool wrote = i2s_channel_write(tx, words, sizeof(words), &bytes, 30) == ESP_OK
                           && bytes == sizeof(words);
        portENTER_CRITICAL(&lock);
        if (!wrote) lipTap.reset();
        else if (speakerOpen && !paused && !fault) lipTap.commit(pair.reference, playEpoch);
        portEXIT_CRITICAL(&lock);
        if (!wrote || (receiving && (i2s_channel_read(rx, words, sizeof(words), &bytes, 30) != ESP_OK ||
                                      bytes != sizeof(words)))) {
            if (++failures >= 4) fatal(1);
            else discontinuity();
            vTaskDelay(1);
            continue;
        }
        failures = 0;
        if (!receiving || !listen || epoch != requested) continue;
        if (settling) { --settling; continue; }
        for (size_t i = 0; i < kBlock; ++i)
            pair.mic[i] = otto::clip(words[i] >> 12); // same input gain as Otto Cam
        pair.epoch = epoch;
        if (xQueueSend(pairs, &pair, 0) != pdTRUE) {
            // Never block the I2S pump or pair non-contiguous microphone and reference frames.
            if (++overflows >= 3) fatal(3);
            else discontinuity();
        } else {
            overflows = 0;
        }
    }
}
} // namespace

void soundBegin() {
    if (tx) return;
    i2s_chan_config_t channels = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channels.dma_desc_num = kDescriptors;
    channels.dma_frame_num = kBlock;
    channels.auto_clear_after_cb = true;
    i2s_std_config_t config = {};
    config.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(16000);
    config.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO);
    config.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;
    config.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    config.gpio_cfg.ws = GPIO_NUM_40;
    config.gpio_cfg.bclk = GPIO_NUM_42;
    config.gpio_cfg.din = GPIO_NUM_41;
    config.gpio_cfg.dout = GPIO_NUM_39;

    if (i2s_new_channel(&channels, &tx, &rx) == ESP_OK &&
        i2s_channel_init_std_mode(tx, &config) == ESP_OK &&
        i2s_channel_init_std_mode(rx, &config) == ESP_OK &&
        i2s_channel_enable(tx) == ESP_OK) {
        pairs = xQueueCreate(16, sizeof(AudioPair));
        if (!pairs || !voice.begin()) { fatal(2); return; }
        TaskHandle_t dsp = nullptr;
        if (xTaskCreatePinnedToCore(voiceWorker, "otto_dsp", 12288, nullptr, 4, &dsp, 1) == pdPASS) {
            fault = 0;
            if (xTaskCreatePinnedToCore(audioWorker, "otto_i2s", 4096, nullptr, 6, nullptr, 0) == pdPASS)
                return;
            vTaskDelete(dsp);
        }
        fatal(3);
        return;
    }
    if (rx) i2s_del_channel(rx);
    if (tx) i2s_del_channel(tx);
    rx = tx = nullptr;
    fatal(1);
}

uint8_t soundFault() { return fault.load(); }

void soundMute(bool value) {
    portENTER_CRITICAL(&lock);
    if (muted != value) {
        muted = value;
        resetMic();
    }
    portEXIT_CRITICAL(&lock);
}

void soundPause(bool pause) {
    portENTER_CRITICAL(&lock);
    if (paused != pause) {
        paused = pause;
        muted = true;
        resetMic();
        playback.reset();
        lipTap.reset();
    }
    portEXIT_CRITICAL(&lock);
}

otto::Mouth soundMouth(uint32_t now) {
    static otto::LipSync tracker;
    static otto::LipFrame frame;
    portENTER_CRITICAL(&lock);
    lipTap.snapshot(frame);
    portEXIT_CRITICAL(&lock);
    const auto result = tracker.update(frame, now);
    portENTER_CRITICAL(&lock);
    const bool active = speakerOpen && !paused && !fault && frame.stream == lipTap.epoch();
    portEXIT_CRITICAL(&lock);
    return active ? result : otto::Mouth{};
}

void soundStreams(bool speaker, bool mic) {
    portENTER_CRITICAL(&lock);
    if (speakerOpen != speaker) {
        speakerOpen = speaker;
        playback.reset();
        lipTap.reset();
    }
    if (micOpen != mic) {
        micOpen = mic;
        resetMic();
    }
    portEXIT_CRITICAL(&lock);
}

void soundPlay(const int16_t *samples, size_t count) {
    while (count) {
        const size_t n = count < kBlock ? count : kBlock;
        portENTER_CRITICAL(&lock);
        if (speakerOpen && !paused && !fault) playback.push(samples, n);
        portEXIT_CRITICAL(&lock);
        samples += n;
        count -= n;
    }
}

bool soundRead(int16_t *samples, size_t count) {
    const size_t length = count;
    size_t pos = 0;
    while (pos < length) {
        const size_t n = length - pos < kBlock ? length - pos : kBlock;
        portENTER_CRITICAL(&lock);
        const bool live = allowed();
        if (live) capture.pull(samples + pos, n);
        portEXIT_CRITICAL(&lock);
        if (!live) {
            memset(samples, 0, length * sizeof(*samples));
            return false;
        }
        pos += n;
    }
    return true;
}
