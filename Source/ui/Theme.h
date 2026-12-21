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
inline const juce::Colour out         { 0xff5fb2ff }; // output feed
inline const juce::Colour fm          = green;
inline const juce::Colour warn        { 0xffff6b5b };

inline juce::Colour modColour (int src)
{
    switch (src)
    {
        case 0:  return juce::Colour (0xff3fd6c8); // ENV 2 - teal
        case 1:  return juce::Colour (0xffb48cff); // LFO - violet
        case 2:  return juce::Colour (0xffffc94d); // MOD WHEEL - amber
        default: return juce::Colour (0xffff7fae); // VELOCITY - pink
    }
}

struct Fonts
{
    juce::Typeface::Ptr bold, regular, value, thin, medium;
    static Fonts& get()
    {
        static Fonts f;
        return f;
    }
private:
    Fonts()
    {
        bold    = juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowSemiCondensedBold_ttf, BinaryData::BarlowSemiCondensedBold_ttfSize);
        regular = juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowSemiCondensed_ttf, BinaryData::BarlowSemiCondensed_ttfSize);
        value   = juce::Typeface::createSystemTypefaceFor (BinaryData::NunitoRegular_ttf, BinaryData::NunitoRegular_ttfSize);
        thin    = juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowSemiCondensedLight_ttf, BinaryData::BarlowSemiCondensedLight_ttfSize);
        medium  = juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowSemiCondensedMedium_ttf, BinaryData::BarlowSemiCondensedMedium_ttfSize);
    }
};

inline juce::Font label (float size)   { return juce::Font (juce::FontOptions (Fonts::get().bold).withHeight (size)); }
inline juce::Font regular (float size) { return juce::Font (juce::FontOptions (Fonts::get().regular).withHeight (size)); }
inline juce::Font value (float size)   { return juce::Font (juce::FontOptions (Fonts::get().value).withHeight (size)); }
// secondary text: hints, readouts, small captions
inline juce::Font thin (float size)    { return juce::Font (juce::FontOptions (Fonts::get().thin).withHeight (size)); }
inline juce::Font medium (float size)  { return juce::Font (juce::FontOptions (Fonts::get().medium).withHeight (size)); }
inline const juce::Colour teal { 0xff3fd6c8 };

inline void panelBox (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c = panel, float radius = 4.0f)
{
    g.setColour (c); g.fillRoundedRectangle (r, radius);
    g.setColour (panelEdge); g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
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
