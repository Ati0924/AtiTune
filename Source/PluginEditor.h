#pragma once

#include "PluginProcessor.h"

// JUCE 7 compatibility: FontOptions only exists in JUCE 8
#if JUCE_MAJOR_VERSION < 8
namespace juce
{
struct FontOptions
{
    Font font;
    FontOptions (float h, int style = Font::plain) : font (h, style) {}
    FontOptions withKerningFactor (float k) const { FontOptions c (*this); c.font.setExtraKerningFactor (k); return c; }
    operator Font() const { return font; }
};
} // namespace juce
#endif

// Palette: graphite + one champagne-gold accent
namespace lt
{
const juce::Colour bg (0xff0b0c0f), panel (0xff121317), line (0xff24262e), text (0xffe9e6df), dim (0xff7d808c),
    gold (0xffd6b98c), goldDeep (0xff9d8260), keyOff (0xff16181d);
}

class LtLook : public juce::LookAndFeel_V4
{
public:
    LtLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
};

// piano-style key: lit = this note may be used as a target
class NoteButton : public juce::ToggleButton
{
public:
    bool inScale = true, blackKey = false;
    float level = 0.f; // key-learning histogram (0..1)
    void paintButton (juce::Graphics&, bool, bool) override;
};

// scrolling pitch graph: faint line = what you sang, gold line = what comes out, bands = notes that can be hit
class PitchGraph : public juce::Component
{
public:
    explicit PitchGraph (AtiTuneProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    std::array<bool, 12> allowed {};

private:
    AtiTuneProcessor& proc;
    float viewCenter = 66.f;
};

class AtiTuneEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit AtiTuneEditor (AtiTuneProcessor&);
    ~AtiTuneEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void setupKnob (juce::Slider&, juce::Label& title, const juce::String& t, const juce::String& hint);
    void onDetectKey();
    void showHint (const juce::String&);

    AtiTuneProcessor& proc;
    LtLook look;
    PitchGraph graph;

    juce::Slider retune, humanize, flex, vibrato, mix, transpose, refA, gate;
    juce::Label tRetune, tHumanize, tFlex, tVibrato, tMix, tTranspose, tRefA, tGate;
    juce::ComboBox key, scale, range, presets;
    juce::ToggleButton midiBtn { "MIDI TARGET" };
    juce::TextButton keyBtn { "DETECT KEY" };
    juce::Label keyInfo, hintLabel, lKey, lScale;
    NoteButton notes[12];
    std::vector<std::pair<juce::Component*, juce::String>> hints;

    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SA> aRetune, aHumanize, aFlex, aVibrato, aMix, aTranspose, aRefA, aGate;
    std::unique_ptr<CA> aKey, aScale, aRange;
    std::unique_ptr<BA> aMidi, aNote[12];

    float shownDetected = -1.f, shownCents = 0.f;
    bool learning = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AtiTuneEditor)
};
