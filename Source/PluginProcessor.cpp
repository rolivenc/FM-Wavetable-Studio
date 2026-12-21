#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace fmws;

juce::AudioProcessorValueTreeState::ParameterLayout FmwsProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto secs = [] (float v, int) { return v < 1.0f ? String (v * 1000.0f, 0) + " ms" : String (v, 2) + " s"; };
    auto timeRange = [] (float lo, float hi, float def)
    { NormalisableRange<float> r (lo, hi); r.setSkewForCentre (def); return r; };

    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "position", 1 }, "WT Position",
        NormalisableRange<float> (0.0f, 1.0f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (1 + (int) std::lround (v * 255.0f)) + " / 256"; })));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "attack", 1 }, "Attack", timeRange (0.0f, 5.0f, 0.3f), 0.003f,
        AudioParameterFloatAttributes().withStringFromValueFunction (secs)));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "decay", 1 }, "Decay", timeRange (0.001f, 10.0f, 0.6f), 0.5f,
        AudioParameterFloatAttributes().withStringFromValueFunction (secs)));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "sustain", 1 }, "Sustain", NormalisableRange<float> (0.0f, 1.0f), 1.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v * 100.0f, 0) + " %"; })));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Release", timeRange (0.001f, 10.0f, 0.6f), 0.001f, // starts at minimum (0%)
        AudioParameterFloatAttributes().withStringFromValueFunction (secs)));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "level", 1 }, "Level", NormalisableRange<float> (-48.0f, 6.0f), -9.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; })));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "env2a", 1 }, "Env2 Attack", timeRange (0.0f, 10.0f, 0.5f), 0.4f,
        AudioParameterFloatAttributes().withStringFromValueFunction (secs)));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "env2d", 1 }, "Env2 Decay", timeRange (0.001f, 10.0f, 0.8f), 1.5f,
        AudioParameterFloatAttributes().withStringFromValueFunction (secs)));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "env2s", 1 }, "Env2 Sustain", NormalisableRange<float> (0.0f, 1.0f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v * 100.0f, 0) + " %"; })));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "env2r", 1 }, "Env2 Release", timeRange (0.001f, 10.0f, 0.6f), 0.5f,
        AudioParameterFloatAttributes().withStringFromValueFunction (secs)));
    {
        NormalisableRange<float> r (0.01f, 30.0f); r.setSkewForCentre (1.5f);
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "lforate", 1 }, "LFO Rate", r, 1.0f,
            AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, v < 10 ? 2 : 1) + " Hz"; })));
    }
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "lfosync", 1 }, "LFO Sync", true));
    {
        StringArray divs; for (int i = 0; i < kNumDivs; ++i) divs.add (divName (i));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "lfodiv", 1 }, "LFO Division", divs, 5));
        StringArray shapes; for (int i = 0; i < numLfoShapes; ++i) shapes.add (lfoShapeName (i));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "lfoshape", 1 }, "LFO Shape", shapes, 0));
    }
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "lforetrig", 1 }, "LFO Retrig", true));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "transpose", 1 }, "Transpose", -24, 24, 0,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return (v > 0 ? "+" : "") + String (v) + " st"; })));
    return l;
}

FmwsProcessor::FmwsProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "FMWS", createLayout())
{
    pPosition = apvts.getRawParameterValue ("position");
    pAttack   = apvts.getRawParameterValue ("attack");
    pDecay    = apvts.getRawParameterValue ("decay");
    pSustain  = apvts.getRawParameterValue ("sustain");
    pRelease  = apvts.getRawParameterValue ("release");
    pLevel    = apvts.getRawParameterValue ("level");

    pE2A = apvts.getRawParameterValue ("env2a"); pE2D = apvts.getRawParameterValue ("env2d");
    pE2S = apvts.getRawParameterValue ("env2s"); pE2R = apvts.getRawParameterValue ("env2r");
    pLfoRate = apvts.getRawParameterValue ("lforate"); pLfoSync = apvts.getRawParameterValue ("lfosync");
    pLfoDiv = apvts.getRawParameterValue ("lfodiv"); pLfoShape = apvts.getRawParameterValue ("lfoshape");
    pLfoRetrig = apvts.getRawParameterValue ("lforetrig"); pTranspose = apvts.getRawParameterValue ("transpose");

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
    renderer.onBankReady = nullptr;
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

void FmwsProcessor::requestRender() { renderer.request (treeToRecipe (listenedRecipe), getAntiAlias()); }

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
    for (int i = 0; i < kMaxModSlots; ++i)
        p.mods[(size_t) i] = { modSlots[(size_t) i].source.load(), modSlots[(size_t) i].target.load(), modSlots[(size_t) i].amount.load(), modSlots[(size_t) i].bipolar.load() };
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
        modSlots[(size_t) i].source = (int) c.getProperty ("src", -1);
        modSlots[(size_t) i].target = (int) c.getProperty ("dst", -1);
        modSlots[(size_t) i].amount = (float) c.getProperty ("amt", 0.0f);
        modSlots[(size_t) i].bipolar = (bool) c.getProperty ("bi", false);
        ++i;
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
    auto* um = undoable ? &recipeUndo : nullptr;
    if (undoable) recipeUndo.beginNewTransaction ("Load recipe");
    setRecipeTree (r, rec.empty() ? defaultRecipe() : rec, name, um);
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
            if (recipeTree().getNumChildren() == 0) { auto r = recipeTree(); setRecipeTree (r, defaultRecipe(), "Untitled", nullptr); }
            recipeUndo.clearUndoHistory();
            attachRecipeListener();
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FmwsProcessor(); }
