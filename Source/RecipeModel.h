// The recipe lives in a juce::ValueTree so edits get undo/redo and save with the DAW session.
// Recipe files keep the original app's XML layout, so files made here open in the old
// Serum FM Wavetable Studio and the old ~/Serum Wavetable Recipes files open here.
#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include "dsp/FmEngine.h"

namespace fmws::ids
{
#define FMWS_ID(n) static const juce::Identifier n { #n };
FMWS_ID (Recipe) FMWS_ID (Osc) FMWS_ID (name)
FMWS_ID (shape) FMWS_ID (power) FMWS_ID (harmonic)
FMWS_ID (fmStart) FMWS_ID (fmEnd) FMWS_ID (fmCurve)
FMWS_ID (outStart) FMWS_ID (outEnd) FMWS_ID (outCurve)
FMWS_ID (linkFm) FMWS_ID (linkOut) FMWS_ID (invert) FMWS_ID (mute)
#undef FMWS_ID
}

namespace fmws
{
inline juce::ValueTree oscToTree (const Osc& o)
{
    juce::ValueTree t (ids::Osc);
    t.setProperty (ids::shape, o.shape, nullptr);       t.setProperty (ids::power, o.power, nullptr);
    t.setProperty (ids::harmonic, o.harmonic, nullptr);
    t.setProperty (ids::fmStart, o.fmStart, nullptr);   t.setProperty (ids::fmEnd, o.fmEnd, nullptr);
    t.setProperty (ids::fmCurve, o.fmCurve, nullptr);
    t.setProperty (ids::outStart, o.outStart, nullptr); t.setProperty (ids::outEnd, o.outEnd, nullptr);
    t.setProperty (ids::outCurve, o.outCurve, nullptr);
    t.setProperty (ids::linkFm, o.linkFm, nullptr);     t.setProperty (ids::linkOut, o.linkOut, nullptr);
    t.setProperty (ids::invert, o.phaseInvert, nullptr); t.setProperty (ids::mute, o.mute, nullptr);
    return t;
}

inline Osc treeToOsc (const juce::ValueTree& t)
{
    auto b = [&] (const juce::Identifier& id, int lo, int hi, int def)
    { return (uint8_t) juce::jlimit (lo, hi, (int) t.getProperty (id, def)); };
    Osc o;
    o.shape = b (ids::shape, 0, kNumShapes - 1, 0);       o.power = b (ids::power, 0, kNumPowers - 1, 0);
    o.harmonic = b (ids::harmonic, 0, 255, 0);
    o.fmStart = b (ids::fmStart, 0, 255, 0);             o.fmEnd = b (ids::fmEnd, 0, 255, 0);
    o.fmCurve = b (ids::fmCurve, 0, kNumCurves - 1, 0);
    o.outStart = b (ids::outStart, 0, 255, 0);           o.outEnd = b (ids::outEnd, 0, 255, 0);
    o.outCurve = b (ids::outCurve, 0, kNumCurves - 1, 0);
    o.linkFm = (bool) t.getProperty (ids::linkFm, true);  o.linkOut = (bool) t.getProperty (ids::linkOut, true);
    o.phaseInvert = (bool) t.getProperty (ids::invert, false);
    o.mute = (bool) t.getProperty (ids::mute, false);
    return o;
}

inline Recipe treeToRecipe (const juce::ValueTree& r)
{
    Recipe rec;
    for (auto c : r) if (c.hasType (ids::Osc)) rec.push_back (treeToOsc (c));
    return rec;
}

inline void setRecipeTree (juce::ValueTree& r, const Recipe& rec, const juce::String& name, juce::UndoManager* um)
{
    r.removeAllChildren (um);
    for (auto& o : rec) r.appendChild (oscToTree (o), um);
    r.setProperty (ids::name, name, um);
}

// ---- legacy XML (same element names as the original app) ----
inline std::unique_ptr<juce::XmlElement> recipeToLegacyXml (const Recipe& rec, const juce::String& name)
{
    auto root = std::make_unique<juce::XmlElement> ("WavetableRecipe");
    if (name.isNotEmpty()) root->setAttribute ("Name", name); // the old app ignores attributes
    auto add = [] (juce::XmlElement* p, const char* tag, const juce::String& v)
    { p->createNewChildElement (tag)->addTextElement (v); };
    auto tf = [] (bool b) { return juce::String (b ? "True" : "False"); };
    for (auto& o : rec)
    {
        auto* e = root->createNewChildElement ("Osc");
        add (e, "Waveshape", juce::String (o.legacyWaveshape())); // new shapes fall back to a sine in the original app
        if (! o.isLegacyShape()) add (e, "Shape", shapeName (o.shape));
        add (e, "Harmonic", juce::String (o.harmonic));
        add (e, "StartingFeedNext", juce::String (o.fmStart));
        add (e, "EndingFeedNext", juce::String (o.fmEnd));
        add (e, "FeedNextMorphShape", juce::String (o.fmCurve));
        add (e, "StartingFeedOut", juce::String (o.outStart));
        add (e, "EndingFeedOut", juce::String (o.outEnd));
        add (e, "FeedOutMorphShape", juce::String (o.outCurve));
        add (e, "EqualFeedNext", tf (o.linkFm));
        add (e, "EqualFeedOut", tf (o.linkOut));
        add (e, "PhaseInvert", tf (o.phaseInvert));
        if (o.mute) add (e, "Mute", "True"); // new field, unknown tags are skipped by the old app
    }
    return root;
}

inline bool legacyXmlToRecipe (const juce::XmlElement& root, Recipe& out, juce::String& nameOut)
{
    if (! root.hasTagName ("WavetableRecipe")) return false;
    out.clear();
    nameOut = root.getStringAttribute ("Name");
    for (auto* e : root.getChildIterator())
    {
        if (! e->hasTagName ("Osc")) continue;
        Osc o;
        for (auto* p : e->getChildIterator())
        {
            const auto t = p->getAllSubText().trim();
            const int v = juce::jlimit (0, 255, t.getIntValue());
            const bool b = t.equalsIgnoreCase ("true");
            const auto tag = p->getTagName();
            if      (tag == "Waveshape")          o.setLegacyWaveshape (juce::jmin (v, kNumLegacyShapes * 5 - 1));
            else if (tag == "Shape")
            {
                for (int k = kNumLegacyShapes; k < kNumShapes; ++k)
                    if (t == shapeName (k)) { const auto pw = o.power; o.shape = (uint8_t) k; o.power = pw; }
            }
            else if (tag == "Harmonic")           o.harmonic = (uint8_t) v;
            else if (tag == "StartingFeedNext")   o.fmStart = (uint8_t) v;
            else if (tag == "EndingFeedNext")     o.fmEnd = (uint8_t) v;
            else if (tag == "FeedNextMorphShape") o.fmCurve = (uint8_t) juce::jmin (v, kNumCurves - 1);
            else if (tag == "StartingFeedOut")    o.outStart = (uint8_t) v;
            else if (tag == "EndingFeedOut")      o.outEnd = (uint8_t) v;
            else if (tag == "FeedOutMorphShape")  o.outCurve = (uint8_t) juce::jmin (v, kNumCurves - 1);
            else if (tag == "EqualFeedNext")      o.linkFm = b;
            else if (tag == "EqualFeedOut")       o.linkOut = b;
            else if (tag == "PhaseInvert")        o.phaseInvert = b;
            else if (tag == "Mute")               o.mute = b;
        }
        out.push_back (o);
        if ((int) out.size() >= kMaxOscs) break;
    }
    return ! out.empty();
}
} // namespace fmws
