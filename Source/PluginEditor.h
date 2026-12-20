#pragma once

#include "PluginProcessor.h"
#include "ui/LookAndFeel.h"
#include "ui/OscEditor.h"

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

    static constexpr int baseW = 820, baseH = 488, keysH = 54;
    void setKeysVisible (bool);

private:
    class Content;
    void timerCallback() override;
    float scale() const;

    FmwsProcessor& proc;
    fmws::FmwsLookAndFeel lnf;
    std::unique_ptr<Content> content;
    juce::TooltipWindow tooltips { this, 700 };
    bool keysVisible = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FmwsEditor)
};
