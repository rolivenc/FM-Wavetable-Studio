// Editor for the selected oscillator. Writes straight into the recipe ValueTree (undoable).
#pragma once

#include "Views.h"

namespace fmws
{
class OscEditor : public juce::Component, private juce::ValueTree::Listener
{
public:
    OscEditor (juce::ValueTree recipeTree, juce::UndoManager& um) : recipe (recipeTree), undo (um)
    {
        recipe.addListener (this);

        // ---- shape ----
        addAndMakeVisible (shapeBox);
        juce::StringArray cats[] = {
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
                    if (n == shapeName (s)) shapeBox.addItem (n, s + 1);
        }
        shapeBox.onChange = [this] { set (ids::shape, shapeBox.getSelectedId() - 1, "Shape"); };
        shapeBox.setTooltip ("Waveshape");

        addAndMakeVisible (shapePreview);

        // ---- level (/10 powers): the signature control ----
        for (int p = 0; p < kNumPowers; ++p)
        {
            auto* b = powerButtons.add (new juce::TextButton (p == 0 ? "1" : (p == 1 ? "/10" : p == 2 ? "/100" : p == 3 ? "/1k" : "/10k")));
            b->setClickingTogglesState (false);
            b->setConnectedEdges ((p > 0 ? juce::Button::ConnectedOnLeft : 0) | (p < kNumPowers - 1 ? juce::Button::ConnectedOnRight : 0));
            b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3d5a2a));
            b->getProperties().set ("lit", (int) theme::green.getARGB());
            b->onClick = [this, p] { set (ids::power, p, "Level"); };
            b->setTooltip ("Divide this oscillator by " + juce::String (std::pow (10, p), 0) + ". Tiny levels are what make the FM chain sing.");
            addAndMakeVisible (b);
        }

        // ---- harmonic ----
        harmonic.setSliderStyle (juce::Slider::LinearBar);
        harmonic.setRange (1, 256, 1);
        harmonic.setColour (juce::Slider::trackColourId, juce::Colour (0xff2f4a57));
        harmonic.textFromValueFunction = [] (double v) { return "HARM  x" + juce::String ((int) v); };
        harmonic.setMouseDragSensitivity (600);
        harmonic.updateText();
        harmonic.setVelocityBasedMode (false);
        harmonic.onDragStart = [this] { undo.beginNewTransaction ("Harmonic"); };
        harmonic.onValueChange = [this] { setNoTx (ids::harmonic, (int) harmonic.getValue() - 1); };
        addAndMakeVisible (harmonic);

        for (auto* t : { &invertBtn, &muteBtn }) { t->setClickingTogglesState (true); addAndMakeVisible (t); }
        invertBtn.onClick = [this] { set (ids::invert, invertBtn.getToggleState(), "Invert"); };
        muteBtn.onClick   = [this] { set (ids::mute, muteBtn.getToggleState(), "Mute"); };
        invertBtn.setTooltip ("Phase invert"); muteBtn.setTooltip ("Mute this oscillator (keeps its settings)");

        setupFeed (fm,  juce::String::fromUTF8 ("FM \xe2\x96\xbc NEXT"), theme::fm,  ids::fmStart,  ids::fmEnd,  ids::fmCurve,  ids::linkFm);
        setupFeed (out, "OUTPUT",               theme::out, ids::outStart, ids::outEnd, ids::outCurve, ids::linkOut);
        fm.panelTip  = "How hard this oscillator phase-modulates the one below it, from frame 1 (Start) to frame 256 (End).";
        out.panelTip = "How much of this oscillator is heard, from frame 1 (Start) to frame 256 (End). Mixed relative to the others.";
    }

    ~OscEditor() override { recipe.removeListener (this); }

    void setRecipe (juce::ValueTree r) { recipe.removeListener (this); recipe = r; recipe.addListener (this); refresh(); }
    void setIndex (int i) { index = i; refresh(); }
    int getIndex() const { return index; }

    void paint (juce::Graphics& g) override
    {
        theme::panelBox (g, getLocalBounds().toFloat());
        auto o = node();
        g.setFont (theme::label (11.5f));
        g.setColour (theme::textDim);
        g.drawText ("SHAPE", shapeBox.getBounds().translated (0, -14).withHeight (13), juce::Justification::centredLeft);
        g.drawText ("LEVEL", powerButtons[0]->getBounds().translated (0, -14).withHeight (13), juce::Justification::centredLeft);
        for (auto* f : { &fm, &out })
        {
            auto box = f->area.toFloat();
            g.setColour (theme::inset.withAlpha (0.6f)); g.fillRoundedRectangle (box, 3.0f);
            g.setColour (f->colour); g.setFont (theme::label (12.0f));
            g.drawText (f->title, box.reduced (7, 3).removeFromTop (17), juce::Justification::centredLeft);
            g.setColour (theme::textDim); g.setFont (theme::label (10.5f));
            g.drawText ("START", f->start.getBounds().withY (f->start.getBottom() - 1).withHeight (11), juce::Justification::centred);
            g.drawText ("END",   f->end.getBounds().withY (f->end.getBottom() - 1).withHeight (11), juce::Justification::centred);
            g.setFont (theme::value (11.0f)); g.setColour (theme::text.withAlpha (0.8f));
            auto pct = [] (double v) { return juce::String (juce::roundToInt (v / 2.55)) + "%"; };
            g.drawText (pct (f->start.getValue()) + "  >  " + pct (f->end.getValue()),
                        box.reduced (7, 3).removeFromTop (17).withTrimmedRight (50), juce::Justification::centredRight);
        }
        if (o.isValid() && index == recipe.getNumChildren() - 1)
        {
            g.setColour (theme::textDim.withAlpha (0.8f)); g.setFont (theme::regular (11.5f));
            g.drawText ("last osc - nothing below", fm.curve.getBounds().translated (0, -16).withHeight (14), juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 7);
        left = r.removeFromLeft (226);
        auto l = left;
        l.removeFromTop (14);
        auto row = l.removeFromTop (22);
        shapePreview.setBounds (row.removeFromRight (48));
        row.removeFromRight (5);
        shapeBox.setBounds (row);
        l.removeFromTop (16);
        auto prow = l.removeFromTop (22);
        const int bw = prow.getWidth() / kNumPowers;
        for (int i = 0; i < kNumPowers; ++i) powerButtons[i]->setBounds (i == kNumPowers - 1 ? prow : prow.removeFromLeft (bw));
        l.removeFromTop (7);
        auto hrow = l.removeFromTop (21);
        muteBtn.setBounds (hrow.removeFromRight (42));
        hrow.removeFromRight (3);
        invertBtn.setBounds (hrow.removeFromRight (34));
        hrow.removeFromRight (5);
        harmonic.setBounds (hrow);

        r.removeFromLeft (8);
        const int w = (r.getWidth() - 8) / 2;
        layoutFeed (fm, r.removeFromLeft (w));
        r.removeFromLeft (8);
        layoutFeed (out, r);
    }

private:
    struct Feed
    {
        juce::String title, panelTip; juce::Colour colour;
        juce::Identifier startId, endId, curveId, linkId;
        juce::Slider start, end; juce::TextButton link { "LINK" }; juce::ComboBox curve; FunctionPreview curvePreview;
        juce::Rectangle<int> area;
    };

    void setupFeed (Feed& f, const juce::String& title, juce::Colour c, const juce::Identifier& s, const juce::Identifier& e,
                    const juce::Identifier& cv, const juce::Identifier& lk)
    {
        f.title = title; f.colour = c; f.startId = s; f.endId = e; f.curveId = cv; f.linkId = lk;
        for (auto* k : { &f.start, &f.end })
        {
            k->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            k->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            k->setRange (0, 255, 1);
            k->setColour (juce::Slider::rotarySliderFillColourId, c);
            k->setDoubleClickReturnValue (true, 0);
            k->setPopupDisplayEnabled (true, true, this);
            k->setRotaryParameters (KnobGeom::a0, KnobGeom::a1, true);
            k->setMouseDragSensitivity (220);
            k->textFromValueFunction = [] (double v) { return juce::String (v / 2.55, 1) + " %"; };
            k->onDragStart = [this, &f] { undo.beginNewTransaction (f.title); };
            addAndMakeVisible (k);
        }
        f.start.onValueChange = [this, &f] { feedChanged (f, true); };
        f.end.onValueChange   = [this, &f] { feedChanged (f, false); };

        f.link.setClickingTogglesState (true);
        f.link.setColour (juce::TextButton::buttonOnColourId, c.withAlpha (0.35f).overlaidWith (juce::Colour (0x00000000)));
        f.link.getProperties().set ("lit", (int) c.getARGB());
        f.link.setTooltip ("Link: Start and End move together (no morph across the table)");
        f.link.onClick = [this, &f]
        {
            auto n = node(); if (! n.isValid()) return;
            undo.beginNewTransaction ("Link");
            n.setProperty (f.linkId, f.link.getToggleState(), &undo);
            if (f.link.getToggleState()) n.setProperty (f.endId, n.getProperty (f.startId), &undo);
        };
        addAndMakeVisible (f.link);

        for (int i = 0; i < kNumCurves; ++i) f.curve.addItem (curveName (i), i + 1);
        f.curve.onChange = [this, &f] { set (f.curveId, f.curve.getSelectedId() - 1, "Curve"); };
        f.curve.setTooltip ("How Start morphs into End across the 256 frames");
        addAndMakeVisible (f.curve);

        f.curvePreview.unipolar = true; f.curvePreview.colour = c;
        f.curvePreview.fn = [this, &f] (double x)
        {
            auto o = treeToOsc (node());
            const bool isFm = &f == &fm;
            return feedAt (isFm ? o.fmStart : o.outStart, isFm ? o.fmEnd : o.outEnd, isFm ? o.fmCurve : o.outCurve,
                           (int) std::lround (x * 255));
        };
        addAndMakeVisible (f.curvePreview);
    }

    void layoutFeed (Feed& f, juce::Rectangle<int> a)
    {
        f.area = a;
        a = a.reduced (7, 4);
        auto top = a.removeFromTop (17);
        f.link.setBounds (top.removeFromRight (40).reduced (0, 1));
        auto bottom = a.removeFromBottom (20);
        f.curvePreview.setBounds (bottom.removeFromRight (40));
        bottom.removeFromRight (4);
        f.curve.setBounds (bottom);
        a.removeFromBottom (3);
        auto knobs = a.withTrimmedBottom (10);
        const int kw = juce::jmin (knobs.getHeight(), 46);
        knobs = knobs.withSizeKeepingCentre (kw * 2 + 20, kw);
        f.start.setBounds (knobs.removeFromLeft (kw));
        f.end.setBounds (knobs.removeFromRight (kw));
        for (auto* c : std::initializer_list<juce::SettableTooltipClient*> { &f.start, &f.end, &f.curve })
            if (c->getTooltip().isEmpty()) c->setTooltip (f.panelTip);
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
        auto setFeed = [] (Feed& f, int s, int e, int c, bool l)
        {
            f.start.setValue (s, juce::dontSendNotification); f.end.setValue (e, juce::dontSendNotification);
            f.curve.setSelectedId (c + 1, juce::dontSendNotification); f.link.setToggleState (l, juce::dontSendNotification);
            f.curvePreview.repaint();
        };
        setFeed (fm,  o.fmStart,  o.fmEnd,  o.fmCurve,  o.linkFm);
        setFeed (out, o.outStart, o.outEnd, o.outCurve, o.linkOut);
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
    FunctionPreview shapePreview;
    juce::OwnedArray<juce::TextButton> powerButtons;
    juce::Slider harmonic;
    juce::TextButton invertBtn { "INV" }, muteBtn { "MUTE" };
    Feed fm, out;
    juce::Rectangle<int> left;
};
} // namespace fmws
