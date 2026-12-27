#pragma once

// Mouth estimates from the mono speaker stream only. No text, account, mic,
// locale, generated animation clock or per-voice calibration is required.
#include "audio_core.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace otto {
enum class Shape : uint8_t { Rest, Press, Narrow, Wide, Open, Round, Pucker, Teeth };

struct Mouth {
    Shape shape = Shape::Rest;
    int width = 17;   // half width in LCD pixels
    int gap = 0;      // half height of the inner lip opening
    int teeth = 0;    // 0..8
    int tongue = 0;   // 0..8
    int lift = 0;     // raises smile corners
    int accent = 0;   // 0..16, smoothed emphasis, independent of microphone
    bool talking() const { return shape != Shape::Rest; }
};

inline Mouth targetMouth(Shape shape, int energy) {
    const int a = std::max(0, std::min(16, energy));
    switch (shape) {
        case Shape::Press:  return {shape, 14, 0, 0, 0, 0, a/3};
        case Shape::Narrow: return {shape, 22+a/4, 3+a/5, 6, 0, 4, a};
        case Shape::Wide:   return {shape, 20+a/4, 6+a/3, 5, 3, 3, a};
        case Shape::Open:   return {shape, 16+a/3, 8+a*5/8, 2, 8, 1, a};
        case Shape::Round:  return {shape, 11+a/4, 8+a/2, 0, 4, 0, a};
        case Shape::Pucker: return {shape, 7+a/6, 4+a/4, 0, 1, 0, a};
        case Shape::Teeth:  return {shape, 17+a/4, 3+a/7, 8, 0, 1, a};
        default: return {};
    }
}

// Exactly the last 16 ms handed to the I2S TX driver. This small FIFO takes
// post-gain, post-resampling, post-jitter-buffer samples. Called under the audio
// lock. All spectral analysis is done on the display task, outside the lock.
struct LipFrame {
    static constexpr unsigned count = 256;
    int16_t pcm[count]{};
    uint32_t stream = 0, serial = 0;
    bool ready = false;
};

class SpeakerTap {
    static constexpr unsigned count = LipFrame::count;
    static_assert(count % kBlock == 0 && (count & (count-1)) == 0);
    int16_t pcm[count]{};
    unsigned cursor = 0;
    uint32_t stream = 0, serial = 0;
    bool ready = false;

public:
    uint32_t epoch() const { return stream; }
    void reset() {
        ++stream;
        cursor = 0;
        ready = false;
        std::memset(pcm, 0, sizeof(pcm));
    }
    // Only accept blocks from this stream, including across a quick close/open.
    void commit(const int16_t (&block)[kBlock], uint32_t beforeWrite) {
        if (beforeWrite != stream) return;
        std::memcpy(pcm + cursor, block, sizeof(block));
        cursor = (cursor + kBlock) & (count - 1);
        ++serial;
        ready = true;
    }
    void snapshot(LipFrame &out) const {
        out.stream = stream;
        out.serial = serial;
        out.ready = ready;
        std::memcpy(out.pcm, pcm + cursor, (count - cursor)*sizeof(int16_t));
        if (cursor) std::memcpy(out.pcm + count - cursor, pcm, cursor*sizeof(int16_t));
    }
};

class LipSync {
    static constexpr unsigned N = LipFrame::count;
    static_assert(N == 256);
    float real[N]{}, imag[N]{};
    float peak = 0, previousRms = 0;
    Mouth pose{};
    uint32_t lastBlockAt = 0, lastSerial = 0, stream = 0;
    bool haveBlock = false;

    // Periodic Hann, DC suppression and a 256-point radix-2 transform. One
    // butterfly rotation per bin, no trigonometric calls in the frame loop.
    void spectrum(const int16_t *src, float mean) {
        float c = 1.f, s = 0.f;
        for (unsigned i = 0, j = 0; i < N; ++i) {
            real[j] = (float(src[i]) - mean) * (.5f - .5f*c);
            imag[j] = 0.f;
            float old = c;
            c = old * .9996988187f - s * .0245412285f;
            s = s * .9996988187f + old * .0245412285f;
            unsigned bit = N >> 1;
            while (j & bit) { j ^= bit; bit >>= 1; }
            j |= bit;
        }
        static constexpr float twiddle[8][2] = {
            {-1.f,0.f}, {0.f,-1.f}, {.70710678f,-.70710678f},
            {.92387953f,-.38268343f}, {.98078528f,-.19509032f},
            {.99518473f,-.09801714f}, {.99879546f,-.04906767f},
            {.99969882f,-.02454123f}
        };
        unsigned stage = 0;
        for (unsigned n = 2; n <= N; n <<= 1, ++stage) {
            const unsigned half = n >> 1;
            const float dc = twiddle[stage][0], ds = twiddle[stage][1];
            float wr = 1.f, wi = 0.f;
            for (unsigned j = 0; j < half; ++j) {
                for (unsigned k = j; k < N; k += n) {
                    const unsigned h = k + half;
                    const float tr = wr*real[h] - wi*imag[h];
                    const float ti = wr*imag[h] + wi*real[h];
                    real[h] = real[k]-tr; imag[h] = imag[k]-ti;
                    real[k] += tr; imag[k] += ti;
                }
                const float x = wr;
                wr = x*dc - wi*ds;
                wi = x*ds + wi*dc;
            }
        }
    }
    float power(unsigned first, unsigned end) const {
        float energy = 0;
        for (unsigned i = first; i < end; ++i)
            energy += real[i]*real[i] + imag[i]*imag[i];
        return energy;
    }

    Shape classify() const {
        // Bins are 62.5 Hz apart. Compare regions, not absolute pitch or gain.
        const float low = power(2, 7), lowMid = power(7, 11);
        const float jaw = power(11, 17), body = power(17, 28);
        const float front = power(28, 39), bright = power(39, 58);
        const float hiss = power(58, 111);
        const float core = low + lowMid + jaw + body;
        const float top = front + bright;
        const float total = core + top + hiss;
        if (total < 1.f) return Shape::Rest;
        if (hiss > .26f*total || top+hiss > 1.2f*core) return Shape::Teeth;
        // A voiced lip closure can still be loud. Test for the nasal murmur
        // and loss of upper formants before selecting a rounded vowel.
        if (low > .94f*total && jaw+body < .014f*total && top+hiss < .0018f*total)
            return Shape::Press;
        if (low > .55f*total && (top+hiss > .005f*total ||
            (top+hiss > .001f*total && jaw+body < .008f*total && bright > front)) &&
            top+hiss > .35f*(jaw+body) && jaw+body < .15f*total) return Shape::Narrow;
        // With a high fundamental the first two harmonics of /u/ can cross
        // the low/lowMid boundary. The absence of energy above 1 kHz matters
        // more than the strongest individual harmonic.
        if (low > .16f*core && low+lowMid > .72f*core &&
            body < .012f*core && top+hiss < .005f*core) return Shape::Pucker;
        if (top < .002f*core && jaw > .6f*core) return Shape::Round;
        if (body > .38f*core && front < .1f*core) return Shape::Open;
        if (jaw > .39f*core && body > .09f*core && front > .003f*core &&
            front < .045f*core && lowMid < .2f*core) return Shape::Open;
        if (lowMid > .08f*core && top < .035f*core && body < .2f*core &&
            jaw+body > .3f*core) return Shape::Round;
        if (front > .055f*core || top > .14f*core ||
            (top > .026f*core && top > .85f*body)) return Shape::Wide;
        if (body > .28f*jaw && (body > .19f*core || jaw > .25f*core) &&
            (front+bright > .007f*core || body > .42f*core)) return Shape::Open;
        if (jaw > .42f*core && body > .22f*core) return Shape::Open;
        if (low > .49f*core && jaw+body < .14f*core) return Shape::Pucker;
        if (top < .012f*core || lowMid > .42f*core) return Shape::Round;
        return Shape::Open;
    }

    static int glide(int before, int after) {
        const int d = after - before;
        return before + (3*d + (d < 0 ? -3 : 3))/4;
    }

public:
    Mouth update(const LipFrame &frame, uint32_t now) {
        if (!frame.ready || stream != frame.stream) {
            pose = {}; peak = previousRms = 0; haveBlock = false;
            stream = frame.stream;
            if (!frame.ready) return pose;
        }
        if (haveBlock && lastSerial == frame.serial) {
            if (now - lastBlockAt >= 55) { pose = {}; peak = previousRms = 0; }
            return pose;
        }
        haveBlock = true;
        lastSerial = frame.serial;
        lastBlockAt = now;
        int32_t sum = 0;
        for (auto v : frame.pcm) sum += v;
        const float mean = float(sum) / N;
        float energy = 0.f;
        for (auto v : frame.pcm) {
            const float x = float(v)-mean;
            energy += x*x;
        }
        const float rms = std::sqrt(energy / N);
        const bool tail = rms < .8f*previousRms && rms < .5f*peak;
        previousRms = rms;
        peak = std::max(rms, peak*.96f);
        const float threshold = std::max(4.f, .016f*peak);
        if (rms < threshold*(pose.talking() ? .75f : 1.f)) return pose = {};
        spectrum(frame.pcm,mean);
        Shape shape = classify();
        // A weakening vowel should not sprout a second articulation merely
        // because the high harmonics disappeared first. Never mask a closure.
        if (tail && pose.talking() && pose.shape != Shape::Teeth && pose.shape != Shape::Press &&
            shape != Shape::Teeth && shape != Shape::Rest && shape != Shape::Press)
            shape = pose.shape;
        int strength = std::min(16, int(2.f + 15.f*std::sqrt(rms/std::max(50.f,peak))));
        Mouth next = targetMouth(shape,strength);
        if (pose.talking() && next.talking() && next.shape != Shape::Press) {
            next.width = glide(pose.width,next.width);
            next.gap = glide(pose.gap,next.gap);
            next.teeth = glide(pose.teeth,next.teeth);
            next.tongue = glide(pose.tongue,next.tongue);
            next.lift = glide(pose.lift,next.lift);
            next.accent = glide(pose.accent,next.accent);
        }
        return pose = next;
    }
};
} // namespace otto
