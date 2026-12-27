#pragma once
#include <cstdint>

namespace encoder
{
// 16:9 H.264 at 30 fps. Keep the menu, profile loader and isolated
// encoder on the same bitrate limits (kbit/s).
struct Quality
{
    int height, minimum, recommended, maximum;
};
inline constexpr Quality qualities[] {
    { 2160, 11000, 42000, 50000 },
    { 1440,  7000, 21000, 30000 },
    { 1080,  5000, 14000, 18000 },
    {  720,  3000,  8000, 18000 }
};

constexpr const Quality* qualityFor (int height)
{
    for (const auto& q : qualities) if (q.height == height) return &q;
    return nullptr;
}

constexpr bool validVideo (int height, int kbps)
{
    const auto* q = qualityFor (height);
    return q && kbps >= q->minimum && kbps <= q->maximum;
}

// Modes 0 and 1 retain the original artwork + stereo PCM layout. A particle
// stream instead starts with its visual clock, then carries a small control
// record ahead of each block of interleaved stereo floats.
constexpr int still = 0, orbit = 1, particles = 2;
constexpr int blockFrames = 2048;
constexpr int particleError = 4;
struct Header
{
    std::uint32_t magic = 0x464c5331;
    int rate = 0, height = 0, kbps = 0, animate = 0, youtube = 0;
    char destination[4096] {};
};
struct ParticleBlock
{
    int samples = 0, colour = 0;
    float x = 0, y = 0, pull = 0, event = 0, heat = 0;
    float padX = .5f, padY = .5f;
    int padKnown = 0;
};
}
