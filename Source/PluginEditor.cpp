#include "PluginEditor.h"

using namespace fmws;
using APVTS = juce::AudioProcessorValueTreeState;

// ============================================================================
// Plugin name in the header; click for About
class TitleButton : public juce::Button
{
public:
    TitleButton() : juce::Button ("FM WAVETABLE STUDIO") { setTooltip ("About FM Wavetable Studio"); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        g.setFont (theme::label (18.0f));
        g.setColour (over ? juce::Colours::white : theme::text);
        g.drawText ("FM WAVETABLE STUDIO", getLocalBounds(), juce::Justification::centredLeft);
    }
};

class AboutOverlay : public juce::Component
{
public:
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.6f));
        auto card = getLocalBounds().toFloat().withSizeKeepingCentre (420, 290);
        theme::panelBox (g, card, theme::panel, 6.0f);
        auto r = card.reduced (26, 20);

        g.setColour (theme::text); g.setFont (theme::label (26.0f));
        g.drawText ("FM WAVETABLE STUDIO", r.removeFromTop (30), juce::Justification::centred);
        g.setColour (theme::textDim); g.setFont (theme::value (12.0f));
        g.drawText ("Version " JucePlugin_VersionString, r.removeFromTop (18), juce::Justification::centred);
        r.removeFromTop (14);

        auto block = [&] (const juce::String& head, const juce::String& who, const juce::String& what)
        {
            theme::sectionTitle (g, r.removeFromTop (16), head);
            r.removeFromTop (4);
            g.setColour (theme::text); g.setFont (theme::label (16.0f));
            g.drawText (who, r.removeFromTop (20), juce::Justification::centred);
            g.setColour (theme::textDim); g.setFont (theme::regular (13.0f));
            g.drawFittedText (what, r.removeFromTop (34).toNearestInt(), juce::Justification::centredTop, 2);
            r.removeFromTop (8);
        };
        block ("ORIGINAL APP", juce::String::fromUTF8 ("Jesse Hufstetler  \xc2\xb7  Glow Shrimp Software"),
               "Serum FM Wavetable Studio (2015) - the FM engine and all its shapes.");
        block ("THIS VERSION", juce::String::fromUTF8 ("Rafael Olivencia  \xc2\xb7  Soundkiller"),
               "VST3 rebuild for Serum 2: preview synth, modulation, drag to Serum.");

        g.setColour (theme::textDim.withAlpha (0.7f)); g.setFont (theme::regular (11.0f));
        g.drawText (juce::String::fromUTF8 ("Fonts: Barlow & Nunito (SIL Open Font License)   \xc2\xb7   click to close"), r.removeFromBottom (14), juce::Justification::centred);
    }
    void mouseDown (const juce::MouseEvent&) override { setVisible (false); }
};

// ============================================================================
class FmwsEditor::Content : public juce::Component
{
public:
    explicit Content (FmwsProcessor& p)
        : proc (p), recipe (p.recipeTree()), stack (recipe), oscEditor (recipe, p.recipeUndo),
          keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
    {
        // ---- mod host: lets knobs talk to the processor's routing ----
        modHost.modsFor   = [this] (int t) { return proc.modsForTarget (t); };
        modHost.add       = [this] (int s, int t) { proc.addMod (s, t, t == dstPitch ? 0.25f : 0.5f); };
        modHost.setAmount = [this] (int s, int t, float a) { proc.setModAmount (s, t, a); };
        modHost.remove    = [this] (int s, int t) { proc.removeMod (s, t); };
        modHost.setBipolar = [this] (int s, int t, bool b) { proc.setModBipolar (s, t, b); };
        modHost.beginGesture = [this] { proc.recipeUndo.beginNewTransaction ("Mod amount"); };

        // ---- header ----
        nameLabel.setText (proc.recipeName(), juce::dontSendNotification);
        nameLabel.setEditable (false, true, false);
        nameLabel.setFont (theme::label (14.0f));
        nameLabel.setJustificationType (juce::Justification::centred);
        nameLabel.setColour (juce::Label::backgroundColourId, theme::inset);
        nameLabel.setColour (juce::Label::outlineColourId, theme::panelEdge);
        nameLabel.setTooltip ("Double-click to rename. The name is used for the exported wavetable.");
        nameLabel.onTextChange = [this]
        {
            proc.recipeUndo.beginNewTransaction ("Rename");
            const auto t = nameLabel.getText().trim();
            recipe.setProperty (ids::name, t.isEmpty() ? juce::String ("Untitled") : t, &proc.recipeUndo);
        };
        addAndMakeVisible (nameLabel);

        titleBtn.onClick = [this] { about.setVisible (true); about.toFront (false); };
        addAndMakeVisible (titleBtn);

        auto btn = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> fn)
        { b.setTooltip (tip); b.onClick = std::move (fn); addAndMakeVisible (b); };
        btn (undoBtn, "Undo (Cmd+Z)", [this] { proc.recipeUndo.undo(); });
        btn (redoBtn, "Redo (Cmd+Shift+Z)", [this] { proc.recipeUndo.redo(); });
        btn (openBtn, "Open a recipe (.xml). Old Serum FM Wavetable Studio recipes open too.", [this] { openRecipe(); });
        btn (saveBtn, "Save this recipe (.xml, same format as the original app)", [this] { saveRecipe(); });
        btn (randBtn, "Randomize the recipe", [this] { randomize(); });
        btn (keysBtn, "Show / hide the on-screen keyboard", [this] { if (onToggleKeys) onToggleKeys (keysBtn.getToggleState()); });
        keysBtn.setClickingTogglesState (true);
        btn (menuBtn, "Init, export options, folders, about", [this] { showMenu(); });

        dragTile.makeFile = [this] { return proc.exportWavetable(); };
        dragTile.onClick = [] (const juce::File& f) { f.revealToUser(); };
        addAndMakeVisible (dragTile);

        // ---- oscillator stack ----
        stackViewport.setViewedComponent (&stack, false);
        stackViewport.setScrollBarsShown (true, false);
        stackViewport.setScrollBarThickness (5);
        addAndMakeVisible (stackViewport);
        stack.onSelect = [this] (int i) { select (i); };
        stack.onToggleMute = [this] (int i)
        {
            auto n = recipe.getChild (i);
            proc.recipeUndo.beginNewTransaction ("Mute");
            n.setProperty (ids::mute, ! (bool) n.getProperty (ids::mute, false), &proc.recipeUndo);
        };
        stack.onContextMenu = [this] (int i) { oscMenu (i); };
        stack.onMove = [this] (int from, int to)
        {
            proc.recipeUndo.beginNewTransaction ("Move oscillator");
            recipe.moveChild (from, to, &proc.recipeUndo);
            select (to);
        };
        btn (addBtn, "Add a sine ABOVE the selected oscillator (raise its FM to bend the one below)", [this] { addOsc(); });
        btn (dupBtn, "Duplicate (Cmd+D)", [this] { dupOsc(); });
        btn (delBtn, "Delete", [this] { delOsc(); });
        btn (upBtn, "Move up", [this] { moveSel (-1); });
        btn (downBtn, "Move down", [this] { moveSel (1); });

        // ---- wave display ----
        addAndMakeVisible (tableView);
        auto* posParam = proc.apvts.getParameter ("position");
        tableView.onDragStart = [posParam] { posParam->beginChangeGesture(); };
        tableView.onDragEnd   = [posParam] { posParam->endChangeGesture(); };
        tableView.onPositionDrag = [posParam] (float v) { posParam->setValueNotifyingHost (v); };
        tableView.onModDropped = [this] (int s) { modHost.add (s, dstPosition); };

        addAndMakeVisible (oscEditor);

        // ---- preview strip ----
        for (auto* c : { &env2Chip, &lfoChip, &mwChip, &velChip }) addAndMakeVisible (c);

        knob (ampA, "attack"); knob (ampD, "decay"); knob (ampS, "sustain"); knob (ampR, "release");
        knob (e2A, "env2a"); knob (e2D, "env2d"); knob (e2S, "env2s"); knob (e2R, "env2r");
        knob (lfoRate, "lforate"); knob (lfoDiv, "lfodiv");
        knob (wtPos, "position"); knob (level, "level"); knob (pitch, "transpose");
        pitch.getProperties().set ("bipolar", true);
        lfoDiv.setMouseDragSensitivity (300);

        ampView.colour = theme::wave;
        ampView.getAdsr = [this] { return adsrOf ("attack", "decay", "sustain", "release"); };
        env2View.getAdsr = [this] { return adsrOf ("env2a", "env2d", "env2s", "env2r"); };
        env2View.getLevel = [this] { return proc.getSynth().displayPosition.load() >= 0 ? proc.getSynth().displayEnv2.load() : 0.0f; };
        lfoView.getShape = [this] { return (int) proc.apvts.getRawParameterValue ("lfoshape")->load(); };
        lfoView.getPhase = [this] { return proc.getSynth().displayLfo.load(); };
        for (auto* v : std::initializer_list<juce::Component*> { &ampView, &env2View, &lfoView }) addAndMakeVisible (v);

        for (int i = 0; i < numLfoShapes; ++i) lfoShape.addItem (lfoShapeName (i), i + 1);
        lfoShape.setColour (juce::ComboBox::backgroundColourId, theme::stripText);
        shapeAtt = std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, "lfoshape", lfoShape);
        addAndMakeVisible (lfoShape);

        toggle (lfoSync, "lfosync", "Sync the LFO to the host tempo");
        toggle (lfoRetrig, "lforetrig", "Restart the LFO on every note");
        lfoSync.onStateChange = [this] { updateRateKnob(); };

        mwView.get = [this] { return proc.getModWheel(); };
        mwView.set = [this] (float v) { proc.setModWheel (v); };
        addAndMakeVisible (mwView);


        keyboard.setAvailableRange (24, 107);
        keyboard.setKeyPressBaseOctave (4);
        keyboard.setScrollButtonWidth (0);
        keyboard.setWantsKeyboardFocus (false);
        addChildComponent (keyboard);

        updateRateKnob();
        select (0);
        addChildComponent (about); // last, so it sits above everything
        if (juce::SystemStats::getEnvironmentVariable ("FMWS_SHOW_ABOUT", {}).isNotEmpty()) about.setVisible (true);
    }

    std::function<void (bool)> onToggleKeys;

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::bg);
        // header
        auto h = getLocalBounds().removeFromTop (36).toFloat();
        g.setGradientFill (juce::ColourGradient (theme::headerHi, 0, 0, theme::header, 0, h.getBottom(), false));
        g.fillRect (h);
        g.setColour (theme::panelEdge); g.drawHorizontalLine (36, 0, (float) getWidth());

        // osc column
        theme::panelBox (g, oscPanel.toFloat());
        theme::sectionTitle (g, oscPanel.toFloat().reduced (6, 4).removeFromTop (16), "OSCILLATORS");

        // preview strip (grey-blue, like Serum's control strips)
        auto s = strip.toFloat();
        g.setGradientFill (juce::ColourGradient (theme::stripHi, 0, s.getY(), theme::strip, 0, s.getBottom(), false));
        g.fillRoundedRectangle (s, 4.0f);
        g.setColour (theme::panelEdge); g.drawRoundedRectangle (s.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (theme::stripText.withAlpha (0.35f));
        for (auto x : dividers) g.fillRect ((float) x, s.getY() + 8, 1.0f, s.getHeight() - 16);
        g.setFont (theme::label (13.0f)); g.setColour (theme::stripText);
        for (auto& t : stripTitles) g.drawText (t.text, t.area, juce::Justification::centredLeft);
    }

    void resized() override
    {
        // header
        auto h = juce::Rectangle<int> (0, 0, getWidth(), 36).reduced (8, 6);
        titleBtn.setBounds (h.removeFromLeft (172).withTrimmedLeft (2));
        h.removeFromLeft (4);
        menuBtn.setBounds (h.removeFromRight (52)); h.removeFromRight (6);
        dragTile.setBounds (h.removeFromRight (128)); h.removeFromRight (10);
        keysBtn.setBounds (h.removeFromRight (44)); h.removeFromRight (4);
        randBtn.setBounds (h.removeFromRight (40)); h.removeFromRight (4);
        saveBtn.setBounds (h.removeFromRight (44)); h.removeFromRight (4);
        openBtn.setBounds (h.removeFromRight (46)); h.removeFromRight (10);
        redoBtn.setBounds (h.removeFromRight (44)); h.removeFromRight (4);
        undoBtn.setBounds (h.removeFromRight (44)); h.removeFromRight (12);
        nameLabel.setBounds (h);

        auto body = juce::Rectangle<int> (8, 44, getWidth() - 16, baseH - 52);
        strip = body.removeFromBottom (124);
        body.removeFromBottom (8);

        oscPanel = body.removeFromLeft (150);
        {
            auto o = oscPanel.reduced (5, 5);
            o.removeFromTop (20);
            auto bar = o.removeFromBottom (20);
            const int bw = (bar.getWidth() - 8) / 5;
            for (auto* b : { &addBtn, &dupBtn, &delBtn, &upBtn, &downBtn }) { b->setBounds (bar.removeFromLeft (bw)); bar.removeFromLeft (2); }
            o.removeFromBottom (5);
            stackViewport.setBounds (o);
            stack.setSize (o.getWidth() - (stack.getHeight() > o.getHeight() ? 6 : 0), stack.getHeight());
        }
        body.removeFromLeft (8);
        oscEditor.setBounds (body.removeFromBottom (118));
        body.removeFromBottom (8);
        tableView.setBounds (body);

        layoutStrip();
        about.setBounds (getLocalBounds());
        keyboard.setBounds (8, baseH, getWidth() - 16, keysH - 8);
        keyboard.setKeyWidth ((float) keyboard.getWidth() / 49.0f);
        keyboard.setLowestVisibleKey (24);
    }

    void refreshFromProcessor()
    {
        const auto c = proc.bankCounter.load();
        if (c != lastCounter) { lastCounter = c; tableView.setBank (proc.currentBank()); }
        tableView.setBusy (proc.isRendering());
        const float pos = proc.apvts.getRawParameterValue ("position")->load();
        tableView.setPosition (pos);
        tableView.setLive (proc.getSynth().displayPosition.load());
        float lo = pos, hi = pos;
        for (auto& m : proc.modsForTarget (dstPosition))
        {
            if (m.bipolar) { lo -= std::abs (m.amount); hi += std::abs (m.amount); }
            else if (m.amount >= 0) hi += m.amount; else lo += m.amount;
        }
        tableView.setModRange (juce::jlimit (0.0f, 1.0f, lo), juce::jlimit (0.0f, 1.0f, hi));

        undoBtn.setEnabled (proc.recipeUndo.canUndo());
        redoBtn.setEnabled (proc.recipeUndo.canRedo());
        if (! nameLabel.isBeingEdited() && nameLabel.getText() != proc.recipeName())
            nameLabel.setText (proc.recipeName(), juce::dontSendNotification);
        const int n = recipe.getNumChildren();
        if (n > 0 && oscEditor.getIndex() >= n) select (n - 1);
        delBtn.setEnabled (n > 1);
        addBtn.setEnabled (n < kMaxOscs);

        lfoView.repaint(); mwView.repaint(); env2View.repaint();
        for (auto* k : { &ampA, &ampD, &ampS, &ampR, &e2A, &e2D, &e2S, &e2R, &lfoRate, &lfoDiv, &wtPos, &level, &pitch })
            if (k->isVisible()) k->repaint();
    }

    void rebindRecipe()
    {
        recipe = proc.recipeTree();
        stack.setRecipe (recipe);
        oscEditor.setRecipe (recipe);
        select (0);
    }

    bool handleKey (const juce::KeyPress& k)
    {
        const bool cmd = k.getModifiers().isCommandDown();
        if (cmd && k.getKeyCode() == 'Z') { k.getModifiers().isShiftDown() ? proc.recipeUndo.redo() : proc.recipeUndo.undo(); return true; }
        if (cmd && k.getKeyCode() == 'Y') { proc.recipeUndo.redo(); return true; }
        if (cmd && k.getKeyCode() == 'S') { saveRecipe(); return true; }
        if (cmd && k.getKeyCode() == 'O') { openRecipe(); return true; }
        if (cmd && k.getKeyCode() == 'D') { dupOsc(); return true; }
        if (k.getKeyCode() == juce::KeyPress::upKey)   { select (juce::jmax (0, oscEditor.getIndex() - 1)); return true; }
        if (k.getKeyCode() == juce::KeyPress::downKey) { select (juce::jmin (recipe.getNumChildren() - 1, oscEditor.getIndex() + 1)); return true; }
        if (k.getKeyCode() == juce::KeyPress::deleteKey || k.getKeyCode() == juce::KeyPress::backspaceKey) { delOsc(); return true; }
        return false;
    }

    juce::ValueTree currentRecipe() const { return recipe; }
    void setKeys (bool on) { keyboard.setVisible (on); keysBtn.setToggleState (on, juce::dontSendNotification); }

private:
    struct Title { juce::String text; juce::Rectangle<float> area; };

    void knob (ModKnob& k, const juce::String& id)
    {
        k.setColour (juce::Slider::rotarySliderFillColourId, theme::stripText);
        k.setTooltip (proc.apvts.getParameter (id)->getName (64) + "  (right-click to type)");
        k.title = proc.apvts.getParameter (id)->getName (64).toUpperCase();
        atts.push_back (std::make_unique<APVTS::SliderAttachment> (proc.apvts, id, k));
        addAndMakeVisible (k);
    }
    void toggle (juce::TextButton& b, const juce::String& id, const juce::String& tip)
    {
        b.setClickingTogglesState (true);
        b.setTooltip (tip);
        b.getProperties().set ("strip", true);
        b.setColour (juce::TextButton::buttonOnColourId, theme::stripText);
        btnAtts.push_back (std::make_unique<APVTS::ButtonAttachment> (proc.apvts, id, b));
        addAndMakeVisible (b);
    }
    std::array<float, 4> adsrOf (const char* a, const char* d, const char* s, const char* r)
    {
        auto v = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        return { v (a), v (d), v (s), v (r) };
    }
    void updateRateKnob()
    {
        const bool sync = lfoSync.getToggleState();
        lfoRate.setVisible (! sync); lfoDiv.setVisible (sync);
    }

    void layoutStrip()
    {
        dividers.clear(); stripTitles.clear();
        auto s = strip.reduced (10, 6);
        const int kw = 40, kh = 54;
        auto section = [&] (int w) { auto a = s.removeFromLeft (w); if (s.getWidth() > 0) { dividers.add (s.getX() + 4); s.removeFromLeft (9); } return a; };
        auto title = [&] (juce::Rectangle<int>& a, const juce::String& t) { stripTitles.add ({ t, a.removeFromTop (18).toFloat() }); a.removeFromTop (2); };
        auto chipRow = [&] (juce::Rectangle<int>& a, ModSourceChip& c, int w) { c.setBounds (a.removeFromTop (18).removeFromLeft (w)); a.removeFromTop (2); };

        // MOD WHEEL first, like on a keyboard
        auto mw = section (42);
        chipRow (mw, mwChip, 42);
        mwView.setBounds (mw.withSizeKeepingCentre (28, mw.getHeight()));

        // AMP
        auto amp = section (4 * kw);
        title (amp, "AMP");
        { auto row = amp.removeFromTop (kh); for (auto* k : { &ampA, &ampD, &ampS, &ampR }) k->setBounds (row.removeFromLeft (kw)); }
        amp.removeFromTop (4); ampView.setBounds (amp);

        // ENV 2
        auto e2 = section (4 * kw);
        chipRow (e2, env2Chip, 62);
        { auto row = e2.removeFromTop (kh); for (auto* k : { &e2A, &e2D, &e2S, &e2R }) k->setBounds (row.removeFromLeft (kw)); }
        e2.removeFromTop (4); env2View.setBounds (e2);

        // LFO
        auto lfo = section (164);
        chipRow (lfo, lfoChip, 52);
        {
            auto row = lfo.removeFromTop (kh);
            auto k = row.removeFromLeft (kw + 4); lfoRate.setBounds (k); lfoDiv.setBounds (k);
            row.removeFromLeft (6);
            lfoShape.setBounds (row.removeFromTop (22)); row.removeFromTop (5);
            auto b = row.removeFromTop (20);
            lfoSync.setBounds (b.removeFromLeft (b.getWidth() / 2 - 1)); b.removeFromLeft (2); lfoRetrig.setBounds (b);
        }
        lfo.removeFromTop (4); lfoView.setBounds (lfo);

        // VOICE
        auto v = s;
        {
            auto t = v.removeFromTop (18);
            velChip.setBounds (t.removeFromRight (58));
            stripTitles.add ({ "VOICE", t.toFloat() });
            v.removeFromTop (2);
        }
        {
            // three larger knobs, centred in the space under the title
            const int big = juce::jmin ((v.getWidth() - 8) / 3, v.getHeight() - 2);
            auto row = v.withSizeKeepingCentre (big * 3 + 8, big);
            for (auto* k : { &wtPos, &level, &pitch }) { k->setBounds (row.removeFromLeft (big)); row.removeFromLeft (4); }
        }
    }

    void oscMenu (int i)
    {
        juce::PopupMenu m;
        auto n = recipe.getChild (i);
        const bool muted = (bool) n.getProperty (ids::mute, false);
        const int count = recipe.getNumChildren();
        m.addSectionHeader ("OSC " + juce::String (i + 1) + "  " + shapeName ((int) n.getProperty (ids::shape, 0)));
        m.addItem ("Add sine above", count < kMaxOscs, false, [this, i] { insertOsc (i); });
        m.addItem ("Add sine below", count < kMaxOscs, false, [this, i] { insertOsc (i + 1); });
        m.addItem ("Duplicate", count < kMaxOscs, false, [this] { dupOsc(); });
        m.addSeparator();
        m.addItem ("Copy settings", [this, n] { clipboardOsc = n.createCopy(); });
        m.addItem ("Paste settings", clipboardOsc.isValid(), false, [this, i]
        {
            proc.recipeUndo.beginNewTransaction ("Paste oscillator");
            recipe.getChild (i).copyPropertiesFrom (clipboardOsc, &proc.recipeUndo);
        });
        m.addItem ("Reset to sine", [this, i]
        {
            proc.recipeUndo.beginNewTransaction ("Reset oscillator");
            recipe.getChild (i).copyPropertiesFrom (oscToTree (Osc()), &proc.recipeUndo);
        });
        m.addSeparator();
        m.addItem (muted ? "Unmute" : "Mute", [this, i, muted]
        {
            proc.recipeUndo.beginNewTransaction ("Mute");
            recipe.getChild (i).setProperty (ids::mute, ! muted, &proc.recipeUndo);
        });
        m.addItem ("Solo (mute the others)", count > 1, false, [this, i]
        {
            proc.recipeUndo.beginNewTransaction ("Solo");
            for (int k = 0; k < recipe.getNumChildren(); ++k) recipe.getChild (k).setProperty (ids::mute, k != i, &proc.recipeUndo);
        });
        m.addItem ("Unmute all", [this]
        {
            proc.recipeUndo.beginNewTransaction ("Unmute all");
            for (auto c : recipe) c.setProperty (ids::mute, false, &proc.recipeUndo);
        });
        m.addSeparator();
        m.addItem ("Move up", i > 0, false, [this] { moveSel (-1); });
        m.addItem ("Move down", i < count - 1, false, [this] { moveSel (1); });
        m.addItem ("Move to top", i > 0, false, [this, i] { proc.recipeUndo.beginNewTransaction ("Move"); recipe.moveChild (i, 0, &proc.recipeUndo); select (0); });
        m.addItem ("Move to bottom", i < count - 1, false, [this, i, count] { proc.recipeUndo.beginNewTransaction ("Move"); recipe.moveChild (i, count - 1, &proc.recipeUndo); select (count - 1); });
        m.addSeparator();
        m.addItem ("Delete", count > 1, false, [this] { delOsc(); });
        m.showMenuAsync (juce::PopupMenu::Options());
    }

    void insertOsc (int at)
    {
        if (recipe.getNumChildren() >= kMaxOscs) return;
        proc.recipeUndo.beginNewTransaction ("Add oscillator");
        recipe.addChild (oscToTree (Osc()), at, &proc.recipeUndo);
        select (at);
    }

    void select (int i)
    {
        i = juce::jlimit (0, juce::jmax (0, recipe.getNumChildren() - 1), i);
        stack.setSelected (i);
        oscEditor.setIndex (i);
        stackViewport.setViewPosition (0, juce::jlimit (0, juce::jmax (0, stack.getHeight() - stackViewport.getHeight()),
                                                        i * OscStackView::rowH - stackViewport.getHeight() / 2));
    }

    void addOsc()
    {
        if (recipe.getNumChildren() >= kMaxOscs) return;
        const int at = oscEditor.getIndex();
        proc.recipeUndo.beginNewTransaction ("Add oscillator");
        recipe.addChild (oscToTree (Osc()), at, &proc.recipeUndo);
        select (at);
    }
    void dupOsc()
    {
        if (recipe.getNumChildren() >= kMaxOscs) return;
        const int at = oscEditor.getIndex();
        proc.recipeUndo.beginNewTransaction ("Duplicate oscillator");
        recipe.addChild (recipe.getChild (at).createCopy(), at + 1, &proc.recipeUndo);
        select (at + 1);
    }
    void delOsc()
    {
        if (recipe.getNumChildren() <= 1) return;
        const int at = oscEditor.getIndex();
        proc.recipeUndo.beginNewTransaction ("Delete oscillator");
        recipe.removeChild (at, &proc.recipeUndo);
        select (juce::jmin (at, recipe.getNumChildren() - 1));
    }
    void moveSel (int d)
    {
        const int at = oscEditor.getIndex(), to = at + d;
        if (to < 0 || to >= recipe.getNumChildren()) return;
        proc.recipeUndo.beginNewTransaction ("Move oscillator");
        recipe.moveChild (at, to, &proc.recipeUndo);
        select (to);
    }

    void randomize()
    {
        auto& rnd = juce::Random::getSystemRandom();
        Recipe r;
        const int n = 2 + rnd.nextInt (4);
        for (int i = 0; i < n; ++i)
        {
            Osc o;
            o.shape = (uint8_t) rnd.nextInt (kNumShapes);
            o.power = (uint8_t) (i == n - 1 ? 0 : rnd.nextInt (kNumPowers));
            o.harmonic = (uint8_t) (rnd.nextFloat() < 0.6f ? rnd.nextInt (4) : rnd.nextInt (16));
            o.linkFm = rnd.nextFloat() < 0.25f;
            o.fmStart = (uint8_t) rnd.nextInt (90); o.fmEnd = o.linkFm ? o.fmStart : (uint8_t) rnd.nextInt (256);
            o.fmCurve = (uint8_t) rnd.nextInt (kNumCurves);
            const bool audible = i == n - 1 || rnd.nextFloat() < 0.35f;
            o.linkOut = rnd.nextFloat() < 0.6f;
            o.outStart = (uint8_t) (audible ? 60 + rnd.nextInt (196) : 0);
            o.outEnd = o.linkOut ? o.outStart : (uint8_t) (audible ? rnd.nextInt (256) : 0);
            o.outCurve = (uint8_t) rnd.nextInt (kNumCurves);
            o.phaseInvert = rnd.nextFloat() < 0.15f;
            r.push_back (o);
        }
        proc.loadRecipe (r, "Random " + juce::String::toHexString (rnd.nextInt (0xffff)).toUpperCase());
        select (0);
    }

    void openRecipe()
    {
        auto start = FmwsProcessor::recipeFolder().isDirectory() ? FmwsProcessor::recipeFolder()
                   : FmwsProcessor::legacyRecipeFolder().isDirectory() ? FmwsProcessor::legacyRecipeFolder()
                   : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        chooser = std::make_unique<juce::FileChooser> ("Open recipe", start, "*.xml");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f == juce::File()) return;
                if (proc.loadRecipeFile (f)) select (0);
                else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Open recipe", "That file isn't a wavetable recipe.");
            });
    }

    void saveRecipe()
    {
        FmwsProcessor::recipeFolder().createDirectory();
        auto f = FmwsProcessor::recipeFolder().getChildFile (juce::File::createLegalFileName (proc.recipeName()) + ".xml");
        chooser = std::make_unique<juce::FileChooser> ("Save recipe", f, "*.xml");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
            [this] (const juce::FileChooser& fc)
            {
                auto file = fc.getResult();
                if (file == juce::File()) return;
                file = file.withFileExtension ("xml");
                proc.recipeUndo.beginNewTransaction ("Rename");
                recipe.setProperty (ids::name, file.getFileNameWithoutExtension(), &proc.recipeUndo);
                proc.saveRecipeFile (file);
            });
    }

    void showMenu()
    {
        juce::PopupMenu m, frames;
        auto& eo = proc.exportOptions;
        m.addItem ("Init recipe", [this] { proc.loadRecipe (defaultRecipe(), "Untitled"); select (0); });
        m.addSectionHeader ("EXPORT");
        for (int n : { 256, 128, 64, 32, 16, 8, 4, 2, 1 })
            frames.addItem (juce::String (n) + (n == 1 ? " frame" : " frames"), true, eo.numFrames == n, [&eo, n] { eo.numFrames = n; });
        m.addSubMenu ("Frames in exported table", frames);
        m.addItem ("Normalize to 0 dB", true, eo.normalize, [&eo] { eo.normalize = ! eo.normalize; });
        m.addItem ("Remove DC per frame", true, eo.removeDc, [&eo] { eo.removeDc = ! eo.removeDc; });
        m.addItem ("Export wavetable as...", [this] { exportAs(); });
        m.addSectionHeader ("FOLDERS");
        m.addItem ("Show exported wavetables", [] { FmwsProcessor::wavetableFolder().createDirectory(); FmwsProcessor::wavetableFolder().startAsProcess(); });
        m.addItem ("Show recipes", [] { FmwsProcessor::recipeFolder().createDirectory(); FmwsProcessor::recipeFolder().startAsProcess(); });
        if (FmwsProcessor::legacyRecipeFolder().isDirectory())
            m.addItem ("Show old 'Serum Wavetable Recipes'", [] { FmwsProcessor::legacyRecipeFolder().startAsProcess(); });
        m.addSeparator();
        m.addItem ("About", [this] { about.setVisible (true); about.toFront (false); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menuBtn));
    }

    void exportAs()
    {
        FmwsProcessor::wavetableFolder().createDirectory();
        auto f = FmwsProcessor::wavetableFolder().getChildFile (juce::File::createLegalFileName ("FMWS " + proc.recipeName()) + ".wav");
        chooser = std::make_unique<juce::FileChooser> ("Export wavetable", f, "*.wav");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
            [this] (const juce::FileChooser& fc)
            {
                auto file = fc.getResult();
                if (file != juce::File()) proc.exportWavetable (file.withFileExtension ("wav"));
            });
    }

    FmwsProcessor& proc;
    juce::ValueTree recipe;
    ModHost modHost;

    juce::Label nameLabel;
    TitleButton titleBtn;
    AboutOverlay about;
    juce::TextButton undoBtn { "UNDO" }, redoBtn { "REDO" }, openBtn { "OPEN" }, saveBtn { "SAVE" }, randBtn { "RND" },
                     keysBtn { "KEYS" }, menuBtn { "MENU" };
    juce::TextButton addBtn { "+" }, dupBtn { "DUP" }, delBtn { "DEL" },
                     upBtn { juce::String::fromUTF8 ("\xe2\x96\xb2") }, downBtn { juce::String::fromUTF8 ("\xe2\x96\xbc") };
    DragToSerum dragTile;

    OscStackView stack;
    juce::Viewport stackViewport;
    WavetableView tableView;
    OscEditor oscEditor;

    ModSourceChip env2Chip { srcEnv2, "ENV 2" }, lfoChip { srcLfo, "LFO" }, mwChip { srcModWheel, "MW" }, velChip { srcVelocity, "VELO" };
    ModKnob ampA { "A", -1, &modHost }, ampD { "D", -1, &modHost }, ampS { "S", -1, &modHost }, ampR { "R", -1, &modHost };
    ModKnob e2A { "A", -1, &modHost }, e2D { "D", -1, &modHost }, e2S { "S", -1, &modHost }, e2R { "R", -1, &modHost };
    ModKnob lfoRate { "RATE", dstLfoRate, &modHost }, lfoDiv { "RATE", dstLfoRate, &modHost };
    ModKnob wtPos { "WT POS", dstPosition, &modHost }, level { "LEVEL", dstLevel, &modHost },
            pitch { "PITCH", dstPitch, &modHost };
    EnvView ampView, env2View;
    LfoView lfoView;
    ModWheelView mwView;
    juce::ComboBox lfoShape;
    juce::TextButton lfoSync { "SYNC" }, lfoRetrig { "RETRIG" };
    juce::MidiKeyboardComponent keyboard;

    std::vector<std::unique_ptr<APVTS::SliderAttachment>> atts;
    std::vector<std::unique_ptr<APVTS::ButtonAttachment>> btnAtts;
    std::unique_ptr<APVTS::ComboBoxAttachment> shapeAtt;

    juce::Rectangle<int> oscPanel, strip;
    juce::Array<int> dividers;
    juce::Array<Title> stripTitles;
    uint64_t lastCounter = ~0ull;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ValueTree clipboardOsc;
};

// ============================================================================
FmwsEditor::FmwsEditor (FmwsProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);
    content = std::make_unique<Content> (p);
    content->setSize (baseW, baseH + keysH);
    content->onToggleKeys = [this] (bool on) { setKeysVisible (on); };
    addAndMakeVisible (*content);

    keysVisible = (bool) proc.apvts.state.getProperty ("showKeys", false);
    content->setKeys (keysVisible);

    setResizable (true, true);
    const int h = baseH + (keysVisible ? keysH : 0);
    setResizeLimits (baseW * 3 / 4, h * 3 / 4, baseW * 2, h * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) baseW / h);
    const double sc = (double) proc.apvts.state.getProperty ("uiScale", 1.0);
    setSize (juce::roundToInt (baseW * sc), juce::roundToInt (h * sc));
    setWantsKeyboardFocus (true);
    startTimerHz (30);
}

FmwsEditor::~FmwsEditor() { setLookAndFeel (nullptr); }

float FmwsEditor::scale() const { return (float) getWidth() / (float) baseW; }

void FmwsEditor::setKeysVisible (bool on)
{
    keysVisible = on;
    proc.apvts.state.setProperty ("showKeys", on, nullptr);
    content->setKeys (on);
    const int h = baseH + (on ? keysH : 0);
    const float sc = scale();
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) baseW / h);
    setResizeLimits (baseW * 3 / 4, h * 3 / 4, baseW * 2, h * 2);
    setSize (getWidth(), juce::roundToInt (h * sc));
}

void FmwsEditor::paint (juce::Graphics& g) { g.fillAll (theme::bg); }

void FmwsEditor::resized()
{
    content->setTransform (juce::AffineTransform::scale (scale()));
    proc.apvts.state.setProperty ("uiScale", (double) scale(), nullptr);
}

bool FmwsEditor::keyPressed (const juce::KeyPress& k) { return content->handleKey (k); }

void FmwsEditor::timerCallback()
{
    if (content->currentRecipe() != proc.recipeTree()) content->rebindRecipe();
    content->refreshFromProcessor();
}

juce::AudioProcessorEditor* FmwsProcessor::createEditor() { return new FmwsEditor (*this); }
