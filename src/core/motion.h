#pragma once

namespace bruma::core {

// Pure helpers for the animations a page drives itself (the ones inside a page, which the
// compositor cannot run: a shape that morphs, a value that eases). Time is in
// milliseconds, the caller's clock.

inline float Clamp01(float value) {
    return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

// Out-cubic: fast at the start and settling, the same curve the panels open with.
inline float EaseOutCubic(float t) {
    const float u = 1.0f - Clamp01(t);
    return 1.0f - u * u * u;
}

// A one-shot transition from 0 to 1. Idle until Start, and done once its time is up.
struct Transition {
    long long startMs = 0;
    int durationMs = 0;
    bool started = false;

    void Start(long long nowMs, int duration) {
        startMs = nowMs;
        durationMs = duration;
        started = true;
    }
    void Finish() { started = false; }

    // 1 before it starts or once it is over; eased from 0 in between.
    float Progress(long long nowMs) const {
        if (!started || durationMs <= 0) return 1.0f;
        return EaseOutCubic(static_cast<float>(nowMs - startMs) / static_cast<float>(durationMs));
    }
    bool Running(long long nowMs) const {
        return started && durationMs > 0 && nowMs - startMs < durationMs;
    }
};

// Moves `value` toward `target` at a constant speed that covers the whole 0..1 range in
// `durationMs`, for `elapsedMs` of time. Used for hover and press fades, which can
// reverse at any moment and so cannot be fixed-length transitions.
inline float Approach(float value, float target, long long elapsedMs, int durationMs) {
    if (durationMs <= 0) return target;
    const float step = static_cast<float>(elapsedMs) / static_cast<float>(durationMs);
    if (value < target) return value + step > target ? target : value + step;
    return value - step < target ? target : value - step;
}

} // namespace bruma::core
