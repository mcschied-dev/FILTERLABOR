#pragma once
#include "FoundSounds.h"
#include <memory>

namespace found
{
// Nur der Lader erzeugt und entsorgt Daten. Der Audio-Thread liest jeweils
// einen Ausschnitt und blendet beim Wechsel oder Schließen kurz aus.
class Preview
{
public:
    ~Preview()
    {
        delete incoming.exchange (nullptr);
        delete retired.exchange (nullptr);
        delete current;
    }

    void stop() noexcept { generation.fetch_add (1); }
    int ticket() const noexcept { return generation.load(); }
    bool playing() const noexcept { return running.load() || incoming.load() != nullptr; }
    void collect() { delete retired.exchange (nullptr); }

    void offer (std::unique_ptr<Sample> sample, int request)
    {
        sample->token = request;
        delete retired.exchange (nullptr);
        delete incoming.exchange (sample.release());
    }

    void process (float* left, float* right, int length, double rate) noexcept
    {
        if (current == nullptr)
        {
            if (retired.load() != nullptr) return;
            current = incoming.exchange (nullptr);
            if (! current) return;
            position = 0;
            gain = 0;
        }
        const bool stopNow = current->token != ticket();
        const double step = current->sampleRate / rate;
        const double end = (double) current->left.size() - 1;
        const float delta = (float) (1.0 / (0.025 * rate));
        running.store (! stopNow);
        for (int i = 0; i < length; ++i)
        {
            gain = stopNow ? std::max (0.0f, gain - delta) : std::min (1.0f, gain + delta);
            if (gain <= 0 || position >= end)
            {
                retired.store (current);
                current = nullptr;
                running.store (false);
                break;
            }
            const auto idx = (size_t) position;
            const float fraction = (float) (position - (double) idx);
            auto read = [idx, fraction] (const auto& data) { return data[idx] + fraction * (data[idx + 1] - data[idx]); };
            const float level = current->gain * gain * (float) std::min (1.0, (end - position) / (0.15 * current->sampleRate));
            left[i] += level * read (current->left);
            right[i] += level * read (current->right.empty() ? current->left : current->right);
            position += step;
        }
    }

private:
    std::atomic<Sample*> incoming { nullptr }, retired { nullptr };
    std::atomic<int> generation { 1 };
    std::atomic<bool> running { false };
    Sample* current = nullptr;
    double position = 0;
    float gain = 0;
};
}
