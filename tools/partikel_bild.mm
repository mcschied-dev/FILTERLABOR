// Renders the particle picture of the Ambient view to a PNG file, outside the plugin and without a window.
// For looking at a form with a given sound, and for measuring the time the graphics card needs.
//   cmake --build build --target partikel_bild
//   ./build/partikel_bild bild.png ember 0.7 0.6 0.4 0.3 0.0
// Arguments: file, form (ember, stream, ferro), level, bass, mid, high, flux, then optional width, height,
// pictures before the one that is saved, particles, pictures per second. FL_COLOUR=0 .. 4 before the call
// chooses the colours (0 follows the form, then tube, dusk, aurora, silver).
// FL_FILM=rise|arms|kick before the call plays twelve seconds of changing sound instead and saves a picture
// every half second as file-00.png, file-01.png and so on: silence, sound and silence again (rise), the weight
// moving through the ranges (arms), a beat every second (kick).
#include "../Source/ParticleField.h"

#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static bool writePng (const char* path, const std::vector<uint8_t>& bgra, int width, int height)
{
    CGColorSpaceRef space = CGColorSpaceCreateWithName (kCGColorSpaceSRGB);
    CGDataProviderRef provider = CGDataProviderCreateWithData (nullptr, bgra.data(), bgra.size(), nullptr);
    CGImageRef image = CGImageCreate ((size_t) width, (size_t) height, 8, 32, (size_t) width * 4, space,
                                      (CGBitmapInfo) kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little,
                                      provider, nullptr, false, kCGRenderingIntentDefault);
    NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
    CGImageDestinationRef destination = CGImageDestinationCreateWithURL ((__bridge CFURLRef) url, CFSTR ("public.png"), 1, nullptr);
    bool ok = false;
    if (destination != nullptr)
    {
        CGImageDestinationAddImage (destination, image, nullptr);
        ok = CGImageDestinationFinalize (destination);
        CFRelease (destination);
    }
    CGImageRelease (image);
    CGDataProviderRelease (provider);
    CGColorSpaceRelease (space);
    return ok;
}

int main (int argc, char** argv)
{
    @autoreleasepool
    {
        if (argc < 8)
        {
            std::fprintf (stderr, "usage: %s file.png ember|stream|ferro level bass mid high flux [width height warmup particles fps]\n", argv[0]);
            return 2;
        }
        const auto number = [&] (int i, double fallback) { return argc > i ? std::atof (argv[i]) : fallback; };
        particle::Frame frame;
        frame.form = std::strcmp (argv[2], "ferro") == 0 ? particle::Form::ferro
                   : std::strcmp (argv[2], "stream") == 0 ? particle::Form::stream : particle::Form::ember;
        if (const char* colour = std::getenv ("FL_COLOUR")) frame.colour = std::atoi (colour);
        // The veil, held for a look: FL_PARTICLE_FIGURE=0 .. 5 (a place in the old round), FL_PARTICLE_PAIR=from:to:way
        // (a place between two figures, 0 cloth, 1 band, 2 ring, 3 shell, 4 calyx), FL_VEIL_APART, FL_VEIL_SWARM and
        // FL_VEIL_NEAR (0 .. 1: threads let go, the net as a cloud, the camera close to a fold).
        if (const char* v = std::getenv ("FL_PARTICLE_FIGURE")) frame.figure = (float) std::atof (v);
        if (const char* v = std::getenv ("FL_PARTICLE_PAIR")) std::sscanf (v, "%d:%d:%f", &frame.pairFrom, &frame.pairTo, &frame.pairMix);
        if (const char* v = std::getenv ("FL_VEIL_APART")) frame.apart = (float) std::atof (v);
        if (const char* v = std::getenv ("FL_VEIL_SWARM")) frame.swarm = (float) std::atof (v);
        if (const char* v = std::getenv ("FL_VEIL_NEAR")) frame.nearness = (float) std::atof (v);
        if (const char* v = std::getenv ("FL_VEIL_OPENING")) frame.opening = (float) std::atof (v);     // an opening between two folds, 0 .. 1
        if (const char* v = std::getenv ("FL_VEIL_STRANDS")) frame.strands = (float) std::atof (v);     // threads that span out, 0 .. 1
        auto& d = frame.drive;
        d.level = (float) number (3, 0.6);
        d.bass = (float) number (4, 0.5);
        d.mid = (float) number (5, 0.4);
        d.high = (float) number (6, 0.3);
        d.flux = (float) number (7, 0.0);
        d.motion = 0.3f;
        d.width = 0.3f;
        if (const char* v = std::getenv ("FL_VEIL_WIDTH")) d.width = (float) std::atof (v);      // stereo width, 0 .. 1
        d.centroid = 0.4f;
        // a plausible spectrum from the three ranges: the bands between follow them
        for (int b = 0; b < particle::numBands; ++b)
        {
            const float x = (float) b / (float) (particle::numBands - 1);
            const float shape = d.bass * std::exp (-x * x * 30.0f) + d.mid * std::exp (-(x - 0.45f) * (x - 0.45f) * 22.0f)
                              + d.high * std::exp (-(x - 0.85f) * (x - 0.85f) * 26.0f);
            d.bands[(size_t) b] = std::min (1.0f, shape * (0.75f + 0.25f * std::sin ((float) b * 1.9f)));
        }
        frame.width = (int) number (8, 1600);
        frame.height = (int) number (9, 900);
        const int warmUp = (int) number (10, 420);
        const int particles = (int) number (11, 320000);
        const double fps = number (12, 60.0);
        frame.dt = (float) (1.0 / fps);
        frame.seconds = 40.0;

        particle::Field field (particles, 1, true);
        if (! field.ready())
        {
            std::fprintf (stderr, "no picture: %s\n", field.failure().c_str());
            return 1;
        }
        if (const char* film = std::getenv ("FL_FILM"))
        {
            const particle::Drive loud = frame.drive;
            const int perShot = std::max (1, (int) std::lround (fps * 0.5));
            for (int shot = 0; shot < 24; ++shot)
            {
                for (int i = 0; i < perShot; ++i)
                {
                    const float t = ((float) (shot * perShot + i)) / (float) fps;
                    auto& now = frame.drive;
                    now = loud;
                    if (std::strcmp (film, "rise") == 0)
                    {
                        const float on = (t >= 2.0f && t < 8.0f) ? 1.0f : 0.0f;
                        now.level *= on;  now.bass *= on;  now.mid *= on;  now.high *= on;
                        for (auto& b : now.bands) b *= on;
                    }
                    else if (std::strcmp (film, "arms") == 0)
                    {
                        const int part = std::min (2, (int) (t / 4.0f));
                        for (int b = 6; b < particle::numBands; ++b)
                            now.bands[(size_t) b] = ((b - 6) / 6 == part) ? 0.95f : 0.08f;
                    }
                    else
                    {
                        const float beat = t - std::floor (t);
                        now.flux = beat < 0.06f ? 0.9f : 0.0f;
                        now.event = beat < 0.06f ? 1.0f : 0.0f;
                    }
                    frame.seconds += frame.dt;
                    if (! field.renderNow (frame, 0)) { std::fprintf (stderr, "rendering failed\n"); return 1; }
                }
                std::vector<uint8_t> shotPixels;
                int sw = 0, sh = 0;
                char name[1024];
                std::string base (argv[1]);
                if (base.size() > 4 && base.compare (base.size() - 4, 4, ".png") == 0) base.resize (base.size() - 4);
                std::snprintf (name, sizeof (name), "%s-%02d.png", base.c_str(), shot);
                if (! field.take (shotPixels, sw, sh) || ! writePng (name, shotPixels, sw, sh)) { std::fprintf (stderr, "could not write %s\n", name); return 1; }
            }
            std::printf ("%s: 24 pictures, one every half second\n", film);
            return 0;
        }
        if (! field.renderNow (frame, warmUp)) { std::fprintf (stderr, "rendering failed\n"); return 1; }

        // the time of the graphics card for one picture, median of 60
        std::vector<double> times;
        for (int i = 0; i < 60; ++i)
        {
            frame.seconds += frame.dt;
            if (! field.renderNow (frame, 0)) return 1;
            times.push_back (field.lastGpuMs());
        }
        std::sort (times.begin(), times.end());

        std::vector<uint8_t> pixels;
        int w = 0, h = 0;
        if (! field.take (pixels, w, h) || ! writePng (argv[1], pixels, w, h)) { std::fprintf (stderr, "could not write %s\n", argv[1]); return 1; }
        double sum = 0.0;
        int bright = 0;
        for (size_t i = 0; i < pixels.size(); i += 4)
        {
            const double luma = (0.114 * pixels[i] + 0.587 * pixels[i + 1] + 0.299 * pixels[i + 2]) / 255.0;
            sum += luma;
            bright += luma > 0.9 ? 1 : 0;
        }
        std::printf ("%s: %d x %d, %d particles, mean brightness %.4f, %.2f %% nearly white, graphics card %.2f ms median, %.2f ms worst\n",
                     argv[1], w, h, field.particleCount(), sum / (double) (w * h), 100.0 * bright / (double) (w * h),
                     times[times.size() / 2], times.back());
    }
    return 0;
}
