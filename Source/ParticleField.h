#pragma once

#include "ParticleAudio.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// The particle picture of the Ambient view. The grains are simulated and everything is drawn on the graphics
// card (Metal), the liquid of the third form is simulated on the processor (FerroFluid.h) in the thread of the
// caller. The result comes back as a plain picture that the view paints like any other image. No JUCE in here, so it renders
// without a window and can be tested as a picture. One object belongs to one thread (the one that paints):
// only the setup runs on a thread of its own, and nothing is called back from the system.
namespace particle
{
enum class Form { ember = 0, stream = 1, ferro = 2 };      // stream is the veil: a folded sheet of threads
constexpr int numForms = 3;
/** The colours of the picture. 0 follows the form (embers glow like a tube, the veil and the pane of the
    liquid show dusk), 1 to 4 are tube, dusk, aurora and silver for every form. */
constexpr int numColours = 5;

/** Everything one picture needs. */
struct Frame
{
    Form form = Form::ember;
    int colour = 0;                 // 0 .. numColours - 1
    double seconds = 0.0;           // running time of the picture
    float dt = 1.0f / 60.0f;        // time since the last picture
    Drive drive;                    // what the picture hears
    float pointerX = 0.0f, pointerY = 0.0f;     // pointer in the picture, -1 .. 1, y up
    float pointerPull = 0.0f;       // how strongly the pointer stirs, 0 .. 1
    int width = 1280, height = 720; // size of the picture in pixels
    float figure = -1.0f;           // the figure of the veil to hold, 0 .. 5 (sheet, band, ring, shell, calyx, the fraction is the way to the next). Negative: it wanders by itself
};

class Field
{
public:
    explicit Field (int particles = 320000, uint32_t seed = 1, bool waitForSetup = false);
    ~Field();

    /** The graphics card is set up and nothing went wrong. False while the shaders compile. */
    bool ready() const noexcept;
    /** Something went wrong, at setup or later: this object draws nothing any more. A new one may. */
    bool failed() const noexcept;
    /** The machine has no graphics card that speaks Metal (the only failure a test may skip). */
    bool unavailable() const noexcept;
    std::string failure() const;
    /** For tests of the way back to the gallery picture. */
    void injectFailure (const char* what);

    /** Starts the next picture and does not wait for the graphics card (in the third form the liquid is moved on
        first, here in the thread of the caller). False if the last one is still on its way or nothing is ready.
        A finished picture that nobody took is dropped. */
    bool submit (const Frame&);

    /** Renders warmUp pictures before this one and waits for the result (preview and tests). */
    bool renderNow (const Frame&, int warmUp);

    /** The newest finished picture, BGRA with 8 bits each, opaque. False if there is none newer than the last call. */
    bool take (std::vector<uint8_t>& pixels, int& width, int& height);

    /** Time the graphics card spent on the last picture, in milliseconds. */
    double lastGpuMs() const noexcept;
    int particleCount() const noexcept;

private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};
}
