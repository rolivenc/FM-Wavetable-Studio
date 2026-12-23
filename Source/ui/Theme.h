// Colours, fonts and drawing helpers. Palette follows Serum 2 (charcoal header, teal-slate
// wave display, grey-blue control strip) so it feels familiar; the controls are our own.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>

namespace fmws::theme
{
inline const juce::Colour bg          { 0xff121518 };
inline const juce::Colour header      { 0xff191d21 };
inline const juce::Colour headerHi    { 0xff24292e };
inline const juce::Colour panel       { 0xff1f2528 };
inline const juce::Colour panelHi     { 0xff283035 };
inline const juce::Colour panelEdge   { 0xff0c0f11 };
inline const juce::Colour inset       { 0xff14191c };
inline const juce::Colour dispTop     { 0xff192429 };
inline const juce::Colour dispBottom  { 0xff2a3633 };
inline const juce::Colour strip       { 0xff8193a1 }; // grey-blue control strip
inline const juce::Colour stripHi     { 0xff95a6b3 };
inline const juce::Colour stripLo     { 0xff6d7f8c };
inline const juce::Colour stripText   { 0xff1b2328 };
inline const juce::Colour text        { 0xffd9dfe4 };
inline const juce::Colour textDim     { 0xff7d8a93 };
inline const juce::Colour green       { 0xff8ad13f }; // section headers / FM
inline const juce::Colour wave        { 0xffb4dcff }; // wavetable line
inline const juce::Colour waveBlue    { 0xff4d93d6 };
inline const juce::Colour out         { 0xffb4dcff }; // output feed
inline const juce::Colour fm          = green;
inline const juce::Colour teal        { 0xffb4dcff };
inline const juce::Colour amber       { 0xffb4dcff };
inline const juce::Colour selection   { 0xff2f4a57 }; // selected rows, highlighted menu items

inline juce::Colour modColour (int src)
{
    switch (src)
    {
        case 0:  return teal;                      // ENV 2 - teal
        case 1:  return juce::Colour (0xffb4dcff); // LFO - violet
        case 2:  return amber;                     // MOD WHEEL - amber
        default: return juce::Colour (0xffb4dcff); // VELOCITY - pink
    }
}

struct Fonts
{
    static juce::Typeface::Ptr load (const char* data, int size) { return juce::Typeface::createSystemTypefaceFor (data, (size_t) size); }
    #define FMWS_FONT(n) load (BinaryData::n##_ttf, BinaryData::n##_ttfSize)
    juce::Typeface::Ptr bold    = FMWS_FONT (BarlowSemiCondensedBold),  regular = FMWS_FONT (BarlowSemiCondensed),
                        thin    = FMWS_FONT (BarlowSemiCondensedLight), medium  = FMWS_FONT (BarlowSemiCondensedMedium),
                        value   = FMWS_FONT (NunitoRegular);
    #undef FMWS_FONT
    static Fonts& get() { static Fonts f; return f; }
};

inline juce::Font font (const juce::Typeface::Ptr& t, float size) { return juce::Font (juce::FontOptions (t).withHeight (size)); }
inline juce::Font label (float size)   { return font (Fonts::get().bold, size); }
inline juce::Font regular (float size) { return font (Fonts::get().regular, size); }
inline juce::Font value (float size)   { return font (Fonts::get().value, size); }
inline juce::Font thin (float size)    { return font (Fonts::get().thin, size); } // secondary text: hints, readouts, small captions
inline juce::Font medium (float size)  { return font (Fonts::get().medium, size); }

inline void panelBox (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c = panel, float radius = 4.0f)
{
    g.setColour (c); g.fillRoundedRectangle (r, radius);
    g.setColour (panelEdge); g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

// a line through at (0), at (1) ... at (steps)
template <typename PointFn>
juce::Path polyline (int steps, PointFn at)
{
    juce::Path p;
    p.preallocateSpace (3 * (steps + 1));
    p.startNewSubPath (at (0));
    for (int i = 1; i <= steps; ++i) p.lineTo (at (i));
    return p;
}

inline void dot (juce::Graphics& g, juce::Point<float> centre, float size = 5.0f) { g.fillEllipse (juce::Rectangle<float> (size, size).withCentre (centre)); }

inline void styleEditor (juce::TextEditor& e)
{
    e.setColour (juce::TextEditor::backgroundColourId, inset);
    e.setColour (juce::TextEditor::textColourId, text);
    e.setColour (juce::TextEditor::outlineColourId, panelEdge);
    e.setColour (juce::TextEditor::focusedOutlineColourId, waveBlue);
}

// green Serum-style header with lines either side:  ——— TITLE ———
inline void sectionTitle (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& t, juce::Colour c = green, bool lines = true)
{
    g.setFont (label (12.5f));
    const float tw = (float) juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), t);
    g.setColour (c);
    g.drawText (t, r, juce::Justification::centred);
    if (! lines) return;
    g.setColour (c.withAlpha (0.25f));
    const float y = r.getCentreY(), gap = tw * 0.5f + 8.0f;
    g.drawHorizontalLine ((int) y, r.getX() + 4, r.getCentreX() - gap);
    g.drawHorizontalLine ((int) y, r.getCentreX() + gap, r.getRight() - 4);
}
} // namespace fmws::theme
