#pragma once

#include "Mod.h"
#include "../dsp/WavetableBank.h"
#include "../RecipeModel.h"

namespace fmws
{
// --------------------------------------------------------------------------
// Wave display: 2D / 3D like Serum. Drag on the display or the frame bar to scan;
// drop a mod source on it to modulate WT POS.
// --------------------------------------------------------------------------
class WavetableView : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient
{
public:
    std::function<void (float)> onPositionDrag;   // 0..1
    std::function<void()> onDragStart, onDragEnd;
    std::function<void (int src)> onModDropped;

    WavetableView()
    {
        // the background and the 3D stack of frames only change with the table, so they are cached as an
        // image; playing a note or moving the position only redraws the highlighted frame on top
        back.owner = this;
        back.setBufferedToImage (true);
        back.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (back);
        front.owner = this;
        front.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (front);

        addAndMakeVisible (modeBtn);
        modeBtn.setClickingTogglesState (true);
        modeBtn.setToggleState (true, juce::dontSendNotification);
        modeBtn.onClick = [this] { modeBtn.setButtonText (is3D() ? "3D" : "2D"); back.repaint(); repaint(); };
        modeBtn.getProperties().set ("lit", (int) theme::wave.getARGB());
    }

    void setBank (std::shared_ptr<const WavetableBank> b) { bank = std::move (b); back.repaint(); repaint(); }
    void setPosition (float p) { if (std::abs (p - position) > 1e-5f) { position = p; repaint(); } }
    void setLive (float p) { if (std::abs (p - live) > 1e-4f) { live = p; repaint(); } }
    void setModRange (float lo, float hi) { if (lo != modLo || hi != modHi) { modLo = lo; modHi = hi; repaint(); } }
    void setBusy (bool b) { if (b != busy) { busy = b; repaint(); } }

    void resized() override
    {
        back.setBounds (getLocalBounds());
        front.setBounds (getLocalBounds());
        modeBtn.setBounds (getWidth() - barW - 38, 6, 30, 18);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        auto bar = r.removeFromRight ((float) barW);
        paintFrameBar (g, bar);
        if (bank == nullptr) return;
        const int cur = currentFrame();
        g.setFont (theme::thin (13.0f));
        g.setColour (theme::textDim.brighter (0.2f));
        g.drawText (juce::String (cur + 1) + " / " + juce::String (bank->numFrames), r.reduced (9, 5), juce::Justification::topLeft);
        if (busy) { g.setColour (theme::green); g.drawText ("rendering", r.reduced (9, 5), juce::Justification::bottomLeft); }
        if (dropHover)
        {
            g.setColour (theme::modColour (dropSource).withAlpha (0.25f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
            g.setColour (juce::Colours::white); g.setFont (theme::label (14.0f));
            g.drawText (juce::String (modSourceName (dropSource)) + "  ->  WT POS", getLocalBounds(), juce::Justification::centred);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        onBar = e.x >= getWidth() - barW;
        startPos = position;
        if (onDragStart) onDragStart();
        if (onBar) mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        float p;
        if (onBar) p = 1.0f - juce::jlimit (0.0f, 1.0f, (e.position.y - 8.0f) / (float) (getHeight() - 16));
        else p = juce::jlimit (0.0f, 1.0f, startPos - (float) e.getDistanceFromDragStartY() * (e.mods.isShiftDown() ? 0.0006f : 0.005f));
        if (onPositionDrag) onPositionDrag (p);
    }
    void mouseUp (const juce::MouseEvent&) override { if (onDragEnd) onDragEnd(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (onDragStart) onDragStart();
        if (onPositionDrag) onPositionDrag (juce::jlimit (0.0f, 1.0f, position + w.deltaY * 0.04f));
        if (onDragEnd) onDragEnd();
    }

    bool isInterestedInDragSource (const SourceDetails& d) override { return parseModDrag (d.description) >= 0; }
    void itemDragEnter (const SourceDetails& d) override { dropHover = true; dropSource = parseModDrag (d.description); repaint(); }
    void itemDragExit (const SourceDetails&) override { dropHover = false; repaint(); }
    void itemDropped (const SourceDetails& d) override { dropHover = false; if (onModDropped) onModDropped (parseModDrag (d.description)); repaint(); }

    static constexpr int barW = 16;

private:
    // cached layer: background gradient + every 5th frame of the 3D stack
    struct BackLayer : public juce::Component
    {
        WavetableView* owner = nullptr;
        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setGradientFill (juce::ColourGradient (theme::dispTop, 0, 0, theme::dispBottom, 0, r.getBottom(), false));
            g.fillRoundedRectangle (r, 4.0f);
            auto& o = *owner;
            if (o.bank == nullptr) return;
            const auto area = o.waveArea();
            if (! o.is3D())
            {
                g.setColour (juce::Colours::white.withAlpha (0.07f));
                g.drawHorizontalLine ((int) area.getCentreY(), area.getX(), area.getRight());
                return;
            }
            const int nf = o.bank->numFrames;
            for (int f = nf - 1; f >= 0; f -= 5)
            {
                const float t = (float) f / (float) juce::jmax (1, nf - 1);
                g.setColour (theme::wave.withAlpha (0.07f + 0.10f * (1.0f - t)));
                g.strokePath (o.framePath (f, o.slab (area, t), 160), juce::PathStrokeType (1.0f));
            }
        }
    };

    // the highlighted frame, under the 2D/3D button
    struct FrontLayer : public juce::Component
    {
        WavetableView* owner = nullptr;
        void paint (juce::Graphics& g) override
        {
            auto& o = *owner;
            if (o.bank == nullptr) return;
            const int cur = o.currentFrame();
            const auto area = o.waveArea();
            if (o.is3D())
            {
                auto p = o.framePath (cur, o.slab (area, (float) cur / (float) juce::jmax (1, o.bank->numFrames - 1)), 400);
                g.setColour (theme::waveBlue.withAlpha (0.35f)); g.strokePath (p, juce::PathStrokeType (4.0f));
                g.setColour (theme::wave);                       g.strokePath (p, juce::PathStrokeType (1.5f));
            }
            else
            {
                auto p = o.framePath (cur, area, 800);
                juce::Path fill (p);
                fill.lineTo (area.getRight(), area.getCentreY()); fill.lineTo (area.getX(), area.getCentreY()); fill.closeSubPath();
                g.setColour (theme::waveBlue.withAlpha (0.28f)); g.fillPath (fill);
                g.setColour (theme::wave); g.strokePath (p, juce::PathStrokeType (1.5f));
            }
        }
    };

    int currentFrame() const
    {
        const int nf = bank->numFrames;
        return juce::jlimit (0, nf - 1, (int) std::lround ((live >= 0 ? live : position) * (nf - 1)));
    }

    bool is3D() const { return modeBtn.getToggleState(); }

    juce::Rectangle<float> waveArea() const
    {
        auto r = getLocalBounds().toFloat();
        r.removeFromRight ((float) barW);
        auto area = r.reduced (14.0f, 14.0f);
        return is3D() ? area.withTrimmedTop (area.getHeight() * 0.38f).withTrimmedRight (area.getWidth() * 0.16f) : area;
    }

    // frame t (0..1) of the 3D stack, shifted up and right from the front slab
    juce::Rectangle<float> slab (juce::Rectangle<float> frontSlab, float t) const
    {
        auto full = getLocalBounds().toFloat().withTrimmedRight ((float) barW).reduced (14.0f, 14.0f);
        return frontSlab.translated (full.getWidth() * 0.16f * t, -full.getHeight() * 0.38f * t);
    }

    void paintFrameBar (juce::Graphics& g, juce::Rectangle<float> bar)
    {
        g.setColour (juce::Colours::black.withAlpha (0.25f)); g.fillRect (bar);
        auto track = bar.reduced (5.0f, 8.0f);
        auto yOf = [&] (float v) { return track.getBottom() - v * track.getHeight(); };
        g.setColour (juce::Colour (0xff3a454b)); g.fillRoundedRectangle (track, 2.0f);           // grey when empty
        g.setColour (theme::teal);                                                               // fills teal as you go up
        g.fillRoundedRectangle (track.withTop (yOf (position)), 2.0f);
        if (modHi > modLo + 1e-4f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.22f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (track.getX() - 2, yOf (modHi), track.getRight() + 2, yOf (modLo)));
        }
        g.setColour (juce::Colours::white);
        g.fillRoundedRectangle (juce::Rectangle<float> (track.getWidth() + 4, 2.5f).withCentre ({ track.getCentreX(), yOf (position) }), 1.0f);
        if (live >= 0)
            g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ track.getCentreX(), yOf (live) }));
    }

    juce::Path framePath (int frame, juce::Rectangle<float> a, int points) const
    {
        juce::Path p;
        p.preallocateSpace (3 * (points + 1));
        const float* d = bank->raw.data() + (size_t) frame * kFrameSize;
        const float scale = (bank->peak > 1.0f ? 1.0f / bank->peak : 1.0f) * a.getHeight() * 0.46f;
        for (int i = 0; i <= points; ++i)
        {
            const int idx = juce::jmin (kFrameSize - 1, i * kFrameSize / points);
            const float x = a.getX() + a.getWidth() * (float) i / (float) points;
            const float y = a.getCentreY() - d[idx] * scale;
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        return p;
    }

    BackLayer back;
    FrontLayer front;
    std::shared_ptr<const WavetableBank> bank;
    juce::TextButton modeBtn { "3D" };
    float position = 0, startPos = 0, live = -1, modLo = 0, modHi = 0;
    bool busy = false, onBar = false, dropHover = false; int dropSource = 0;
};

// --------------------------------------------------------------------------
class FunctionPreview : public juce::Component
{
public:
    std::function<double (double)> fn;
    bool unipolar = false;
    juce::Colour colour = theme::wave;

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::inset); g.fillRoundedRectangle (r, 3.0f);
        if (! fn) return;
        auto a = r.reduced (4.0f, 4.0f);
        juce::Path p;
        const int n = juce::jmax (32, (int) a.getWidth() * 2);
        for (int i = 0; i <= n; ++i)
        {
            const double x = (double) i / n;
            const double y = juce::jlimit (-1.0, 1.0, fn (x));
            const float py = unipolar ? a.getBottom() - (float) y * a.getHeight() : a.getCentreY() - (float) y * a.getHeight() * 0.5f;
            const float px = a.getX() + (float) x * a.getWidth();
            if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
        }
        g.setColour (colour); g.strokePath (p, juce::PathStrokeType (1.3f));
    }
};

// --------------------------------------------------------------------------
// Oscillator stack: narrow rows, top modulates the one below
// --------------------------------------------------------------------------
class OscStackView : public juce::Component, private juce::ValueTree::Listener
{
public:
    std::function<void (int)> onSelect;
    std::function<void (int, int)> onMove;
    std::function<void (int)> onToggleMute;
    std::function<void (int)> onContextMenu;

    explicit OscStackView (juce::ValueTree r) { setRecipe (r); }
    ~OscStackView() override { recipe.removeListener (this); }

    void setRecipe (juce::ValueTree r) { recipe.removeListener (this); recipe = r; recipe.addListener (this); updateSize(); }
    void setSelected (int i) { selected = i; repaint(); }
    static constexpr int rowH = 24;

    void updateSize() { setSize (getWidth(), juce::jmax (rowH, recipe.getNumChildren() * rowH)); repaint(); }

    void paint (juce::Graphics& g) override
    {
        const int n = recipe.getNumChildren();
        for (int i = 0; i < n; ++i)
        {
            const auto o = treeToOsc (recipe.getChild (i));
            auto row = juce::Rectangle<int> (0, i * rowH, getWidth(), rowH).toFloat();
            const bool sel = i == selected;
            g.setColour (sel ? juce::Colour (0xff2f4a57) : (i % 2 ? theme::panel : theme::panel.brighter (0.03f)));
            g.fillRect (row.reduced (0, 0.5f));
            if (sel) { g.setColour (theme::wave); g.fillRect (row.getX(), row.getY() + 1, 2.0f, row.getHeight() - 2); }
            if (i == dragFrom && dragTo >= 0) { g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillRect (row); continue; }

            auto a = row.reduced (6, 0);
            g.setFont (theme::thin (12.5f)); g.setColour (theme::textDim);
            g.drawText (juce::String (i + 1), a.removeFromLeft (14), juce::Justification::centredLeft);

            // routing glyphs: FM (green arrow down) and OUT (blue arrow right), dimmed when off
            auto glyphs = a.removeFromRight (24);
            const bool fmOn = o.fmStart + o.fmEnd > 0 && i < n - 1, outOn = o.outStart + o.outEnd > 0 && ! o.mute;
            drawArrow (g, glyphs.removeFromLeft (12).reduced (2, 6), true, fmOn ? theme::fm : theme::textDim.withAlpha (0.25f));
            drawArrow (g, glyphs.reduced (2, 6), false, outOn ? theme::out : theme::textDim.withAlpha (0.25f));

            if (o.power > 0)
            {
                g.setFont (theme::label (10.5f)); g.setColour (theme::green);
                g.drawText (powerName (o.power), a.removeFromRight (30), juce::Justification::centredRight);
            }
            g.setFont (sel ? theme::medium (13.5f) : theme::regular (13.5f));
            g.setColour (o.mute ? theme::textDim.withAlpha (0.5f) : (sel ? juce::Colours::white : theme::text));
            juce::String t = shapeName (o.shape);
            if (o.harmonic > 0) t << " x" << (o.harmonic + 1);
            g.drawText (t, a.reduced (2, 0), juce::Justification::centredLeft, true);
        }
        if (dragTo >= 0)
        {
            if (dragTo != dragFrom)
            {
                g.setColour (theme::wave);
                g.fillRect (2, (dragTo > dragFrom ? dragTo + 1 : dragTo) * rowH - 1, getWidth() - 4, 2);
            }
            // the row being dragged follows the mouse
            const auto o = treeToOsc (recipe.getChild (dragFrom));
            auto ghost = juce::Rectangle<float> (0, (float) dragY - rowH * 0.5f, (float) getWidth(), (float) rowH).reduced (1);
            g.setColour (juce::Colour (0xee2f4a57)); g.fillRoundedRectangle (ghost, 3.0f);
            g.setColour (theme::wave); g.drawRoundedRectangle (ghost, 3.0f, 1.0f);
            g.setFont (theme::regular (13.0f)); g.setColour (juce::Colours::white);
            g.drawText (juce::String (dragFrom + 1) + "   " + shapeName (o.shape) + (o.power > 0 ? juce::String ("  ") + powerName (o.power) : juce::String()),
                        ghost.reduced (8, 0), juce::Justification::centredLeft);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = e.y / rowH;
        if (i < 0 || i >= recipe.getNumChildren()) return;
        if (e.mods.isPopupMenu()) { if (onSelect) onSelect (i); if (onContextMenu) onContextMenu (i); return; }
        if (e.x > getWidth() - 14) { if (onToggleMute) onToggleMute (i); return; }
        dragFrom = i; dragTo = -1;
        if (onSelect) onSelect (i);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragFrom < 0 || e.getDistanceFromDragStart() < 4) return;
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        dragY = juce::jlimit (0, getHeight(), e.y);
        dragTo = juce::jlimit (0, recipe.getNumChildren() - 1, dragY / rowH);
        if (auto* vp = findParentComponentOfClass<juce::Viewport>()) vp->autoScroll (e.getEventRelativeTo (vp).x, e.getEventRelativeTo (vp).y, 16, 6);
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragFrom >= 0 && dragTo >= 0 && dragTo != dragFrom && onMove) onMove (dragFrom, dragTo);
        dragFrom = dragTo = -1; setMouseCursor (juce::MouseCursor::NormalCursor); repaint();
    }

private:
    int dragY = 0;
    static void drawArrow (juce::Graphics& g, juce::Rectangle<float> r, bool down, juce::Colour c)
    {
        juce::Path p;
        if (down) p.addTriangle (r.getX(), r.getY(), r.getRight(), r.getY(), r.getCentreX(), r.getBottom());
        else      p.addTriangle (r.getX(), r.getY(), r.getX(), r.getBottom(), r.getRight(), r.getCentreY());
        g.setColour (c); g.fillPath (p);
    }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { repaint(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { updateSize(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { updateSize(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { repaint(); }

    juce::ValueTree recipe;
    int selected = 0, dragFrom = -1, dragTo = -1;
};

// --------------------------------------------------------------------------
// Drag handle: drag onto a Serum 2 oscillator. Click = save + show file.
// --------------------------------------------------------------------------
class DragToSerum : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<juce::File()> makeFile;
    std::function<void (const juce::File&)> onClick;

    DragToSerum()
    {
        setTooltip ("Drag into Serum, or click to save the WAV");
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (hover ? juce::Colour (0xff2f4a57) : juce::Colour (0xff253740));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (theme::wave.withAlpha (0.6f)); g.drawRoundedRectangle (r, 3.0f, 1.0f);
        auto icon = r.removeFromLeft (r.getHeight()).reduced (r.getHeight() * 0.25f);
        juce::Path w;
        for (int i = 0; i <= 20; ++i)
        {
            const float x = icon.getX() + icon.getWidth() * i / 20.0f;
            const float y = icon.getCentreY() - std::sin (i / 20.0f * juce::MathConstants<float>::twoPi) * icon.getHeight() * 0.42f;
            if (i == 0) w.startNewSubPath (x, y); else w.lineTo (x, y);
        }
        g.setColour (theme::wave); g.strokePath (w, juce::PathStrokeType (1.5f));
        g.setFont (theme::label (12.5f)); g.setColour (theme::text);
        g.drawText (status.isNotEmpty() ? status : "DRAG TO SERUM", r.withTrimmedRight (6), juce::Justification::centredLeft);
    }

    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override { dragging = false; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() < 5 || ! makeFile) return;
        dragging = true;
        auto f = makeFile();
        if (! f.existsAsFile()) { flash ("EXPORT FAILED"); return; }
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this,
            [safe = juce::Component::SafePointer<DragToSerum> (this)] { if (safe) safe->flash ("DROPPED"); });
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() >= 5 || ! makeFile) return;
        auto f = makeFile();
        if (f.existsAsFile()) { flash ("SAVED"); if (onClick) onClick (f); } else flash ("EXPORT FAILED");
    }
    void flash (const juce::String& s)
    {
        status = s; repaint();
        juce::Timer::callAfterDelay (1200, [safe = juce::Component::SafePointer<DragToSerum> (this)] { if (safe) { safe->status = {}; safe->repaint(); } });
    }

private:
    bool hover = false, dragging = false; juce::String status;
};
} // namespace fmws
