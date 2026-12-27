#pragma once

// Portable, allocation-free audio primitives shared by the target and host tests.
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace otto {
constexpr size_t kBlock = 64;  // 4 ms at the board's 16 kHz
constexpr size_t kUsbSamples = 16;
constexpr size_t kRatio = 3;

inline int16_t clip(int32_t v) {
    return v < -32768 ? -32768 : v > 32767 ? 32767 : static_cast<int16_t>(v);
}

// Capacity must be a power of two. The caller serializes access to each ring.
// Slip a single sample at most per call, only outside the normal jitter window.
// Linear interpolation smooths the correction without changing USB packet size.
template<size_t Capacity, size_t Prime, size_t Low, size_t High>
struct PcmRing {
    static_assert((Capacity & (Capacity - 1)) == 0);
    static_assert(Low < Prime && Prime < High && High < Capacity);
    int16_t data[Capacity]{};
    size_t front = 0, used = 0;
    bool primed = false;

    void reset(bool wipe = false) {
        front = used = 0;
        primed = false;
        if (wipe) std::memset(data, 0, sizeof(data));
    }
    int16_t &at(size_t offset) {
        return data[(front + offset) & (Capacity - 1)];
    }
    void skip(size_t n) {
        front = (front + n) & (Capacity - 1);
        used -= n;
    }
    void push(const int16_t *src, size_t n) {
        if (n > Capacity) { src += n - Capacity; n = Capacity; }
        if (used + n > Capacity) skip(used + n - Capacity);
        for (size_t i = 0; i < n; ++i) at(used++) = src[i];
    }
    void pull(int16_t *dst, size_t n) {
        if (!n) return;
        if (used >= Prime) primed = true;
        if (!primed || used < n) {
            const size_t take = primed ? used : 0;
            for (size_t i = 0; i < take; ++i) dst[i] = at(i);
            std::memset(dst + take, 0, (n - take) * sizeof(*dst));
            skip(take);
            primed = false;
            return;
        }
        const int slip = used > High && used > n ? 1 : (used < Low && n >= 2 ? -1 : 0);
        for (size_t i = 0; i < n; ++i) {
            int32_t v = at(i);
            if (slip && i) v += (at(slip > 0 ? i+1 : i-1) - v) * int32_t(i) / int32_t(n);
            dst[i] = int16_t(v);
        }
        skip(slip > 0 ? n + 1 : (slip < 0 ? n - 1 : n));
    }
};

// 6.8 kHz low-pass, 63-tap Hamming-windowed sinc, normalized to unity in Q15.
// sum(abs(coeffs)) = 57364. The three interpolation phases each sum to
// less than 19212 in absolute value, so all intermediate products fit int32.
constexpr int16_t kFir[] = {
    17, 29, 20, -8, -40, -50, -18, 49, 101,
    82, -23, -152, -195, -76, 157, 334, 276, -47,
    -440, -577, -252, 408, 939, 829, -69, -1288, -1895,
    -1019, 1542, 5045, 8073, 9264, 8073, 5045, 1542, -1019,
    -1895, -1288, -69, 829, 939, 408, -252, -577, -440,
    -47, 276, 334, 157, -76, -195, -152, -23, 82,
    101, 49, -18, -50, -40, -8, 20, 29, 17
};
static_assert(sizeof(kFir) / sizeof(*kFir) == 63);

class UsbPlayback {
    int16_t history[64]{};
    unsigned next = 0;
public:
    void reset() {
        std::memset(history, 0, sizeof(history));
        next = 0;
    }
    // Each pair of stereo samples goes to one mono sample before decimation.
    void convert(const int16_t *src, int16_t *dst, int32_t gainQ15) {
        for (size_t j = 0; j < kUsbSamples; ++j) {
            for (int k = 0; k < 3; ++k) {
                next = (next - 1) & 63;
                history[next] = int16_t((int32_t(src[0]) + src[1]) / 2);
                src += 2;
            }
            int32_t sum = 0;
            for (unsigned i = 0; i < 63; ++i) sum += kFir[i] * history[(next + i) & 63];
            dst[j] = clip(((sum >> 15) * gainQ15) >> 15);
        }
    }
};

class UsbCapture {
    int16_t history[32]{};
    unsigned next = 0;
public:
    void reset() {
        std::memset(history, 0, sizeof(history));
        next = 0;
    }
    void convert(const int16_t *src, int16_t *dst) {
        for (size_t j = 0; j < kUsbSamples; ++j) {
            next = (next - 1) & 31;
            history[next] = *src++;
            for (unsigned phase = 0; phase < 3; ++phase) {
                int32_t sum = 0;
                for (unsigned k = 0; k < 21; ++k)
                    sum += kFir[phase + 3*k] * history[(next + k) & 31];
                *dst++ = clip((3 * sum) >> 15);
            }
        }
    }
};
} // namespace otto
