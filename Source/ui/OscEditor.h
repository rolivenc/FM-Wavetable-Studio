// Editor for the selected oscillator. Writes straight into the recipe ValueTree (undoable).
#pragma once

#include "Views.h"

namespace fmws
{
// Morph curve you bend by dragging up/down (steps through the original app's curves, so recipes stay compatible).
class CurveDrag : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<int()> getCurve;
    std::function<std::pair<int, int>()> getStartEnd;
    std::function<void (int)> setCurve;  // called with a curve index 0..9
    std::function<void()> beginGesture;
    juce::Colour colour = theme::wave;

    CurveDrag()
    {
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        setTooltip ("Drag up/down to bend the morph from START to END. Double-click = linear, right-click for all curves (incl. Blip).");
    }

    // bend order, most "slow start" (bulges down) to most "fast start" (bulges up)
    static constexpr int order[9] = { 4, 3, 2, 1, 0, 5, 6, 7, 8 };
    static int slotOf (int curve) { for (int i = 0; i < 9; ++i) if (order[i] == curve) return i; return 4; }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (hover || dragging ? theme::inset.brighter (0.08f) : theme::inset); g.fillRoundedRectangle (r, 3.0f);
        g.setColour (dragging ? colour.withAlpha (0.8f) : theme::panelEdge); g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
        if (! getCurve) return;
        const int c = getCurve();
        auto a = r.reduced (6, 4).withTrimmedRight (74);
        auto [s, e] = getStartEnd ? getStartEnd() : std::pair<int, int> { 0, 255 };
        juce::Path p;
        for (int i = 0; i <= 48; ++i)
        {
            const double x = i / 48.0;
            const float y = (float) feedAt (s, e, c, (int) std::lround (x * 255));
            const float px = a.getX() + (float) x * a.getWidth(), py = a.getBottom() - y * a.getHeight();
            if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
        }
        g.setColour (colour); g.strokePath (p, juce::PathStrokeType (1.5f));
        g.setColour (theme::text.withAlpha (0.85f)); g.setFont (theme::regular (12.0f));
        g.drawText (curveName (c), r.reduced (6, 0), juce::Justification::centredRight);
    }

    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { showMenu(); return; }
        startSlot = getCurve ? slotOf (getCurve()) : 4;
        dragging = true;
        if (beginGesture) beginGesture();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging || ! setCurve) return;
        const int slot = juce::jlimit (0, 8, startSlot + (int) std::lround (-e.getDistanceFromDragStartY() / 14.0));
        if (getCurve() != order[slot]) setCurve (order[slot]);
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { dragging = false; repaint(); }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (beginGesture) beginGesture(); if (setCurve) setCurve (0); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (! setCurve || ! getCurve) return;
        if (beginGesture) beginGesture();
        setCurve (order[juce::jlimit (0, 8, slotOf (getCurve()) + (w.deltaY > 0 ? 1 : -1))]);
    }

private:
    void showMenu()
    {
        juce::PopupMenu m;
        const int cur = getCurve ? getCurve() : 0;
        for (int i = 8; i >= 0; --i) m.addItem (curveName (order[i]), true, cur == order[i], [this, c = order[i]] { if (beginGesture) beginGesture(); setCurve (c); });
        m.addSeparator();
        m.addItem ("Blip", true, cur == 9, [this] { if (beginGesture) beginGesture(); setCurve (9); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }
    bool hover = false, dragging = false; int startSlot = 4;
};

class OscEditor : public juce::Component, private juce::ValueTree::Listener
{
public:
    OscEditor (juce::ValueTree recipeTree, juce::UndoManager& um) : recipe (recipeTree), undo (um)
    {
        recipe.addListener (this);

        // ---- shape, grouped, with prev / next ----
        addAndMakeVisible (shapeBox);
        const juce::StringArray cats[] = {
            { "Sine", "Triangle", "Square", "Saw", "Phat Sub", "Pulse" },
            { "Vintage Saw 1", "Vintage Saw 2", "Vintage Square", "Blip", "Curve Saw" },
            { "Sin^2", "Sin^3", "Sin^(1/2)", "Sin^(1/3)", "Tri^2", "Tri^3", "Tri^(1/2)", "Tri^(1/3)", "pos Tri^2", "pos Tri^3", "pos Tri^(1/2)", "pos Tri^(1/3)" },
            { "Octaved Sine", "Octaved Triangle", "Octaved Square", "Octaved Saw", "Octaved Pulse" },
            { "LoFi Sin", "LoFi Sin 2", "LoFi Sin 3", "LoFi Saw", "LoFi Tri 1", "LoFi Tri 2", "LoFi Tri 3", "LoFi Blip" } };
        const char* heads[] = { "Basic", "Vintage", "Powers", "Octaved", "LoFi" };
        for (int c = 0; c < 5; ++c)
        {
            shapeBox.addSectionHeading (heads[c]);
            for (auto& n : cats[c])
                for (int s = 0; s < kNumShapes; ++s)
                    if (n == shapeName (s)) { shapeBox.addItem (n, s + 1); shapeOrder.add (s); }
        }
        shapeBox.onChange = [this] { set (ids::shape, shapeBox.getSelectedId() - 1, "Shape"); };
        shapeBox.setTooltip ("Waveshape");
        for (auto* b : { &prevShape, &nextShape }) { addAndMakeVisible (b); b->setTooltip ("Previous / next shape"); }
        prevShape.onClick = [this] { stepShape (-1); };
        nextShape.onClick = [this] { stepShape (1); };
        addAndMakeVisible (shapePreview);

        // ---- level (/10 powers) ----
        for (int p = 0; p < kNumPowers; ++p)
        {
            auto* b = powerButtons.add (new juce::TextButton (p == 0 ? "1" : (p == 1 ? "/10" : p == 2 ? "/100" : p == 3 ? "/1k" : "/10k")));
            b->setConnectedEdges ((p > 0 ? juce::Button::ConnectedOnLeft : 0) | (p < kNumPowers - 1 ? juce::Button::ConnectedOnRight : 0));
            b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3d5a2a));
            b->getProperties().set ("lit", (int) theme::green.getARGB());
            b->onClick = [this, p] { set (ids::power, p, "Level"); };
            b->setTooltip ("Divide this oscillator by " + juce::String (std::pow (10, p), 0) + ". Tiny levels are what make the FM chain sing.");
            addAndMakeVisible (b);
        }

        // ---- harmonic: exponential feel, so 2, 3, 4 are easy to hit ----
        harmonic.title = "HARMONIC";
        harmonic.setSliderStyle (juce::Slider::LinearBar);
        harmonic.setRange (1, 256, 1);
        harmonic.setSkewFactorFromMidPoint (12.0);
        harmonic.setColour (juce::Slider::trackColourId, juce::Colour (0xff2f4a57));
        harmonic.textFromValueFunction = [] (double v) { return "HARM  x" + juce::String ((int) v); };
        harmonic.valueFromTextFunction = [] (const juce::String& t) { return (double) juce::jlimit (1, 256, t.retainCharacters ("0123456789").getIntValue()); };
        harmonic.setMouseDragSensitivity (500);
        harmonic.setVelocityBasedMode (false);
        harmonic.setDoubleClickReturnValue (true, 1);
        harmonic.setTooltip ("Harmonic (frequency multiple). Drag, scroll or right-click to type.");
        harmonic.onDragStart = [this] { undo.beginNewTransaction ("Harmonic"); };
        harmonic.onValueChange = [this] { setNoTx (ids::harmonic, (int) harmonic.getValue() - 1); };
        harmonic.updateText();
        addAndMakeVisible (harmonic);

        for (auto* t : { &invertBtn, &muteBtn }) { t->setClickingTogglesState (true); addAndMakeVisible (t); }
        invertBtn.onClick = [this] { set (ids::invert, invertBtn.getToggleState(), "Invert"); };
        muteBtn.onClick   = [this] { set (ids::mute, muteBtn.getToggleState(), "Mute"); };
        invertBtn.setTooltip ("Phase invert"); muteBtn.setTooltip ("Mute this oscillator (keeps its settings)");

        setupFeed (fm,  juce::String::fromUTF8 ("FM \xe2\x96\xbc NEXT"), theme::fm, ids::fmStart, ids::fmEnd, ids::fmCurve, ids::linkFm);
        setupFeed (out, "OUTPUT", theme::out, ids::outStart, ids::outEnd, ids::outCurve, ids::linkOut);
        fm.tip  = "How hard this oscillator phase-modulates the one below it, from frame 1 (START) to frame 256 (END). Right-click to type.";
        out.tip = "How much of this oscillator is heard, from frame 1 (START) to frame 256 (END). Right-click to type.";
        for (auto* f : { &fm, &out }) { f->start.setTooltip (f->tip); f->end.setTooltip (f->tip); }
    }

    ~OscEditor() override { recipe.removeListener (this); }

    void setRecipe (juce::ValueTree r) { recipe.removeListener (this); recipe = r; recipe.addListener (this); refresh(); }
    void setIndex (int i) { index = i; refresh(); }
    int getIndex() const { return index; }

    void paint (juce::Graphics& g) override
    {
        theme::panelBox (g, getLocalBounds().toFloat());
        g.setFont (theme::label (11.5f)); g.setColour (theme::textDim);
        g.drawText ("OSC " + juce::String (index + 1) + "  SHAPE", shapeRowLabel, juce::Justification::centredLeft);
        g.drawText ("LEVEL", levelRowLabel, juce::Justification::centredLeft);
        for (auto* f : { &fm, &out })
        {
            auto box = f->area.toFloat();
            g.setColour (theme::inset.withAlpha (0.6f)); g.fillRoundedRectangle (box, 3.0f);
            g.setColour (f->colour); g.setFont (theme::label (12.0f));
            g.drawText (f->title, box.reduced (7, 3).removeFromTop (17), juce::Justification::centredLeft);
            g.setFont (theme::label (10.5f)); g.setColour (theme::textDim);
            auto pct = [] (double v) { return juce::String (juce::roundToInt (v / 2.55)) + "%"; };
            g.drawText ("START " + pct (f->start.getValue()), f->start.getBounds().withY (f->start.getBottom()).withHeight (11).expanded (10, 0), juce::Justification::centred);
            g.drawText ("END "   + pct (f->end.getValue()),   f->end.getBounds().withY (f->end.getBottom()).withHeight (11).expanded (10, 0), juce::Justification::centred);
        }
        if (node().isValid() && index == recipe.getNumChildren() - 1)
        {
            g.setColour (theme::textDim.withAlpha (0.8f)); g.setFont (theme::regular (11.0f));
            g.drawText ("(last osc)", fm.area.reduced (7, 3).removeFromTop (17).withTrimmedRight (44), juce::Justification::centredRight);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto l = r.removeFromLeft (214);
        shapeRowLabel = l.removeFromTop (13);
        auto row = l.removeFromTop (22);
        shapePreview.setBounds (row.removeFromRight (40)); row.removeFromRight (4);
        prevShape.setBounds (row.removeFromLeft (20)); row.removeFromLeft (2);
        nextShape.setBounds (row.removeFromRight (20)); row.removeFromRight (2);
        shapeBox.setBounds (row);
        l.removeFromTop (4);
        levelRowLabel = l.removeFromTop (13);
        auto prow = l.removeFromTop (22);
        const int bw = prow.getWidth() / kNumPowers;
        for (int i = 0; i < kNumPowers; ++i) powerButtons[i]->setBounds (i == kNumPowers - 1 ? prow : prow.removeFromLeft (bw));
        l.removeFromTop (6);
        auto hrow = l.removeFromTop (21);
        muteBtn.setBounds (hrow.removeFromRight (40)); hrow.removeFromRight (3);
        invertBtn.setBounds (hrow.removeFromRight (32)); hrow.removeFromRight (4);
        harmonic.setBounds (hrow);

        r.removeFromLeft (8);
        const int w = (r.getWidth() - 6) / 2;
        layoutFeed (fm, r.removeFromLeft (w));
        r.removeFromLeft (6);
        layoutFeed (out, r);
    }

private:
    struct Feed
    {
        juce::String title, tip; juce::Colour colour;
        juce::Identifier startId, endId, curveId, linkId;
        TypeKnob start, end; juce::TextButton link { "LINK" }; CurveDrag curve;
        juce::Rectangle<int> area;
    };

    void stepShape (int d)
    {
        auto n = node(); if (! n.isValid()) return;
        const int cur = shapeOrder.indexOf ((int) n.getProperty (ids::shape, 0));
        const int next = shapeOrder[(cur + d + shapeOrder.size()) % shapeOrder.size()];
        set (ids::shape, next, "Shape");
    }

    void setupFeed (Feed& f, const juce::String& title, juce::Colour c, const juce::Identifier& s, const juce::Identifier& e,
                    const juce::Identifier& cv, const juce::Identifier& lk)
    {
        f.title = title; f.colour = c; f.startId = s; f.endId = e; f.curveId = cv; f.linkId = lk;
        f.start.title = title + " START"; f.end.title = title + " END";
        for (auto* k : { &f.start, &f.end })
        {
            k->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            k->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            k->setRange (0, 255, 1);
            k->setColour (juce::Slider::rotarySliderFillColourId, c);
            k->setDoubleClickReturnValue (true, 0);
            k->setPopupDisplayEnabled (true, false, this);
            k->setRotaryParameters (KnobGeom::a0, KnobGeom::a1, true);
            k->setMouseDragSensitivity (220);
            k->textFromValueFunction = [] (double v) { return juce::String (v / 2.55, 1) + " %"; };
            k->valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.0, 255.0, std::round (t.retainCharacters ("-.0123456789").getDoubleValue() * 2.55)); };
            k->onDragStart = [this, &f] { undo.beginNewTransaction (f.title); };
            addAndMakeVisible (k);
        }
        f.start.onValueChange = [this, &f] { feedChanged (f, true); };
        f.end.onValueChange   = [this, &f] { feedChanged (f, false); };

        f.link.setClickingTogglesState (true);
        f.link.setColour (juce::TextButton::buttonOnColourId, c.withAlpha (0.35f));
        f.link.getProperties().set ("lit", (int) c.getARGB());
        f.link.setTooltip ("Link: START and END move together (no morph across the table)");
        f.link.onClick = [this, &f]
        {
            auto n = node(); if (! n.isValid()) return;
            undo.beginNewTransaction ("Link");
            n.setProperty (f.linkId, f.link.getToggleState(), &undo);
            if (f.link.getToggleState()) n.setProperty (f.endId, n.getProperty (f.startId), &undo);
        };
        addAndMakeVisible (f.link);

        f.curve.colour = c;
        f.curve.getCurve = [this, &f] { return (int) node().getProperty (f.curveId, 0); };
        f.curve.getStartEnd = [this, &f] { auto n = node(); return std::pair<int, int> { (int) n.getProperty (f.startId, 0), (int) n.getProperty (f.endId, 0) }; };
        f.curve.beginGesture = [this] { undo.beginNewTransaction ("Curve"); };
        f.curve.setCurve = [this, &f] (int c2) { setNoTx (f.curveId, c2); };
        addAndMakeVisible (f.curve);
    }

    void layoutFeed (Feed& f, juce::Rectangle<int> a)
    {
        f.area = a;
        a = a.reduced (7, 4);
        auto top = a.removeFromTop (17);
        f.link.setBounds (top.removeFromRight (38).reduced (0, 1));
        f.curve.setBounds (a.removeFromBottom (22));
        a.removeFromBottom (3);
        auto knobs = a.withTrimmedBottom (11);
        const int kw = juce::jmin (knobs.getHeight(), 44);
        knobs = knobs.withSizeKeepingCentre (kw * 2 + 26, kw);
        f.start.setBounds (knobs.removeFromLeft (kw));
        f.end.setBounds (knobs.removeFromRight (kw));
    }

    void feedChanged (Feed& f, bool isStart)
    {
        if (refreshing) return;
        auto n = node(); if (! n.isValid()) return;
        const int v = (int) (isStart ? f.start : f.end).getValue();
        n.setProperty (isStart ? f.startId : f.endId, v, &undo);
        if ((bool) n.getProperty (f.linkId, true)) n.setProperty (isStart ? f.endId : f.startId, v, &undo);
    }

    juce::ValueTree node() const { return recipe.getChild (index); }

    void set (const juce::Identifier& id, const juce::var& v, const juce::String& txName)
    {
        if (refreshing) return;
        auto n = node(); if (! n.isValid()) return;
        undo.beginNewTransaction (txName);
        n.setProperty (id, v, &undo);
    }
    void setNoTx (const juce::Identifier& id, const juce::var& v)
    {
        if (refreshing) return;
        auto n = node(); if (n.isValid()) n.setProperty (id, v, &undo);
    }

    void refresh()
    {
        auto n = node();
        const bool ok = n.isValid();
        for (auto* c : getChildren()) c->setEnabled (ok);
        if (! ok) return;
        const auto o = treeToOsc (n);
        juce::ScopedValueSetter<bool> svs (refreshing, true);
        shapeBox.setSelectedId (o.shape + 1, juce::dontSendNotification);
        for (int p = 0; p < kNumPowers; ++p) powerButtons[p]->setToggleState (p == o.power, juce::dontSendNotification);
        harmonic.setValue (o.harmonic + 1, juce::dontSendNotification);
        invertBtn.setToggleState (o.phaseInvert, juce::dontSendNotification);
        muteBtn.setToggleState (o.mute, juce::dontSendNotification);
        auto setFeed = [] (Feed& f, int s, int e, bool l)
        {
            f.start.setValue (s, juce::dontSendNotification); f.end.setValue (e, juce::dontSendNotification);
            f.link.setToggleState (l, juce::dontSendNotification);
            f.curve.repaint();
        };
        setFeed (fm,  o.fmStart,  o.fmEnd,  o.linkFm);
        setFeed (out, o.outStart, o.outEnd, o.linkOut);
        const bool last = index == recipe.getNumChildren() - 1;
        for (auto* c : std::initializer_list<juce::Component*> { &fm.start, &fm.end, &fm.curve, &fm.link }) c->setAlpha (last ? 0.4f : 1.0f);
        shapePreview.fn = [o] (double x) { return oscValue (o.shape, 0, x * kTwoPi, o.phaseInvert); };
        shapePreview.repaint();
        repaint();
    }

    void valueTreePropertyChanged (juce::ValueTree& t, const juce::Identifier&) override { if (t == node()) refresh(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { refresh(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { refresh(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { refresh(); }

    juce::ValueTree recipe;
    juce::UndoManager& undo;
    int index = 0;
    bool refreshing = false;

    juce::ComboBox shapeBox;
    juce::Array<int> shapeOrder;
    juce::TextButton prevShape { juce::String::fromUTF8 ("\xe2\x97\x80") }, nextShape { juce::String::fromUTF8 ("\xe2\x96\xb6") };
    FunctionPreview shapePreview;
    juce::OwnedArray<juce::TextButton> powerButtons;
    TypeKnob harmonic;
    juce::TextButton invertBtn { "INV" }, muteBtn { "MUTE" };
    Feed fm, out;
    juce::Rectangle<int> shapeRowLabel, levelRowLabel;
};
} // namespace fmws
