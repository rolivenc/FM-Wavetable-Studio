#pragma once

#include "Theme.h"

namespace fmws
{
// geometry shared by the knob drawing and ModKnob's mod rings
struct KnobGeom
{
    juce::Point<float> c; float r, body, modR, valR;
    static KnobGeom of (juce::Rectangle<float> b)
    {
        KnobGeom k; k.c = b.getCentre();
        k.r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 1.0f;
        k.body = k.r * 0.60f; k.modR = k.r * 0.80f; k.valR = k.r * 0.96f;
        return k;
    }
    static constexpr float a0 = juce::MathConstants<float>::pi * 1.22f, a1 = juce::MathConstants<float>::pi * 2.78f;
};

class FmwsLookAndFeel : public juce::LookAndFeel_V4
{
public:
    FmwsLookAndFeel()
    {
        using namespace theme;
        setDefaultSansSerifTypeface (Fonts::get().regular);
        setColour (juce::ResizableWindow::backgroundColourId, bg);
        setColour (juce::ComboBox::backgroundColourId, inset);
        setColour (juce::ComboBox::outlineColourId, panelEdge);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, textDim);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1c2226));
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff2f4a57));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::PopupMenu::headerTextColourId, green);
        setColour (juce::TextButton::buttonColourId, panelHi);
        setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff35505c));
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        setColour (juce::Label::textColourId, text);
        setColour (juce::Label::backgroundWhenEditingColourId, inset);
        setColour (juce::Label::textWhenEditingColourId, text);
        setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff35505c));
        setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        setColour (juce::CaretComponent::caretColourId, wave);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xee14191c));
        setColour (juce::Slider::rotarySliderFillColourId, wave);
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff1c2226));
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, panelEdge);
        setColour (juce::BubbleComponent::backgroundColourId, juce::Colour (0xf01c2226));
        setColour (juce::BubbleComponent::outlineColourId, panelEdge);
        setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffb9c4cc));
        setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff1c2226));
        setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xff5d6b75));
        setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, waveBlue.withAlpha (0.8f));
        setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, waveBlue.withAlpha (0.25f));
        setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
        setColour (juce::MidiKeyboardComponent::textLabelColourId, stripText);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override             { return theme::medium (13.5f); }
    juce::Font getPopupMenuFont() override                             { return theme::regular (14.0f); }
    juce::Font getTextButtonFont (juce::TextButton&, int h) override   { return theme::label (juce::jmin (13.0f, h * 0.62f)); }
    juce::Font getLabelFont (juce::Label&) override                    { return theme::regular (13.0f); }
    juce::Font getSliderPopupFont (juce::Slider&) override             { return theme::thin (13.0f); }
    int getSliderPopupPlacement (juce::Slider&) override               { return juce::BubbleComponent::above; }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (theme::panelEdge);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
        juce::Path p; const float cx = w - 10.0f, cy = h * 0.5f;
        p.addTriangle (cx - 3.5f, cy - 1.5f, cx + 3.5f, cy - 1.5f, cx, cy + 2.5f);
        g.setColour (theme::textDim); g.fillPath (p);
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (5, 0, box.getWidth() - 20, box.getHeight());
        label.setFont (getComboBoxFont (box));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool onStrip = (bool) b.getProperties().getWithDefault ("strip", false);
        auto c = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId)
                                    : (onStrip ? theme::stripLo : b.findColour (juce::TextButton::buttonColourId));
        if (down) c = c.brighter (0.12f); else if (over) c = c.brighter (0.06f);
        const bool l = ! b.isConnectedOnLeft(), rr = ! b.isConnectedOnRight();
        juce::Path p; p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 3.0f, 3.0f, l, rr, l, rr);
        g.setColour (c); g.fillPath (p);
        g.setColour (theme::panelEdge.withAlpha (onStrip ? 0.6f : 1.0f));
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        const bool onStrip = (bool) b.getProperties().getWithDefault ("strip", false);
        g.setFont (getTextButtonFont (b, b.getHeight()));
        g.setColour (b.getToggleState() ? juce::Colours::white
                     : onStrip ? theme::stripText : b.findColour (juce::TextButton::textColourOffId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
        g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
    }

    // Our knob: charcoal body, a lit notch, a thin value arc. Mod rings are drawn by ModKnob.
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider& s) override
    {
        auto k = KnobGeom::of ({ (float) x, (float) y, (float) w, (float) h });
        const bool onStrip = (bool) s.getProperties().getWithDefault ("strip", false);
        const bool bipolar = (bool) s.getProperties().getWithDefault ("bipolar", false);
        const auto lit = s.findColour (juce::Slider::rotarySliderFillColourId);
        const float ang = KnobGeom::a0 + pos * (KnobGeom::a1 - KnobGeom::a0);
        const auto stroke = juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        // faint ring: the coloured arcs on it belong to modulation (drawn by ModKnob); the notch shows the value
        juce::Path track; track.addCentredArc (k.c.x, k.c.y, k.valR, k.valR, 0, KnobGeom::a0, KnobGeom::a1, true);
        g.setColour (onStrip ? theme::stripLo.withAlpha (0.7f) : juce::Colour (0xff2a3337));
        g.strokePath (track, stroke);
        juce::ignoreUnused (bipolar);

        // body with soft drop shadow
        g.setColour (juce::Colours::black.withAlpha (onStrip ? 0.22f : 0.35f));
        g.fillEllipse (k.c.x - k.body, k.c.y - k.body + 1.5f, k.body * 2, k.body * 2);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff363f45), k.c.x, k.c.y - k.body,
                                                 juce::Colour (0xff15191c), k.c.x, k.c.y + k.body, false));
        g.fillEllipse (k.c.x - k.body, k.c.y - k.body, k.body * 2, k.body * 2);
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.drawEllipse (k.c.x - k.body + 0.5f, k.c.y - k.body + 0.5f, k.body * 2 - 1, k.body * 2 - 1, 1.0f);

        // notch
        const auto dir = juce::Point<float> (std::sin (ang), -std::cos (ang));
        g.setColour (s.isEnabled() ? (onStrip ? juce::Colours::white : lit.brighter (0.3f)) : theme::textDim);
        g.drawLine ({ k.c + dir * (k.body * 0.35f), k.c + dir * (k.body * 0.85f) }, 2.2f);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        if (style == juce::Slider::LinearBar)
        {
            g.setColour (theme::inset); g.fillRoundedRectangle (b, 3.0f);
            g.setColour (s.findColour (juce::Slider::trackColourId));
            g.fillRoundedRectangle (b.withRight (juce::jmax (b.getX() + 3.0f, pos)), 3.0f);
            g.setColour (theme::panelEdge); g.drawRoundedRectangle (b.reduced (0.5f), 3.0f, 1.0f);
            return;
        }
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s);
    }

    juce::Label* createSliderTextBox (juce::Slider& s) override
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (theme::thin (13.0f));
        l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
        return l;
    }

    juce::Rectangle<int> getTooltipBounds (const juce::String& tip, juce::Point<int> pos, juce::Rectangle<int> parent) override
    {
        juce::TextLayout tl; tl.createLayout (tipText (tip), 240.0f);
        // round UP: a box even a fraction too narrow re-wraps to an extra line when drawn and clips
        const int w = (int) std::ceil (tl.getWidth()) + 2 * tipPadX + 2, h = (int) std::ceil (tl.getHeight()) + 2 * tipPadY;
        return juce::Rectangle<int> (pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 18,
                                     pos.y > parent.getCentreY() ? pos.y - (h + 6) : pos.y + 10, w, h).constrainedWithin (parent);
    }
    void drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h);
        g.setColour (juce::Colour (0xf21a2024)); g.fillRoundedRectangle (r, 3.0f);
        g.setColour (theme::panelEdge); g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
        juce::TextLayout tl; tl.createLayout (tipText (text), (float) (w - 2 * tipPadX));
        tl.draw (g, r.reduced ((float) tipPadX, (float) tipPadY));
    }
    static constexpr int tipPadX = 9, tipPadY = 6;
    static juce::AttributedString tipText (const juce::String& t)
    {
        juce::AttributedString s; s.setJustification (juce::Justification::centredLeft);
        s.append (t, theme::thin (14.0f), theme::text.withAlpha (0.92f));
        return s;
    }

    void drawBubble (juce::Graphics& g, juce::BubbleComponent&, const juce::Point<float>&, const juce::Rectangle<float>& body) override
    {
        g.setColour (juce::Colour (0xf01c2226)); g.fillRoundedRectangle (body, 3.0f);
        g.setColour (theme::panelEdge); g.drawRoundedRectangle (body, 3.0f, 1.0f);
    }
};
} // namespace fmws
