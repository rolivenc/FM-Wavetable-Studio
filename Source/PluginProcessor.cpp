#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace fmws;

juce::AudioProcessorValueTreeState::ParameterLayout FmwsProcessor::createLayout()
{
    using namespace juce;
    using Range = NormalisableRange<float>;
    AudioProcessorValueTreeState::ParameterLayout l;

    // toText / fromText must be inverses: the right-click panel shows a value as text and reads it back
    auto add = [&l] (const char* id, const char* name, Range range, float def, std::function<String (float)> toText, std::function<float (const String&)> fromText)
    {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def, AudioParameterFloatAttributes()
            .withStringFromValueFunction ([toText] (float v, int) { return toText (v); }).withValueFromStringFunction (std::move (fromText))));
    };
    auto skewed = [] (float lo, float hi, float centre) { Range r (lo, hi); r.setSkewForCentre (centre); return r; };
    auto number = [] (const String& t) { return t.getFloatValue(); };
    auto addTime = [&] (const char* id, const char* name, Range range, float def)
    {
        add (id, name, range, def, [] (float v) { return v < 1.0f ? String (v * 1000.0f, 0) + " ms" : String (v, 2) + " s"; },
             [] (const String& t) { return t.getFloatValue() * (t.containsIgnoreCase ("ms") ? 0.001f : 1.0f); });
    };
    auto addPercent = [&] (const char* id, const char* name, float def)
    {
        add (id, name, { 0.0f, 1.0f }, def, [] (float v) { return String (v * 100.0f, 0) + " %"; }, [] (const String& t) { return t.getFloatValue() * 0.01f; });
    };

    add ("position", "WT Position", { 0.0f, 1.0f }, 0.0f, [] (float v) { return String (1 + (int) std::lround (v * 255.0f)) + " / 256"; },
         [] (const String& t) { return (t.getFloatValue() - 1.0f) / 255.0f; }); // typed as a frame number, 1..256
    addTime ("attack", "Attack", skewed (0.0f, 5.0f, 0.3f), 0.003f);
    addTime ("decay", "Decay", skewed (0.001f, 10.0f, 0.6f), 0.5f);
    addPercent ("sustain", "Sustain", 1.0f);
    addTime ("release", "Release", skewed (0.001f, 10.0f, 0.6f), 0.001f); // starts at minimum (0%)
    add ("level", "Level", { -48.0f, 6.0f }, -9.0f, [] (float v) { return String (v, 1) + " dB"; }, number);
    addTime ("env2a", "Env2 Attack", skewed (0.0f, 10.0f, 0.5f), 0.4f);
    addTime ("env2d", "Env2 Decay", skewed (0.001f, 10.0f, 0.8f), 1.5f);
    addPercent ("env2s", "Env2 Sustain", 0.0f);
    addTime ("env2r", "Env2 Release", skewed (0.001f, 10.0f, 0.6f), 0.5f);
    add ("lforate", "LFO Rate", skewed (0.01f, 30.0f, 1.5f), 1.0f, [] (float v) { return String (v, v < 10 ? 2 : 1) + " Hz"; }, number);
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "lfosync", 1 }, "LFO Sync", true));
    StringArray divs, shapes;
    for (int i = 0; i < kNumDivs; ++i) divs.add (divName (i));
    for (int i = 0; i < numLfoShapes; ++i) shapes.add (lfoShapeName (i));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "lfodiv", 1 }, "LFO Division", divs, 5));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "lfoshape", 1 }, "LFO Shape", shapes, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "lforetrig", 1 }, "LFO Retrig", true));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "transpose", 1 }, "Transpose", -24, 24, 0,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return (v > 0 ? "+" : "") + String (v) + " st"; })));
    return l;
}

FmwsProcessor::FmwsProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "FMWS", createLayout())
{
    renderer.onBankReady = [this] (TableRenderer::BankPtr b)
    {
        { const juce::SpinLock::ScopedLockType sl (bankLock); publishedBank = std::move (b); }
        ++bankCounter;
    };

    auto r = recipeTree();
    setRecipeTree (r, defaultRecipe(), "Untitled", nullptr);
    attachRecipeListener();
}

FmwsProcessor::~FmwsProcessor()
{
    listenedRecipe.removeListener (this);
    listenedMods.removeListener (this);
    renderer.stop(); // before any member goes away: its thread calls back into this object
}

void FmwsProcessor::attachRecipeListener()
{
    listenedRecipe.removeListener (this);
    listenedRecipe = recipeTree();
    listenedRecipe.addListener (this);
    listenedMods.removeListener (this);
    listenedMods = modTree();
    listenedMods.addListener (this);
    requestRender();
    syncMods();
}

void FmwsProcessor::requestRender() { if (! loadingRecipe) renderer.request (treeToRecipe (listenedRecipe), getAntiAlias()); }

const char* FmwsProcessor::antiAliasName (int os)
{
    switch (os)
    {
        case 1:  return "Off (original app, default)";
        case 4:  return "4x (fast)";
        case 16: return "16x";
        case 64: return "64x (max, slower)";
        default: return "?";
    }
}

int FmwsProcessor::getAntiAlias() const
{
    const int v = (int) apvts.state.getProperty ("antiAlias", kAntiAliasDefault);
    for (int c : kAntiAliasChoices) if (c == v) return v;
    return kAntiAliasDefault;
}

void FmwsProcessor::setAntiAlias (int os)
{
    if (os == getAntiAlias()) return;
    apvts.state.setProperty ("antiAlias", os, nullptr);
    requestRender();
}

TableRenderer::BankPtr FmwsProcessor::exportBank()
{
    // The published bank may still be the quick draft (or an older edit) while the clean pass runs.
    // An export must always be the finished table, so render it here if it isn't ready yet.
    auto bank = currentBank();
    const int os = getAntiAlias();
    if (bank != nullptr && ! renderer.isBusy() && bank->oversample == os) return bank;

    auto b = std::make_shared<WavetableBank>();
    b->raw.resize ((size_t) kNumFrames * kFrameSize);
    b->oversample = os;
    renderTable (treeToRecipe (recipeTree()), b->raw.data(), kNumFrames, os);
    return b;
}

TableRenderer::BankPtr FmwsProcessor::currentBank() const
{
    const juce::SpinLock::ScopedLockType sl (bankLock);
    return publishedBank;
}

bool FmwsProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void FmwsProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    synth.prepare (sampleRate, juce::jmax (64, samplesPerBlock));
    setLatencySamples (synth.getLatencySamples());
    keyboardState.reset();
}

void FmwsProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    {   // pick up a freshly rendered table without ever blocking
        const juce::SpinLock::ScopedTryLockType sl (bankLock);
        if (sl.isLocked() && publishedBank != audioBank) audioBank = publishedBank;
    }
    synth.setBank (audioBank.get());

    SynthParams p;
    p.position = pPosition->load();
    p.attack = pAttack->load(); p.decay = pDecay->load(); p.sustain = pSustain->load(); p.release = pRelease->load();
    p.gain = juce::Decibels::decibelsToGain (pLevel->load());

    p.env2Attack = pE2A->load(); p.env2Decay = pE2D->load(); p.env2Sustain = pE2S->load(); p.env2Release = pE2R->load();
    p.lfoShape = (int) pLfoShape->load();
    p.lfoRetrig = pLfoRetrig->load() > 0.5f;
    p.transpose = pTranspose->load();
    if (pLfoSync->load() > 0.5f)
    {
        double bpm = 120.0;
        if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) if (auto b = pos->getBpm()) bpm = *b;
        p.lfoHz = (float) (bpm / 60.0 / divBeats ((int) pLfoDiv->load()));
    }
    else p.lfoHz = pLfoRate->load();

    keyboardState.processNextMidiBuffer (midi, 0, buffer.getNumSamples(), true);
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isController() && m.getControllerNumber() == 1) modWheel = m.getControllerValue() / 127.0f;
    }
    p.modWheel = modWheel.load();
    for (size_t i = 0; i < p.mods.size(); ++i)
    {
        const auto& slot = modSlots[i];
        p.mods[i] = { slot.source.load(), slot.target.load(), slot.amount.load(), slot.bipolar.load() };
    }
    synth.setParams (p);

    int pos = 0;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int t = juce::jlimit (0, buffer.getNumSamples(), meta.samplePosition);
        if (t > pos) { synth.render (buffer, pos, t - pos); pos = t; }
        if (m.isNoteOn()) synth.noteOn (m.getNoteNumber(), m.getFloatVelocity());
        else if (m.isNoteOff()) synth.noteOff (m.getNoteNumber());
        else if (m.isAllNotesOff() || m.isAllSoundOff()) synth.allNotesOff();
    }
    if (pos < buffer.getNumSamples()) synth.render (buffer, pos, buffer.getNumSamples() - pos);
}

const char* FmwsProcessor::divName (int i)
{
    static const char* n[kNumDivs] = { "1/32", "1/16", "1/8", "1/4", "1/2", "1 BAR", "2 BARS", "4 BARS", "8 BARS" };
    return n[juce::jlimit (0, kNumDivs - 1, i)];
}
double FmwsProcessor::divBeats (int i)
{
    static const double b[kNumDivs] = { 0.125, 0.25, 0.5, 1, 2, 4, 8, 16, 32 };
    return b[juce::jlimit (0, kNumDivs - 1, i)];
}

// ---- modulation routing ----
void FmwsProcessor::syncMods()
{
    int i = 0;
    for (auto c : listenedMods)
    {
        if (i >= kMaxModSlots) break;
        auto& slot = modSlots[(size_t) i++];
        slot.source = (int) c.getProperty ("src", -1);
        slot.target = (int) c.getProperty ("dst", -1);
        slot.amount = (float) c.getProperty ("amt", 0.0f);
        slot.bipolar = (bool) c.getProperty ("bi", false);
    }
    for (; i < kMaxModSlots; ++i) modSlots[(size_t) i].source = -1;
}

static juce::ValueTree findMod (juce::ValueTree mods, int s, int t)
{
    for (auto c : mods) if ((int) c.getProperty ("src") == s && (int) c.getProperty ("dst") == t) return c;
    return {};
}

void FmwsProcessor::addMod (int s, int t, float amount)
{
    auto mods = modTree();
    if (findMod (mods, s, t).isValid() || mods.getNumChildren() >= kMaxModSlots) return;
    recipeUndo.beginNewTransaction ("Add modulation");
    juce::ValueTree m ("Mod");
    m.setProperty ("src", s, nullptr); m.setProperty ("dst", t, nullptr); m.setProperty ("amt", amount, nullptr);
    mods.appendChild (m, &recipeUndo);
}

void FmwsProcessor::setModAmount (int s, int t, float amount)
{
    auto m = findMod (modTree(), s, t);
    if (m.isValid()) m.setProperty ("amt", juce::jlimit (-1.0f, 1.0f, amount), &recipeUndo);
}

void FmwsProcessor::setModBipolar (int s, int t, bool bi)
{
    auto m = findMod (modTree(), s, t);
    if (! m.isValid()) return;
    recipeUndo.beginNewTransaction ("Mod polarity");
    m.setProperty ("bi", bi, &recipeUndo);
}

void FmwsProcessor::removeMod (int s, int t)
{
    auto mods = modTree();
    auto m = findMod (mods, s, t);
    if (! m.isValid()) return;
    recipeUndo.beginNewTransaction ("Remove modulation");
    mods.removeChild (m, &recipeUndo);
}

juce::Array<ModSlot> FmwsProcessor::modsForTarget (int t)
{
    juce::Array<ModSlot> r;
    for (auto c : modTree())
        if ((int) c.getProperty ("dst") == t) r.add ({ (int) c.getProperty ("src"), t, (float) c.getProperty ("amt"), (bool) c.getProperty ("bi", false) });
    return r;
}

void FmwsProcessor::loadRecipe (const Recipe& rec, const juce::String& name, bool undoable)
{
    auto r = recipeTree();
    if (undoable) recipeUndo.beginNewTransaction ("Load recipe");
    {
        const juce::ScopedValueSetter<bool> svs (loadingRecipe, true);
        setRecipeTree (r, rec.empty() ? defaultRecipe() : rec, name, undoable ? &recipeUndo : nullptr);
    }
    requestRender();
}

bool FmwsProcessor::saveRecipeFile (const juce::File& f)
{
    auto xml = recipeToLegacyXml (treeToRecipe (recipeTree()), recipeName());
    f.getParentDirectory().createDirectory();
    if (! xml->writeTo (f)) return false;
    apvts.state.setProperty ("recipeFile", f.getFullPathName(), nullptr);
    ++libraryVersion;
    return true;
}

bool FmwsProcessor::loadRecipeFile (const juce::File& f)
{
    auto xml = juce::XmlDocument::parse (f);
    Recipe rec; juce::String name;
    if (xml == nullptr || ! legacyXmlToRecipe (*xml, rec, name)) return false;
    loadRecipe (rec, name.isNotEmpty() ? name : f.getFileNameWithoutExtension());
    apvts.state.setProperty ("recipeFile", f.getFullPathName(), nullptr);
    return true;
}

void FmwsProcessor::recipeFileRenamed (const juce::File& from, const juce::File& to)
{
    if (from != currentRecipeFile()) return;
    recipeUndo.beginNewTransaction ("Rename");
    recipeTree().setProperty (ids::name, to.getFileNameWithoutExtension(), &recipeUndo);
    apvts.state.setProperty ("recipeFile", to.getFullPathName(), nullptr);
}

juce::File FmwsProcessor::userFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
               .getChildFile ("SoundKiller").getChildFile ("FM WT Studio");
}

juce::File FmwsProcessor::exportWavetable (juce::File target)
{
    auto bank = exportBank();
    if (bank == nullptr) return {};
    const auto wav = makeSerumWav (bank->raw.data(), bank->numFrames, exportOptions);
    if (target == juce::File())
    {
        auto base = juce::File::createLegalFileName ("FMWS " + recipeName());
        target = wavetableFolder().getChildFile (base + ".wav");
        // same name + same content -> reuse; otherwise number it so Serum never gets a stale file
        int n = 2;
        while (target.existsAsFile())
        {
            juce::MemoryBlock existing; target.loadFileAsData (existing);
            if (existing == wav) return target;
            target = wavetableFolder().getChildFile (base + " " + juce::String (n++) + ".wav");
        }
    }
    target.getParentDirectory().createDirectory();
    return target.replaceWithData (wav.getData(), wav.getSize()) ? target : juce::File();
}

void FmwsProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("stateVersion", 1, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void FmwsProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            if (auto r = recipeTree(); r.getNumChildren() == 0) setRecipeTree (r, defaultRecipe(), "Untitled", nullptr);
            recipeUndo.clearUndoHistory();
            attachRecipeListener();
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FmwsProcessor(); }
