// The recipe lives in a juce::ValueTree so edits get undo/redo and save with the DAW session.
// Recipe files keep the original app's XML layout, so files made here open in the old
// Serum FM Wavetable Studio and the old ~/Serum Wavetable Recipes files open here.
#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include "dsp/FmEngine.h"

namespace fmws::ids
{
#define FMWS_ID(n) inline const juce::Identifier n { #n };
FMWS_ID (Recipe) FMWS_ID (Osc) FMWS_ID (name)
FMWS_ID (shape) FMWS_ID (power) FMWS_ID (harmonic)
FMWS_ID (fmStart) FMWS_ID (fmEnd) FMWS_ID (fmCurve)
FMWS_ID (outStart) FMWS_ID (outEnd) FMWS_ID (outCurve)
FMWS_ID (linkFm) FMWS_ID (linkOut) FMWS_ID (invert) FMWS_ID (mute)
#undef FMWS_ID
}

namespace fmws
{
// Every stored field of an oscillator: its session property, its tag in the original app's XML, and its range.
// (shape / power share one "Waveshape" byte in the original XML, so they have no tag of their own)
struct ByteField { const juce::Identifier& id; const char* tag; uint8_t Osc::* member; int max; };
struct BoolField { const juce::Identifier& id; const char* tag; bool Osc::* member; };
inline const ByteField kByteFields[] = {
    { ids::shape,    nullptr,              &Osc::shape,    kNumShapes - 1 },
    { ids::power,    nullptr,              &Osc::power,    kNumPowers - 1 },
    { ids::harmonic, "Harmonic",           &Osc::harmonic, 255 },
    { ids::fmStart,  "StartingFeedNext",   &Osc::fmStart,  255 },
    { ids::fmEnd,    "EndingFeedNext",     &Osc::fmEnd,    255 },
    { ids::fmCurve,  "FeedNextMorphShape", &Osc::fmCurve,  kNumCurves - 1 },
    { ids::outStart, "StartingFeedOut",    &Osc::outStart, 255 },
    { ids::outEnd,   "EndingFeedOut",      &Osc::outEnd,   255 },
    { ids::outCurve, "FeedOutMorphShape",  &Osc::outCurve, kNumCurves - 1 } };
inline const BoolField kBoolFields[] = {
    { ids::linkFm,  "EqualFeedNext", &Osc::linkFm },
    { ids::linkOut, "EqualFeedOut",  &Osc::linkOut },
    { ids::invert,  "PhaseInvert",   &Osc::phaseInvert },
    { ids::mute,    "Mute",          &Osc::mute } }; // not in the original app, which skips unknown tags

inline juce::ValueTree oscToTree (const Osc& o)
{
    juce::ValueTree t (ids::Osc);
    for (auto& f : kByteFields) t.setProperty (f.id, o.*f.member, nullptr);
    for (auto& f : kBoolFields) t.setProperty (f.id, o.*f.member, nullptr);
    return t;
}

inline Osc treeToOsc (const juce::ValueTree& t)
{
    Osc o; // missing properties keep the defaults
    for (auto& f : kByteFields) o.*f.member = (uint8_t) juce::jlimit (0, f.max, (int) t.getProperty (f.id, o.*f.member));
    for (auto& f : kBoolFields) o.*f.member = (bool) t.getProperty (f.id, o.*f.member);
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
    for (auto& o : rec)
    {
        auto* e = root->createNewChildElement ("Osc");
        add (e, "Waveshape", juce::String (o.legacyWaveshape())); // new shapes fall back to a sine in the original app
        if (! o.isLegacyShape()) add (e, "Shape", shapeName (o.shape));
        for (auto& f : kByteFields) if (f.tag != nullptr) add (e, f.tag, juce::String (o.*f.member));
        for (auto& f : kBoolFields)
            if (f.member != &Osc::mute || o.mute) add (e, f.tag, o.*f.member ? "True" : "False");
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
            const auto tag = p->getTagName();
            if (tag == "Waveshape") o.setLegacyWaveshape (juce::jmin (v, kNumLegacyShapes * 5 - 1));
            else if (tag == "Shape")
            {
                for (int k = kNumLegacyShapes; k < kNumShapes; ++k)
                    if (t == shapeName (k)) o.shape = (uint8_t) k; // power stays as read from Waveshape
            }
            for (auto& f : kByteFields) if (f.tag != nullptr && tag == f.tag) o.*f.member = (uint8_t) juce::jmin (v, f.max);
            for (auto& f : kBoolFields) if (tag == f.tag) o.*f.member = t.equalsIgnoreCase ("true");
        }
        out.push_back (o);
        if ((int) out.size() >= kMaxOscs) break;
    }
    return ! out.empty();
}
} // namespace fmws
