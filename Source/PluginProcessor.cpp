#include "PluginProcessor.h"
#include "PluginEditor.h"

using Float  = juce::AudioParameterFloat;
using Choice = juce::AudioParameterChoice;
using Group  = juce::AudioProcessorParameterGroup;
using Range  = juce::NormalisableRange<float>;

static juce::ParameterID pid (const char* id)   { return { id, 1 }; }

static Range skewed (float lo, float hi, float centre)
{
    Range r (lo, hi);
    r.setSkewForCentre (centre);
    return r;
}

/** Text des Hosts fuer Schwinden und Glanz: unter null steht dort, wem der Regler folgt, sonst Prozent. */
static juce::AudioParameterFloatAttributes followText (const char* leader)
{
    const juce::String text = juce::String ("follows ") + leader;
    return juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction ([text] (float v, int) { return drone::isFollowing (v) ? text : juce::String (juce::roundToInt (100.0f * juce::jmax (0.0f, v))) + " %"; })
        .withValueFromStringFunction ([] (const juce::String& s) { return s.trim().startsWithIgnoreCase ("f") ? drone::follows : 0.01f * s.getFloatValue(); });
}

juce::AudioProcessorValueTreeState::ParameterLayout FilterlaborProcessor::createLayout (bool effectVersion)
{
    const juce::StringArray waves { "Saw", "Square", "Triangle", "Sine" };
    const auto timeRange = skewed (0.001f, 8.0f, 0.4f);

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<Group> ("osc", "Oscillators", "|",
        std::make_unique<Choice> (pid ("osc1Wave"), "Osc 1 Wave", waves, 0),
        std::make_unique<Choice> (pid ("osc2Wave"), "Osc 2 Wave", waves, 0),
        std::make_unique<Float>  (pid ("osc2Semi"), "Osc 2 Semitones", Range (-24.0f, 24.0f, 1.0f), 0.0f),
        std::make_unique<Float>  (pid ("osc2Detune"), "Osc 2 Detune (cent)", Range (-50.0f, 50.0f), 7.0f),
        std::make_unique<Float>  (pid ("oscMix"), "Osc Mix", Range (0.0f, 1.0f), 0.5f),
        std::make_unique<Float>  (pid ("subLevel"), "Sub Level", Range (0.0f, 1.0f), 0.0f),
        std::make_unique<Float>  (pid ("noiseLevel"), "Noise Level", Range (0.0f, 1.0f), 0.0f)));

    layout.add (std::make_unique<Group> ("filter", "Ladder Filter", "|",
        std::make_unique<Float>  (pid ("cutoff"), "Cutoff (Hz)", skewed (20.0f, 20000.0f, 1000.0f), 1200.0f),
        std::make_unique<Float>  (pid ("resonance"), "Resonance", Range (0.0f, 1.0f), 0.3f),
        std::make_unique<Float>  (pid ("drive"), "Drive (dB)", Range (-12.0f, 30.0f), 0.0f),
        std::make_unique<Choice> (pid ("slope"), "Slope", juce::StringArray { "6 dB", "12 dB", "18 dB", "24 dB" }, 3),
        std::make_unique<Float>  (pid ("bassComp"), "Bass Compensation", Range (0.0f, 1.0f), 0.5f),
        std::make_unique<Float>  (pid ("keyTrack"), "Key Tracking", Range (0.0f, 1.0f), 0.5f),
        std::make_unique<Choice> (pid ("solver"), "Solver", juce::StringArray { "Fast (1 pass)", "Fine (2 passes)", "Precise (3 passes)" }, 1)));

    layout.add (std::make_unique<Group> ("fenv", "Filter Envelope", "|",
        std::make_unique<Float> (pid ("envAmount"), "Env Amount (oct)", Range (-6.0f, 6.0f), 3.0f),
        std::make_unique<Float> (pid ("fAttack"), "Filter Attack (s)", timeRange, 0.003f),
        std::make_unique<Float> (pid ("fDecay"), "Filter Decay (s)", timeRange, 0.35f),
        std::make_unique<Float> (pid ("fSustain"), "Filter Sustain", Range (0.0f, 1.0f), 0.3f),
        std::make_unique<Float> (pid ("fRelease"), "Filter Release (s)", timeRange, 0.3f)));

    layout.add (std::make_unique<Group> ("aenv", "Amp Envelope", "|",
        std::make_unique<Float> (pid ("aAttack"), "Amp Attack (s)", timeRange, 0.003f),
        std::make_unique<Float> (pid ("aDecay"), "Amp Decay (s)", timeRange, 0.25f),
        std::make_unique<Float> (pid ("aSustain"), "Amp Sustain", Range (0.0f, 1.0f), 0.8f),
        std::make_unique<Float> (pid ("aRelease"), "Amp Release (s)", timeRange, 0.25f)));

    layout.add (std::make_unique<Group> ("lfo", "LFO to Cutoff", "|",
        std::make_unique<Float> (pid ("lfoRate"), "LFO Rate (Hz)", skewed (0.05f, 40.0f, 4.0f), 2.0f),
        std::make_unique<Float> (pid ("lfoDepth"), "LFO Depth (oct)", Range (0.0f, 4.0f), 0.0f)));

    layout.add (std::make_unique<Group> ("fat", "Fat", "|",
        std::make_unique<Float> (pid ("fat"), "Fat", Range (0.0f, 1.0f), 0.0f),
        std::make_unique<Float> (pid ("fatColor"), "Fat Color", Range (0.0f, 1.0f), 0.3f)));

    const juce::StringArray sources { "Classic", "Swarm", "Overtones", "Breath", "Choir", "Bowl" };
    juce::StringArray fugueNames { "Off" };
    for (const auto& f : bach::fugues)
        fugueNames.add (f.name);
    fugueNames.add ("Own MIDI File");               // bach::userChoice, immer der letzte Eintrag

    layout.add (std::make_unique<Group> ("drone", "Drone", "|",
        std::make_unique<juce::AudioParameterBool> (pid ("droneOn"), "Drone On", false),
        std::make_unique<Choice> (pid ("droneRoot"), "Drone Root", juce::StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 2),
        std::make_unique<Choice> (pid ("droneOct"), "Drone Octave", juce::StringArray { "1", "2", "3" }, 1),
        std::make_unique<Choice> (pid ("droneMood"), "Drone Mood", juce::StringArray { "Root", "Fifth", "Minor", "Major", "Sus2", "Sus4", "Dark",
                                                                                    "Minor 7", "Major 7", "Dominant 7", "Diminished", "Add 9" }, 1),
        std::make_unique<Choice> (pid ("droneWave"), "Drone Wave", waves, 0),
        std::make_unique<Float>  (pid ("droneMove"), "Drone Movement", Range (0.0f, 1.0f), 0.5f),
        std::make_unique<Float>  (pid ("droneTempo"), "Drone Tempo (x)", skewed (0.1f, 4.0f, 1.0f), 1.0f),
        std::make_unique<Float>  (pid ("droneBeat"), "Drone Beating", skewed (0.0f, 3.0f, 1.0f), 1.0f),
        std::make_unique<Float>  (pid ("droneDrift"), "Drone Drift (cent)", Range (0.0f, 30.0f), 8.0f),
        std::make_unique<Choice> (pid ("droneFugue"), "Drone Bach Fugue", fugueNames, 0),
        std::make_unique<Choice> (pid ("droneFugueMode"), "Drone Fugue Plays", juce::StringArray { "Chords", "Melody", "Both" }, 2),
        std::make_unique<Float>  (pid ("droneFugueCycle"), "Drone Fugue Cycle (s)", skewed (8.0f, 600.0f, 60.0f), 60.0f),
        std::make_unique<Float>  (pid ("droneFilterMove"), "Drone Filter Movement (oct)", Range (0.0f, 3.0f), 1.0f),
        std::make_unique<Float>  (pid ("droneWidth"), "Drone Width", Range (0.0f, 1.0f), 0.7f),
        std::make_unique<Float>  (pid ("droneNoise"), "Drone Noise", Range (0.0f, 1.0f), 0.15f),
        std::make_unique<Float>  (pid ("droneNoiseColor"), "Drone Noise Color (Hz)", skewed (100.0f, 6000.0f, 800.0f), 800.0f),
        std::make_unique<Float>  (pid ("droneBinaural"), "Drone Binaural Beat (Hz)", skewed (0.0f, 40.0f, 8.0f), 0.0f),
        std::make_unique<Float>  (pid ("droneBinauralLevel"), "Drone Binaural Level (dB)", Range (-48.0f, -6.0f), -24.0f),
        std::make_unique<Float>  (pid ("droneLevel"), "Drone Level (dB)", Range (-36.0f, 6.0f), -9.0f),
        std::make_unique<Float>  (pid ("droneL1"), "Drone Layer 1", Range (0.0f, 1.0f), 0.8f),
        std::make_unique<Float>  (pid ("droneL2"), "Drone Layer 2", Range (0.0f, 1.0f), 0.7f),
        std::make_unique<Float>  (pid ("droneL3"), "Drone Layer 3", Range (0.0f, 1.0f), 0.5f),
        std::make_unique<Float>  (pid ("droneL4"), "Drone Layer 4", Range (0.0f, 1.0f), 0.35f),
        std::make_unique<Float>  (pid ("droneL5"), "Drone Layer 5", Range (0.0f, 1.0f), 0.2f),
        std::make_unique<Choice> (pid ("droneSrc1"), "Drone Source 1", sources, 0),
        std::make_unique<Choice> (pid ("droneSrc2"), "Drone Source 2", sources, 0),
        std::make_unique<Choice> (pid ("droneSrc3"), "Drone Source 3", sources, 0),
        std::make_unique<Choice> (pid ("droneSrc4"), "Drone Source 4", sources, 0),
        std::make_unique<Choice> (pid ("droneSrc5"), "Drone Source 5", sources, 0),
        // leichter und luftiger: neue Parameter statt weiterer Eintraege in Oktave oder Stimmung, damit alte Automationen gelten
        std::make_unique<Choice> (pid ("droneLift"), "Drone Upper Layers (oct)", juce::StringArray { "0", "+1", "+2" }, 0),
        std::make_unique<Float>  (pid ("droneSmooth"), "Drone Smoothness", Range (0.0f, 1.0f), 0.0f),
        std::make_unique<Float>  (pid ("droneAir"), "Drone Air", Range (0.0f, 1.0f), 0.0f)));

    layout.add (std::make_unique<Group> ("reverb", "Reverb", "|",
        std::make_unique<Float>  (pid ("revMix"), "Reverb Mix", Range (0.0f, 1.0f), 0.0f),
        std::make_unique<Choice> (pid ("revMode"), "Reverb Mode", juce::StringArray { "Room", "Hall", "Plate", "Wide" }, 1),
        std::make_unique<Float>  (pid ("revDecay"), "Reverb Decay (s)", skewed (0.3f, 60.0f, 6.0f), 6.0f),
        std::make_unique<Float>  (pid ("revSize"), "Reverb Size", Range (0.3f, 2.5f), 1.0f),
        std::make_unique<Float>  (pid ("revPreDelay"), "Reverb Pre-Delay (ms)", Range (0.0f, 250.0f), 20.0f),
        std::make_unique<Float>  (pid ("revDiffusion"), "Reverb Diffusion", Range (0.0f, 1.0f), 0.8f),
        std::make_unique<Float>  (pid ("revDamp"), "Reverb High Damping (Hz)", skewed (500.0f, 20000.0f, 5000.0f), 6000.0f),
        std::make_unique<Float>  (pid ("revLowCut"), "Reverb Low Damping (Hz)", skewed (20.0f, 1000.0f, 150.0f), 80.0f),
        std::make_unique<Float>  (pid ("revMod"), "Reverb Modulation", Range (0.0f, 1.0f), 0.3f),
        std::make_unique<Float>  (pid ("revWidth"), "Reverb Width", Range (0.0f, 1.0f), 1.0f),
        std::make_unique<Float>  (pid ("revShimmer"), "Reverb Shimmer", Range (0.0f, 1.0f), 0.0f),
        std::make_unique<Choice> (pid ("revPitch"), "Reverb Shimmer Interval", juce::StringArray { "+12", "+7", "+19", "-12" }, 0),
        std::make_unique<juce::AudioParameterBool> (pid ("revFreeze"), "Reverb Freeze", false)));

    auto foundGroup = std::make_unique<Group> ("found", "Found Sounds", "|",
        std::make_unique<juce::AudioParameterBool> (pid ("foundOn"), "Found Sounds On", false),
        std::make_unique<Float> (pid ("foundLevel"), "Found Sounds Level (dB)", Range (-36.0f, 12.0f), 0.0f),
        std::make_unique<Float> (pid ("foundDensity"), "Found Sounds Density", Range (0.0f, 1.0f), 0.6f),
        std::make_unique<Float> (pid ("foundTone"), "Found Sounds Tone (Hz)", skewed (300.0f, 20000.0f, 3000.0f), 8000.0f),
        std::make_unique<Float> (pid ("foundReverb"), "Found Sounds Reverb", Range (0.0f, 1.0f), 0.35f));
    for (int c = 0; c < found::numCategories; ++c)
        foundGroup->addChild (std::make_unique<juce::AudioParameterBool> (pid (("foundCat" + juce::String (c + 1)).toRawUTF8()),
                                                                           juce::String ("Found: ") + found::categories[c].label, true));
    layout.add (std::move (foundGroup));

    // Equalizer: vier Baender, Grundeinstellung ohne Wirkung (alle Gains 0)
    auto eqGroup = std::make_unique<Group> ("eq", "Equalizer", "|",
        std::make_unique<juce::AudioParameterBool> (pid ("eqOn"), "EQ On", false));
    const juce::StringArray eqTypes { "Off", "Low Cut", "Low Shelf", "Bell", "Notch", "Band Pass", "High Shelf", "High Cut" };
    const int   eqType[4] = { Equalizer::lowShelf, Equalizer::bell, Equalizer::bell, Equalizer::highShelf };
    const float eqFreq[4] = { 120.0f, 500.0f, 3000.0f, 8000.0f };
    const float eqQ[4]    = { 0.71f, 1.0f, 1.0f, 0.71f };
    for (int b = 0; b < 4; ++b)
    {
        const juce::String n (b + 1);
        eqGroup->addChild (std::make_unique<Choice> (pid (("eq" + n + "Type").toRawUTF8()), "EQ " + n + " Type", eqTypes, eqType[b]));
        eqGroup->addChild (std::make_unique<Float> (pid (("eq" + n + "Freq").toRawUTF8()), "EQ " + n + " Frequency (Hz)", skewed (20.0f, 20000.0f, 1000.0f), eqFreq[b]));
        eqGroup->addChild (std::make_unique<Float> (pid (("eq" + n + "Gain").toRawUTF8()), "EQ " + n + " Gain (dB)", Range (-18.0f, 18.0f), 0.0f));
        eqGroup->addChild (std::make_unique<Float> (pid (("eq" + n + "Q").toRawUTF8()), "EQ " + n + " Q", skewed (0.2f, 10.0f, 1.0f), eqQ[b]));
    }
    layout.add (std::move (eqGroup));

    layout.add (std::make_unique<Group> ("out", "Output", "|",
        std::make_unique<Float> (pid ("gain"), "Gain (dB)", Range (-36.0f, 12.0f), effectVersion ? 0.0f : -6.0f)));     // als Effekt neutral

    // Eingang der Effekt-Fassung. Die Instrument-Fassung hat dieselben Parameter (ohne Wirkung), damit der Zustand
    // zwischen beiden austauschbar bleibt.
    layout.add (std::make_unique<Group> ("input", "Input", "|",
        std::make_unique<juce::AudioParameterBool> (pid ("inputOn"), "Input On", true),
        std::make_unique<Float> (pid ("inputLevel"), "Input Level (dB)", Range (-24.0f, 24.0f), 0.0f)));

    // Umbauten an den Klangerzeugern (14.12.2026), ans Ende gehaengt. Grundstellung: alles wie bisher.
    // Schwinden und Glanz haben am unteren Ende den Zustand "folgt" (drone::follows): so gelten alte Projekte und
    // Automationen von Schwebung und Luft weiter.
    layout.add (std::make_unique<Group> ("shape", "Sound Shaping", "|",
        std::make_unique<Float> (pid ("saturation"), "Ladder Saturation", Range (0.0f, 1.0f), 1.0f),
        std::make_unique<Float> (pid ("droneThin"), "Drone Untangle", Range (0.0f, 1.0f), 0.0f),
        std::make_unique<Float> (pid ("droneDetune"), "Drone Partial Detune", Range (0.0f, 1.0f), 1.0f),
        std::make_unique<Float> (pid ("droneFade"), "Drone Fading (below 0: follows Beating)", Range (drone::follows, 3.0f), drone::follows, followText ("Beating")),
        std::make_unique<Float> (pid ("droneAirLines"), "Drone Air Lines (below 0: follows Air)", Range (drone::follows, 1.0f), drone::follows, followText ("Air"))));

    layout.add (std::make_unique<Group> ("ensemble", "Drone Ensemble", "|",
        std::make_unique<Choice> (pid ("droneEnsemble"), "Drone Mode", juce::StringArray { "Base", "Ensemble" }, 0),
        std::make_unique<Float> (pid ("droneDensity"), "Ensemble Density", Range (0.0f, 1.0f), 0.62f),
        std::make_unique<Float> (pid ("droneChange"), "Ensemble Change (s)", skewed (8.0f, 180.0f, 32.0f), 32.0f),
        std::make_unique<Choice> (pid ("droneHold"), "Ensemble Motion", juce::StringArray { "Flow", "Hold" }, 0)));

    auto tracks = std::make_unique<Group> ("sampleMixer", "Sample Mixer", "|",
        std::make_unique<Choice> (pid ("foundLink"), "Sample Playback", juce::StringArray { "Free", "Follow drone (CC0)" }, 0));
    for (int i = 0; i < 3; ++i)
    {
        const auto& ids = stripIds[i];
        const auto label = "Sample " + juce::String (i + 1);
        tracks->addChild (std::make_unique<Float> (pid (ids[0]), label + " Level (dB)", Range (-60.0f, 6.0f), 0.0f));
        tracks->addChild (std::make_unique<Float> (pid (ids[1]), label + " HP (Hz)", skewed (0, 1800, 150), 0.0f));
        tracks->addChild (std::make_unique<Float> (pid (ids[2]), label + " LP (Hz)", skewed (200, 20000, 3800), 20000.0f));
        tracks->addChild (std::make_unique<Float> (pid (ids[3]), label + " Send", Range (0.0f, 1.0f), 1.0f));
        tracks->addChild (std::make_unique<Float> (pid (ids[4]), label + " Variation", Range (0.0f, 1.0f), 0.0f));
    }
    layout.add (std::move (tracks));
    return layout;
}

FilterlaborProcessor::FilterlaborProcessor (bool effectVersion)
    : AudioProcessor (effectVersion ? BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                    : BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout (effectVersion)),
      effect (effectVersion)
{
    synth.addSound (new LabSound());
    for (int i = 0; i < numVoices; ++i)
        synth.addVoice (new LabVoice (voiceParams));
    synth.setMinimumRenderingSubdivisionSize (4, true);      // MIDI auf ein Sample genau (4 Samples im hohen Takt)
}

double FilterlaborProcessor::getTailLengthSeconds() const
{
    // Der Drone laeuft ohne Tasten weiter, ein gehaltener Hall ebenso: fuer den Host ein Generator ohne Ende.
    // Der Hall zaehlt auch, solange der Nachhall der Fundklaenge noch klingt (ihr Anteil ist vom Hall-Mix unabhaengig).
    const bool reverbOn = value ("revMix") > 0.0f || foundTail.load (std::memory_order_relaxed);
    if (value ("droneOn") > 0.5f || (value ("foundOn") > 0.5f && value ("foundLink") < 0.5f) || (reverbOn && value ("revFreeze") > 0.5f))
        return std::numeric_limits<double>::infinity();

    double tail = (double) juce::jmax (value ("aRelease"), 4.0f);
    if (effect && value ("inputOn") > 0.5f)
    {
        // Effekt: das Filter des Eingangs klingt nach, je mehr Resonanz und je tiefer der Cutoff, desto laenger
        // (langsamster Pol des Ladders). Ab etwa 90 % Resonanz schwingt es von selbst weiter.
        // die groesste Rueckkopplung haengt an der Saettigung: unter rund 78 % schwingt das Filter nie von selbst
        const double k = LadderFilter::maxFeedback ((double) value ("saturation"))
                         * juce::jmin (1.0, (double) value ("resonance") * (1.0 + 0.25 * (double) value ("droneMove")));
        if (k >= 3.9)
            return std::numeric_limits<double>::infinity();
        // tiefster Cutoff, den der Eingang erreichen kann: Filterbewegung, LFO und der Versatz der Kanaele ziehen ihn
        // nach unten, das Filter selbst endet bei 5 Hz (vorher stand hier 20 Hz ohne LFO: bis zum Vierfachen zu kurz)
        const double down = (double) value ("droneFilterMove") + (double) value ("lfoDepth") + 0.06 * (double) value ("droneWidth");
        const double lowest = juce::jmax (5.0, (double) value ("cutoff") * std::exp2 (-down));
        tail = juce::jmax (tail, 6.9 / (6.283185307179586 * lowest * (1.0 - std::pow (k / 4.0, 0.25))));
    }
    return tail + (reverbOn ? 1.5 * (double) value ("revDecay") + 0.5 : 0.0);
}

bool FilterlaborProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    return ! effect || layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
}

void FilterlaborProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    maxBlock = juce::jmax (16, samplesPerBlock);
    scopeFifo.reset();

    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
        (size_t) 2, (size_t) oversamplingStages,
        juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
    oversampling->initProcessing ((size_t) maxBlock);
    // Gemeldet wird nur der Weg nach unten: das Signal entsteht erst im hohen Takt und durchlaeuft das
    // Hochtakten nie. Gemessen sind 2,08 Samples (hin und zurueck waeren es 4,43).
    // Als Effekt laeuft der Eingang hin und zurueck: dann gilt der ganze Weg.
    setLatencySamples (juce::roundToInt ((effect ? 1.0f : 0.5f) * oversampling->getLatencyInSamples()));
    inputScratch.setSize (2, maxBlock << oversamplingStages, false, true, false);
    // Effekt im Bypass: der Eingang kommt um die gemeldete Latenz verzoegert heraus, sonst verrutscht er gegen andere Spuren
    dryDelay = juce::jlimit (1, (int) dryRing[0].size(), getLatencySamples());
    dryScratch.setSize (2, juce::jmax (maxBlock, 4096), false, true, false);
    for (auto& ring : dryRing)
        ring.fill (0.0f);
    dryPos = 0;
    bypassMix = 0.0f;
    resetPending.store (false, std::memory_order_release);
    foundTail.store (false, std::memory_order_relaxed);

    synth.setCurrentPlaybackSampleRate (sampleRate * (double) (1 << oversamplingStages));
    previewVoice.setCurrentPlaybackSampleRate (sampleRate * (double) (1 << oversamplingStages));
    previewVoice.stopNote (0, false);
    fattener.setParams (value ("fat"), value ("fatColor"));
    fattener.prepare (sampleRate * (double) (1 << oversamplingStages));
    drone.prepare (sampleRate * (double) (1 << oversamplingStages));
    reverb.prepare (sampleRate);
    air.prepare (sampleRate);
    foundMixer.prepare (sampleRate);
    foundScratch.setSize (4, maxBlock, false, true, false);
    foundHallSamples = 0;
    equalizer.prepare (sampleRate);
    foundLibrary.start();
    synth.allNotesOff (0, false);
    lastGain = -1.0f;           // der erste Block uebernimmt Gain ohne Rampe: der erste Anschlag einer Aufnahme bleibt ganz
}

void FilterlaborProcessor::readParameters()
{
    auto& p = voiceParams;

    p.osc1Wave    = (int) value ("osc1Wave");
    p.osc2Wave    = (int) value ("osc2Wave");
    p.osc2Semi    = value ("osc2Semi");
    p.osc2Detune  = value ("osc2Detune");
    p.oscMix      = value ("oscMix");
    p.subLevel    = value ("subLevel");
    p.noiseLevel  = value ("noiseLevel");

    p.cutoffHz     = value ("cutoff");
    p.resonance    = value ("resonance");
    p.driveGain    = juce::Decibels::decibelsToGain (value ("drive"));
    p.slope        = (int) value ("slope");
    p.bassComp     = value ("bassComp");
    p.saturation   = value ("saturation");
    p.keyTrack     = value ("keyTrack");
    p.iterations   = 1 + (int) value ("solver");
    p.envAmountOct = value ("envAmount");

    p.filtEnv = { value ("fAttack"), value ("fDecay"), value ("fSustain"), value ("fRelease") };
    p.ampEnv  = { value ("aAttack"), value ("aDecay"), value ("aSustain"), value ("aRelease") };

    p.lfoRateHz   = value ("lfoRate");
    p.lfoDepthOct = value ("lfoDepth");

    auto& d = droneParams;
    d.on            = value ("droneOn") > 0.5f;
    d.rootMidi      = 24 + 12 * (int) value ("droneOct") + (int) value ("droneRoot");
    d.mood          = (int) value ("droneMood");
    d.wave          = (int) value ("droneWave");
    d.move          = value ("droneMove");
    d.tempo         = value ("droneTempo");
    d.beat          = value ("droneBeat");
    d.driftCents    = value ("droneDrift");
    d.fugue         = (int) value ("droneFugue");
    d.fugueMode     = (int) value ("droneFugueMode");
    d.fugueCycle    = value ("droneFugueCycle");
    d.filterMoveOct = value ("droneFilterMove");
    d.width         = value ("droneWidth");
    d.noise         = value ("droneNoise");
    d.noiseColorHz  = value ("droneNoiseColor");
    d.levelGain     = juce::Decibels::decibelsToGain (value ("droneLevel"));
    d.binauralHz    = value ("droneBinaural");
    d.binauralGain  = juce::Decibels::decibelsToGain (value ("droneBinauralLevel"));
    d.layer         = { value ("droneL1"), value ("droneL2"), value ("droneL3"), value ("droneL4"), value ("droneL5") };
    d.source        = { (int) value ("droneSrc1"), (int) value ("droneSrc2"), (int) value ("droneSrc3"), (int) value ("droneSrc4"), (int) value ("droneSrc5") };
    d.lift          = (int) value ("droneLift");
    d.smooth        = value ("droneSmooth");
    d.air           = value ("droneAir");
    d.thin          = value ("droneThin");
    d.ensemble      = { value ("droneEnsemble") > 0.5f, value ("droneDensity"), value ("droneChange"), value ("droneHold") > 0.5f };
    d.detune        = value ("droneDetune");
    // unteres Ende des Bereichs: Schwinden folgt der Schwebung, Glanz folgt der Luft (wie vor dem Umbau)
    const float fade = value ("droneFade"), airLines = value ("droneAirLines");
    d.fading        = drone::isFollowing (fade) ? -1.0f : juce::jmax (0.0f, fade);
    d.airLines      = drone::isFollowing (airLines) ? -1.0f : juce::jmax (0.0f, airLines);
    d.inputGain     = effect && value ("inputOn") > 0.5f ? juce::Decibels::decibelsToGain (value ("inputLevel")) : 0.0f;
    d.inputLfoHz    = p.lfoRateHz;
    d.inputLfoOct   = p.lfoDepthOct;

    reverbParams = currentReverbParams();

    foundParams.linked  = value ("foundLink") > 0.5f;
    foundParams.on      = value ("foundOn") > 0.5f && (! foundParams.linked || d.on);
    foundParams.level   = juce::Decibels::decibelsToGain (value ("foundLevel"));
    foundParams.density = value ("foundDensity");
    foundParams.toneHz  = value ("foundTone");
    foundReverb         = value ("foundReverb");
    foundParams.allowed = foundCategoryMask();
    foundLibrary.setAllowed (foundParams.allowed, foundParams.linked);
    for (int i = 0; i < 3; ++i)
    {
        const auto& ids = stripIds[i];
        foundParams.strip[i] = { juce::Decibels::decibelsToGain (value (ids[0]), -60.0f),
                                 value (ids[1]), value (ids[2]), value (ids[3]), value (ids[4]) };
    }

    eqParams = currentEqParams();

    // der Drone laeuft durch dasselbe Filter A wie die Stimmen
    d.cutoffHz = p.cutoffHz;   d.resonance = p.resonance;   d.driveGain = p.driveGain;
    d.bassComp = p.bassComp;   d.slope = p.slope;           d.iterations = p.iterations;
    d.saturation = p.saturation;
}

unsigned FilterlaborProcessor::foundCategoryMask() const
{
    static const char* const ids[found::numCategories] = { "foundCat1", "foundCat2", "foundCat3", "foundCat4", "foundCat5", "foundCat6",
                                                           "foundCat7", "foundCat8", "foundCat9", "foundCat10", "foundCat11", "foundCat12" };
    unsigned mask = 0;
    for (int c = 0; c < found::numCategories; ++c)
        if (value (ids[c]) > 0.5f)
            mask |= 1u << c;
    return mask;
}

EqParams FilterlaborProcessor::currentEqParams() const
{
    static const char* const ids[4][4] = { { "eq1Type", "eq1Freq", "eq1Gain", "eq1Q" }, { "eq2Type", "eq2Freq", "eq2Gain", "eq2Q" },
                                           { "eq3Type", "eq3Freq", "eq3Gain", "eq3Q" }, { "eq4Type", "eq4Freq", "eq4Gain", "eq4Q" } };
    EqParams e;
    e.on = value ("eqOn") > 0.5f;
    for (int b = 0; b < 4; ++b)
        e.bands[(size_t) b] = { (int) value (ids[b][0]), value (ids[b][1]), value (ids[b][2]), value (ids[b][3]) };
    return e;
}

ReverbParams FilterlaborProcessor::currentReverbParams() const
{
    ReverbParams r;
    r.mix        = value ("revMix");            r.mode      = (int) value ("revMode");
    r.decay      = value ("revDecay");          r.size      = value ("revSize");
    r.preDelayMs = value ("revPreDelay");       r.diffusion = value ("revDiffusion");
    r.dampHz     = value ("revDamp");           r.lowCutHz  = value ("revLowCut");
    r.mod        = value ("revMod");            r.width     = value ("revWidth");
    r.shimmer    = value ("revShimmer");        r.pitch     = (int) value ("revPitch");
    r.freeze     = value ("revFreeze") > 0.5f;
    return r;
}

//==============================================================================
juce::StringArray FilterlaborProcessor::reverbPresetNames()
{
    juce::StringArray names { "Grundeinstellung" };
    for (const auto& p : reverbPresets::all)
        names.add (juce::String::fromUTF8 (p.name));
    return names;
}

void FilterlaborProcessor::applyReverbPreset (int choice)
{
    PresetValues values;
    reverbPresets::get (choice).forEach ([&] (const char* id, float v)
    {
        if (auto* param = apvts.getParameter (id))
            values.push_back ({ id, param->convertTo0to1 (v) });
    });
    applyPresetValues (values, false);
}

int FilterlaborProcessor::matchingReverbPreset() const
{
    for (int choice = 0; choice <= reverbPresets::count; ++choice)
    {
        bool same = true;
        reverbPresets::get (choice).forEach ([&] (const char* id, float v)
        {
            if (auto* param = apvts.getParameter (id))
                if (std::abs (param->getValue() - param->convertTo0to1 (v)) > 0.002f)
                    same = false;
        });
        if (same)
            return choice;
    }
    return -1;
}

//==============================================================================
juce::StringArray FilterlaborProcessor::eqPresetNames()
{
    juce::StringArray names { "Grundeinstellung" };
    for (const auto& p : eqPresets::all)
        names.add (juce::String::fromUTF8 (p.name));
    return names;
}

void FilterlaborProcessor::applyEqPreset (int choice)
{
    PresetValues values;
    eqPresets::get (choice).forEach ([&] (const char* id, float v)
    {
        if (auto* param = apvts.getParameter (id))
            values.push_back ({ id, param->convertTo0to1 (v) });
    });
    applyPresetValues (values, false);
}

int FilterlaborProcessor::matchingEqPreset() const
{
    for (int choice = 0; choice <= eqPresets::count; ++choice)
    {
        bool same = true;
        eqPresets::get (choice).forEach ([&] (const char* id, float v)
        {
            if (auto* param = apvts.getParameter (id))
                if (std::abs (param->getValue() - param->convertTo0to1 (v)) > 0.002f)
                    same = false;
        });
        if (same)
            return choice;
    }
    return -1;
}

//==============================================================================
juce::StringArray FilterlaborProcessor::dronePresetNames()
{
    juce::StringArray names { "Grundeinstellung" };
    for (const auto& p : dronePresets::all)
        names.add (juce::String::fromUTF8 (p.name));
    return names;
}

int FilterlaborProcessor::dronePresetChoice() const
{
    // Der Name gilt vor der Nummer: so bleibt die Auswahl richtig, auch wenn die Tabelle spaeter umsortiert wird.
    // Projekte aus der Zeit vor dem Namen haben nur die Nummer.
    const auto name = apvts.state.getProperty ("dronePresetName", juce::String()).toString();
    if (name.isNotEmpty())
        for (int i = 0; i < dronePresets::count; ++i)
            if (name == juce::String::fromUTF8 (dronePresets::all[i].name))
                return i + 1;

    return juce::jlimit (0, (int) dronePresets::count, (int) apvts.state.getProperty ("dronePreset", 0));
}

juce::String FilterlaborProcessor::userDronePreset() const
{
    return apvts.state.getProperty ("dronePresetUser", juce::String()).toString();
}

juce::String FilterlaborProcessor::dronePresetName() const
{
    const auto user = userDronePreset();
    return user.isNotEmpty() ? user : dronePresetNames()[dronePresetChoice()];
}

/** Werte eines Werkspresets. Die Liste der betroffenen Parameter kommt immer aus einem Preset, auch fuer die Standardwerte. */
FilterlaborProcessor::PresetValues FilterlaborProcessor::factoryPresetValues (int choice, bool withSamples) const
{
    PresetValues values;
    const auto& preset = dronePresets::all[choice > 0 ? choice - 1 : 0];
    auto add = [&] (const juce::String& id, float v)
    {
        if (auto* param = apvts.getParameter (id))
            values.push_back ({ id, choice > 0 ? param->convertTo0to1 (v) : param->getDefaultValue() });
    };
    preset.forEach (add);
    const auto& sound = preset.soundscape;
    if (withSamples || (choice > 0 && sound.mask != 0))
    {
        add ("foundOn", 1); add ("foundLevel", sound.levelDb); add ("foundDensity", sound.density);
        add ("foundTone", sound.toneHz); add ("foundReverb", sound.reverb);
        for (int c = 0; c < found::numCategories; ++c)
            add ("foundCat" + juce::String (c + 1), (float) ((sound.mask >> c) & 1u));
        // Die drei Quellen liegen in der Reihenfolge der angehakten Kategorien.
        int i = 0;
        for (int c = 0; c < found::numCategories && i < 3; ++c)
            if (withSamples || (sound.mask & (1u << c)) != 0)
            {
                const bool detail = c == found::ice || c == found::metal || c == found::shortwave;
                const bool low = c == found::geophone || c == found::underwater || c == found::thunder;
                const auto& ids = stripIds[i++];
                add (ids[0], detail ? -5.0f : -1.0f);
                add (ids[1], detail ? 250.0f : (low ? 65.0f : 105.0f));
                add (ids[2], low ? 1700.0f : 6500.0f);
                add (ids[3], detail ? 0.95f : 0.62f);
                add (ids[4], detail ? 0.73f : 0.42f);
            }
    }
    return values;
}

void FilterlaborProcessor::applyPresetValues (const PresetValues& values, bool switchDroneOn)
{
    auto setNormalised = [this] (const juce::String& id, float normalised)
    {
        if (auto* param = apvts.getParameter (id))
            if (std::abs (param->getValue() - normalised) > 1.0e-6f)
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (normalised);
                param->endChangeGesture();
            }
    };

    // Beim Rückweg zu einem alten Preset dürfen gekoppelte Samples nicht
    // plötzlich frei weiterlaufen. Freie Mischungen bleiben unangetastet.
    if (value ("foundLink") > 0.5f)
        for (const auto& v : values)
            if (v.first == "foundLink" && v.second < 0.5f)
                setNormalised ("foundOn", 0);
    for (const auto& v : values)
        setNormalised (v.first, v.second);

    if (switchDroneOn)
        setNormalised ("droneOn", 1.0f);
}

void FilterlaborProcessor::applyDronePreset (int choice, bool switchDroneOn)
{
    choice = juce::jlimit (0, (int) dronePresets::count, choice);
    if (choice > 0 && dronePresets::all[choice - 1].soundscape.mask != 0)
        foundLibrary.restoreSlots (nullptr);
    applyPresetValues (factoryPresetValues (choice), switchDroneOn);
    apvts.state.setProperty ("dronePreset", choice, nullptr);
    apvts.state.setProperty ("dronePresetName", choice > 0 ? juce::String::fromUTF8 (dronePresets::all[choice - 1].name) : juce::String(), nullptr);
    apvts.state.setProperty ("dronePresetUser", juce::String(), nullptr);
}

//==============================================================================
// Eigene Presets

static juce::File& presetFolderOverride()
{
    static juce::File folder;
    return folder;
}

void FilterlaborProcessor::setUserDronePresetFolder (const juce::File& folder)      { presetFolderOverride() = folder; }

juce::File FilterlaborProcessor::userDronePresetFolder()
{
    if (presetFolderOverride() != juce::File())
        return presetFolderOverride();

    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("Filterlabor").getChildFile ("Drone-Presets");
}

juce::String FilterlaborProcessor::legalDronePresetName (const juce::String& name)
{
    return juce::File::createLegalFileName (name.trim()).trim().substring (0, 48).trim();
}

static juce::File userPresetFile (const juce::String& name)
{
    return FilterlaborProcessor::userDronePresetFolder().getChildFile (FilterlaborProcessor::legalDronePresetName (name) + ".xml");
}

juce::StringArray FilterlaborProcessor::userDronePresetNames()
{
    juce::StringArray names;
    for (const auto& f : userDronePresetFolder().findChildFiles (juce::File::findFiles, false, "*.xml"))
        names.add (f.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

bool FilterlaborProcessor::saveUserDronePreset (const juce::String& rawName)
{
    const auto name = legalDronePresetName (rawName);
    if (name.isEmpty())
        return false;

    // gespeichert werden die echten Werte (Hz, dB, ...), damit die Datei lesbar bleibt
    juce::XmlElement xml ("DronePreset");
    xml.setAttribute ("name", name);
    xml.setAttribute ("version", 1);
    PresetValues values;
    for (const auto& v : factoryPresetValues (0, value ("foundLink") > 0.5f))
        if (auto* param = apvts.getParameter (v.first))
        {
            const float now = param->getValue();          // einmal lesen: Datei und Vergleichswert muessen gleich sein
            auto* p = xml.createNewChildElement ("P");
            p->setAttribute ("id", v.first);
            p->setAttribute ("value", (double) param->convertFrom0to1 (now));
            values.push_back ({ v.first, now });
        }

    if (value ("foundLink") > 0.5f) foundLibrary.saveSlots (xml);
    const auto file = userPresetFile (name);
    if (! file.getParentDirectory().createDirectory().wasOk() || ! xml.writeTo (file))
        return false;

    cachedUserName = name;
    cachedUserValues = std::move (values);
    apvts.state.setProperty ("dronePreset", 0, nullptr);
    apvts.state.setProperty ("dronePresetName", juce::String(), nullptr);
    apvts.state.setProperty ("dronePresetUser", name, nullptr);
    return true;
}

/** Liest ein eigenes Preset. Fehlt ein Parameter in der Datei (aeltere Fassung), gilt sein Standardwert. Leer, wenn die Datei fehlt. */
FilterlaborProcessor::PresetValues FilterlaborProcessor::userPresetValues (const juce::String& name) const
{
    PresetValues values;
    const auto xml = juce::parseXML (userPresetFile (name));
    if (xml == nullptr || ! xml->hasTagName ("DronePreset"))
        return values;

    for (const auto& v : factoryPresetValues (0, xml->getChildByAttribute ("id", "foundOn") != nullptr))
        if (auto* param = apvts.getParameter (v.first))
        {
            float normalised = param->getDefaultValue();
            if (auto* p = xml->getChildByAttribute ("id", v.first))
            {
                const auto& range = param->getNormalisableRange();
                normalised = param->convertTo0to1 (juce::jlimit (range.start, range.end, (float) p->getDoubleAttribute ("value")));
            }
            values.push_back ({ v.first, normalised });
        }
    return values;
}

bool FilterlaborProcessor::applyUserDronePreset (const juce::String& name, bool switchDroneOn)
{
    auto values = userPresetValues (name);
    if (values.empty())
        return false;

    if (auto xml = juce::parseXML (userPresetFile (name)))
        if (xml->hasAttribute ("audioSlot0")) foundLibrary.restoreSlots (xml.get());
    applyPresetValues (values, switchDroneOn);
    cachedUserName = name;
    cachedUserValues = std::move (values);
    apvts.state.setProperty ("dronePreset", 0, nullptr);
    apvts.state.setProperty ("dronePresetName", juce::String(), nullptr);
    apvts.state.setProperty ("dronePresetUser", name, nullptr);
    return true;
}

bool FilterlaborProcessor::deleteUserDronePreset (const juce::String& name)
{
    const auto file = userPresetFile (name);
    if (! file.existsAsFile() || ! file.moveToTrash())
        return false;

    if (userDronePreset() == name)
        apvts.state.setProperty ("dronePresetUser", juce::String(), nullptr);
    if (cachedUserName == name)
    {
        cachedUserName.clear();
        cachedUserValues.clear();
    }
    return true;
}

void FilterlaborProcessor::reapplyDronePreset()
{
    const auto user = userDronePreset();
    if (user.isNotEmpty())
        applyUserDronePreset (user, false);
    else
        applyDronePreset (dronePresetChoice(), false);
}

bool FilterlaborProcessor::dronePresetChanged()
{
    const auto user = userDronePreset();
    if (userCacheStale.exchange (false))
        cachedUserName.clear();

    if (user.isNotEmpty() && cachedUserName != user)
    {
        // nach dem Laden eines Projekts: Werte des eigenen Presets einmal von der Platte holen
        cachedUserName = user;
        cachedUserValues = userPresetValues (user);
    }

    // die Datei des eigenen Presets fehlt oder ist unlesbar: dann gilt der Klang als ungesichert
    if (user.isNotEmpty() && cachedUserValues.empty())
        return true;

    const auto values = user.isNotEmpty() ? cachedUserValues : factoryPresetValues (dronePresetChoice());
    for (const auto& v : values)
        if (auto* param = apvts.getParameter (v.first))
        {
            // Schwinden und Glanz: erst der Zustand ("folgt" oder ein Wert), dann die Zahl. Zwei Werte unter null sind
            // beide "folgt" und damit gleich, ein Wechsel zwischen "folgt" und 0 % zaehlt immer als Aenderung.
            if (v.first == "droneFade" || v.first == "droneAirLines")
            {
                const bool followsNow = drone::isFollowing (param->convertFrom0to1 (param->getValue()));
                const bool followsPreset = drone::isFollowing (param->convertFrom0to1 (v.second));
                if (followsNow != followsPreset)
                    return true;
                if (followsNow)
                    continue;
            }
            if (std::abs (param->getValue() - v.second) > 0.002f)
                return true;
        }
    return false;
}

//==============================================================================
void FilterlaborProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    render (buffer, midi, false);
}

void FilterlaborProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    render (buffer, midi, true);
}

void FilterlaborProcessor::reset()
{
    // Der Host ruft das beim Anhalten und vor einem neuen Start, auch von einem anderen Thread als dem Audio-Thread:
    // hier nur vormerken, geleert wird am Anfang des naechsten Blocks.
    resetPending.store (true, std::memory_order_release);
}

void FilterlaborProcessor::silence (bool keepDry)
{
    // Gehaltene Toene, Pedale, der Nachhall und alle Speicher mit fremdem Audio. Der Drone selbst laeuft weiter
    // (er ist ein Generator ohne Tasten), nur das Filter seines Effekt-Eingangs wird geleert.
    synth.allNotesOff (0, false);
    previewVoice.stopNote (0, false);
    previewRequest.store (-1, std::memory_order_relaxed);
    drone.flushInput();
    fattener.reset();
    reverb.reset();
    air.reset();
    equalizer.reset();
    foundHallSamples = 0;
    foundTail.store (false, std::memory_order_relaxed);
    lastGain = -1.0f;
    if (oversampling != nullptr)
        oversampling->reset();
    if (! keepDry)
    {
        for (auto& ring : dryRing)
            ring.fill (0.0f);
        dryPos = 0;
    }
}

void FilterlaborProcessor::playMidi (const juce::MidiMessageMetadata& meta)
{
    // Kanalnachrichten haben hoechstens drei Bytes und brauchen keinen Speicher. SysEx geht den Synth nichts an.
    if (meta.numBytes > 0 && meta.numBytes <= 3 && meta.data[0] < 0xf0)
        synth.handleMidiEvent (juce::MidiMessage (meta.data, meta.numBytes, 0.0));
}

void FilterlaborProcessor::render (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool bypassed)
{
    juce::ScopedNoDenormals noDenormals;
    if (! effect)
        buffer.clear();                 // als Instrument gibt es keinen Eingang, der Puffer kann beliebiges enthalten

    if (oversampling == nullptr || buffer.getNumChannels() < 2)
    {
        buffer.clear();
        return;
    }
    for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    const int factor = 1 << oversamplingStages;
    const int total  = buffer.getNumSamples();

    if (resetPending.exchange (false, std::memory_order_acq_rel))
        silence (false);

    // Bypass: ueber 10 ms ueberblenden. Solange laeuft das Plugin weiter (auch seine Note-offs), danach ruht es.
    // Die verzoegerte Kopie des Eingangs passt nur fuer Bloecke bis zur vorbereiteten Groesse: sonst wird hart geschaltet.
    const float bypassTarget = bypassed ? 1.0f : 0.0f;
    const bool dryKept = total <= dryScratch.getNumSamples();
    if (bypassMix != bypassTarget && effect && ! dryKept)
    {
        bypassMix = bypassTarget;
        if (bypassed)
            silence (true);
    }
    const bool resting = bypassed && bypassMix >= 1.0f;

    if (effect)
    {
        // Ungueltige Werte vom Host werden zu Stille, sonst blieben sie im Hochtakter haengen. Dazu die Spitze fuer
        // die Anzeige und der um die Latenz verzoegerte Eingang (im ruhenden Bypass ist er der Ausgang).
        float peak = 0.0f;
        int pos = dryPos;
        for (int ch = 0; ch < 2; ++ch)
        {
            float* in = buffer.getWritePointer (ch);
            float* dry = dryKept ? dryScratch.getWritePointer (ch) : nullptr;
            auto& ring = dryRing[(size_t) ch];
            pos = dryPos;
            for (int i = 0; i < total; ++i)
            {
                const float x = std::isfinite (in[i]) ? in[i] : 0.0f;
                peak = juce::jmax (peak, std::abs (x));
                const float delayed = ring[(size_t) pos];
                ring[(size_t) pos] = x;
                pos = pos + 1 < dryDelay ? pos + 1 : 0;
                if (dry != nullptr)
                    dry[i] = delayed;
                in[i] = resting ? delayed : x;
            }
        }
        dryPos = pos;
        inPeak.store (peak, std::memory_order_relaxed);
    }

    const int preview = previewRequest.exchange (-1, std::memory_order_relaxed);
    if (resting)
    {
        // ruhender Bypass: als Instrument Stille, als Effekt der verzoegerte Eingang. Toene gibt es keine mehr,
        // was an MIDI kommt, wird nicht gespielt.
        midi.clear();
        for (auto& s : stageSat)
            s.store (0.0f, std::memory_order_relaxed);
        fatActivity.store (0.0f, std::memory_order_relaxed);
        reverbLevel.store (0.0f, std::memory_order_relaxed);
        const float peak = total > 0 ? juce::jmax (buffer.getMagnitude (0, 0, total), buffer.getMagnitude (1, 0, total)) : 0.0f;
        outPeak.store (peak, std::memory_order_relaxed);
        outGuard.store (0.0f, std::memory_order_relaxed);
        return;
    }

    readParameters();
    if (preview == 0)
        previewVoice.stopNote (0, true);
    else if (preview > 0 && ! bypassed)
        previewVoice.startNote (preview, 0.8f, nullptr, 8192);
    fattener.setParams (value ("fat"), value ("fatColor"));

    juce::dsp::AudioBlock<float> whole (buffer.getArrayOfWritePointers(), 2, (size_t) total);

    // MIDI geht Ereignis fuer Ereignis an den Synth, dazwischen wird gerendert (auf ein Sample des Hosts genau).
    // So braucht es keinen zweiten Puffer, und ein Note-off wirkt auch in einem Block ohne Samples.
    auto midiNext = midi.cbegin();
    const auto midiEnd = midi.cend();

    // Der Host darf groessere Bloecke schicken als angekuendigt: in Portionen verarbeiten
    for (int offset = 0; offset < total; offset += maxBlock)
    {
        const int len = juce::jmin (maxBlock, total - offset);
        auto block = whole.getSubBlock ((size_t) offset, (size_t) len);

        // Stimmen direkt im ueberabgetasteten Takt rendern, danach einmal heruntertakten
        // Als Effekt steht im Puffer der Eingang: hochtakten und beiseitelegen, er laeuft im Drone durch das Filter.
        auto os = oversampling->processSamplesUp (block);
        float* channels[2] = { os.getChannelPointer (0), os.getChannelPointer (1) };
        const int osLen = (int) os.getNumSamples();
        const bool useInput = effect && osLen <= inputScratch.getNumSamples();
        if (useInput)
        {
            inputScratch.copyFrom (0, 0, channels[0], osLen);
            inputScratch.copyFrom (1, 0, channels[1], osLen);
        }
        os.clear();

        juce::AudioBuffer<float> osBuffer (channels, 2, osLen);
        int done = 0;
        for (; midiNext != midiEnd; ++midiNext)
        {
            const auto meta = *midiNext;
            if (meta.samplePosition >= offset + len)
                break;
            const int at = juce::jlimit (done, osLen, (meta.samplePosition - offset) * factor);
            if (at > done)
            {
                synth.renderNextBlock (osBuffer, emptyMidi, done, at - done);
                done = at;
            }
            playMidi (meta);
        }
        if (done < osLen)
            synth.renderNextBlock (osBuffer, emptyMidi, done, osLen - done);
        previewVoice.renderNextBlock (osBuffer, 0, osLen);

        // Drone-Generator dazumischen (laeuft ohne gedrueckte Taste), als Effekt samt dem gefilterten Eingang
        drone.process (channels[0], channels[1], osBuffer.getNumSamples(), droneParams,
                       useInput ? inputScratch.getReadPointer (0) : nullptr, useInput ? inputScratch.getReadPointer (1) : nullptr);

        // Fett-Stufe hinter dem Filter, noch im ueberabgetasteten Takt (weniger Aliasing)
        fattener.process (channels[0], channels[1], osBuffer.getNumSamples());

        oversampling->processSamplesDown (block);

        // Ab hier im normalen Takt. Die Fundklaenge entstehen in einem eigenen Puffer, damit sie ihren eigenen
        // Anteil im Hall bekommen (foundReverb), unabhaengig vom Hall-Mix des uebrigen Klangs.
        float* outL = buffer.getWritePointer (0) + offset;
        float* outR = buffer.getWritePointer (1) + offset;

        // Luft des Drones: folgt seinem Pegel, kommt hinter Fett-Stufe und Heruntertakten dazu und geht mit in den Hall
        AirParams airParams;
        airParams.amount = droneParams.air;
        airParams.drive  = drone.airDrive();
        airParams.baseHz = drone.airBaseHz();
        airParams.width  = droneParams.width;
        airParams.lines  = droneParams.airLines;
        air.process (outL, outR, len, airParams);

        float* foundL = foundScratch.getWritePointer (0);
        float* foundR = foundScratch.getWritePointer (1);
        auto* sendL = foundScratch.getWritePointer (2);
        auto* sendR = foundScratch.getWritePointer (3);
        foundScratch.clear (0, len);
        foundMixer.process (foundL, foundR, len, foundParams, sendL, sendR);

        // Hall: der Klang mit dem Hall-Mix, die Fundklaenge mit ihrem eigenen Anteil. Nach dem Ausblenden der
        // Fundklaenge gilt ihr Anteil weiter, bis ihr Nachhall verklungen ist (bei "Halten": solange er steht).
        // Danach gibt es kein zweites Signal mehr, und bei Mix 0 bleibt der Puffer unberuehrt.
        const bool foundRunning = foundMixer.active();
        if (foundRunning)
            foundHallSamples = (long) ((1.5 * (double) reverbParams.decay + 1.0) * getSampleRate());
        else if (foundHallSamples > 0 && ! reverbParams.freeze)
            foundHallSamples -= len;
        reverb.process (outL, outR, foundRunning ? foundL : nullptr, foundRunning ? foundR : nullptr,
                        foundHallSamples > 0 ? foundReverb : 0.0f, len, reverbParams,
                        foundRunning ? sendL : nullptr, foundRunning ? sendR : nullptr);
        foundLibrary.preview.process (outL, outR, len, getSampleRate());
    }
    // was der Host hinter das Ende des Blocks gelegt hat oder in einem Block ohne Samples schickt: trotzdem annehmen
    for (; midiNext != midiEnd; ++midiNext)
        playMidi (*midiNext);

    reverbLevel.store (reverb.level(), std::memory_order_relaxed);
    foundTail.store (foundHallSamples > 0 && foundReverb > 0.0f, std::memory_order_relaxed);

    // Equalizer auf der Summe von allem, hinter dem Hall und vor Gain
    equalizer.process (buffer.getWritePointer (0), buffer.getWritePointer (1), total, eqParams);

    const float gain = juce::Decibels::decibelsToGain (value ("gain"));
    if (total > 0)
    {
        for (int ch = 0; ch < 2; ++ch)
            buffer.applyGainRamp (ch, 0, total, lastGain < 0.0f ? gain : lastGain, gain);
        lastGain = gain;
    }

    // Schutz am Ausgang: bis 0,8 unberuehrt, darueber weich auf hoechstens 1,0. Ungueltige Werte werden still,
    // und alles, was sie weitertragen koennte, wird geleert.
    {
        float peak = 0.0f;
        bool guarded = false, broken = false;
        for (int ch = 0; ch < 2; ++ch)
        {
            float* data = buffer.getWritePointer (ch);
            for (int i = 0; i < total; ++i)
            {
                float x = data[i];
                if (! std::isfinite (x))
                {
                    broken = true;
                    x = 0.0f;
                }
                const float a = std::abs (x);
                if (a > 0.8f)
                {
                    x = std::copysign (0.8f + 0.2f * std::tanh ((a - 0.8f) * 5.0f), x);
                    guarded = true;
                }
                data[i] = x;
                peak = juce::jmax (peak, std::abs (x));
            }
        }
        if (broken)
        {
            reverb.reset();
            air.reset();
            foundHallSamples = 0;
            equalizer.reset();
            fattener.reset();
            drone.prepare (getSampleRate() * (double) factor);
            synth.allNotesOff (0, false);
            previewVoice.stopNote (0, false);
        }
        outPeak.store (peak, std::memory_order_relaxed);
        outGuard.store (guarded || broken ? 1.0f : 0.0f, std::memory_order_relaxed);
        // fuer die Anzeige sammeln, bis die Oberflaeche abholt (zwischen zwei Bildern liegen viele Bloecke)
        if (peak > outPeakHold.load (std::memory_order_relaxed))
            outPeakHold.store (peak, std::memory_order_relaxed);
        if (guarded || broken)
            outGuardHold.store (true, std::memory_order_relaxed);
    }

    // Uebergang in den Bypass oder zurueck: Plugin gegen den verzoegerten Eingang (als Instrument gegen Stille)
    if (bypassMix != bypassTarget && total > 0)
    {
        const float step = (float) (1.0 / (0.010 * juce::jmax (1000.0, getSampleRate()))) * (bypassed ? 1.0f : -1.0f);
        const float start = bypassMix;
        for (int ch = 0; ch < 2; ++ch)
        {
            float* data = buffer.getWritePointer (ch);
            const float* dry = effect ? dryScratch.getReadPointer (ch) : nullptr;
            float m = start;
            for (int i = 0; i < total; ++i)
            {
                m = juce::jlimit (0.0f, 1.0f, m + step);
                data[i] = (1.0f - m) * data[i] + (dry != nullptr ? m * dry[i] : 0.0f);
            }
            bypassMix = m;
        }
        if (bypassed && bypassMix >= 1.0f)
            silence (true);             // ab jetzt ruht das Plugin: nichts Altes darf nach dem Bypass wiederkommen
    }

    // Anzeige: Saettigung der Stufen (Maximum ueber alle Stimmen) und Ausgang fuers Spektrum
    auto sat = previewVoice.satMeter;
    for (int v = 0; v < synth.getNumVoices(); ++v)
        if (auto* voice = dynamic_cast<LabVoice*> (synth.getVoice (v)))
            for (size_t s = 0; s < 4; ++s)
                sat[s] = juce::jmax (sat[s], voice->satMeter[s]);
    for (size_t s = 0; s < 4; ++s)
        sat[s] = juce::jmax (sat[s], drone.inputSat[s]);        // Effekt-Fassung: das Filter des Eingangs
    for (size_t s = 0; s < 4; ++s)
        stageSat[s].store (sat[s], std::memory_order_relaxed);
    fatActivity.store (fattener.activity(), std::memory_order_relaxed);

    {
        const float* left = buffer.getReadPointer (0);
        const float* right = buffer.getReadPointer (1);
        const int count = juce::jmin (total, scopeFifo.getFreeSpace());
        int start1, size1, start2, size2;
        scopeFifo.prepareToWrite (count, start1, size1, start2, size2);
        std::copy (left, left + size1, scope.begin() + start1);
        std::copy (left + size1, left + size1 + size2, scope.begin() + start2);
        std::copy (right, right + size1, scopeRight.begin() + start1);
        std::copy (right + size1, right + size1 + size2, scopeRight.begin() + start2);
        scopeFifo.finishedWrite (size1 + size2);
    }

    midi.clear();
}

int FilterlaborProcessor::readScope (float* dest, int maxSamples)
{
    return readScope (dest, nullptr, maxSamples);
}

int FilterlaborProcessor::readScope (float* destLeft, float* destRight, int maxSamples)
{
    const int count = juce::jmin (maxSamples, scopeFifo.getNumReady());
    int start1, size1, start2, size2;
    scopeFifo.prepareToRead (count, start1, size1, start2, size2);
    std::copy (scope.begin() + start1, scope.begin() + start1 + size1, destLeft);
    std::copy (scope.begin() + start2, scope.begin() + start2 + size2, destLeft + size1);
    if (destRight != nullptr)
    {
        std::copy (scopeRight.begin() + start1, scopeRight.begin() + start1 + size1, destRight);
        std::copy (scopeRight.begin() + start2, scopeRight.begin() + start2 + size2, destRight + size1);
    }
    scopeFifo.finishedRead (size1 + size2);
    return size1 + size2;
}

juce::AudioProcessorEditor* FilterlaborProcessor::createEditor()
{
    return new FilterlaborEditor (*this);
}

void FilterlaborProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
    {
        foundLibrary.saveSlots (*xml);
        copyXmlToBinary (*xml, destData);
    }
}

void FilterlaborProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            foundLibrary.restoreSlots (xml.get());
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            userCacheStale.store (true);
            restoreMidiFugue();
        }
}

//==============================================================================
// Eigene Fuge aus einer MIDI-Datei

static FilterlaborProcessor::MidiFugueInfo describe (const bach::UserFugue& f, double seconds)
{
    FilterlaborProcessor::MidiFugueInfo info;
    info.name = juce::String::fromUTF8 (f.name.c_str());
    info.key = juce::String (bach::keyName (f));
    info.notes = (int) f.melody.size();
    info.chords = (int) f.chords.size();
    info.sourceNotes = f.sourceNotes;
    info.beats = 0.001 * (double) f.beatsMilli;
    info.seconds = seconds;
    info.truncated = f.truncated;
    return info;
}

FilterlaborProcessor::MidiFugueInfo FilterlaborProcessor::midiFugueInfo() const
{
    const juce::ScopedLock lock (midiLock);
    return midiInfo;
}

void FilterlaborProcessor::restoreMidiFugue()
{
    const auto name = apvts.state.getProperty ("midiFugueName").toString();
    const auto data = apvts.state.getProperty ("midiFugueData").toString();
    auto* fugue = data.isNotEmpty() ? bach::decode (data.toStdString(), name.toStdString()) : nullptr;

    const juce::ScopedLock lock (midiLock);
    midiInfo = fugue != nullptr ? describe (*fugue, (double) apvts.state.getProperty ("midiFugueSeconds", 0.0)) : MidiFugueInfo();
    drone.offerUserFugue (fugue != nullptr ? fugue : new bach::UserFugue());       // eine leere entfernt die bisherige
}

bool FilterlaborProcessor::loadMidiFugue (const juce::File& file, juce::String& message)
{
    const auto shown = file.getFileNameWithoutExtension();
    juce::MidiFile midi;
    {
        juce::FileInputStream in (file);
        if (! in.openedOk() || in.getTotalLength() > 16 * 1024 * 1024 || ! midi.readFrom (in))
        {
            message = juce::String::fromUTF8 ("Keine lesbare MIDI-Datei: ") + file.getFileName();
            return false;
        }
    }

    // Dauer im Tempo der Datei
    double seconds = 0.0;
    {
        juce::MidiFile timed (midi);
        timed.convertTimestampTicksToSeconds();
        seconds = timed.getLastTimestamp();
    }

    // Zeiten in Vierteln. Dateien mit Zeitcode statt Taktraster: eine halbe Sekunde zaehlt als Viertel.
    const int format = midi.getTimeFormat();
    if (format <= 0)
        midi.convertTimestampTicksToSeconds();
    const double perBeat = format > 0 ? (double) format : 0.5;

    // Obergrenze fuer alle Spuren zusammen (vorher endete nur die laufende Spur)
    const size_t maxNotes = 200000;
    std::vector<bach::MidiNote> notes;
    for (int t = 0; t < midi.getNumTracks() && notes.size() < maxNotes; ++t)
    {
        juce::MidiMessageSequence track (*midi.getTrack (t));
        track.updateMatchedPairs();
        for (const auto* event : track)
        {
            const auto& m = event->message;
            if (! m.isNoteOn() || m.getChannel() == 10)             // Kanal 10 ist Schlagzeug
                continue;
            const double start = m.getTimeStamp();
            const double end = event->noteOffObject != nullptr ? event->noteOffObject->message.getTimeStamp() : start + perBeat;
            notes.push_back ({ start / perBeat, end / perBeat, m.getNoteNumber() });
            if (notes.size() >= maxNotes)
                break;
        }
    }

    auto* fugue = bach::fromNotes (std::move (notes), shown.toStdString());
    if (fugue == nullptr)
    {
        message = juce::String::fromUTF8 ("Keine Noten in ") + file.getFileName();
        return false;
    }
    if (seconds <= 0.0)
        seconds = 0.0005 * (double) fugue->beatsMilli;

    apvts.state.setProperty ("midiFugueName", shown, nullptr);
    apvts.state.setProperty ("midiFugueData", juce::String (bach::encode (*fugue)), nullptr);
    apvts.state.setProperty ("midiFugueSeconds", seconds, nullptr);

    MidiFugueInfo info;
    {
        const juce::ScopedLock lock (midiLock);
        info = midiInfo = describe (*fugue, seconds);
        drone.offerUserFugue (fugue);
    }

    // auswaehlen, und der Durchlauf beginnt im Tempo der Datei (soweit der Regler reicht)
    auto set = [this] (const char* id, float real)
    {
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (real));
            p->endChangeGesture();
        }
    };
    set ("droneFugue", (float) bach::userChoice);
    set ("droneFugueCycle", juce::jlimit (8.0f, 600.0f, (float) seconds));

    message = info.key + ", " + juce::String (info.notes) + juce::String::fromUTF8 (" Töne, ") + juce::String (info.chords) + " Akkorde"
            + (info.truncated ? juce::String::fromUTF8 (" (zu lang, am Ende gekürzt)") : juce::String());
    return true;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new FilterlaborProcessor (FILTERLABOR_FX != 0);
}
