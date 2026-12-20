// Serum-style drag-and-drop modulation: drag a source chip (ENV 2, LFO, MOD WHEEL, VELOCITY)
// onto a knob. Its coloured ring shows the depth; drag the ring to change it, right-click for options.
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
    std::function<void (int src, int target)> remove;
    std::function<void()> beginGesture;
};

inline int parseModDrag (const juce::var& desc)
{
    const auto s = desc.toString();
    return s.startsWith ("mod:") ? s.substring (4).getIntValue() : -1;
}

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
        g.setColour (theme::stripText.withAlpha (hover ? 0.95f : 0.85f));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        // drag glyph: four-way arrows
        auto ic = r.removeFromLeft (r.getHeight()).reduced (r.getHeight() * 0.26f);
        g.setColour (c);
        g.drawLine (ic.getX(), ic.getCentreY(), ic.getRight(), ic.getCentreY(), 1.6f);
        g.drawLine (ic.getCentreX(), ic.getY(), ic.getCentreX(), ic.getBottom(), 1.6f);
        g.fillEllipse (ic.getCentreX() - 2.2f, ic.getCentreY() - 2.2f, 4.4f, 4.4f);
        g.setFont (theme::label (12.0f));
        g.drawText (name, r.withTrimmedRight (6), juce::Justification::centredLeft);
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
class ModKnob : public juce::Slider, public juce::DragAndDropTarget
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
        auto& lf = getLookAndFeel();
        lf.drawRotarySlider (g, (int) area.getX(), (int) area.getY(), (int) area.getWidth(), (int) area.getHeight(),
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

    // ring drag = modulation depth of the selected source
    void mouseDown (const juce::MouseEvent& e) override
    {
        ringDrag = false;
        if (target >= 0 && host != nullptr)
        {
            auto mods = host->modsFor (target);
            if (e.mods.isPopupMenu()) { showMenu (mods); return; }
            auto k = KnobGeom::of (knobArea());
            const float d = e.position.getDistanceFrom (k.c);
            if (! mods.isEmpty() && d > k.body + 1.0f && d <= k.r + 3.0f)
            {
                ringDrag = true;
                auto it = std::find_if (mods.begin(), mods.end(), [&] (const ModSlot& m) { return m.source == activeSource; });
                if (it == mods.end()) activeSource = mods.getLast().source;
                ringStart = (float) (it == mods.end() ? mods.getLast().amount : it->amount);
                if (host->beginGesture) host->beginGesture();
                return;
            }
        }
        juce::Slider::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! ringDrag) { juce::Slider::mouseDrag (e); return; }
        const float delta = (float) (e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY()) / (e.mods.isShiftDown() ? 600.0f : 150.0f);
        host->setAmount (activeSource, target, juce::jlimit (-1.0f, 1.0f, ringStart + delta));
        repaint();
    }
    void mouseUp (const juce::MouseEvent& e) override { if (! ringDrag) juce::Slider::mouseUp (e); ringDrag = false; }
    void mouseDoubleClick (const juce::MouseEvent& e) override { if (! ringDrag) juce::Slider::mouseDoubleClick (e); }

    // DnD target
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

    void paintMods (juce::Graphics& g, juce::Rectangle<float> area)
    {
        auto mods = host->modsFor (target);
        if (mods.isEmpty()) return;
        auto k = KnobGeom::of (area);
        const float v = (float) valueToProportionOfLength (getValue());
        float rad = k.modR;
        for (auto& m : mods)
        {
            const float end = juce::jlimit (0.0f, 1.0f, v + m.amount);
            const float aA = KnobGeom::a0 + v * (KnobGeom::a1 - KnobGeom::a0);
            const float aB = KnobGeom::a0 + end * (KnobGeom::a1 - KnobGeom::a0);
            juce::Path p; p.addCentredArc (k.c.x, k.c.y, rad, rad, 0, juce::jmin (aA, aB), juce::jmax (aA, aB), true);
            const auto c = theme::modColour (m.source);
            g.setColour (c.withAlpha (m.source == activeSource ? 1.0f : 0.75f));
            g.strokePath (p, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            // handle dot at the end
            const auto dir = juce::Point<float> (std::sin (aB), -std::cos (aB));
            g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (k.c + dir * rad));
            rad -= 3.0f;
        }
    }

    void showMenu (const juce::Array<ModSlot>& mods)
    {
        juce::PopupMenu m;
        m.addSectionHeader (label + "  MODULATION");
        if (mods.isEmpty()) m.addItem ("Drag ENV 2, LFO, MOD WHEEL or VELOCITY here", false, false, [] {});
        for (auto& md : mods)
        {
            juce::PopupMenu sub;
            const int s = md.source; const float a = md.amount;
            for (float v : { 1.0f, 0.75f, 0.5f, 0.25f, -0.25f, -0.5f, -1.0f })
                sub.addItem (juce::String (v * 100.0f, 0) + " %", true, std::abs (a - v) < 0.005f, [this, s, v] { host->beginGesture(); host->setAmount (s, target, v); repaint(); });
            sub.addSeparator();
            sub.addItem ("Invert", [this, s, a] { host->beginGesture(); host->setAmount (s, target, -a); repaint(); });
            sub.addItem ("Remove", [this, s] { host->remove (s, target); repaint(); });
            m.addSubMenu (juce::String (modSourceName (s)) + "   " + (a >= 0 ? "+" : "") + juce::String (a * 100.0f, 0) + " %", sub);
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }

    ModHost* host;
    bool ringDrag = false, dropHover = false;
    int activeSource = -1, dropSource = 0;
    float ringStart = 0;
};

// --------------------------------------------------------------------------
// LFO shape with a moving dot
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
        juce::Path p;
        for (int i = 0; i <= 64; ++i)
        {
            const double ph = i / 64.0;
            const float v = shape == lfoSampleHold ? (float) std::sin (std::floor (ph * 6) * 2.1) : lfoValue (shape, ph, 0);
            const float x = a.getX() + a.getWidth() * (float) ph, y = a.getCentreY() - v * a.getHeight() * 0.5f;
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        const auto c = theme::modColour (srcLfo);
        g.setColour (c.withAlpha (0.85f)); g.strokePath (p, juce::PathStrokeType (1.4f));
        if (getPhase)
        {
            const float ph = getPhase();
            const float v = shape == lfoSampleHold ? (float) std::sin (std::floor (ph * 6) * 2.1) : lfoValue (shape, ph, 0);
            g.setColour (juce::Colours::white);
            g.fillEllipse (juce::Rectangle<float> (5, 5).withCentre ({ a.getX() + a.getWidth() * ph, a.getCentreY() - v * a.getHeight() * 0.5f }));
        }
    }
};

// ADSR curve preview
class EnvView : public juce::Component
{
public:
    std::function<std::array<float, 4>()> getAdsr; // a, d (s), s (0..1), r
    std::function<float()> getLevel;
    juce::Colour colour = theme::modColour (srcEnv2);
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::stripText.withAlpha (0.92f)); g.fillRoundedRectangle (r, 3.0f);
        if (! getAdsr) return;
        auto a = r.reduced (5, 6);
        auto adsr = getAdsr();
        auto squash = [] (float t) { return std::sqrt (juce::jmax (0.0f, t)); };
        const float wa = squash (adsr[0]) + 0.05f, wd = squash (adsr[1]) + 0.05f, ws = 0.6f, wr = squash (adsr[3]) + 0.05f;
        const float tot = wa + wd + ws + wr, sx = a.getWidth() / tot;
        const float s = adsr[2];
        juce::Path p;
        float x = a.getX();
        p.startNewSubPath (x, a.getBottom());
        x += wa * sx; p.lineTo (x, a.getY());
        x += wd * sx; p.quadraticTo (x - wd * sx * 0.8f, a.getBottom() - s * a.getHeight(), x, a.getBottom() - s * a.getHeight());
        x += ws * sx; p.lineTo (x, a.getBottom() - s * a.getHeight());
        x += wr * sx; p.quadraticTo (x - wr * sx * 0.8f, a.getBottom(), x, a.getBottom());
        g.setColour (colour.withAlpha (0.18f));
        juce::Path f (p); f.lineTo (a.getX(), a.getBottom()); f.closeSubPath(); g.fillPath (f);
        g.setColour (colour.withAlpha (0.9f)); g.strokePath (p, juce::PathStrokeType (1.4f));
        if (getLevel)
        {
            const float lv = getLevel();
            if (lv > 0.001f) { g.setColour (juce::Colours::white.withAlpha (0.8f)); g.fillRect (a.getRight() + 1.5f, a.getBottom() - lv * a.getHeight(), 2.0f, lv * a.getHeight()); }
        }
    }
};

// Mod wheel: vertical, drag to set
class ModWheelView : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<float()> get;
    std::function<void (float)> set;
    ModWheelView() { setTooltip ("Mod wheel (also follows CC1 from your keyboard). Drag the MOD WHEEL chip onto a knob to use it."); }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::stripText.withAlpha (0.92f)); g.fillRoundedRectangle (r, 4.0f);
        const float v = get ? get() : 0.0f;
        auto inner = r.reduced (4);
        // ribs
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        for (float y = inner.getY() + 3; y < inner.getBottom(); y += 5) g.drawHorizontalLine ((int) y, inner.getX() + 2, inner.getRight() - 2);
        auto fill = inner.withTop (inner.getBottom() - v * inner.getHeight());
        g.setColour (theme::modColour (srcModWheel).withAlpha (0.8f)); g.fillRoundedRectangle (fill, 2.0f);
        g.setColour (juce::Colours::white); g.fillRect (inner.getX(), fill.getY() - 1.0f, inner.getWidth(), 2.0f);
    }
    void mouseDown (const juce::MouseEvent& e) override { start = get ? get() : 0.0f; juce::ignoreUnused (e); }
    void mouseDrag (const juce::MouseEvent& e) override { if (set) set (juce::jlimit (0.0f, 1.0f, start - e.getDistanceFromDragStartY() / (float) getHeight())); repaint(); }
    void mouseUp (const juce::MouseEvent& e) override { if (e.mods.isAltDown() && set) set (0.0f); }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (set) set (0.0f); repaint(); }
private:
    float start = 0;
};
} // namespace fmws
