// Serum-style drag-and-drop modulation: drag a source chip (MW, ENV 2, LFO, VELO) onto a knob.
// The arc on the knob's ring IS the modulation: drag the ring up/down to set the depth,
// right-click any knob to type exact values.
#pragma once

#include "LookAndFeel.h"
#include "../dsp/WavetableSynth.h"

namespace fmws
{
struct ModHost
{
    std::function<juce::Array<ModSlot> (int target)> modsFor;
    std::function<void (int src, int target)> add;
    std::function<void (int src, int target, float amt)> setAmount;
    std::function<void (int src, int target, bool bipolar)> setBipolar;
    std::function<void (int src, int target)> remove;
    std::function<void()> beginGesture;
};

inline int parseModDrag (const juce::var& desc)
{
    const auto s = desc.toString();
    return s.startsWith ("mod:") ? s.substring (4).getIntValue() : -1;
}

inline juce::String pctText (float a) { return (a > 0 ? "+" : "") + juce::String (a * 100.0f, std::abs (a) < 0.1f ? 1 : 0) + "%"; }

// --------------------------------------------------------------------------
// Right-click panel: type the value, and every modulation amount on this control
// --------------------------------------------------------------------------
class ValuePanel : public juce::Component
{
public:
    ValuePanel (juce::Slider& s, const juce::String& title, ModHost* h, int target)
        : slider (&s), host (h), modTarget (target), name (title)
    {
        setLookAndFeel (&s.getLookAndFeel());
        styleEditor (valueEd);
        valueEd.setText (s.getTextFromValue (s.getValue()), false);
        valueEd.onReturnKey = [this] { applyValue(); if (auto* cb = findParentComponentOfClass<juce::CallOutBox>()) cb->dismiss(); };
        valueEd.onFocusLost = [this] { applyValue(); };
        addAndMakeVisible (valueEd);
        rebuildMods();
    }
    ~ValuePanel() override { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::text); g.setFont (theme::label (14.0f));
        g.drawText (name, 10, 6, getWidth() - 20, 18, juce::Justification::centredLeft);
        g.setColour (theme::textDim); g.setFont (theme::label (11.0f));
        g.drawText ("VALUE", 10, 30, 60, 22, juce::Justification::centredLeft);
        if (! rows.isEmpty())
        {
            g.drawText ("MODULATION", 10, 60, 120, 14, juce::Justification::centredLeft);
            for (auto* r : rows)
            {
                g.setColour (theme::modColour (r->source));
                g.fillEllipse (14.0f, (float) r->y + 7.5f, 7.0f, 7.0f);
                g.setFont (theme::label (12.0f));
                g.drawText (modSourceName (r->source), 26, r->y, 70, 22, juce::Justification::centredLeft);
            }
        }
        g.setColour (theme::textDim.withAlpha (0.8f)); g.setFont (theme::thin (12.5f));
        g.drawText ("Type and press Enter", 10, getHeight() - 18, getWidth() - 20, 14, juce::Justification::centredLeft);
    }

    void resized() override
    {
        valueEd.setBounds (70, 30, getWidth() - 80, 22);
        for (auto* r : rows)
        {
            r->amount.setBounds (98, r->y, 62, 22);
            r->bi.setBounds (164, r->y, 30, 22);
            r->del.setBounds (198, r->y, 22, 22);
        }
    }

private:
    struct Row
    {
        int source = 0, y = 0;
        juce::TextEditor amount; juce::TextButton bi { "BI" }, del { "X" };
    };

    static void styleEditor (juce::TextEditor& e)
    {
        e.setFont (theme::value (13.0f));
        e.setJustification (juce::Justification::centredLeft);
        e.setColour (juce::TextEditor::backgroundColourId, theme::inset);
        e.setColour (juce::TextEditor::textColourId, theme::text);
        e.setColour (juce::TextEditor::outlineColourId, theme::panelEdge);
        e.setColour (juce::TextEditor::focusedOutlineColourId, theme::waveBlue);
        e.setIndents (6, 3);
        e.setSelectAllWhenFocused (true);
    }

    void applyValue()
    {
        if (slider == nullptr) return;
        const auto t = valueEd.getText().trim();
        if (t.isEmpty()) return;
        slider->setValue (slider->getValueFromText (t), juce::sendNotificationSync);
        valueEd.setText (slider->getTextFromValue (slider->getValue()), false);
    }

    void rebuildMods()
    {
        rows.clear();
        int y = 78;
        if (host != nullptr && modTarget >= 0)
            for (auto& m : host->modsFor (modTarget))
            {
                auto* r = rows.add (new Row());
                r->source = m.source; r->y = y; y += 26;
                styleEditor (r->amount);
                r->amount.setText (pctText (m.amount), false);
                const int s = m.source;
                auto apply = [this, r, s]
                {
                    auto t = r->amount.getText().retainCharacters ("-+.0123456789");
                    if (t.isEmpty()) return;
                    const float v = juce::jlimit (-1.0f, 1.0f, t.getFloatValue() / 100.0f);
                    host->beginGesture(); host->setAmount (s, modTarget, v);
                    r->amount.setText (pctText (v), false);
                    if (slider) slider->repaint();
                };
                r->amount.onReturnKey = apply;
                r->amount.onFocusLost = apply;
                r->bi.setClickingTogglesState (true);
                r->bi.setToggleState (m.bipolar, juce::dontSendNotification);
                r->bi.setTooltip ("Bipolar: modulate both ways around the knob (an LFO then swings above AND below)");
                r->bi.onClick = [this, r, s] { host->setBipolar (s, modTarget, r->bi.getToggleState()); if (slider) slider->repaint(); };
                r->del.setTooltip ("Remove");
                juce::Component::SafePointer<ValuePanel> safeSelf (this); // made out here: MSVC can't form it inside a nested lambda
                r->del.onClick = [this, s, safeSelf]
                {
                    host->remove (s, modTarget);
                    if (slider) slider->repaint();
                    juce::MessageManager::callAsync ([safeSelf]
                        { if (auto* p = safeSelf.getComponent()) { p->rebuildMods(); p->resized(); p->repaint(); } });
                };
                for (auto* c : std::initializer_list<juce::Component*> { &r->amount, &r->bi, &r->del }) addAndMakeVisible (c);
            }
        setSize (230, (rows.isEmpty() ? 60 : y) + 22);
    }

    juce::Component::SafePointer<juce::Slider> slider;
    ModHost* host;
    int modTarget;
    juce::String name;
    juce::TextEditor valueEd;
    juce::OwnedArray<Row> rows;
};

inline void showValuePanel (juce::Slider& s, const juce::String& title, ModHost* host = nullptr, int target = -1)
{
    auto panel = std::make_unique<ValuePanel> (s, title, host, target);
    juce::CallOutBox::launchAsynchronously (std::move (panel), s.getScreenBounds(), nullptr);
}

// --------------------------------------------------------------------------
// A knob that opens the type-in panel on right-click
// --------------------------------------------------------------------------
class TypeKnob : public juce::Slider
{
public:
    juce::String title;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { showValuePanel (*this, title.isNotEmpty() ? title : getName()); return; }
        juce::Slider::mouseDown (e);
    }
};

// --------------------------------------------------------------------------
class ModSourceChip : public juce::Component, public juce::SettableTooltipClient
{
public:
    ModSourceChip (int src, const juce::String& text) : source (src), name (text)
    {
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        setTooltip ("Drag onto a knob (or the wave display) to modulate it with " + juce::String (modSourceName (src)));
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        const auto c = theme::modColour (source);
        g.setColour (theme::stripText.withAlpha (hover ? 1.0f : 0.88f));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        // thin drag cross at the left, text centred in the pill
        auto ic = r.withWidth (r.getHeight()).reduced (r.getHeight() * 0.3f).translated (2.0f, 0.0f);
        g.setColour (c);
        g.drawLine (ic.getX(), ic.getCentreY(), ic.getRight(), ic.getCentreY(), 1.0f);
        g.drawLine (ic.getCentreX(), ic.getY(), ic.getCentreX(), ic.getBottom(), 1.0f);
        g.setFont (theme::label (11.5f));
        g.drawText (name, r.withTrimmedLeft (ic.getRight() - r.getX()).withTrimmedRight (ic.getWidth() * 0.6f), juce::Justification::centred);
    }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 3) return;
        if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! dc->isDragAndDropActive())
            {
                juce::Image img (juce::Image::ARGB, 18, 18, true);
                { juce::Graphics g (img); g.setColour (theme::modColour (source)); g.fillEllipse (2, 2, 14, 14); g.setColour (juce::Colours::white); g.drawEllipse (2, 2, 14, 14, 1.5f); }
                dc->startDragging ("mod:" + juce::String (source), this, juce::ScaledImage (img), true);
            }
    }
    const int source;
private:
    juce::String name; bool hover = false;
};

// --------------------------------------------------------------------------
class ModKnob : public TypeKnob, public juce::DragAndDropTarget
{
public:
    ModKnob (const juce::String& labelText, int modTarget, ModHost* h, bool onStrip = true)
        : label (labelText), target (modTarget), host (h)
    {
        setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        setPopupDisplayEnabled (true, true, nullptr);
        setRotaryParameters (KnobGeom::a0, KnobGeom::a1, true);
        getProperties().set ("strip", onStrip);
        setVelocityBasedMode (false);
        setMouseDragSensitivity (220);
    }

    void paint (juce::Graphics& g) override
    {
        auto area = knobArea();
        getLookAndFeel().drawRotarySlider (g, (int) area.getX(), (int) area.getY(), (int) area.getWidth(), (int) area.getHeight(),
                                           (float) valueToProportionOfLength (getValue()), KnobGeom::a0, KnobGeom::a1, *this);
        if (target >= 0 && host != nullptr) paintMods (g, area);
        if (dropHover)
        {
            auto k = KnobGeom::of (area);
            g.setColour (theme::modColour (dropSource).withAlpha (0.35f));
            g.fillEllipse (k.c.x - k.r, k.c.y - k.r, k.r * 2, k.r * 2);
        }
        const bool onStrip = (bool) getProperties().getWithDefault ("strip", false);
        g.setColour (onStrip ? theme::stripText : theme::textDim);
        g.setFont (theme::label (11.5f));
        g.drawText (label, getLocalBounds().removeFromBottom (13), juce::Justification::centred);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        if (! ringDrag) return;
        // live readout while dragging the depth
        auto mods = host->modsFor (target);
        for (auto& m : mods)
            if (m.source == activeSource)
            {
                const auto txt = pctText (m.amount);
                auto f = theme::value (12.0f);
                const float w = (float) juce::GlyphArrangement::getStringWidthInt (f, txt) + 10.0f;
                auto r = juce::Rectangle<float> (w, 17).withCentre (knobArea().getCentre());
                g.setColour (juce::Colour (0xf0151a1d)); g.fillRoundedRectangle (r, 3.0f);
                g.setColour (theme::modColour (m.source)); g.drawRoundedRectangle (r, 3.0f, 1.0f);
                g.setFont (f); g.drawText (txt, r, juce::Justification::centred);
            }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        TypeKnob::mouseMove (e);
        const int s = ringHit (e.position);
        if (s != hoverSource) { hoverSource = s; setMouseCursor (s >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor); repaint(); }
    }
    void mouseExit (const juce::MouseEvent& e) override { TypeKnob::mouseExit (e); if (hoverSource >= 0) { hoverSource = -1; setMouseCursor (juce::MouseCursor::NormalCursor); repaint(); } }

    void mouseDown (const juce::MouseEvent& e) override
    {
        ringDrag = false;
        if (target >= 0 && host != nullptr)
        {
            if (e.mods.isPopupMenu()) { showValuePanel (*this, label, host, target); return; }
            const int s = ringHit (e.position);
            if (s >= 0)
            {
                ringDrag = true; activeSource = s;
                for (auto& m : host->modsFor (target)) if (m.source == s) ringStart = m.amount;
                if (host->beginGesture) host->beginGesture();
                repaint();
                return;
            }
        }
        TypeKnob::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! ringDrag) { TypeKnob::mouseDrag (e); return; }
        const float delta = (float) -e.getDistanceFromDragStartY() / (e.mods.isShiftDown() ? 800.0f : 160.0f);
        host->setAmount (activeSource, target, juce::jlimit (-1.0f, 1.0f, ringStart + delta));
        repaint();
    }
    void mouseUp (const juce::MouseEvent& e) override { if (! ringDrag) TypeKnob::mouseUp (e); ringDrag = false; repaint(); }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int s = ringHit (e.position);
        if (s >= 0) { host->beginGesture(); host->setAmount (s, target, 0.0f); repaint(); return; } // double-click ring = zero depth
        TypeKnob::mouseDoubleClick (e);
    }

    bool isInterestedInDragSource (const SourceDetails& d) override { return target >= 0 && parseModDrag (d.description) >= 0; }
    void itemDragEnter (const SourceDetails& d) override { dropHover = true; dropSource = parseModDrag (d.description); repaint(); }
    void itemDragExit (const SourceDetails&) override { dropHover = false; repaint(); }
    void itemDropped (const SourceDetails& d) override
    {
        dropHover = false;
        const int s = parseModDrag (d.description);
        if (s >= 0 && host) { host->add (s, target); activeSource = s; }
        repaint();
    }

    juce::String label;
    const int target;

private:
    juce::Rectangle<float> knobArea() const
    {
        auto b = getLocalBounds().toFloat().withTrimmedBottom (13);
        const float s = juce::jmin (b.getWidth(), b.getHeight());
        return b.withSizeKeepingCentre (s, s);
    }

    float ringRadius (int index, const KnobGeom& k) const { return k.valR - (float) index * 3.6f; }

    // which modulation's ring is under the mouse (rings sit outside the knob body)
    int ringHit (juce::Point<float> p) const
    {
        if (target < 0 || host == nullptr) return -1;
        auto mods = host->modsFor (target);
        if (mods.isEmpty()) return -1;
        auto k = KnobGeom::of (knobArea());
        const float d = p.getDistanceFrom (k.c);
        if (d < k.body + 1.0f || d > k.r + 4.0f) return -1;
        int best = 0; float bestD = 1e9f;
        for (int i = 0; i < mods.size(); ++i)
        {
            const float dd = std::abs (d - ringRadius (i, k));
            if (dd < bestD) { bestD = dd; best = i; }
        }
        return mods[best].source;
    }

    void paintMods (juce::Graphics& g, juce::Rectangle<float> area)
    {
        auto mods = host->modsFor (target);
        if (mods.isEmpty()) return;
        auto k = KnobGeom::of (area);
        const float v = (float) valueToProportionOfLength (getValue());
        auto angle = [] (float p) { return KnobGeom::a0 + juce::jlimit (0.0f, 1.0f, p) * (KnobGeom::a1 - KnobGeom::a0); };
        for (int i = 0; i < mods.size(); ++i)
        {
            auto& m = mods.getReference (i);
            const float rad = ringRadius (i, k);
            const float lo = m.bipolar ? v - std::abs (m.amount) : juce::jmin (v, v + m.amount);
            const float hi = m.bipolar ? v + std::abs (m.amount) : juce::jmax (v, v + m.amount);
            const bool hot = m.source == hoverSource || (ringDrag && m.source == activeSource);
            const auto c = theme::modColour (m.source);
            juce::Path p; p.addCentredArc (k.c.x, k.c.y, rad, rad, 0, angle (lo), angle (hi), true);
            g.setColour (c.withAlpha (hot ? 1.0f : 0.9f));
            g.strokePath (p, juce::PathStrokeType (hot ? 3.6f : 2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
            // a handle at the far end you can see and grab
            const float endA = angle (m.amount >= 0 ? hi : lo);
            const auto dir = juce::Point<float> (std::sin (endA), -std::cos (endA));
            g.fillEllipse (juce::Rectangle<float> (hot ? 6.0f : 4.5f, hot ? 6.0f : 4.5f).withCentre (k.c + dir * rad));
        }
    }

    ModHost* host;
    bool ringDrag = false, dropHover = false;
    int activeSource = -1, dropSource = 0, hoverSource = -1;
    float ringStart = 0;
};

// --------------------------------------------------------------------------
class LfoView : public juce::Component
{
public:
    std::function<int()> getShape;
    std::function<float()> getPhase;
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::stripText.withAlpha (0.92f)); g.fillRoundedRectangle (r, 3.0f);
        if (! getShape) return;
        auto a = r.reduced (5, 6);
        const int shape = getShape();
        auto val = [shape] (double ph) { return shape == lfoSampleHold ? (float) std::sin (std::floor (ph * 6) * 2.1) : lfoValue (shape, ph, 0); };
        juce::Path p;
        for (int i = 0; i <= 64; ++i)
        {
            const double ph = i / 64.0;
            const float x = a.getX() + a.getWidth() * (float) ph, y = a.getCentreY() - val (ph) * a.getHeight() * 0.5f;
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (theme::modColour (srcLfo).withAlpha (0.85f)); g.strokePath (p, juce::PathStrokeType (1.4f));
        if (getPhase)
        {
            const float ph = getPhase();
            g.setColour (juce::Colours::white);
            g.fillEllipse (juce::Rectangle<float> (5, 5).withCentre ({ a.getX() + a.getWidth() * ph, a.getCentreY() - val (ph) * a.getHeight() * 0.5f }));
        }
    }
};

class EnvView : public juce::Component
{
public:
    std::function<std::array<float, 4>()> getAdsr;                 // attack s, decay s, sustain 0..1, release s
    std::function<std::array<float, 3>()> getPlayhead;             // seconds since note-on (-1 = idle), seconds since release (-1 = held), level
    juce::Colour colour = theme::modColour (srcEnv2);

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::stripText.withAlpha (0.92f)); g.fillRoundedRectangle (r, 3.0f);
        if (! getAdsr) return;
        const auto a = r.reduced (5, 6);
        const auto adsr = getAdsr();
        const auto geo = layout (a, adsr);
        juce::Path p;
        p.startNewSubPath (geo.x0, a.getBottom());
        p.lineTo (geo.xA, a.getY());
        p.lineTo (geo.xD, geo.ySus);
        p.lineTo (geo.xS, geo.ySus);
        p.lineTo (geo.xR, a.getBottom());
        g.setColour (colour.withAlpha (0.18f));
        juce::Path f (p); f.lineTo (geo.x0, a.getBottom()); f.closeSubPath(); g.fillPath (f);
        g.setColour (colour.withAlpha (0.9f)); g.strokePath (p, juce::PathStrokeType (1.4f));

        if (! getPlayhead) return;
        const auto ph = getPlayhead();
        if (ph[0] < 0) return;
        const float t = ph[0], tr = ph[1], lvl = juce::jlimit (0.0f, 1.0f, ph[2]);
        float x;
        if (tr >= 0)                    x = geo.xS + (geo.xR - geo.xS) * juce::jlimit (0.0f, 1.0f, tr / juce::jmax (0.001f, adsr[3]));
        else if (t < adsr[0])           x = geo.x0 + (geo.xA - geo.x0) * t / juce::jmax (0.001f, adsr[0]);
        else if (t < adsr[0] + adsr[1]) x = geo.xA + (geo.xD - geo.xA) * (t - adsr[0]) / juce::jmax (0.001f, adsr[1]);
        else                            x = geo.xD + (geo.xS - geo.xD) * 0.5f; // holding at sustain
        g.setColour (juce::Colours::white);
        g.fillEllipse (juce::Rectangle<float> (5, 5).withCentre ({ x, a.getBottom() - lvl * a.getHeight() }));
    }

private:
    struct Geo { float x0, xA, xD, xS, xR, ySus; };
    static Geo layout (juce::Rectangle<float> a, const std::array<float, 4>& adsr)
    {
        auto w = [] (float sec) { return std::sqrt (juce::jmax (0.0f, sec)) + 0.05f; }; // squash long times so short ones stay visible
        const float wa = w (adsr[0]), wd = w (adsr[1]), ws = 0.6f, wr = w (adsr[3]);
        const float sx = a.getWidth() / (wa + wd + ws + wr);
        Geo g;
        g.x0 = a.getX(); g.xA = g.x0 + wa * sx; g.xD = g.xA + wd * sx; g.xS = g.xD + ws * sx; g.xR = g.xS + wr * sx;
        g.ySus = a.getBottom() - adsr[2] * a.getHeight();
        return g;
    }
};

// --------------------------------------------------------------------------
// Mod wheel drawn like a hardware wheel: a ribbed drum in a slot that rolls as you drag
// --------------------------------------------------------------------------
class ModWheelView : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<float()> get;
    std::function<void (float)> set;
    ModWheelView() { setTooltip ("Mod wheel - drag up/down (follows CC1 from your keyboard). Double-click to reset."); setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        // slot
        g.setColour (theme::stripText); g.fillRoundedRectangle (r, 5.0f);
        auto drum = r.reduced (4.0f, 3.0f);
        // cylinder shading: dark at the top/bottom edges, lit in the middle
        juce::ColourGradient cg (juce::Colour (0xff0e1113), 0, drum.getY(), juce::Colour (0xff0e1113), 0, drum.getBottom(), false);
        cg.addColour (0.5, juce::Colour (0xff4a555c));
        cg.addColour (0.3, juce::Colour (0xff2e363b));
        cg.addColour (0.7, juce::Colour (0xff2e363b));
        g.setGradientFill (cg); g.fillRoundedRectangle (drum, 4.0f);

        const float v = get ? get() : 0.0f;
        // ribs roll with the value; spacing shrinks toward the edges like a real drum
        const float roll = v * 2.4f;
        for (int i = -12; i <= 12; ++i)
        {
            const float a = (float) i * 0.13f + std::fmod (roll, 0.13f) - 0.065f;
            if (std::abs (a) > 1.45f) continue;
            const float y = drum.getCentreY() + std::sin (a) * drum.getHeight() * 0.5f;
            const float shade = std::cos (a);
            g.setColour (juce::Colours::black.withAlpha (0.45f * shade));
            g.fillRect (drum.getX() + 1, y, drum.getWidth() - 2, 1.2f);
            g.setColour (juce::Colours::white.withAlpha (0.06f * shade));
            g.fillRect (drum.getX() + 1, y + 1.2f, drum.getWidth() - 2, 0.8f);
        }
        // position mark (painted line on the wheel) - rides the drum from bottom (0) to top (1)
        const float a = (0.5f - v) * 2.6f;
        const float y = drum.getCentreY() + std::sin (a) * drum.getHeight() * 0.48f;
        g.setColour (theme::modColour (srcModWheel).withAlpha (0.35f + 0.65f * std::cos (a)));
        g.fillRoundedRectangle (drum.getX() + 2, y - 1.5f, drum.getWidth() - 4, 3.0f, 1.5f);
        // value text
        g.setColour (theme::stripText); g.setFont (theme::value (10.5f));
        juce::ignoreUnused (r);
    }
    void mouseDown (const juce::MouseEvent&) override { start = get ? get() : 0.0f; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (set) set (juce::jlimit (0.0f, 1.0f, start - (float) e.getDistanceFromDragStartY() / ((float) getHeight() * (e.mods.isShiftDown() ? 4.0f : 1.2f))));
        repaint();
    }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (set && get) set (juce::jlimit (0.0f, 1.0f, get() + w.deltaY * 0.25f));
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (set) set (0.0f); repaint(); }
private:
    float start = 0;
};
} // namespace fmws
