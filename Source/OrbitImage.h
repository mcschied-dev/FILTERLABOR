#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Three-dimensional orbital paths projected over the chosen artwork. Stereo
// energy drives radius and parallax. No UI, desktop or camera capture.
struct OrbitImage
{
    int w, h;
    double left = 0, right = 0;
    std::vector<uint8_t> photo, pixels;
    static constexpr double tau = 6.283185307179586;
    explicit OrbitImage (int height) : w (height * 16 / 9), h (height) {}

    void light (int x, int y, double radius, double amount, double warm)
    {
        int n = (int) std::ceil (radius);
        if (x < n || x >= w - n || y < n || y >= h - n) return;
        const double inv = 1. / (radius * radius);
        for (int dy = -n; dy <= n; ++dy)
            for (int dx = -n; dx <= n; ++dx)
            {
                double d = 1. - inv * (dx * dx + dy * dy);
                if (d <= 0.) continue;
                auto* p = pixels.data() + ((y + dy) * w + x + dx) * 4;
                const double a = amount * d * d;
                p[0] = (uint8_t) std::min (255., p[0] + a * (1. - .48 * warm));
                p[1] = (uint8_t) std::min (255., p[1] + a * (.96 - .24 * warm));
                p[2] = (uint8_t) std::min (255., p[2] + a * (.54 + .46 * warm));
            }
    }

    void draw (double time)
    {
        pixels = photo;
        const double pulse = std::min (1., (left + right) * 2.4);
        const double angle = .18 * time + .22 * (right - left);
        const double c = std::cos (angle), s = std::sin (angle);
        for (int ring = 0; ring < 8; ++ring)
        {
            const double b = .25 * std::sin (.12 * time + ring * .66) + ring * .035;
            const double r = h * (.178 + .007 * ring + .036 * pulse);
            for (int i = 0; i < 630; ++i)
            {
                const double a = tau * i / 630. + .04 * time + ring * .02;
                const double x = std::cos (a), y = std::sin (a);
                const double z = .27 * std::sin (3 * a + ring * .12 - .25 * time) + b * y;
                const double k = r / (1.1 + .26 * z);
                const double tilt = y * .86 - z * .5;
                int u = (int) (w * .5 + k * (c * x - s * tilt)), v = (int) (h * .5 + k * (s * x + c * tilt));
                const double intensity = (1.1 - z) * (1. + pulse * .55);
                light (u, v, h * .0026, 14 * intensity, ring / 7.);
                if (i % 5 == 0) light (u, v, .012 * h, 2.4 * intensity, ring / 7.);
            }
        }
        for (int i = 0; i < 310; ++i)
        {
            const double a = 2.399963 * i + time * (.012 + .008 * (i % 5));
            const double depth = .5 + .5 * std::sin (i * 45.63 + time * .24);
            const double r = h * (.22 + (i % 81) * .006 + .04 * pulse);
            light ((int) (w * .5 + r * std::cos (a)), (int) (h * .5 + r * std::sin (a)), 1.4 + depth * 2.2, 75 * depth, depth);
        }
    }
};
