#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "dsp/WavetableSynth.h"
#include "TableRenderer.h"
#include "RecipeModel.h"
#include "WavExport.h"

class FmwsProcessor : public juce::AudioProcessor,
                      private juce::ValueTree::Listener
{
public:
    FmwsProcessor();
    ~FmwsProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- used by the editor ----
    juce::AudioProcessorValueTreeState apvts;
    juce::UndoManager recipeUndo;
    juce::MidiKeyboardState keyboardState;

    juce::ValueTree recipeTree() { return apvts.state.getOrCreateChildWithName (fmws::ids::Recipe, nullptr); }
    juce::ValueTree modTree()    { return apvts.state.getOrCreateChildWithName ("Mods", nullptr); }

    // ---- modulation routing (drag a source onto a knob) ----
    void addMod (int source, int target, float amount = 0.5f);
    void setModAmount (int source, int target, float amount);
    void removeMod (int source, int target);
    void setModBipolar (int source, int target, bool bipolar);
    juce::Array<fmws::ModSlot> modsForTarget (int target);
    float getModWheel() const noexcept { return modWheel.load(); }
    void setModWheel (float v) noexcept { modWheel = juce::jlimit (0.0f, 1.0f, v); }
    const fmws::WavetableSynth& getSynth() const noexcept { return synth; }
    fmws::TableRenderer::BankPtr currentBank() const;
    bool isRendering() const noexcept { return renderer.isBusy(); }
    std::atomic<uint64_t> bankCounter { 0 }; // bumps every time a new table is ready

    juce::String recipeName() { return recipeTree().getProperty (fmws::ids::name, "Untitled").toString(); }
    void loadRecipe (const fmws::Recipe&, const juce::String& name, bool undoable = true);

    bool saveRecipeFile (const juce::File&);
    bool loadRecipeFile (const juce::File&);
    void recipeFileRenamed (const juce::File& from, const juce::File& to); // follows a rename without reloading (unsaved edits stay)
    juce::File currentRecipeFile() const { return juce::File (apvts.state.getProperty ("recipeFile").toString()); }
    std::atomic<int> libraryVersion { 0 }; // bumps when a recipe is saved, so the browser rescans
    juce::File exportWavetable (juce::File target = {}); // empty target -> auto-named file in the Wavetables folder

    // Anti-aliasing of the rendered table (saved with the session). 1 = the original app's output.
    static constexpr int kAntiAliasChoices[] = { 1, 4, 16, 64 };
    static const char* antiAliasName (int oversample);
    int getAntiAlias() const;
    void setAntiAlias (int oversample);

    fmws::ExportOptions exportOptions;

    static juce::File userFolder();
    static juce::File wavetableFolder()  { return userFolder().getChildFile ("Wavetables"); }
    static juce::File recipeFolder()     { return userFolder().getChildFile ("Recipes"); }
    static juce::File favoritesFile()    { return userFolder().getChildFile ("favorites.txt"); }
    static juce::File legacyRecipeFolder() { return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Serum Wavetable Recipes"); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void requestRender();
    fmws::TableRenderer::BankPtr exportBank(); // the current recipe at full quality, rendering it now if needed
    // recipe properties that don't touch the sound never re-render the table
    static bool affectsTable (const juce::Identifier& id) { return id != fmws::ids::name && id != fmws::ids::linkFm && id != fmws::ids::linkOut; }
    void treeChanged (juce::ValueTree& t) { if (t == listenedMods || t.getParent() == listenedMods) syncMods(); else requestRender(); }
    void valueTreePropertyChanged (juce::ValueTree& t, const juce::Identifier& id) override { if (affectsTable (id)) treeChanged (t); }
    void valueTreeChildAdded (juce::ValueTree& p, juce::ValueTree&) override { treeChanged (p); }
    void valueTreeChildRemoved (juce::ValueTree& p, juce::ValueTree&, int) override { treeChanged (p); }
    void valueTreeChildOrderChanged (juce::ValueTree& p, int, int) override { treeChanged (p); }
    void syncMods();
    juce::ValueTree listenedMods;
    struct AtomicSlot { std::atomic<int> source { -1 }, target { -1 }; std::atomic<float> amount { 0.0f }; std::atomic<bool> bipolar { false }; };
    std::array<AtomicSlot, fmws::kMaxModSlots> modSlots;
    std::atomic<float> modWheel { 0.0f };

    fmws::TableRenderer renderer;
    fmws::WavetableSynth synth;

    void attachRecipeListener();
    juce::ValueTree listenedRecipe;

    juce::SpinLock bankLock;
    fmws::TableRenderer::BankPtr publishedBank, audioBank;

    bool loadingRecipe = false; // several tree edits, one render at the end

    std::atomic<float>* raw (const char* id) const { return apvts.getRawParameterValue (id); }
    std::atomic<float> *const pPosition = raw ("position"), *const pLevel = raw ("level"), *const pTranspose = raw ("transpose"),
                       *const pAttack = raw ("attack"), *const pDecay = raw ("decay"), *const pSustain = raw ("sustain"), *const pRelease = raw ("release"),
                       *const pE2A = raw ("env2a"), *const pE2D = raw ("env2d"), *const pE2S = raw ("env2s"), *const pE2R = raw ("env2r"),
                       *const pLfoRate = raw ("lforate"), *const pLfoSync = raw ("lfosync"), *const pLfoDiv = raw ("lfodiv"),
                       *const pLfoShape = raw ("lfoshape"), *const pLfoRetrig = raw ("lforetrig");

    static constexpr int kNumDivs = 9;
    static const char* divName (int i);
    static double divBeats (int i);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FmwsProcessor)
};
