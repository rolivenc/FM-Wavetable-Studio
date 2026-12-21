// Renders the editor to a PNG (dev tool for checking layout without a DAW).
#include "PluginProcessor.h"
#include "PluginEditor.h"
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    FmwsProcessor proc;
    proc.prepareToPlay (48000, 512);
    if (argc > 2) proc.loadRecipeFile (juce::File (argv[2]));
    if (argc > 3) { proc.addMod (1, 0, 0.35f); proc.addMod (0, 0, -0.5f); proc.addMod (2, 1, 0.6f); proc.apvts.getParameter ("position")->setValueNotifyingHost (0.4f); }
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    if (juce::SystemStats::getEnvironmentVariable ("FMWS_PLAY", {}).isNotEmpty())
    {
        for (int i = 0; i < 300 && proc.isRendering(); ++i) juce::Thread::sleep (20);
        juce::Thread::sleep (200);
        proc.addMod (0, 0, 0.5f);
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 48, 1.0f), 0);
        for (int b = 0; b < 40; ++b) { buf.clear(); proc.processBlock (buf, midi); midi.clear(); }
    }
    for (int i = 0; i < 300 && proc.isRendering(); ++i) juce::Thread::sleep (20);
    juce::Thread::sleep (300);
    { auto* mm = juce::MessageManager::getInstance(); for (int i = 0; i < 40; ++i) { mm->runDispatchLoopUntil (10); } }
    if (juce::SystemStats::getEnvironmentVariable ("FMWS_SHOW_BROWSER", {}).isNotEmpty())
    {   // the editor isn't on screen, so paint once to request thumbnails, then wait for them
        ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto* mm = juce::MessageManager::getInstance(); for (int i = 0; i < 6; ++i) { juce::Thread::sleep (250); mm->runDispatchLoopUntil (50); }
    }
    auto tip = juce::SystemStats::getEnvironmentVariable ("FMWS_TIP", {});
    if (tip.isNotEmpty())
    {   // draw one tooltip on its own, at 3x, to check its sizing
        auto& lf = ed->getLookAndFeel();
        auto b = lf.getTooltipBounds (tip, { 10, 10 }, { 0, 0, 800, 600 });
        juce::Image ti (juce::Image::ARGB, b.getWidth() * 3 + 20, b.getHeight() * 3 + 20, true);
        { juce::Graphics g (ti); g.fillAll (juce::Colours::magenta); g.addTransform (juce::AffineTransform::scale (3.0f).translated (10, 10)); lf.drawTooltip (g, tip, b.getWidth(), b.getHeight()); }
        juce::File tf ("/tmp/tip.png"); tf.deleteFile(); juce::FileOutputStream ts (tf); juce::PNGImageFormat().writeImageToStream (ti, ts);
    }
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.5f);
    juce::File out (argc > 1 ? argv[1] : "snapshot.png");
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat().writeImageToStream (img, os);
    return 0;
}
