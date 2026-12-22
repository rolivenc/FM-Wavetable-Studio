#pragma once

#include "PluginProcessor.h"
#include "ui/LookAndFeel.h"
#include "ui/OscEditor.h"
#include "ui/RecipeBrowser.h"

class FmwsEditor : public juce::AudioProcessorEditor,
                   public juce::DragAndDropContainer,
                   private juce::Timer
{
public:
    explicit FmwsEditor (FmwsProcessor&);
    ~FmwsEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    static constexpr int baseW = 760, baseH = 432, keysH = 54;
    void setKeysVisible (bool);

    // dim the UI and light up what can be modulated while a mod source is dragged
    void dragOperationStarted (const juce::DragAndDropTarget::SourceDetails&) override;
    void dragOperationEnded (const juce::DragAndDropTarget::SourceDetails&) override;

private:
    class Content;
    void timerCallback() override;
    float scale() const;
    void applyLayout (bool keysVisible, double uiScale);

    FmwsProcessor& proc;
    fmws::FmwsLookAndFeel lnf;
    std::unique_ptr<Content> content;
    juce::TooltipWindow tooltips { this, 2500 }; // hints appear after hovering ~2.5 s

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FmwsEditor)
};
