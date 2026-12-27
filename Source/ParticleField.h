#pragma once

#include "ParticleAudio.h"
#include "VeilConductor.h"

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
    float dt = 1.0f / 60.0f;        // time since the last picture, for the grains: at most a tenth of a second counts
    // The time that has really passed since the last picture, if it is longer than dt (a slow host, a busy
    // graphics card): the veil decides by it, so that a rest of twenty seconds stays twenty seconds with five
    // pictures a second as well. At most one second counts, negative: the same as dt.
    float elapsed = -1.0f;
    Drive drive;                    // what the picture hears
    float pointerX = 0.0f, pointerY = 0.0f;     // pointer in the picture, -1 .. 1, y up
    float pointerPull = 0.0f;       // how strongly the pointer stirs, 0 .. 1
    int width = 1280, height = 720; // size of the picture in pixels
    float figure = -1.0f;           // the figure of the veil to hold, 0 .. 5 (sheet, band, ring, shell, calyx, the fraction is the way to the next). Negative: the sound decides
    // What the veil is told from outside. A live capture that has just succeeded is shown once: the caller sets
    // the mark in every picture until the conductor has answered it (capturesHeard has grown; before that: crystalsEver has grown or crystalNow
    // says so). The pad is the first pad of the filter,
    // 0 .. 1 on both axes: a slow pull on it leads a fold through the net.
    bool captured = false;
    bool padKnown = false;
    float padX = 0.5f, padY = 0.5f;
    // For tests and previews of the veil, negative leaves the decision to the net: a place on the way between
    // two figures, how far the threads have let go, the net as a cloud, how near the camera is, how far an
    // opening between two folds is open, how far threads span out of the outline.
    int pairFrom = -1, pairTo = -1;
    float pairMix = 0.0f;
    float apart = -1.0f, swarm = -1.0f, nearness = -1.0f;
    float opening = -1.0f, strands = -1.0f;
    bool nativeVideo = false;       // full UHD textures for the encoder and Syphon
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
    /** What decides the long course of the veil: its figure, its changes and why, the camera. For tools and tests. */
    const veil::Conductor& conductor() const noexcept;

private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};
}
