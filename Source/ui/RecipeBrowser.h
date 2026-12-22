// Recipe browser: packs on the left, search + list in the middle, preview on the right.
// Recipes live in Documents/SoundKiller/FM WT Studio/Recipes. Each subfolder is a pack.
#pragma once

#include "Views.h"
#include "../PluginProcessor.h"

namespace fmws
{
// ---------------------------------------------------------------------------
// Scans the Recipes folder. Message-thread only.
// ---------------------------------------------------------------------------
struct RecipeEntry
{
    juce::File file;
    juce::String name, pack;   // pack = subfolder path ("" = loose in Recipes)
    int oscCount = 0;
};

class RecipeLibrary
{
public:
    juce::Array<RecipeEntry> entries;
    juce::StringArray packs;
    juce::StringArray favorites; // full paths

    void rescan()
    {
        entries.clear(); packs.clear();
        auto root = FmwsProcessor::recipeFolder();
        root.createDirectory();
        for (const auto& it : juce::RangedDirectoryIterator (root, true, "*.xml", juce::File::findFiles))
        {
            const auto f = it.getFile();
            RecipeEntry e;
            e.file = f;
            e.pack = f.getParentDirectory() == root ? juce::String() : f.getParentDirectory().getRelativePathFrom (root).replaceCharacter ('\\', '/');
            e.name = f.getFileNameWithoutExtension();
            if (auto xml = juce::XmlDocument::parse (f))
            {
                if (! xml->hasTagName ("WavetableRecipe")) continue;
                e.oscCount = xml->getNumChildElements();
            }
            else continue;
            entries.add (e);
            if (e.pack.isNotEmpty()) packs.addIfNotAlreadyThere (e.pack);
        }
        packs.sortNatural();
        std::sort (entries.begin(), entries.end(), [] (const RecipeEntry& a, const RecipeEntry& b)
        {
            if (a.pack != b.pack) return a.pack.compareNatural (b.pack) < 0;
            return a.name.compareNatural (b.name) < 0;
        });
        favorites.clear();
        favorites.addLines (FmwsProcessor::favoritesFile().loadFileAsString());
        favorites.removeEmptyStrings();
    }

    bool isFavorite (const juce::File& f) const { return favorites.contains (f.getFullPathName()); }
    void toggleFavorite (const juce::File& f)
    {
        if (isFavorite (f)) favorites.removeString (f.getFullPathName()); else favorites.add (f.getFullPathName());
        saveFavorites();
    }
    // a renamed recipe stays a favorite
    void favoriteMoved (const juce::File& from, const juce::File& to)
    {
        if (const int i = favorites.indexOf (from.getFullPathName()); i >= 0) { favorites.set (i, to.getFullPathName()); saveFavorites(); }
    }

private:
    void saveFavorites() const
    {
        FmwsProcessor::favoritesFile().getParentDirectory().createDirectory();
        FmwsProcessor::favoritesFile().replaceWithText (favorites.joinIntoString ("\n"));
    }
};

// ---------------------------------------------------------------------------
// Renders small previews (16 frames) in the background, cached by file + date.
// ---------------------------------------------------------------------------
class ThumbCache : private juce::Thread, private juce::AsyncUpdater
{
public:
    static constexpr int kFrames = 16, kPoints = 256;
    using Thumb = std::vector<float>; // kFrames * kPoints
    std::function<void()> onReady;    // called on the message thread

    ThumbCache() : juce::Thread ("FMWS thumbs") {}
    ~ThumbCache() override { stopThread (2000); cancelPendingUpdate(); }

    std::shared_ptr<const Thumb> get (const juce::File& f)
    {
        const auto key = keyOf (f);
        const juce::ScopedLock sl (lock);
        auto it = cache.find (key);
        if (it != cache.end()) return it->second;
        if (! queue.contains (f.getFullPathName())) { queue.add (f.getFullPathName()); startThread (juce::Thread::Priority::normal); notify(); } // started by the first request
        return nullptr;
    }

private:
    static juce::String keyOf (const juce::File& f) { return f.getFullPathName() + "|" + juce::String (f.getLastModificationTime().toMilliseconds()); }

    void handleAsyncUpdate() override { if (onReady) onReady(); }

    void run() override
    {
        while (! threadShouldExit())
        {
            juce::String path;
            { const juce::ScopedLock sl (lock); if (! queue.isEmpty()) { path = queue[0]; queue.remove (0); } }
            if (path.isEmpty()) { wait (-1); continue; }

            juce::File f (path);
            auto thumb = std::make_shared<Thumb> ((size_t) kFrames * kPoints, 0.0f);
            if (auto xml = juce::XmlDocument::parse (f))
            {
                Recipe r; juce::String n;
                if (legacyXmlToRecipe (*xml, r, n))
                {
                    std::vector<float> table ((size_t) kFrames * kFrameSize);
                    renderTable (r, table.data(), [this] { return threadShouldExit(); }, kFrames);
                    float peak = 1e-6f; for (auto v : table) peak = std::max (peak, std::abs (v));
                    for (int fr = 0; fr < kFrames; ++fr)
                        for (int i = 0; i < kPoints; ++i)
                            (*thumb)[(size_t) (fr * kPoints + i)] = table[(size_t) fr * kFrameSize + (size_t) (i * kFrameSize / kPoints)] / peak;
                }
            }
            { const juce::ScopedLock sl (lock); cache[keyOf (f)] = thumb; }
            triggerAsyncUpdate(); // cancelled in the destructor, so it can't fire after the browser is gone
        }
    }

    juce::CriticalSection lock;
    std::map<juce::String, std::shared_ptr<const Thumb>> cache;
    juce::StringArray queue;
};

inline void drawThumb (juce::Graphics& g, juce::Rectangle<float> r, const ThumbCache::Thumb* t, bool big)
{
    if (t == nullptr) return;
    const int nf = ThumbCache::kFrames, np = ThumbCache::kPoints;
    const float dx = r.getWidth() * 0.16f, dy = r.getHeight() * 0.36f;
    auto front = r.withTrimmedTop (dy).withTrimmedRight (dx);
    for (int fr = nf - 1; fr >= 0; --fr)
    {
        const float k = (float) fr / (nf - 1);
        auto a = front.translated (dx * k, -dy * k);
        const int step = big ? 1 : 2;
        const auto p = theme::polyline ((np - 1) / step, [&] (int n)
        {
            const int i = n * step;
            return juce::Point<float> (a.getX() + a.getWidth() * (float) i / (np - 1), a.getCentreY() - (*t)[(size_t) (fr * np + i)] * a.getHeight() * 0.46f);
        });
        const bool first = fr == 0;
        g.setColour (first ? theme::wave : theme::wave.withAlpha (0.10f + 0.12f * (1.0f - k)));
        g.strokePath (p, juce::PathStrokeType (first ? (big ? 1.5f : 1.1f) : 1.0f));
    }
}

// ---------------------------------------------------------------------------
class RecipeBrowser : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    std::function<void()> onLoaded;

    explicit RecipeBrowser (FmwsProcessor& p) : proc (p)
    {
        search.setTextToShowWhenEmpty ("Search recipes", theme::textDim);
        search.setFont (theme::regular (14.0f));
        theme::styleEditor (search);
        search.setIndents (8, 5);
        search.onTextChange = [this] { refilter(); };
        search.onEscapeKey = [this] { close(); };
        search.onReturnKey = [this] { if (! visible.isEmpty()) loadRow (juce::jmax (0, list.getSelectedRow()), true); };
        addAndMakeVisible (search);

        list.setModel (this);
        list.setRowHeight (26);
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        list.setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
        list.getViewport()->setScrollBarThickness (6);
        addAndMakeVisible (list);

        auto btn = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> fn)
        { b.setTooltip (tip); b.onClick = std::move (fn); addAndMakeVisible (b); };
        btn (closeBtn, {}, [this] { close(); });
        btn (folderBtn, "Each subfolder is a pack", [] { FmwsProcessor::recipeFolder().createDirectory(); FmwsProcessor::recipeFolder().startAsProcess(); });
        btn (importBtn, "Import recipes from the original app", [this] { importOld(); });
        btn (refreshBtn, {}, [this] { rescan(); });

        thumbs.onReady = [this] { list.repaint(); repaint (previewArea); };
    }

    void open()
    {
        rescan();
        setVisible (true); toFront (true);
        selectFile (proc.currentRecipeFile());
        search.grabKeyboardFocus();
    }
    void close() { setVisible (false); }
    void visibilityChanged() override { if (isVisible()) startTimerHz (4); else stopTimer(); } // watches for newly saved recipes

    // header arrows: step through the current list without opening the browser
    void step (int d)
    {
        if (lib.entries.isEmpty()) rescan();
        if (visible.isEmpty()) refilter();
        if (visible.isEmpty()) return;
        int cur = -1;
        const auto curFile = proc.currentRecipeFile();
        for (int i = 0; i < visible.size(); ++i) if (lib.entries[visible[i]].file == curFile) cur = i;
        const int next = cur < 0 ? (d > 0 ? 0 : visible.size() - 1) : (cur + d + visible.size()) % visible.size();
        loadRow (next, false);
        list.selectRow (next);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::bg.withAlpha (0.97f));
        theme::panelBox (g, packArea.toFloat());
        theme::sectionTitle (g, packArea.toFloat().reduced (6, 4).removeFromTop (16), "PACKS");
        theme::panelBox (g, listArea.toFloat());
        theme::panelBox (g, previewArea.toFloat());

        // pack list
        int y = packArea.getY() + 26;
        if (g.clipRegionIntersects (packArea)) // counting recipes is the slow part, so skip it when only the preview repaints
            for (int i = 0; i < packNames.size(); ++i)
            {
                auto row = juce::Rectangle<int> (packArea.getX() + 4, y, packArea.getWidth() - 8, 24);
                const bool sel = i == selectedPack;
                if (sel) { g.setColour (theme::selection); g.fillRoundedRectangle (row.toFloat(), 3.0f); }
                g.setColour (sel ? juce::Colours::white : theme::text.withAlpha (0.85f));
                g.setFont (i < 2 ? theme::label (13.0f) : theme::regular (13.5f));
                g.drawText (packNames[i], row.reduced (8, 0), juce::Justification::centredLeft, true);
                g.setFont (theme::thin (12.0f)); g.setColour (theme::textDim);
                g.drawText (juce::String (packCount (i)), row.reduced (8, 0), juce::Justification::centredRight);
                y += 26;
            }

        // preview
        auto pv = previewArea.toFloat().reduced (12, 10);
        const int sel = list.getSelectedRow();
        if (sel >= 0 && sel < visible.size())
        {
            const auto& e = lib.entries.getReference (visible[sel]);
            g.setColour (theme::text); g.setFont (theme::label (17.0f));
            g.drawFittedText (e.name, pv.removeFromTop (22).toNearestInt(), juce::Justification::centredLeft, 1);
            g.setColour (theme::textDim); g.setFont (theme::thin (13.5f));
            g.drawText ((e.pack.isEmpty() ? juce::String ("User") : e.pack) + juce::String::fromUTF8 ("  \xc2\xb7  ") + juce::String (e.oscCount) + " osc", pv.removeFromTop (18), juce::Justification::centredLeft);
            pv.removeFromTop (8);
            auto box = pv.removeFromTop (pv.getWidth() * 0.62f);
            g.setGradientFill (juce::ColourGradient (theme::dispTop, 0, box.getY(), theme::dispBottom, 0, box.getBottom(), false));
            g.fillRoundedRectangle (box, 4.0f);
            auto t = thumbs.get (e.file);
            drawThumb (g, box.reduced (10, 10), t.get(), true);
            pv.removeFromTop (10);
            g.setColour (theme::textDim); g.setFont (theme::thin (13.0f));
            g.drawFittedText (juce::String::fromUTF8 ("Click to audition  \xc2\xb7  double-click to load and close\nRight-click for rename, duplicate, delete"),
                              pv.removeFromTop (36).toNearestInt(), juce::Justification::topLeft, 2);
        }
        else
        {
            g.setColour (theme::textDim); g.setFont (theme::thin (14.0f));
            g.drawFittedText (lib.entries.isEmpty() ? "No recipes yet.\nSave one with SAVE, or import your old ones."
                                                    : "Select a recipe to preview it.", pv.toNearestInt(), juce::Justification::centred, 3);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        packArea = r.removeFromLeft (170);
        r.removeFromLeft (8);
        previewArea = r.removeFromRight (230);
        r.removeFromRight (8);
        listArea = r;

        auto top = listArea.reduced (8, 8).removeFromTop (26);
        closeBtn.setBounds (top.removeFromRight (60));
        top.removeFromRight (6);
        search.setBounds (top);
        list.setBounds (listArea.reduced (6, 8).withTrimmedTop (32));

        auto pb = packArea.reduced (6, 6).removeFromBottom (24);
        const int w = (pb.getWidth() - 8) / 3;
        folderBtn.setBounds (pb.removeFromLeft (w)); pb.removeFromLeft (4);
        importBtn.setBounds (pb.removeFromLeft (w)); pb.removeFromLeft (4);
        refreshBtn.setBounds (pb);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! packArea.contains (e.getPosition())) return;
        const int i = (e.y - (packArea.getY() + 26)) / 26;
        if (i >= 0 && i < packNames.size()) { selectedPack = i; refilter(); repaint(); }
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { close(); return true; }
        return false;
    }

private:
    // ---- ListBoxModel ----
    int getNumRows() override { return visible.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= visible.size()) return;
        const auto& e = lib.entries.getReference (visible[row]);
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (2, 1);
        if (selected) { g.setColour (theme::selection); g.fillRoundedRectangle (r, 3.0f); }
        else if (row % 2) { g.setColour (juce::Colours::white.withAlpha (0.02f)); g.fillRect (r); }

        // favourite star
        auto star = r.removeFromLeft (24);
        juce::Path s; s.addStar (star.getCentre(), 5, 3.0f, 7.0f, 0.0f);
        const bool fav = lib.isFavorite (e.file);
        g.setColour (fav ? theme::amber : theme::textDim.withAlpha (0.35f));
        if (fav) g.fillPath (s); else g.strokePath (s, juce::PathStrokeType (1.0f));

        // tiny thumbnail
        auto th = r.removeFromLeft (54).reduced (2, 3);
        g.setColour (theme::dispTop); g.fillRoundedRectangle (th, 2.0f);
        auto t = thumbs.get (e.file);
        if (t) drawThumb (g, th.reduced (2, 1), t.get(), false);
        r.removeFromLeft (8);

        const bool isCurrent = e.file == proc.currentRecipeFile();
        g.setFont (isCurrent ? theme::medium (14.0f) : theme::regular (14.0f));
        g.setColour (selected || isCurrent ? juce::Colours::white : theme::text);
        g.drawText (e.name, r.withTrimmedRight (110), juce::Justification::centredLeft, true);
        g.setFont (theme::thin (13.0f)); g.setColour (theme::textDim);
        g.drawText (e.pack.isEmpty() ? juce::String ("User") : e.pack, r.removeFromRight (106), juce::Justification::centredRight, true);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (row < 0 || row >= visible.size()) return;
        if (e.mods.isPopupMenu()) { itemMenu (row); return; }
        if (e.x < 26) { lib.toggleFavorite (lib.entries[visible[row]].file); if (selectedPack == 1) refilter(); list.repaint(); return; }
        loadRow (row, false);
    }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { loadRow (row, true); }
    void selectedRowsChanged (int) override { repaint (previewArea); }
    void returnKeyPressed (int row) override { loadRow (row, true); }
    void deleteKeyPressed (int row) override { deleteRow (row); }

    // ---- actions ----
    void loadRow (int row, bool closeAfter)
    {
        if (row < 0 || row >= visible.size()) return;
        const auto f = lib.entries[visible[row]].file;
        if (proc.loadRecipeFile (f)) { if (onLoaded) onLoaded(); }
        list.repaint();
        repaint (previewArea);
        if (closeAfter) close();
    }

    void itemMenu (int row)
    {
        const auto e = lib.entries[visible[row]];
        juce::PopupMenu m;
        m.addSectionHeader (e.name);
        m.addItem ("Load", [this, row] { loadRow (row, true); });
        m.addItem (lib.isFavorite (e.file) ? "Remove from favorites" : "Add to favorites", [this, e] { lib.toggleFavorite (e.file); refilter(); });
        m.addSeparator();
        m.addItem ("Rename...", [this, e] { rename (e); });
        m.addItem ("Duplicate", [this, e]
        {
            auto copy = e.file.getSiblingFile (e.file.getFileNameWithoutExtension() + " copy.xml").getNonexistentSibling();
            e.file.copyFileTo (copy); rescan(); selectFile (copy);
        });
        m.addItem ("Show in folder", [e] { e.file.revealToUser(); });
        m.addSeparator();
        m.addItem ("Delete (move to Trash)", [this, row] { deleteRow (row); });
        m.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
    }

    void rename (const RecipeEntry& e)
    {
        auto* aw = new juce::AlertWindow ("Rename recipe", {}, juce::MessageBoxIconType::NoIcon);
        aw->addTextEditor ("name", e.name);
        aw->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe = SafePointer<RecipeBrowser> (this), this, aw, e] (int r)
        {
            if (r != 1 || safe == nullptr) return; // the editor may have closed meanwhile
            const auto newName = juce::File::createLegalFileName (aw->getTextEditorContents ("name").trim());
            if (newName.isEmpty() || newName == e.name) return;
            auto target = e.file.getSiblingFile (newName + ".xml");
            if (target.exists()) return;
            if (auto xml = juce::XmlDocument::parse (e.file)) { xml->setAttribute ("Name", newName); xml->writeTo (e.file); }
            if (! e.file.moveFileTo (target)) return;
            lib.favoriteMoved (e.file, target);
            proc.recipeFileRenamed (e.file, target);
            rescan(); selectFile (target);
        }), true);
    }

    void deleteRow (int row)
    {
        if (row < 0 || row >= visible.size()) return;
        const auto f = lib.entries[visible[row]].file;
        juce::NativeMessageBox::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Delete recipe",
            "Move \"" + f.getFileNameWithoutExtension() + "\" to the Trash?", this,
            juce::ModalCallbackFunction::create ([safe = SafePointer<RecipeBrowser> (this), this, f] (int ok) { if (ok && safe != nullptr) { f.moveToTrash(); rescan(); } }));
    }

    void importOld()
    {
        auto src = FmwsProcessor::legacyRecipeFolder();
        if (! src.isDirectory())
        {
            chooser = std::make_unique<juce::FileChooser> ("Choose your old 'Serum Wavetable Recipes' folder", juce::File::getSpecialLocation (juce::File::userHomeDirectory));
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this] (const juce::FileChooser& fc) { if (fc.getResult().isDirectory()) importFrom (fc.getResult()); });
            return;
        }
        importFrom (src);
    }

    void importFrom (const juce::File& src)
    {
        auto dst = FmwsProcessor::recipeFolder().getChildFile ("Imported");
        dst.createDirectory();
        int n = 0;
        for (const auto& it : juce::RangedDirectoryIterator (src, true, "*.xml", juce::File::findFiles))
        {
            auto target = dst.getChildFile (it.getFile().getFileName());
            if (! target.exists() && it.getFile().copyFileTo (target)) ++n;
        }
        rescan();
        selectedPack = juce::jmax (0, packNames.indexOf ("Imported")); refilter(); repaint();
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Import",
            juce::String (n) + " recipe" + (n == 1 ? "" : "s") + " copied into the 'Imported' pack.");
    }

    void rescan()
    {
        const auto keepPack = selectedPack < packNames.size() ? packNames[selectedPack] : juce::String();
        lib.rescan();
        packNames = { "All", "Favorites", "User" };
        packNames.addArray (lib.packs);
        selectedPack = juce::jmax (0, packNames.indexOf (keepPack));
        lastVersion = proc.libraryVersion.load();
        refilter();
        repaint();
    }

    int packCount (int i) const
    {
        int n = 0;
        for (auto& e : lib.entries) if (inPack (e, i)) ++n;
        return n;
    }
    bool inPack (const RecipeEntry& e, int i) const
    {
        if (i == 0) return true;
        if (i == 1) return lib.isFavorite (e.file);
        if (i == 2) return e.pack.isEmpty();
        return e.pack == packNames[i];
    }

    void refilter()
    {
        const auto q = search.getText().trim();
        const auto selFile = list.getSelectedRow() >= 0 && list.getSelectedRow() < visible.size() ? lib.entries[visible[list.getSelectedRow()]].file : juce::File();
        visible.clear();
        for (int i = 0; i < lib.entries.size(); ++i)
        {
            const auto& e = lib.entries.getReference (i);
            if (! inPack (e, selectedPack)) continue;
            if (q.isNotEmpty() && ! e.name.containsIgnoreCase (q) && ! e.pack.containsIgnoreCase (q)) continue;
            visible.add (i);
        }
        list.updateContent();
        selectFile (selFile);
        list.repaint(); repaint();
    }

    void selectFile (const juce::File& f)
    {
        for (int i = 0; i < visible.size(); ++i)
            if (lib.entries[visible[i]].file == f) { list.selectRow (i); return; }
        list.deselectAllRows();
    }

    void timerCallback() override
    {
        if (isVisible() && proc.libraryVersion.load() != lastVersion) rescan();
    }

    FmwsProcessor& proc;
    RecipeLibrary lib;
    ThumbCache thumbs;
    juce::Array<int> visible;
    juce::StringArray packNames { "All", "Favorites", "User" };
    int selectedPack = 0, lastVersion = -1;

    juce::TextEditor search;
    juce::ListBox list;
    juce::TextButton closeBtn { "CLOSE" }, folderBtn { "FOLDER" }, importBtn { "IMPORT" }, refreshBtn { "RESCAN" };
    juce::Rectangle<int> packArea, listArea, previewArea;
    std::unique_ptr<juce::FileChooser> chooser;
};
} // namespace fmws
