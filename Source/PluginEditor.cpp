#include "PluginEditor.h"

namespace
{
const char* kNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
const juce::String kDefaultHint = "Hover over any control for a short description.";

juce::String midiName (int k)
{
    return juce::String (kNames[((k % 12) + 12) % 12]) + juce::String (k / 12 - 1);
}

juce::FontOptions caps (float size, bool bold = false)
{
    return juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain).withKerningFactor (0.10f);
}

constexpr float kBaseW = 900.f, kBaseH = 580.f;
} // namespace

//==============================================================================
LtLook::LtLook()
{
    setColour (juce::ComboBox::textColourId, lt::text);
    setColour (juce::PopupMenu::backgroundColourId, lt::panel);
    setColour (juce::PopupMenu::textColourId, lt::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, lt::gold.withAlpha (0.22f));
    setColour (juce::PopupMenu::highlightedTextColourId, lt::text);
    setColour (juce::Slider::textBoxTextColourId, lt::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::TextButton::textColourOffId, lt::gold);
    setColour (juce::TextButton::textColourOnId, juce::Colour (0xff15130f));
}

void LtLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (6.f);
    const float r = std::min (b.getWidth(), b.getHeight()) * 0.5f;
    const float lw = std::max (2.f, r * 0.075f), ar = r - lw;
    const auto c = b.getCentre();
    const auto col = s.findColour (juce::Slider::rotarySliderFillColourId);

    juce::Path track;
    track.addCentredArc (c.x, c.y, ar, ar, 0.f, a0, a1, true);
    g.setColour (lt::line);
    g.strokePath (track, juce::PathStrokeType (lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float ang = a0 + pos * (a1 - a0);
    juce::Path val;
    val.addCentredArc (c.x, c.y, ar, ar, 0.f, a0, ang, true);
    g.setColour (col.withAlpha (0.16f)); // soft glow
    g.strokePath (val, juce::PathStrokeType (lw * 3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (col);
    g.strokePath (val, juce::PathStrokeType (lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // hairline ring + pointer
    const float ir = ar * 0.66f;
    g.setColour (lt::line);
    g.drawEllipse (c.x - ir, c.y - ir, ir * 2.f, ir * 2.f, 1.f);
    juce::Path ptr;
    ptr.startNewSubPath (0.f, -ir * 0.30f);
    ptr.lineTo (0.f, -ir * 0.95f);
    g.setColour (lt::text);
    g.strokePath (ptr, juce::PathStrokeType (std::max (1.6f, lw * 0.7f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                  juce::AffineTransform::rotation (ang, 0.f, 0.f).translated (c.x, c.y));
}

void LtLook::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    auto r = b.getLocalBounds().toFloat();
    const bool on = b.getToggleState();
    const float d = r.getHeight() * 0.32f;
    g.setColour (on ? lt::gold : lt::dim.withAlpha (over ? 0.9f : 0.6f));
    g.drawEllipse (r.getX() + 2.f, r.getCentreY() - d * 0.5f, d, d, 1.3f);
    if (on) g.fillEllipse (r.getX() + 2.f + d * 0.25f, r.getCentreY() - d * 0.25f, d * 0.5f, d * 0.5f);
    g.setColour (on ? lt::gold : lt::dim);
    g.setFont (caps (r.getHeight() * 0.42f, true));
    g.drawText (b.getButtonText(), r.withTrimmedLeft (d + 10.f).toNearestInt(), juce::Justification::centredLeft);
}

void LtLook::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&)
{
    auto r = juce::Rectangle<float> (0.f, 0.f, (float) w, (float) h).reduced (0.5f);
    g.setColour (lt::panel);
    g.fillRoundedRectangle (r, 7.f);
    g.setColour (lt::line);
    g.drawRoundedRectangle (r, 7.f, 1.f);
    juce::Path p;
    const float cx = (float) w - 14.f, cy = (float) h * 0.5f;
    p.startNewSubPath (cx - 3.5f, cy - 1.5f);
    p.lineTo (cx, cy + 2.f);
    p.lineTo (cx + 3.5f, cy - 1.5f);
    g.setColour (lt::dim);
    g.strokePath (p, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font LtLook::getComboBoxFont (juce::ComboBox& b)
{
    return juce::Font (juce::FontOptions (juce::jlimit (11.f, 17.f, (float) b.getHeight() * 0.46f)));
}

void LtLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bgc, bool over, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (bgc);
    g.fillRoundedRectangle (r, 7.f);
    g.setColour (over ? lt::gold : lt::goldDeep);
    g.drawRoundedRectangle (r, 7.f, 1.f);
}

//==============================================================================
void NoteButton::paintButton (juce::Graphics& g, bool, bool)
{
    auto b = getLocalBounds().toFloat().reduced (1.5f);
    const bool on = getToggleState() && inScale;
    const float rad = blackKey ? 4.f : 6.f;

    g.setColour (on ? lt::gold.withAlpha (blackKey ? 0.30f : 0.16f) : (blackKey ? juce::Colour (0xff0d0e11) : lt::keyOff));
    g.fillRoundedRectangle (b, rad);
    g.setColour (on ? lt::gold.withAlpha (0.75f) : lt::line);
    g.drawRoundedRectangle (b, rad, 1.f);

    if (level > 0.01f) // key learning histogram
    {
        g.setColour (lt::gold.withAlpha (0.85f));
        g.fillRoundedRectangle (b.withTrimmedTop (b.getHeight() * (1.f - level)), rad);
    }

    g.setColour (level > 0.6f ? juce::Colour (0xff15130f) : (on ? lt::gold : (inScale ? lt::text.withAlpha (0.7f) : lt::dim.withAlpha (0.4f))));
    g.setFont (juce::FontOptions (blackKey ? 11.f : 13.f, juce::Font::plain));
    auto tb = getLocalBounds();
    g.drawText (getButtonText(), blackKey ? tb.withTrimmedBottom (6) : tb.withTrimmedTop (tb.getHeight() / 2).withTrimmedBottom (4), juce::Justification::centred);
}

//==============================================================================
void PitchGraph::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff0e0f13));
    g.fillRoundedRectangle (b, 12.f);
    g.setColour (lt::line);
    g.drawRoundedRectangle (b.reduced (0.5f), 12.f, 1.f);

    const auto& core = proc.core;
    const uint32_t wi = core.graphWriteIndex();
    const int span = std::min (atitune::PitchCorrector::kGraph - 8, (int) (4.0 / std::max (1e-4, core.hopSeconds())));

    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < span; i += 4)
    {
        const float v = core.graphIn (wi - (uint32_t) span + (uint32_t) i);
        if (v > 0.f) { lo = std::min (lo, v); hi = std::max (hi, v); }
    }
    if (hi > 0.f) viewCenter += ((lo + hi) * 0.5f - viewCenter) * 0.08f;
    const float semis = 15.f;
    const float top = viewCenter + semis * 0.5f;
    auto yOf = [&] (float m) { return b.getY() + (top - m) / semis * b.getHeight(); };
    const float labelW = 38.f;
    auto plot = b.withTrimmedLeft (labelW).withTrimmedRight (14.f);

    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (b.reduced (1.f).toNearestInt());

    const int kLo = (int) std::floor (viewCenter - semis * 0.5f) - 1, kHi = (int) std::ceil (viewCenter + semis * 0.5f) + 1;
    for (int k = kLo; k <= kHi; ++k)
    {
        if (! allowed[(size_t) (((k % 12) + 12) % 12)]) continue;
        const float y0 = yOf ((float) k + 0.5f), y1 = yOf ((float) k - 0.5f);
        g.setColour (lt::gold.withAlpha (0.045f));
        g.fillRect (juce::Rectangle<float> (b.getX() + labelW, y0, b.getWidth() - labelW, y1 - y0));
        g.setColour (lt::gold.withAlpha (0.20f));
        g.drawHorizontalLine ((int) yOf ((float) k), b.getX() + labelW, b.getRight());
        g.setColour (lt::dim);
        g.setFont (juce::FontOptions (11.f));
        g.drawText (midiName (k), juce::Rectangle<float> (b.getX() + 6.f, y0, labelW - 10.f, y1 - y0).toNearestInt(), juce::Justification::centredLeft);
    }

    auto trace = [&] (bool corrected, juce::Colour col, float thick, float glow)
    {
        juce::Path path;
        bool pen = false;
        for (int i = 0; i < span; ++i)
        {
            const uint32_t idx = wi - (uint32_t) span + (uint32_t) i;
            const float v = corrected ? core.graphOut (idx) : core.graphIn (idx);
            if (v <= 0.f) { pen = false; continue; }
            const float x = plot.getX() + plot.getWidth() * (float) i / (float) (span - 1), y = yOf (v);
            if (! pen) { path.startNewSubPath (x, y); pen = true; }
            else path.lineTo (x, y);
        }
        if (glow > 0.f)
        {
            g.setColour (col.withAlpha (0.07f));
            g.strokePath (path, juce::PathStrokeType (thick * 2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour (col);
        g.strokePath (path, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    trace (false, juce::Colours::white.withAlpha (0.32f), 1.2f, 0.f);
    trace (true, lt::gold, 2.2f, 1.f);

    // quiet legend
    g.setFont (caps (10.f));
    const float lx = b.getRight() - 170.f;
    g.setColour (juce::Colours::white.withAlpha (0.4f));
    g.fillEllipse (lx, 14.f, 6.f, 6.f);
    g.drawText ("YOU", juce::Rectangle<int> ((int) lx + 10, 9, 40, 16), juce::Justification::centredLeft);
    g.setColour (lt::gold);
    g.fillEllipse (lx + 60.f, 14.f, 6.f, 6.f);
    g.drawText ("CORRECTED", juce::Rectangle<int> ((int) lx + 70, 9, 90, 16), juce::Justification::centredLeft);
}

//==============================================================================
AtiTuneEditor::AtiTuneEditor (AtiTuneProcessor& p) : AudioProcessorEditor (&p), proc (p), graph (p)
{
    setLookAndFeel (&look);
    addAndMakeVisible (graph);

    setupKnob (retune, tRetune, "RETUNE SPEED", "Retune Speed: how fast the pitch snaps to the note. Left = robotic (T-Pain), right = natural.");
    setupKnob (humanize, tHumanize, "HUMANIZE", "Humanize: relaxes the correction on long, held notes so they keep a human feel.");
    setupKnob (flex, tFlex, "FLEX-TUNE", "Flex-Tune: leaves small natural drift alone and only fixes notes that are clearly off.");
    setupKnob (vibrato, tVibrato, "VIBRATO", "Vibrato: 0% flattens your vibrato (classic tuned sound), 100% keeps it, 200% exaggerates it.");
    setupKnob (mix, tMix, "MIX", "Mix: blend between your original voice and the tuned voice (latency-aligned).");
    setupKnob (transpose, tTranspose, "TRANSPOSE", "Transpose: shifts the corrected voice up or down in semitones.");
    setupKnob (refA, tRefA, "REF A", "Reference A: the tuning pitch of the song. Leave at 440 Hz unless the track is tuned differently.");
    setupKnob (gate, tGate, "INPUT GATE", "Input Gate: lower it if a quiet vocal is not tracked, raise it if breaths and noise trigger tuning.");

    auto att = [&] (std::unique_ptr<SA>& a, const char* id, juce::Slider& s)
    {
        a = std::make_unique<SA> (proc.apvts, id, s);
        if (auto* prm = proc.apvts.getParameter (id))
            s.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    };
    att (aRetune, "retune", retune);
    att (aHumanize, "humanize", humanize);
    att (aFlex, "flex", flex);
    att (aVibrato, "vibrato", vibrato);
    att (aMix, "mix", mix);
    att (aTranspose, "transpose", transpose);
    att (aRefA, "refA", refA);
    att (aGate, "gate", gate);
    for (auto* s : { &transpose, &refA, &gate }) s->setColour (juce::Slider::rotarySliderFillColourId, lt::dim.brighter (0.25f));

    auto setupCombo = [this] (juce::ComboBox& c, const juce::StringArray& items, const juce::String& hint)
    {
        c.addItemList (items, 1);
        addAndMakeVisible (c);
        hints.push_back ({ &c, hint });
    };
    juce::StringArray keys, scales, ranges { "Low voice - 14 ms", "Mid voice - 10 ms", "High voice - 6 ms" }, presetNames;
    for (auto* n : kNames) keys.add (n);
    for (int i = 0; i < atitune::NumScales; ++i) scales.add (atitune::scaleName (i));
    for (int i = 0; i < proc.getNumPrograms(); ++i) presetNames.add (proc.getProgramName (i));
    setupCombo (key, keys, "Key: the tonic of the song. Not sure? Use Detect Key.");
    setupCombo (scale, scales, "Scale: which notes are allowed. Switch off single notes on the keyboard below.");
    setupCombo (range, ranges, "Voice range: lower voices need more latency to track reliably. Restart playback to apply.");
    setupCombo (presets, presetNames, "Presets: starting points for the correction character. Key and scale are not changed.");
    presets.setTextWhenNothingSelected ("Presets");
    presets.onChange = [this] { if (presets.getSelectedItemIndex() >= 0) proc.setCurrentProgram (presets.getSelectedItemIndex()); };
    aKey = std::make_unique<CA> (proc.apvts, "key", key);
    aScale = std::make_unique<CA> (proc.apvts, "scale", scale);
    aRange = std::make_unique<CA> (proc.apvts, "range", range);

    addAndMakeVisible (midiBtn);
    hints.push_back ({ &midiBtn, "MIDI Target: notes held on a MIDI track become the only targets. With none held, the scale is used." });
    aMidi = std::make_unique<BA> (proc.apvts, "midi", midiBtn);

    keyBtn.onClick = [this] { onDetectKey(); };
    keyBtn.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (keyBtn);
    hints.push_back ({ &keyBtn, "Detect Key: press, play the vocal, press again. AtiTune sets Key and Scale for you." });
    keyInfo.setColour (juce::Label::textColourId, lt::dim);
    keyInfo.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (keyInfo);

    for (auto* l : { &lKey, &lScale })
    {
        l->setColour (juce::Label::textColourId, lt::dim);
        addAndMakeVisible (*l);
    }
    lKey.setText ("KEY", juce::dontSendNotification);
    lScale.setText ("SCALE", juce::dontSendNotification);

    hintLabel.setColour (juce::Label::textColourId, lt::dim);
    hintLabel.setJustificationType (juce::Justification::centredLeft);
    hintLabel.setText (kDefaultHint, juce::dontSendNotification);
    addAndMakeVisible (hintLabel);

    static const int whiteIdx[12] = { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };
    for (int pass = 0; pass < 2; ++pass) // white keys first so black keys sit on top
        for (int i = 0; i < 12; ++i)
        {
            const bool black = whiteIdx[i] < 0;
            if (black != (pass == 1)) continue;
            notes[i].setButtonText (kNames[i]);
            notes[i].blackKey = black;
            addAndMakeVisible (notes[i]);
            aNote[i] = std::make_unique<BA> (proc.apvts, "n" + juce::String (i), notes[i]);
            hints.push_back ({ &notes[i], "Keyboard: click a note to stop AtiTune from tuning to it." });
        }

    addMouseListener (this, true);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) kBaseW / kBaseH);
    setResizeLimits (630, 406, 1800, 1160);
    setSize (900, 580);
    startTimerHz (30);
}

AtiTuneEditor::~AtiTuneEditor()
{
    if (learning) proc.core.setLearning (false);
    setLookAndFeel (nullptr);
}

void AtiTuneEditor::setupKnob (juce::Slider& s, juce::Label& title, const juce::String& t, const juce::String& hint)
{
    s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    s.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
    s.setColour (juce::Slider::rotarySliderFillColourId, lt::gold);
    s.setPopupDisplayEnabled (false, false, nullptr);
    addAndMakeVisible (s);
    title.setText (t, juce::dontSendNotification);
    title.setJustificationType (juce::Justification::centred);
    title.setColour (juce::Label::textColourId, lt::dim);
    addAndMakeVisible (title);
    hints.push_back ({ &s, hint });
}

void AtiTuneEditor::showHint (const juce::String& t) { hintLabel.setText (t, juce::dontSendNotification); }

void AtiTuneEditor::mouseEnter (const juce::MouseEvent& e)
{
    for (auto& h : hints)
        if (h.first == e.eventComponent || h.first->isParentOf (e.eventComponent)) { showHint (h.second); return; }
}

void AtiTuneEditor::mouseExit (const juce::MouseEvent& e)
{
    for (auto& h : hints)
        if (h.first == e.eventComponent || h.first->isParentOf (e.eventComponent)) { showHint (kDefaultHint); return; }
}

void AtiTuneEditor::onDetectKey()
{
    if (! learning)
    {
        learning = true;
        proc.startKeyLearning();
        keyBtn.setButtonText ("STOP & DETECT");
        keyBtn.setColour (juce::TextButton::buttonColourId, lt::gold);
        keyBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff15130f));
        keyInfo.setText ("Play the vocal. The keys show which notes it hears.", juce::dontSendNotification);
        return;
    }
    learning = false;
    const auto r = proc.finishKeyLearning();
    keyBtn.setButtonText ("DETECT KEY");
    keyBtn.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    keyBtn.setColour (juce::TextButton::textColourOffId, lt::gold);
    if (r.ok)
        keyInfo.setText ("Detected " + juce::String (kNames[r.root]) + (r.minor ? " minor" : " major")
                             + " (same notes as " + juce::String (kNames[(r.root + (r.minor ? 3 : 9)) % 12]) + (r.minor ? " major)" : " minor)"),
                         juce::dontSendNotification);
    else
        keyInfo.setText ("Heard only " + juce::String (r.seconds, 1) + " s - need about 3 s. Try again.", juce::dontSendNotification);
}

void AtiTuneEditor::timerCallback()
{
    shownDetected = proc.core.dbgDetected.load (std::memory_order_relaxed);
    shownCents = proc.core.dbgCents.load (std::memory_order_relaxed);

    const auto scaleMask = atitune::scaleNotes (scale.getSelectedItemIndex(), key.getSelectedItemIndex());
    graph.allowed = proc.currentAllowedNotes();

    float mx = 0.f;
    if (learning)
        for (int i = 0; i < 12; ++i) mx = std::max (mx, proc.core.histogram (i));
    for (int i = 0; i < 12; ++i)
    {
        const bool inS = scaleMask[(size_t) i];
        const float lv = (learning && mx > 0.f) ? proc.core.histogram (i) / mx : 0.f;
        if (notes[i].inScale != inS || std::abs (notes[i].level - lv) > 0.01f)
        {
            notes[i].inScale = inS;
            notes[i].level = lv;
            notes[i].repaint();
        }
    }
    graph.repaint();
    const float s = (float) getWidth() / kBaseW;
    repaint (juce::Rectangle<int> ((int) (600 * s), (int) (290 * s), (int) (290 * s), (int) (70 * s)));
}

void AtiTuneEditor::paint (juce::Graphics& g)
{
    const float s = (float) getWidth() / kBaseW;
    g.fillAll (lt::bg);

    // wordmark
    g.setColour (lt::text);
    g.setFont (juce::FontOptions (25.f * s, juce::Font::plain).withKerningFactor (0.06f));
    g.drawText ("AtiTune", juce::Rectangle<float> (24 * s, 12 * s, 150 * s, 36 * s).toNearestInt(), juce::Justification::centredLeft);
    g.setColour (lt::gold);
    g.fillEllipse (118 * s, 33 * s, 5.f * s, 5.f * s);

    // hairlines
    g.setColour (lt::line);
    g.fillRect (juce::Rectangle<float> (560 * s, 388 * s, 1.f, 110 * s));
    g.fillRect (juce::Rectangle<float> (20 * s, 524 * s, 860 * s, 1.f));

    // readout: you -> it becomes
    const bool voiced = shownDetected > 0.f;
    const float rx = 604 * s, ry = 292 * s;
    g.setFont (caps (9.5f * s, true));
    g.setColour (lt::dim);
    g.drawText ("YOU", juce::Rectangle<float> (rx, ry, 70 * s, 12 * s).toNearestInt(), juce::Justification::centredLeft);
    g.drawText ("OUTPUT", juce::Rectangle<float> (rx + 130 * s, ry, 70 * s, 12 * s).toNearestInt(), juce::Justification::centredLeft);
    if (voiced)
    {
        const int nearest = (int) std::lround (shownDetected);
        const int cents = juce::roundToInt ((shownDetected - (float) nearest) * 100.f);
        const int out = (int) std::lround (shownDetected + shownCents / 100.f);
        g.setColour (lt::text);
        g.setFont (juce::FontOptions (28.f * s, juce::Font::plain));
        g.drawText (midiName (nearest), juce::Rectangle<float> (rx, ry + 12 * s, 80 * s, 36 * s).toNearestInt(), juce::Justification::centredLeft);
        g.setColour (lt::gold);
        g.drawText (midiName (out), juce::Rectangle<float> (rx + 130 * s, ry + 12 * s, 80 * s, 36 * s).toNearestInt(), juce::Justification::centredLeft);
        g.setColour (lt::dim);
        g.setFont (juce::FontOptions (11.f * s));
        g.drawText ((cents > 0 ? "+" : "") + juce::String (cents) + " cents", juce::Rectangle<float> (rx, ry + 48 * s, 90 * s, 14 * s).toNearestInt(), juce::Justification::centredLeft);
        const int shift = juce::roundToInt (shownCents);
        g.drawText ((shift > 0 ? "+" : "") + juce::String (shift) + " cents", juce::Rectangle<float> (rx + 130 * s, ry + 48 * s, 90 * s, 14 * s).toNearestInt(), juce::Justification::centredLeft);
        // arrow
        juce::Path a;
        const float ay = ry + 30 * s;
        a.startNewSubPath (rx + 84 * s, ay);
        a.lineTo (rx + 116 * s, ay);
        a.lineTo (rx + 110 * s, ay - 4 * s);
        a.startNewSubPath (rx + 116 * s, ay);
        a.lineTo (rx + 110 * s, ay + 4 * s);
        g.setColour (lt::dim);
        g.strokePath (a, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else
    {
        g.setColour (lt::dim);
        g.setFont (juce::FontOptions (13.f * s));
        g.drawText ("waiting for a voice", juce::Rectangle<float> (rx, ry + 16 * s, 220 * s, 30 * s).toNearestInt(), juce::Justification::centredLeft);
    }
}

void AtiTuneEditor::resized()
{
    const float s = (float) getWidth() / kBaseW;
    auto R = [s] (float x, float y, float w, float h) { return juce::Rectangle<int> (juce::roundToInt (x * s), juce::roundToInt (y * s), juce::roundToInt (w * s), juce::roundToInt (h * s)); };

    // top bar
    presets.setBounds (R (560, 15, 150, 30));
    keyBtn.setBounds (R (722, 15, 158, 30));
    keyBtn.setButtonText (learning ? "STOP & DETECT" : "DETECT KEY");
    keyInfo.setBounds (R (200, 12, 350, 36));
    keyInfo.setJustificationType (juce::Justification::centredRight);
    keyInfo.setFont (juce::FontOptions (12.f * s));

    graph.setBounds (R (20, 62, 860, 216));

    // keyboard + key / scale
    const float kx = 20, ky = 296, kw = 40, kh = 62;
    static const int whiteIdx[12] = { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };
    static const int blackAfter[12] = { -1, 0, -1, 1, -1, -1, 3, -1, 4, -1, 5, -1 };
    for (int i = 0; i < 12; ++i)
    {
        if (whiteIdx[i] >= 0) notes[i].setBounds (R (kx + whiteIdx[i] * kw, ky, kw, kh));
        else notes[i].setBounds (R (kx + (blackAfter[i] + 1) * kw - 12, ky, 24, 36));
    }
    lKey.setBounds (R (322, 292, 60, 12));
    key.setBounds (R (322, 308, 86, 30));
    lScale.setBounds (R (420, 292, 60, 12));
    scale.setBounds (R (420, 308, 150, 30));
    for (auto* l : { &lKey, &lScale }) l->setFont (caps (9.5f * s, true));

    // knobs: five primary, three secondary
    juce::Slider* ks[8] = { &retune, &humanize, &flex, &vibrato, &mix, &transpose, &refA, &gate };
    juce::Label* ts[8] = { &tRetune, &tHumanize, &tFlex, &tVibrato, &tMix, &tTranspose, &tRefA, &tGate };
    for (int i = 0; i < 8; ++i)
    {
        const bool primary = i < 5;
        const float cw = primary ? 104.f : 100.f;
        const float x = primary ? 20 + i * cw : 580 + (i - 5) * cw;
        ts[i]->setBounds (R (x, 372, cw, 14));
        ts[i]->setFont (caps ((primary ? 10.5f : 9.5f) * s, true));
        if (primary) ks[i]->setBounds (R (x + 4, 388, cw - 8, 130));
        else ks[i]->setBounds (R (x + 12, 398, cw - 24, 112));
        ks[i]->setTextBoxStyle (juce::Slider::TextBoxBelow, false, juce::roundToInt (92 * s), juce::roundToInt (22 * s));
    }

    // bottom bar
    hintLabel.setBounds (R (20, 534, 560, 30));
    hintLabel.setFont (juce::FontOptions (12.f * s));
    midiBtn.setBounds (R (604, 536, 120, 26));
    range.setBounds (R (738, 535, 142, 28));
}
