#include "PluginProcessor.h"
#include "PluginEditor.h"

static const char* kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

namespace
{
struct Preset { const char* name; float retune, humanize, flex, vibrato, mix; };
const Preset kPresets[] = {
    { "Natural Pop",        35.f,  40.f, 20.f, 100.f, 100.f },
    { "Tight Pop",          15.f,  15.f,  0.f,  70.f, 100.f },
    { "Hard Tune (Kero)",    0.f,   0.f,  0.f,   0.f, 100.f },
    { "Ballad - Smooth",    60.f,  70.f, 35.f, 100.f, 100.f },
    { "Subtle Fix",        120.f,  60.f, 50.f, 100.f, 100.f },
    { "Vibrato Boost",      40.f,  30.f, 10.f, 140.f, 100.f },
    { "Parallel Blend 50%", 10.f,  20.f,  0.f,  60.f,  50.f },
};
const int kNumPresets = (int) (sizeof (kPresets) / sizeof (kPresets[0]));
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout AtiTuneProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    auto fmt = [] (const String& unit, int decimals, bool showPlus = false)
    {
        return AudioParameterFloatAttributes()
            .withLabel (unit)
            .withStringFromValueFunction ([unit, decimals, showPlus] (float v, int) {
                return (showPlus && v > 0.f ? String ("+") : String()) + String (v, decimals) + " " + unit; })
            .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue(); });
    };

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "retune", 1 }, "Retune Speed",
                                                        NormalisableRange<float> (0.f, 400.f, 0.1f, 0.4f), 35.f, fmt ("ms", 0)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "humanize", 1 }, "Humanize",
                                                        NormalisableRange<float> (0.f, 100.f, 0.1f), 40.f, fmt ("%", 0)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "flex", 1 }, "Flex-Tune",
                                                        NormalisableRange<float> (0.f, 100.f, 0.1f), 20.f, fmt ("%", 0)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "vibrato", 1 }, "Vibrato Keep",
                                                        NormalisableRange<float> (0.f, 200.f, 1.f), 100.f, fmt ("%", 0)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "mix", 1 }, "Mix",
                                                        NormalisableRange<float> (0.f, 100.f, 0.1f), 100.f, fmt ("%", 0)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "transpose", 1 }, "Transpose",
                                                        NormalisableRange<float> (-12.f, 12.f, 1.f), 0.f, fmt ("st", 0, true)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "refA", 1 }, "Reference A",
                                                        NormalisableRange<float> (415.f, 466.f, 0.1f), 440.f, fmt ("Hz", 1)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "gate", 1 }, "Input Gate",
                                                        NormalisableRange<float> (-70.f, -30.f, 0.5f), -56.f, fmt ("dB", 0)));

    StringArray keys;
    for (auto* n : kNoteNames) keys.add (n);
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key", keys, 0));

    StringArray scales;
    for (int i = 0; i < atitune::NumScales; ++i) scales.add (atitune::scaleName (i));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "scale", 1 }, "Scale", scales, 1));

    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "range", 1 }, "Voice Range (latency)",
                                                         StringArray { "Low  (70 Hz+, 14 ms)", "Mid  (100 Hz+, 10 ms)", "High (160 Hz+, 6 ms)" }, 0));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "midi", 1 }, "MIDI Target", false));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));

    for (int i = 0; i < 12; ++i)
        p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "n" + String (i), 1 }, String (kNoteNames[i]), true));

    return { p.begin(), p.end() };
}

float AtiTuneProcessor::rangeToMinHz (int c)
{
    return c == 0 ? 70.f : (c == 1 ? 100.f : 160.f);
}

AtiTuneProcessor::AtiTuneProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    pRetune = apvts.getRawParameterValue ("retune");
    pHumanize = apvts.getRawParameterValue ("humanize");
    pFlex = apvts.getRawParameterValue ("flex");
    pVibrato = apvts.getRawParameterValue ("vibrato");
    pTranspose = apvts.getRawParameterValue ("transpose");
    pRefA = apvts.getRawParameterValue ("refA");
    pMix = apvts.getRawParameterValue ("mix");
    pGate = apvts.getRawParameterValue ("gate");
    pMidi = apvts.getRawParameterValue ("midi");
    pKey = apvts.getRawParameterValue ("key");
    pScale = apvts.getRawParameterValue ("scale");
    pRange = apvts.getRawParameterValue ("range");
    pBypass = apvts.getRawParameterValue ("bypass");
    bypassParam = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter ("bypass"));
    for (int i = 0; i < 12; ++i) pNote[i] = apvts.getRawParameterValue ("n" + juce::String (i));
}

bool AtiTuneProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet();
    const auto out = l.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void AtiTuneProcessor::prepareToPlay (double sampleRate, int)
{
    numCh = juce::jlimit (1, 2, getTotalNumInputChannels());
    core.prepare (sampleRate, numCh, rangeToMinHz ((int) pRange->load()));
    setLatencySamples (core.latencySamples());
    heldCount.fill (0);
}

std::array<bool, 12> AtiTuneProcessor::currentAllowedNotes() const
{
    auto a = atitune::scaleNotes ((int) pScale->load(), (int) pKey->load());
    for (int i = 0; i < 12; ++i) a[(size_t) i] = a[(size_t) i] && pNote[i]->load() > 0.5f;
    return a;
}

void AtiTuneProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int ch = std::min (numCh, buffer.getNumChannels());
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c) buffer.clear (c, 0, n);
    if (ch < numCh) return; // unexpected layout: pass through untouched

    atitune::Params base;
    base.retuneMs = pRetune->load();
    base.humanize = pHumanize->load() * 0.01f;
    base.flex = pFlex->load() * 0.01f;
    base.vibrato = pVibrato->load() * 0.01f;
    base.transpose = pTranspose->load();
    base.refA = pRefA->load();
    base.mix = pMix->load() * 0.01f;
    base.gateDb = pGate->load();
    base.bypass = pBypass->load() > 0.5f;
    base.allowed = currentAllowedNotes();
    const bool midiMode = pMidi->load() > 0.5f;

    float* wr[2] = { buffer.getWritePointer (0), numCh > 1 ? buffer.getWritePointer (1) : nullptr };

    // in MIDI Target mode the notes being held replace the scale; with no note held the scale is used
    auto heldAllowed = [this] (std::array<bool, 12>& out)
    {
        bool any = false;
        std::array<bool, 12> a {};
        for (int k = 0; k < 128; ++k)
            if (heldCount[(size_t) k] > 0) { a[(size_t) (k % 12)] = true; any = true; }
        if (any) out = a;
    };
    auto run = [&] (int start, int count)
    {
        if (count <= 0) return;
        atitune::Params P = base;
        if (midiMode) heldAllowed (P.allowed);
        core.setParams (P);
        const float* in[2] = { wr[0] + start, numCh > 1 ? wr[1] + start : nullptr };
        float* out[2] = { wr[0] + start, numCh > 1 ? wr[1] + start : nullptr };
        core.process (in, out, count);
    };

    int pos = 0;
    for (const auto meta : midi) // sample-accurate: split the block at each MIDI event
    {
        const int ts = juce::jlimit (pos, n, meta.samplePosition);
        run (pos, ts - pos);
        pos = ts;
        const auto msg = meta.getMessage();
        if (msg.isNoteOn()) ++heldCount[(size_t) msg.getNoteNumber()];
        else if (msg.isNoteOff()) heldCount[(size_t) msg.getNoteNumber()] = std::max (0, heldCount[(size_t) msg.getNoteNumber()] - 1);
        else if (msg.isAllNotesOff() || msg.isAllSoundOff()) heldCount.fill (0);
    }
    run (pos, n - pos);
    midi.clear();
}

// ------------------------------------------------------------------ presets
int AtiTuneProcessor::getNumPrograms() { return kNumPresets; }

const juce::String AtiTuneProcessor::getProgramName (int i)
{
    return juce::isPositiveAndBelow (i, kNumPresets) ? juce::String (kPresets[i].name) : juce::String();
}

void AtiTuneProcessor::setParamPlain (const juce::String& id, float v)
{
    if (auto* p = apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v));
}

void AtiTuneProcessor::setCurrentProgram (int i)
{
    if (! juce::isPositiveAndBelow (i, kNumPresets)) return;
    currentPreset = i;
    const auto& p = kPresets[i];
    setParamPlain ("retune", p.retune);
    setParamPlain ("humanize", p.humanize);
    setParamPlain ("flex", p.flex);
    setParamPlain ("vibrato", p.vibrato);
    setParamPlain ("mix", p.mix);
}

// ------------------------------------------------------------------ key detection
void AtiTuneProcessor::startKeyLearning()
{
    core.resetHistogram();
    core.setLearning (true);
}

AtiTuneProcessor::KeyResult AtiTuneProcessor::finishKeyLearning()
{
    core.setLearning (false);
    KeyResult r;
    float h[12], tot = 0.f;
    for (int i = 0; i < 12; ++i) { h[i] = core.histogram (i); tot += h[i]; }
    r.seconds = tot;
    if (tot < 3.f) return r; // not enough material
    r.confidence = atitune::PitchCorrector::detectKey (h, r.root, r.minor);
    r.ok = true;
    setParamPlain ("key", (float) r.root);
    setParamPlain ("scale", r.minor ? (float) atitune::Minor : (float) atitune::Major);
    return r;
}

juce::AudioProcessorEditor* AtiTuneProcessor::createEditor() { return new AtiTuneEditor (*this); }

void AtiTuneProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, dest);
}

void AtiTuneProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AtiTuneProcessor(); }
