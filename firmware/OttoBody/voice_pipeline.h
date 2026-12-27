#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <esp_aec.h>
#include <esp_agc.h>
#include <esp_heap_caps.h>
#include <esp_ns.h>

namespace otto {

// Only the voice worker uses these handles. The playback reference and raw
// microphone must be from the same I2S pump iteration. The AEC sees the actual
// post-volume waveform queued for playback, including underflows and silence.
class VoicePipeline {
    static constexpr size_t kMaxAec = 512;
    static constexpr size_t kNs = 160;  // 10 ms for NS and AGC, always 16 kHz
    struct alignas(16) Frames {
        int16_t nearEnd[kMaxAec], reference[kMaxAec], clean[kMaxAec];
        int16_t in[kNs], denoised[kNs], limited[kNs];
    };
    Frames *frames = nullptr;
    aec_handle_t *aec = nullptr;
    ns_handle_t ns = nullptr;
    void *agc = nullptr;
    size_t frameSize = 0, pending = 0, fill = 0;

public:
    VoicePipeline() = default;
    VoicePipeline(const VoicePipeline &) = delete;
    VoicePipeline &operator=(const VoicePipeline &) = delete;
    ~VoicePipeline() {
        clear();
        if (frames) heap_caps_free(frames);
    }

    void clear() {
        if (agc) esp_agc_close(agc);
        if (ns) ns_destroy(ns);
        if (aec) aec_destroy(aec);
        agc = ns = nullptr;
        aec = nullptr;
        pending = fill = frameSize = 0;
        if (frames) std::memset(frames, 0, sizeof(Frames));
    }

    bool begin() {
        if (frameSize) return true;
        if (!frames) frames = static_cast<Frames *>(heap_caps_aligned_alloc(
            16, sizeof(Frames), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        if (!frames) return false;
        aec = aec_create(16000, 4, 1, AEC_MODE_VOIP_LOW_COST);
        const int n = aec ? aec_get_chunksize(aec) : 0;
        if (n <= 0 || n > int(kMaxAec)) { clear(); return false; }
        ns = ns_pro_create(10, 0, 16000);
        agc = esp_agc_open(AGC_MODE_2, 16000);
        if (!ns || !agc) { clear(); return false; }
        set_agc_config(agc, 6, 1, 9);  // modest boost, limiter on, target -9 dBFS
        frameSize = static_cast<size_t>(n);
        return true;
    }

    template<class Emit>
    bool process(const int16_t *mic, const int16_t *ref, size_t n, Emit emit) {
        if (!frameSize) return false;
        while (n) {
            size_t take = frameSize - fill;
            if (take > n) take = n;
            std::memcpy(frames->nearEnd + fill, mic, take * sizeof(int16_t));
            std::memcpy(frames->reference + fill, ref, take * sizeof(int16_t));
            fill += take;
            mic += take;
            ref += take;
            n -= take;
            if (fill < frameSize) continue;
            aec_process(aec, frames->nearEnd, frames->reference, frames->clean);
            fill = 0;
            // Do not round a 256/512 sample AEC frame to a multiple of 160.
            for (size_t i = 0; i < frameSize; ++i) {
                frames->in[pending++] = frames->clean[i];
                if (pending == kNs) {
                    pending = 0;
                    ns_process(ns, frames->in, frames->denoised);
                    if (esp_agc_process(agc, frames->denoised, frames->limited, kNs, 16000) < 0)
                        return false;
                    emit(frames->limited, kNs);
                }
            }
        }
        return true;
    }
};
} // namespace otto
