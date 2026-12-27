#include "Broadcast.h"
#include "EncoderProtocol.h"
#include "AmbientData.h"
#include <sys/socket.h>
#include <sys/wait.h>
#include <spawn.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <poll.h>

using namespace juce;

Broadcast::Broadcast() : Thread ("Broadcast"), frameTime (Time::getMillisecondCounterHiRes()) {}
Broadcast::~Broadcast() { stop(); waitForThreadToExit (-1); }

void Broadcast::ambientFrame (const particle::Frame& frame)
{
    const ScopedLock l (frameLock);
    ambient = frame;
    frameTime = Time::getMillisecondCounterHiRes();
}

particle::Frame Broadcast::particleFrame (int colour) const
{
    const ScopedLock l (frameLock);
    auto frame = ambient;
    const auto age = jmax (0., (Time::getMillisecondCounterHiRes() - frameTime) * .001);
    frame.form = particle::Form::stream;
    frame.seconds += age;
    // Each video renderer advances its own clock. Capture acknowledgements
    // belong to the interactive Ambient field, not the last stored UI frame.
    frame.elapsed = -1.f;
    frame.captured = false;
    if (colour) frame.colour = colour;
    // Let gestures and transient effects fade even when the editor is hidden.
    frame.pointerPull *= (float) std::exp (-age / 1.4);
    frame.drive.event *= (float) std::exp (-age / .25);
    frame.drive.heat *= (float) std::exp (-age / .9);
    return frame;
}

File Broadcast::helper()
{
    auto bin = File::getSpecialLocation (File::currentExecutableFile);
    auto bundled = bin.getParentDirectory().getSiblingFile ("Helpers").getChildFile ("FilterlaborEncoder");
    return bundled.existsAsFile() ? bundled : bin.getSiblingFile ("FilterlaborEncoder");
}

bool Broadcast::Settings::valid() const
{
    return encoder::validVideo (height, kbps)
        && isPositiveAndBelow (particleColour, particle::numColours)
        && isPositiveAndBelow (art, AmbientData::namedResourceListSize)
        && (picture.isEmpty() || (File::isAbsolutePath (picture) && File (picture).hasFileExtension ("png;jpeg;jpg")));
}

Image Broadcast::image (const Settings& v)
{
    if (! v.valid()) return {};
    if (v.picture.isNotEmpty())
    {
        const File f (v.picture);
        if (! f.existsAsFile() || f.getSize() > 48 * 1024 * 1024) return {};
        return ImageFileFormat::loadFrom (f);
    }
    int bytes = 0;
    const auto* source = AmbientData::getNamedResource (AmbientData::namedResourceList[v.art], bytes);
    return ImageCache::getFromMemory (source, bytes);
}

bool Broadcast::artwork (const Settings& v, std::vector<uint8_t>& background)
{
    auto still = image (v);
    if (! still.isValid()) return false;
    const int h = v.height, w = h * 16 / 9;
    Image frame (Image::ARGB, w, h, true, SoftwareImageType());
    {
        Graphics g (frame);
        g.fillAll (Colours::black);
        g.setImageResamplingQuality (Graphics::highResamplingQuality);
        g.drawImageWithin (still, 0, 0, w, h, RectanglePlacement::fillDestination);
    }
    background.resize ((size_t) (w * h * 4));
    Image::BitmapData data (frame, Image::BitmapData::readOnly);
    for (int y = 0; y < h; ++y) std::memcpy (background.data() + y * w * 4, data.getLinePointer (y), (size_t) w * 4);
    return true;
}

Result Broadcast::start (const Settings& v, double rate, const String& key, const File& recording)
{
    if (running() || writing) return Result::fail ("Encoder busy.");
    const auto encoderFile = helper();
    if (! encoderFile.existsAsFile()) return Result::fail ("Encoder unavailable. Build with FFmpeg libraries.");
    // Distributed helpers may depend on separately installed shared libraries.
    // Report missing dependencies before launching dyld or opening a stream.
    const auto manifest = encoderFile.getParentDirectory().getSiblingFile ("Resources").getChildFile ("FilterlaborEncoder-libraries.txt");
    if (manifest.existsAsFile())
        for (auto& path : StringArray::fromLines (manifest.loadFileAsString()))
            if (path.isNotEmpty() && (! File::isAbsolutePath (path) || ! File (path).existsAsFile()))
                return Result::fail ("Video encoder requires compatible Homebrew FFmpeg libraries. See ReadMe.");
    if (! v.valid() || rate < 22050 || rate > 192000) return Result::fail ("Check audio device and video settings.");
    const bool publish = recording == File();
    if (publish && (key.length() < 8 || key.length() > 192 || ! key.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")))
        return Result::fail ("Enter the YouTube stream key only.");
    if (! publish && (key.isNotEmpty() || ! recording.hasFileExtension ("mp4") || recording.exists() || recording.isSymbolicLink()
                      || recording.getFullPathName().getNumBytesAsUTF8() >= 4096 || recording.getParentDirectory().createDirectory().failed()))
        return Result::fail ("Choose a new MP4 file.");
    if (v.particles)
        particleStart = particleFrame (v.particleColour).seconds;
    else if (! artwork (v, background)) return Result::fail ("Picture unavailable.");
    options = v;
    sampleRate = roundToInt (rate);
    output = recording;
    secret = key;
    streaming = publish;
    elapsed = dropped = 0;
    audio.resize (2 * capacity);
    queue.reset();
    state = 1;
    accepting = true;
    if (startThread()) return Result::ok();
    accepting = false;
    state = -1;
    secret.clear();
    return Result::fail ("Cannot start encoder.");
}

void Broadcast::stop()
{
    accepting = false;
    if (running()) { signalThreadShouldExit(); notify(); }
}

void Broadcast::push (const AudioBuffer<float>& b, double rate) noexcept
{
    if (! accepting.load()) return;
    writing = true;
    if (accepting.load())
    {
        if (roundToInt (rate) != sampleRate) { state = -3; accepting = false; }
        else
        {
            int n = 0;
            auto free = queue.write (b.getNumSamples());
            auto* l = b.getReadPointer (0);
            auto* r = b.getReadPointer (1);
            free.forEach ([&] (int i) { audio[2 * i] = l[n]; audio[2 * i + 1] = r[n++]; });
            if (n != b.getNumSamples()) { dropped += b.getNumSamples() - n; state = -2; accepting = false; }
        }
    }
    writing = false;
}

String Broadcast::status() const
{
    switch (state.load())
    {
        case -3: return "Audio device changed";
        case -2: return "Encoder overloaded";
        case -4: return "Particle renderer failed. Check Metal.";
        case -1: return "Encoder failed. Check FFmpeg, disk or YouTube.";
        case 1: return "Connecting";
        case 2: return (streaming ? "YouTube / " : "MP4 / ") + String (seconds()) + " s";
        case 3: return "Finishing";
        case 4: return streaming ? "Disconnected" : "Saved / " + output.getFileName();
        default: return "Offline";
    }
}

String Broadcast::indicator() const
{
    if (state == 1) return "START";
    if (state != 2) return "STOP";
    return streaming ? "LIVE" : "REC";
}

void Broadcast::run()
{
    int fd[2] { -1, -1 };
    pid_t pid = -1;
    bool ok = ::socketpair (AF_UNIX, SOCK_STREAM, 0, fd) == 0;
    if (ok)
    {
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init (&actions);
        posix_spawn_file_actions_adddup2 (&actions, fd[1], STDIN_FILENO);
        posix_spawn_file_actions_adddup2 (&actions, fd[1], STDOUT_FILENO);
        posix_spawn_file_actions_addopen (&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
        posix_spawnattr_t attrs;
        posix_spawnattr_init (&attrs);
        posix_spawnattr_setflags (&attrs, POSIX_SPAWN_CLOEXEC_DEFAULT);
        auto path = helper().getFullPathName().toStdString();
        char* argv[] { path.data(), nullptr };
        char* env[] { nullptr };
        ok = posix_spawn (&pid, path.c_str(), &actions, &attrs, argv, env) == 0;
        posix_spawnattr_destroy (&attrs);
        posix_spawn_file_actions_destroy (&actions);
        ::close (fd[1]);
        const int one = 1;
        ok = ok && setsockopt (fd[0], SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof (one)) == 0
            && fcntl (fd[0], F_SETFL, O_NONBLOCK) == 0;
    }
    auto sendBlock = [&] (const void* block, size_t count)
    {
        auto* p = (const char*) block;
        const double deadline = Time::getMillisecondCounterHiRes() + 12000;
        while (count)
        {
            auto n = ::send (fd[0], p, count, 0);
            if (n < 0 && (errno == EAGAIN || errno == EINTR))
            {
                if (Time::getMillisecondCounterHiRes() > deadline - (threadShouldExit() ? 9500 : 0)) return false;
                pollfd f { fd[0], POLLOUT, 0 };
                ::poll (&f, 1, 20);
                continue;
            }
            if (n <= 0) return false;
            p += n;
            count -= (size_t) n;
        }
        return true;
    };
    encoder::Header h;
    h.rate = sampleRate;
    h.height = options.height;
    h.kbps = options.kbps;
    h.animate = options.particles ? encoder::particles : options.animate ? encoder::orbit : encoder::still;
    h.youtube = streaming;
    (streaming ? secret : output.getFullPathName()).copyToUTF8 (h.destination, sizeof (h.destination));
    secret.clear();
    ok = ok && sendBlock (&h, sizeof (h)) && (options.particles ? sendBlock (&particleStart, sizeof (particleStart))
                                                               : sendBlock (background.data(), background.size()));
    std::memset (h.destination, 0, sizeof (h.destination));
    background.clear();
    auto last = Time::getMillisecondCounterHiRes();
    while (ok && (accepting || queue.getNumReady() > 0))
    {
        char progress[64];
        auto size = ::recv (fd[0], progress, sizeof (progress), 0);
        if (size == 0) { ok = false; break; }
        if (size > 0)
        {
            for (int i = 0; i < size; ++i) if (progress[i] == '+') ++elapsed;
            if (state > 0) state = 2;
            last = Time::getMillisecondCounterHiRes();
        }
        if (Time::getMillisecondCounterHiRes() - last > 20000) { ok = false; break; }
        auto read = queue.read (options.particles ? encoder::blockFrames : 8192);
        if (! read.blockSize1) { wait (4); continue; }
        if (options.particles)
        {
            const auto f = particleFrame (options.particleColour);
            encoder::ParticleBlock block { read.blockSize1 + read.blockSize2, f.colour, f.pointerX, f.pointerY,
                                            f.pointerPull, f.drive.event, f.drive.heat, f.padX, f.padY, f.padKnown ? 1 : 0 };
            ok = sendBlock (&block, sizeof (block));
        }
        ok = ok && sendBlock (audio.data() + 2 * read.startIndex1, read.blockSize1 * 2 * sizeof (float));
        if (ok && read.blockSize2)
            ok = sendBlock (audio.data() + 2 * read.startIndex2, read.blockSize2 * 2 * sizeof (float));
    }
    accepting = false;
    if (state > 0) state = 3;
    if (fd[0] >= 0) ::shutdown (fd[0], SHUT_WR);
    if (pid > 0)
    {
        int exitStatus = 0;
        const auto limit = Time::getMillisecondCounterHiRes() + (ok ? 6000 : 1000);
        for (;;)
        {
            auto ended = waitpid (pid, &exitStatus, WNOHANG);
            if (ended == pid)
            {
                if (WIFEXITED (exitStatus) && WEXITSTATUS (exitStatus) == encoder::particleError) state = -4;
                ok = ok && WIFEXITED (exitStatus) && WEXITSTATUS (exitStatus) == 0;
                break;
            }
            if (ended < 0 && errno != EINTR) { ok = false; break; }
            if (Time::getMillisecondCounterHiRes() > limit)
            {
                ::kill (pid, SIGKILL);
                waitpid (pid, &exitStatus, 0);
                ok = false;
                break;
            }
            Thread::sleep (20);
        }
    }
    if (fd[0] >= 0) ::close (fd[0]);
    if (state > 0) state = ok ? 4 : -1;
}
