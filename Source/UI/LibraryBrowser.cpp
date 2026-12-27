#include "LibraryBrowser.h"
#include "../Formats/XpnEditor.h"

namespace kaia
{

namespace
{
    juce::Path starShape (juce::Rectangle<float> r)
    {
        juce::Path p;
        auto size = juce::jmin (r.getWidth(), r.getHeight());
        p.addStar (r.getCentre().translated (0.0f, size * 0.04f), 5, size * 0.22f, size * 0.5f);
        return p;
    }
}

//==============================================================================
class LibraryBrowser::Item : public juce::TreeViewItem
{
public:
    explicit Item (LibraryBrowser& b) : browser (b) {}

    int getItemHeight() const override { return 36; }

    // Buttons at the right end of a row: the favourite star (rightmost), then the preview button
    enum Button { noButton, starButton, previewButton };
    static constexpr int kButtonWidth = 32;

    virtual juce::String favouriteKey() const { return {}; }    // empty: can't be starred
    virtual bool hasPreview()                 { return false; }
    virtual bool isPreviewPlaying() const     { return false; }
    virtual void buttonClicked (Button)       {}

    Button buttonAt (int x)
    {
        auto right = getItemPosition (false).getWidth();
        if (favouriteKey().isNotEmpty())
        {
            if (x >= right - kButtonWidth)
                return starButton;
            right -= kButtonWidth;
        }
        return hasPreview() && x >= right - kButtonWidth && x < right ? previewButton : noButton;
    }

    void paintButtons (juce::Graphics& g, juce::Rectangle<int>& r)
    {
        if (auto key = favouriteKey(); key.isNotEmpty())
        {
            auto star = starShape (r.removeFromRight (kButtonWidth).toFloat().withSizeKeepingCentre (18.0f, 18.0f));
            if (browser.isFavourite (key))
            {
                g.setColour (Colours::accent);
                g.fillPath (star);
            }
            else
            {
                g.setColour (Colours::textDim.withAlpha (0.5f));
                g.strokePath (star, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved));
            }
        }
        if (hasPreview())
        {
            // Play turns into stop in the same place, so a second click there stops it
            auto circle = r.removeFromRight (kButtonWidth).toFloat().withSizeKeepingCentre (22.0f, 22.0f);
            juce::Path symbol;
            auto c = circle.getCentre();
            if (isPreviewPlaying())
            {
                g.setColour (Colours::accent);
                g.fillEllipse (circle);
                symbol.addRectangle (juce::Rectangle<float> (8.0f, 8.0f).withCentre (c));
                g.setColour (Colours::panel);
            }
            else
            {
                g.setColour (Colours::textDim);
                g.drawEllipse (circle.reduced (0.6f), 1.2f);
                symbol.addTriangle (c.x - 3.0f, c.y - 5.0f, c.x - 3.0f, c.y + 5.0f, c.x + 5.0f, c.y);
                g.setColour (Colours::text);
            }
            g.fillPath (symbol);
            r.removeFromRight (4);
        }
    }

    void paintItem (juce::Graphics& g, int width, int height) override
    {
        // Texts are measured once: painting runs for every visible row on every scroll step
        auto& fonts = browser.fonts;
        if (! cached)
        {
            cached = true;
            text = isHeading() ? getText().toUpperCase() : getText();
            detail = getDetail();
            if (detail.isNotEmpty())
                detailWidth = juce::GlyphArrangement::getStringWidthInt (fonts.detail, detail) + 8;
        }

        auto area = juce::Rectangle<int> (width, height);
        if (isSelected())
        {
            g.setColour (Colours::accent.withAlpha (0.22f));
            g.fillRoundedRectangle (area.reduced (1, 1).toFloat(), 4.0f);
        }

        auto r = area.reduced (4, 0);
        paintButtons (g, r);
        if (detail.isNotEmpty())
        {
            g.setColour (Colours::textDim);
            g.setFont (fonts.detail);
            g.drawText (detail, r.removeFromRight (juce::jmin (r.getWidth() / 2, detailWidth)), juce::Justification::centredRight);
        }

        g.setColour (isDisabled() ? Colours::textDim : (isSelected() ? Colours::accent : (isHeading() ? Colours::textDim : Colours::text)));
        g.setFont (isHeading() ? fonts.heading : isBold() ? fonts.bold : fonts.plain);
        if (isSelected() && ! isDisabled())
            drawInkText (g, text, r, juce::Justification::centredLeft);
        else
            g.drawText (text, r, juce::Justification::centredLeft, true);
    }

    void itemClicked (const juce::MouseEvent& e) override
    {
        // Clicks and touches act on release (LibraryBrowser::mouseUp), so dragging the list to
        // scroll does nothing
        if (e.mods.isPopupMenu())
            showMenu();
        else
        {
            browser.pendingClick = getItemIdentifierString();
            browser.pendingButton = buttonAt (e.x);
        }
    }

    void itemDoubleClicked (const juce::MouseEvent& e) override
    {
        if (buttonAt (e.x) == noButton)     // a second click on a button is just another click
            activate();
    }

    virtual juce::String getText() const = 0;
    virtual juce::String getDetail() const   { return {}; }
    virtual bool isHeading() const           { return false; }
    virtual bool isBold() const              { return false; }
    virtual bool isDisabled() const          { return false; }
    virtual void clicked()                   { if (mightContainSubItems()) setOpen (! isOpen()); }   // single click
    virtual void activate()                  {}                                                         // double click
    virtual void audition()                  {}
    virtual void showMenu()                  {}

    void playIfWanted()
    {
        if (browser.autoPreview.getToggleState())
        {
            browser.previewKey.clear();     // cuts a program preview
            audition();
        }
    }

    void itemSelectionChanged (bool nowSelected) override
    {
        // Keyboard navigation plays what it lands on (mouse clicks are handled in clicked())
        if (nowSelected && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
            playIfWanted();
    }

    // Touch screens on Linux send mouse events, so the list scrolls on any drag: only a drag
    // that starts sideways (towards the pads) picks the item up.
    static bool dragIsVertical()
    {
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        auto delta = source.getScreenPosition() - source.getLastMouseDownPosition();
        return std::abs (delta.y) > std::abs (delta.x);
    }

    LibraryBrowser& browser;

private:
    bool cached = false;
    juce::String text, detail;
    int detailWidth = 0;

    JUCE_DECLARE_WEAK_REFERENCEABLE (Item)     // a menu can outlive its row (the tree is rebuilt meanwhile)
};

//==============================================================================
class LibraryBrowser::SampleItem : public Item
{
public:
    SampleItem (LibraryBrowser& b, std::shared_ptr<const LibraryIndex> idx, int pack, int sample, bool showPack)
        : Item (b), index (std::move (idx)), packIndex (pack), sampleIndex (sample), withPack (showPack) {}

    const LibraryPack& pack() const      { return index->packs[(size_t) packIndex]; }
    SampleRef ref() const                { return pack().sampleRef (sampleIndex); }

    juce::String getText() const override   { return LibraryPack::displayName (pack().samples[sampleIndex]); }
    juce::String getDetail() const override { return withPack ? pack().title : juce::String(); }
    bool mightContainSubItems() override    { return false; }
    juce::String getUniqueName() const override { return "s:" + ref().toString(); }
    juce::String favouriteKey() const override  { return LibraryBrowser::favouriteKey ("sample", pack(), pack().samples[sampleIndex]); }
    void buttonClicked (Button) override        { browser.toggleFavourite (favouriteKey()); }

    juce::var getDragSourceDescription() override
    {
        if (dragIsVertical() || browser.scroller->pressIsScrolling())
            return {};
        auto* o = new juce::DynamicObject();
        o->setProperty ("kaiaLibrary", "sample");
        o->setProperty ("ref", ref().toString());
        return juce::var (o);
    }

    void clicked() override  { playIfWanted(); }
    void audition() override { browser.processor.previewSample (ref()); }
    void activate() override { browser.processor.assignSamplesToPad (browser.processor.selectedPad, std::vector<SampleRef> { ref() }); }

    void showMenu() override
    {
        auto target = browser.targetPadName();
        juce::PopupMenu m;
        m.addItem (1, "Play");
        m.addItem (2, "Put on pad " + target);
        m.addItem (3, "Add as layer to pad " + target);
        m.addItem (4, "Play in Keys mode");
        m.showMenuAsync (juce::PopupMenu::Options(), [this, safe = juce::WeakReference<Item> (this)] (int r)
        {
            if (safe == nullptr)
                return;
            auto& p = browser.processor;
            if (r == 4)
            {
                p.setInstrumentFromSample (ref());
                p.setKeysMode (true);
            }
            if (r == 1) p.previewSample (ref());
            if (r == 2) p.assignSamplesToPad (p.selectedPad, std::vector<SampleRef> { ref() });
            if (r == 3) p.assignSamplesToPad (p.selectedPad, std::vector<SampleRef> { ref() }, KaiaProcessor::AssignMode::Append);
        });
    }

private:
    std::shared_ptr<const LibraryIndex> index;
    int packIndex, sampleIndex;
    bool withPack;
};

//==============================================================================
class LibraryBrowser::PadItem : public Item
{
public:
    PadItem (LibraryBrowser& b, ProgramLocation loc, std::shared_ptr<const Kit> k, int pad)
        : Item (b), location (std::move (loc)), kit (std::move (k)), padIndex (pad) {}

    const Pad& pad() const { return kit->pads[(size_t) padIndex]; }

    juce::String getText() const override
    {
        auto& p = pad();
        auto name = p.name.isNotEmpty() ? p.name : p.layers.front().name.trim();
        if (name.isEmpty())
            name = p.layers.front().sample.displayName();
        return (p.isKeygroup() ? "KG " + juce::String (padIndex + 1) : padName (padIndex)) + "   " + name;
    }

    juce::String getDetail() const override
    {
        auto n = (int) pad().layers.size();
        juce::String d = n > 1 ? juce::String (n) + " layers" : juce::String();
        bool missing = false;
        for (auto& l : pad().layers)
            missing = missing || l.missing;
        return missing ? (d.isEmpty() ? "missing" : d + ", missing") : d;
    }

    bool mightContainSubItems() override        { return false; }
    juce::String getUniqueName() const override { return "p:" + location.toString() + "#" + juce::String (padIndex); }

    juce::var getDragSourceDescription() override
    {
        if (dragIsVertical() || browser.scroller->pressIsScrolling())
            return {};
        auto* o = new juce::DynamicObject();
        o->setProperty ("kaiaLibrary", "pad");
        o->setProperty ("program", location.toString());
        o->setProperty ("pad", padIndex);
        return juce::var (o);
    }

    void clicked() override  { playIfWanted(); }
    void audition() override { browser.processor.previewPad (pad()); }
    void activate() override { browser.processor.importPad (browser.processor.selectedPad, pad()); }

    void showMenu() override
    {
        juce::PopupMenu m;
        m.addItem (1, "Play");
        m.addItem (2, "Copy to pad " + browser.targetPadName());
        m.addItem (3, "Play in Keys mode");
        m.showMenuAsync (juce::PopupMenu::Options(), [this, safe = juce::WeakReference<Item> (this)] (int r)
        {
            if (safe == nullptr)
                return;
            if (r == 1) audition();
            if (r == 2) activate();
            if (r == 3)
            {
                browser.processor.setInstrumentFromPad (pad(), location.displayName() + " " + getText().fromFirstOccurrenceOf ("   ", false, false));
                browser.processor.setKeysMode (true);
            }
        });
    }

private:
    ProgramLocation location;
    std::shared_ptr<const Kit> kit;
    int padIndex;
};

//==============================================================================
class LibraryBrowser::ProgramItem : public Item
{
public:
    ProgramItem (LibraryBrowser& b, std::shared_ptr<const LibraryIndex> idx, int pack, int program, bool showPack)
        : Item (b), index (std::move (idx)), packIndex (pack), programIndex (program), withPack (showPack) {}

    const LibraryPack& pack() const          { return index->packs[(size_t) packIndex]; }
    ProgramLocation location() const         { return pack().programLocation (programIndex); }
    int programNumber() const noexcept       { return programIndex; }
    int packNumber() const noexcept          { return packIndex; }

    juce::String getText() const override    { return LibraryPack::displayName (pack().programs[programIndex]); }
    juce::String getDetail() const override  { return withPack ? pack().title : juce::String(); }
    bool mightContainSubItems() override     { return true; }
    juce::String getUniqueName() const override { return "g:" + location().toString(); }
    juce::String favouriteKey() const override  { return LibraryBrowser::favouriteKey ("program", pack(), pack().programs[programIndex]); }
    bool isPreviewPlaying() const override      { return browser.previewKey == getUniqueName(); }

    bool hasPreview() override
    {
        if (previewSample == -2)
            previewSample = browser.previewSampleFor (packIndex, programIndex);
        return previewSample >= 0;
    }

    void buttonClicked (Button b) override
    {
        if (b == previewButton && hasPreview())
            browser.togglePreview (getUniqueName(), pack().sampleRef (previewSample));
        else if (b == starButton)
            browser.toggleFavourite (favouriteKey());
    }

    void itemOpennessChanged (bool isNowOpen) override
    {
        if (! isNowOpen || getNumSubItems() > 0)
            return;
        auto kit = browser.programKit (location());
        if (kit == nullptr)
            return;
        for (int i = 0; i < (int) kit->pads.size(); ++i)
            if (! kit->pads[(size_t) i].layers.empty())
                addSubItem (new PadItem (browser, location(), kit, i));
    }

    void clicked() override   { activate(); }
    void activate() override  { browser.processor.openPack (pack().file, location()); }
    void itemDoubleClicked (const juce::MouseEvent&) override {}     // the first click loaded it

    void showMenu() override
    {
        juce::PopupMenu m;
        m.addItem (1, "Load program");
        m.addItem (2, "Show pads");
        if (hasPreview())
            m.addItem (3, isPreviewPlaying() ? "Stop preview" : "Play preview");
        m.addItem (4, "Play in Keys mode (keygroup programs)");
        if (pack().isArchive && ! pack().isProtected)
        {
            auto selected = browser.selectedProgramsOf (pack().file);
            if (! isSelected() || selected.isEmpty())
                selected = juce::StringArray (pack().programs[programIndex]);
            m.addSeparator();
            m.addItem (6, "Rename in the expansion...");
            m.addItem (5, selected.size() > 1 ? "Delete " + juce::String (selected.size()) + " programs from the expansion..."
                                              : juce::String ("Delete from the expansion..."));
        }
        m.showMenuAsync (juce::PopupMenu::Options(), [this, safe = juce::WeakReference<Item> (this)] (int r)
        {
            if (safe == nullptr)
                return;
            if (r == 5)
            {
                auto selected = browser.selectedProgramsOf (pack().file);
                if (! isSelected() || selected.isEmpty())
                    selected = juce::StringArray (pack().programs[programIndex]);
                browser.showDeletePrograms (packIndex, selected);
                return;
            }
            if (r == 6)
            {
                browser.showRenameProgram (packIndex, programIndex);
                return;
            }
            if (r == 4)
            {
                browser.processor.loadInstrumentProgram (location());
                browser.processor.setKeysMode (true);
            }
            if (r == 1) activate();
            if (r == 2) setOpen (true);
            if (r == 3) buttonClicked (previewButton);
        });
    }

private:
    std::shared_ptr<const LibraryIndex> index;
    int packIndex, programIndex;
    bool withPack;
    int previewSample = -2;     // -2: not looked up yet
};

//==============================================================================
// A heading that lists programs or samples of a pack (optionally of one sub folder)
class LibraryBrowser::GroupItem : public Item
{
public:
    enum Kind { Programs, Samples, SampleFolder };

    GroupItem (LibraryBrowser& b, std::shared_ptr<const LibraryIndex> idx, int pack, Kind k, juce::String folderName = {})
        : Item (b), index (std::move (idx)), packIndex (pack), kind (k), folder (std::move (folderName)) {}

    const LibraryPack& pack() const { return index->packs[(size_t) packIndex]; }

    juce::String getText() const override
    {
        if (kind == SampleFolder)
            return folder;
        return kind == Programs ? "Programs" : "Samples";
    }

    juce::String getDetail() const override
    {
        if (kind == Programs) return juce::String (pack().programs.size());
        if (kind == Samples)  return juce::String (pack().samples.size());
        int n = 0;
        for (auto& s : pack().samples)
            if (LibraryPack::folderOf (s) == folder)
                ++n;
        return juce::String (n);      // computed once per item (see Item::paintItem)
    }

    bool isHeading() const override             { return kind != SampleFolder; }
    bool mightContainSubItems() override        { return true; }
    bool canBeSelected() const override         { return kind == SampleFolder; }
    juce::String getUniqueName() const override { return juce::String ((int) kind) + ":" + pack().file.getFullPathName() + ":" + folder; }

    void itemOpennessChanged (bool isNowOpen) override
    {
        if (! isNowOpen || getNumSubItems() > 0)
            return;

        auto& p = pack();
        if (kind == Programs)
        {
            for (int i = 0; i < p.programs.size(); ++i)
                addSubItem (new ProgramItem (browser, index, packIndex, i, false));
            return;
        }

        // Samples: sub folders first (when the pack has more than one), then loose files
        juce::StringArray folders;
        for (auto& s : p.samples)
            folders.addIfNotAlreadyThere (LibraryPack::folderOf (s));

        if (kind == Samples && folders.size() > 1)
        {
            for (auto& f : folders)
                if (f.isNotEmpty())
                    addSubItem (new GroupItem (browser, index, packIndex, SampleFolder, f));
            for (int i = 0; i < p.samples.size(); ++i)
                if (LibraryPack::folderOf (p.samples[i]).isEmpty())
                    addSubItem (new SampleItem (browser, index, packIndex, i, false));
            return;
        }

        for (int i = 0; i < p.samples.size(); ++i)
            if (kind == Samples || LibraryPack::folderOf (p.samples[i]) == folder)
                addSubItem (new SampleItem (browser, index, packIndex, i, false));
    }

private:
    std::shared_ptr<const LibraryIndex> index;
    int packIndex;
    Kind kind;
    juce::String folder;
};

//==============================================================================
class LibraryBrowser::PackItem : public Item
{
public:
    PackItem (LibraryBrowser& b, std::shared_ptr<const LibraryIndex> idx, int pack)
        : Item (b), index (std::move (idx)), packIndex (pack) {}

    const LibraryPack& pack() const { return index->packs[(size_t) packIndex]; }

    juce::String getText() const override    { return pack().title; }
    bool isBold() const override             { return true; }
    bool isDisabled() const override         { return pack().isProtected; }
    juce::String getDetail() const override
    {
        auto& p = pack();
        if (p.isProtected)
            return "copy-protected";
        juce::StringArray parts;
        if (! p.programs.isEmpty()) parts.add (juce::String (p.programs.size()) + " prog");
        if (! p.samples.isEmpty())  parts.add (juce::String (p.samples.size()) + " smp");
        return parts.joinIntoString ("  ");
    }
    bool mightContainSubItems() override     { return ! pack().isProtected; }
    juce::String getUniqueName() const override { return "k:" + pack().file.getFullPathName(); }

    void itemOpennessChanged (bool isNowOpen) override
    {
        if (! isNowOpen || getNumSubItems() > 0)
            return;
        if (! pack().programs.isEmpty())
            addSubItem (new GroupItem (browser, index, packIndex, GroupItem::Programs));
        if (! pack().samples.isEmpty())
            addSubItem (new GroupItem (browser, index, packIndex, GroupItem::Samples));
        for (int i = 0; i < getNumSubItems(); ++i)       // saves a click: programs are usually what's wanted
            getSubItem (i)->setOpen (true);
    }

    void showMenu() override
    {
        juce::PopupMenu m;
        m.addItem (1, "Open in Programs list", ! pack().programs.isEmpty());
        m.addItem (2, "Show in file manager");
        if (pack().isArchive && ! pack().isProtected && ! pack().programs.isEmpty())
        {
            m.addSeparator();
            m.addItem (3, "Delete programs...");
        }
        m.showMenuAsync (juce::PopupMenu::Options(), [this, safe = juce::WeakReference<Item> (this)] (int r)
        {
            if (safe == nullptr)
                return;
            if (r == 1) browser.processor.openPack (pack().file);
            if (r == 2) pack().file.revealToUser();
            if (r == 3) browser.showDeletePrograms (packIndex, browser.selectedProgramsOf (pack().file));
        });
    }

private:
    std::shared_ptr<const LibraryIndex> index;
    int packIndex;
};

//==============================================================================
class LibraryBrowser::PresetItem : public Item
{
public:
    PresetItem (LibraryBrowser& b, Presets::Info i) : Item (b), info (std::move (i)) {}

    juce::String getText() const override       { return info.name; }
    bool mightContainSubItems() override        { return false; }
    juce::String getUniqueName() const override { return "r:" + info.file.getFullPathName(); }
    void clicked() override                     { activate(); }
    void activate() override                    { browser.processor.loadPreset (info.file); }
    void itemDoubleClicked (const juce::MouseEvent&) override {}  // the first click loaded it

    void showMenu() override
    {
        juce::PopupMenu m;
        m.addItem (1, "Load preset");
        m.addItem (2, "Delete preset");
        m.addItem (3, "Show in file manager");
        m.showMenuAsync (juce::PopupMenu::Options(), [file = info.file, b = juce::Component::SafePointer<LibraryBrowser> (&browser)] (int r)
        {
            if (b == nullptr)
                return;
            if (r == 1) b->processor.loadPreset (file);
            if (r == 3) file.revealToUser();
            if (r == 2)
            {
                auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::WarningIcon, "Delete preset",
                                                                            "Delete the preset \"" + file.getFileNameWithoutExtension() + "\"?\n"
                                                                            "Only the preset file is removed, never any samples.",
                                                                            "Delete", "Cancel");
                juce::AlertWindow::showAsync (options, [file, safe = b] (int result)
                {
                    if (result == 1 && Presets::remove (file) && safe != nullptr)
                        safe->refresh();
                });
            }
        });
    }

private:
    Presets::Info info;
};

//==============================================================================
// Deleting programs from an expansion: pick them (ticks), then a warning with the option to delete
// the samples only they use. The archive is checked and rewritten on a background thread.
class LibraryBrowser::DeletePanel : public juce::Component,
                                    private juce::ListBoxModel
{
public:
    DeletePanel (LibraryBrowser& b, const LibraryPack& p, const juce::StringArray& preselected)
        : browser (b), packFile (p.file), packTitle (p.title), programs (p.programs)
    {
        for (auto& pr : programs)
            ticked.push_back (preselected.contains (pr));

        title.setFont (uiFont (17.0f, true));
        title.setColour (juce::Label::textColourId, Colours::text);
        message.setFont (uiFont (13.5f));
        message.setColour (juce::Label::textColourId, Colours::text);
        message.setJustificationType (juce::Justification::topLeft);
        for (auto* l : { &title, &message })
            addAndMakeVisible (l);

        list.setModel (this);
        list.setRowHeight (34);
        list.setColour (juce::ListBox::backgroundColourId, Colours::panel);
        list.setColour (juce::ListBox::outlineColourId, Colours::outline);
        list.setOutlineThickness (1);
        list.getViewport()->setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        addAndMakeVisible (list);

        orphansToggle.setColour (juce::ToggleButton::textColourId, Colours::text);
        addChildComponent (orphansToggle);

        allButton.onClick  = [this] { std::fill (ticked.begin(), ticked.end(), true);  updateChoose(); };
        noneButton.onClick = [this] { std::fill (ticked.begin(), ticked.end(), false); updateChoose(); };
        cancelButton.onClick = [this] { close(); };
        okButton.onClick = [this] { next(); };
        for (auto* btn : { &allButton, &noneButton, &cancelButton, &okButton })
            addAndMakeVisible (btn);

        showChoose();
        if (auto first = std::find (ticked.begin(), ticked.end(), true); first != ticked.end())
            list.scrollToEnsureRowIsOnscreen ((int) (first - ticked.begin()));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Colours::background.withAlpha (0.75f));
        paintPanel (g, box.toFloat());
        if (stage == Working)
        {
            auto bar = box.reduced (24).removeFromBottom (60).removeFromTop (10).toFloat();
            g.setColour (Colours::panelRaised);
            g.fillRoundedRectangle (bar, 4.0f);
            g.setColour (Colours::accent);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, progress)), 4.0f);
        }
    }

    void resized() override
    {
        box = getLocalBounds().withSizeKeepingCentre (juce::jmin (getWidth() - 24, 620), juce::jmin (getHeight() - 24, 560));
        auto r = box.reduced (20);
        title.setBounds (r.removeFromTop (28));
        r.removeFromTop (6);
        auto buttons = r.removeFromBottom (30);
        okButton.setBounds (buttons.removeFromRight (150));
        buttons.removeFromRight (8);
        cancelButton.setBounds (buttons.removeFromRight (90));
        allButton.setBounds (buttons.removeFromLeft (60));
        buttons.removeFromLeft (6);
        noneButton.setBounds (buttons.removeFromLeft (60));
        r.removeFromBottom (12);
        if (stage == Choose)
        {
            message.setBounds (r.removeFromTop (40));
            list.setBounds (r);
        }
        else
        {
            if (orphansToggle.isVisible())
                orphansToggle.setBounds (r.removeFromBottom (48));
            message.setBounds (r);
        }
    }

    // ListBoxModel
    int getNumRows() override { return programs.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
    {
        if (row < 0 || row >= programs.size())
            return;
        bool on = ticked[(size_t) row];
        auto r = juce::Rectangle<int> (width, height).reduced (8, 0);
        auto boxArea = r.removeFromLeft (22).withSizeKeepingCentre (18, 18).toFloat();
        g.setColour (on ? Colours::error : Colours::textDim);
        g.drawRoundedRectangle (boxArea.reduced (0.5f), 3.0f, 1.3f);
        if (on)
        {
            juce::Path tick;
            tick.startNewSubPath (boxArea.getX() + 4.0f, boxArea.getCentreY());
            tick.lineTo (boxArea.getX() + 7.5f, boxArea.getBottom() - 4.5f);
            tick.lineTo (boxArea.getRight() - 4.0f, boxArea.getY() + 4.5f);
            g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        r.removeFromLeft (10);
        auto folder = LibraryPack::folderOf (programs[row]);
        if (folder.isNotEmpty())
        {
            g.setColour (Colours::textDim);
            g.setFont (uiFont (13.0f));
            g.drawText (folder, r.removeFromRight (juce::jmin (r.getWidth() / 2, 220)), juce::Justification::centredRight, true);
        }
        g.setColour (on ? Colours::text : Colours::textDim.interpolatedWith (Colours::text, 0.6f));
        g.setFont (uiFont (16.0f));
        g.drawText (LibraryPack::displayName (programs[row]), r, juce::Justification::centredLeft, true);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (row < 0 || row >= programs.size() || e.mouseWasDraggedSinceMouseDown())
            return;
        if (e.mods.isShiftDown() && lastClicked >= 0)
        {
            // Shift-click: the whole range takes the clicked row's new state
            bool state = ! ticked[(size_t) row];
            for (int i = juce::jmin (row, lastClicked); i <= juce::jmax (row, lastClicked); ++i)
                ticked[(size_t) i] = state;
        }
        else
            ticked[(size_t) row] = ! ticked[(size_t) row];
        lastClicked = row;
        updateChoose();
    }

private:
    enum Stage { Choose, Checking, Confirm, Working };

    juce::StringArray chosen() const
    {
        juce::StringArray c;
        for (int i = 0; i < programs.size(); ++i)
            if (ticked[(size_t) i])
                c.add (programs[i]);
        return c;
    }

    void showChoose()
    {
        stage = Choose;
        title.setText ("Delete programs from " + packTitle, juce::dontSendNotification);
        list.setVisible (true);
        allButton.setVisible (true);
        noneButton.setVisible (true);
        orphansToggle.setVisible (false);
        cancelButton.setEnabled (true);
        updateChoose();
        resized();
    }

    void updateChoose()
    {
        auto n = (int) std::count (ticked.begin(), ticked.end(), true);
        message.setText ("Tick the programs to delete from " + packFile.getFileName() + " (shift-click ticks a range). "
                         "You'll be asked to confirm.", juce::dontSendNotification);
        okButton.setButtonText (n == 0 ? "Delete..." : "Delete " + juce::String (n) + "...");
        okButton.setEnabled (n > 0);
        list.repaint();
    }

    void next()
    {
        if (stage == Choose)
            check();
        else if (stage == Confirm)
            run();
    }

    // Works out the orphaned samples on a background thread
    void check()
    {
        stage = Checking;
        list.setVisible (false);
        allButton.setVisible (false);
        noneButton.setVisible (false);
        okButton.setEnabled (false);
        message.setText ("Checking which samples the other programs use...", juce::dontSendNotification);
        resized();

        juce::Thread::launch ([file = packFile, programsToDelete = chosen(), safe = juce::Component::SafePointer<DeletePanel> (this)]
        {
            auto plan = std::make_shared<XpnEditor::Plan> (XpnEditor::makePlan (file, programsToDelete));
            juce::MessageManager::callAsync ([safe, plan]
            {
                if (safe != nullptr)
                    safe->showConfirm (*plan);
            });
        });
    }

    void showConfirm (const XpnEditor::Plan& p)
    {
        plan = p;
        if (plan.error.isNotEmpty())
        {
            showError (plan.error);
            return;
        }
        stage = Confirm;
        auto n = plan.programs.size();
        title.setText ("Delete " + juce::String (n) + (n == 1 ? " program?" : " programs?"), juce::dontSendNotification);
        title.setColour (juce::Label::textColourId, Colours::error);
        juce::StringArray names;
        for (int i = 0; i < juce::jmin (n, 8); ++i)
            names.add (LibraryPack::displayName (plan.programs[i]));
        auto previews = plan.programFiles.size() - n;

        juce::String text;
        text << "Warning: this permanently changes the expansion " << packFile.getFileName() << ". "
             << "Kaia rewrites the file without "
             << names.joinIntoString (", ") << (n > names.size() ? " and " + juce::String (n - names.size()) + " more" : juce::String())
             << (previews > 0 ? " (and " + juce::String (previews) + " preview render" + (previews == 1 ? ")" : "s)") : juce::String())
             << ". This can't be undone: keep a copy of the .xpn if you may want them back.\n\n";
        if (plan.orphanSamples.isEmpty())
            text << "Every sample of these programs is also used by other programs, so all samples are kept.";
        else if (! plan.unreadable.isEmpty())
            text << plan.orphanSamples.size() << " samples seem to be used only by these programs, but "
                 << plan.unreadable.size() << " other program" << (plan.unreadable.size() == 1 ? "" : "s")
                 << " couldn't be read, so Kaia can't tell whether they use them: all samples are kept.";
        else
            text << plan.orphanSamples.size() << " sample" << (plan.orphanSamples.size() == 1 ? " is" : "s are")
                 << " used only by these programs.";
        message.setText (text, juce::dontSendNotification);

        orphansToggle.setButtonText ("Also delete the " + juce::String (plan.orphanSamples.size()) + " sample"
                                     + (plan.orphanSamples.size() == 1 ? "" : "s") + " no other program uses ("
                                     + XpnEditor::describeSize (plan.orphanBytes) + ")");
        orphansToggle.setToggleState (false, juce::dontSendNotification);
        orphansToggle.setVisible (plan.canDeleteOrphans());
        okButton.setButtonText ("Delete");
        okButton.setColour (juce::TextButton::buttonColourId, Colours::error.withAlpha (0.35f));
        okButton.setEnabled (true);
        resized();
    }

    void run()
    {
        stage = Working;
        bool withOrphans = orphansToggle.isVisible() && orphansToggle.getToggleState();
        orphansToggle.setEnabled (false);
        okButton.setEnabled (false);
        cancelButton.setEnabled (false);
        title.setText ("Deleting...", juce::dontSendNotification);
        message.setText ("Rewriting " + packFile.getFileName() + ". Please wait: the expansion isn't changed until the new file is complete.",
                         juce::dontSendNotification);
        progress = 0.0f;
        repaint();

        juce::Thread::launch ([p = plan, withOrphans, safe = juce::Component::SafePointer<DeletePanel> (this)]
        {
            juce::String error;
            auto lastShown = std::make_shared<std::atomic<int>> (-1);
            bool ok = XpnEditor::apply (p, withOrphans, error, [safe, lastShown] (float f)
            {
                auto percent = (int) (f * 100.0f);
                if (lastShown->exchange (percent) != percent)
                    juce::MessageManager::callAsync ([safe, f] { if (safe != nullptr) { safe->progress = f; safe->repaint(); } });
            });
            juce::MessageManager::callAsync ([safe, ok, error]
            {
                if (safe == nullptr)
                {
                    // The editor was closed meanwhile: others may still show the deleted programs
                    if (auto service = juce::SharedResourcePointer<LibraryService>::getSharedObjectWithoutCreating(); ok && service)
                        (*service)->rescan();
                    return;
                }
                if (ok)
                    safe->finished();
                else
                    safe->showError (error);
            });
        });
    }

    void finished()
    {
        browser.library->rescan();
        close();
    }

    void showError (const juce::String& text)
    {
        stage = Confirm;
        title.setText ("Couldn't delete", juce::dontSendNotification);
        message.setText (text, juce::dontSendNotification);
        orphansToggle.setVisible (false);
        okButton.setVisible (false);
        cancelButton.setEnabled (true);
        cancelButton.setButtonText ("Close");
        resized();
    }

    void close()
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<LibraryBrowser> (&browser)]
        {
            if (safe != nullptr)
                safe->deletePanel = nullptr;
        });
        setVisible (false);
    }

    LibraryBrowser& browser;
    juce::File packFile;
    juce::String packTitle;
    juce::StringArray programs;
    std::vector<bool> ticked;
    int lastClicked = -1;
    Stage stage = Choose;
    XpnEditor::Plan plan;
    float progress = 0.0f;

    juce::Rectangle<int> box;
    juce::Label title, message;
    juce::ListBox list;
    juce::ToggleButton orphansToggle;
    juce::TextButton allButton { "All" }, noneButton { "None" }, cancelButton { "Cancel" }, okButton { "Delete..." };
};

//==============================================================================
// Renaming a program of an expansion: a name to type, then the archive is rewritten on a background thread
class LibraryBrowser::RenamePanel : public juce::Component
{
public:
    RenamePanel (LibraryBrowser& b, const LibraryPack& p, const juce::String& programEntry)
        : browser (b), packFile (p.file), entry (programEntry), oldName (LibraryPack::displayName (programEntry))
    {
        title.setFont (uiFont (17.0f, true));
        title.setColour (juce::Label::textColourId, Colours::text);
        title.setText ("Rename \"" + oldName + "\"", juce::dontSendNotification);
        message.setFont (uiFont (13.5f));
        message.setJustificationType (juce::Justification::topLeft);
        for (auto* l : { &title, &message })
            addAndMakeVisible (l);

        name.setFont (uiFont (16.0f));
        name.setJustification (juce::Justification::centredLeft);
        name.setIndents (8, 0);
        name.setText (oldName, false);
        name.onTextChange = [this] { update(); };
        name.onReturnKey = [this] { if (okButton.isEnabled()) run(); };
        name.onEscapeKey = [this] { if (! working) close(); };
        addAndMakeVisible (name);

        cancelButton.onClick = [this] { close(); };
        okButton.onClick = [this] { run(); };
        addAndMakeVisible (cancelButton);
        addAndMakeVisible (okButton);
        update();
    }

    void startTyping()
    {
        name.grabKeyboardFocus();
        name.selectAll();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Colours::background.withAlpha (0.75f));
        paintPanel (g, box.toFloat());
        if (working)
        {
            auto bar = name.getBounds().withSizeKeepingCentre (name.getWidth(), 10).toFloat();
            g.setColour (Colours::panelRaised);
            g.fillRoundedRectangle (bar, 4.0f);
            g.setColour (Colours::accent);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, progress)), 4.0f);
        }
    }

    void resized() override
    {
        box = getLocalBounds().withSizeKeepingCentre (juce::jmin (getWidth() - 24, 520), juce::jmin (getHeight() - 24, 230));
        auto r = box.reduced (20);
        title.setBounds (r.removeFromTop (28));
        r.removeFromTop (8);
        name.setBounds (r.removeFromTop (32));
        r.removeFromTop (10);
        auto buttons = r.removeFromBottom (30);
        okButton.setBounds (buttons.removeFromRight (110));
        buttons.removeFromRight (8);
        cancelButton.setBounds (buttons.removeFromRight (90));
        r.removeFromBottom (8);
        message.setBounds (r);
    }

private:
    void showMessage (const juce::String& text, bool isError)
    {
        message.setColour (juce::Label::textColourId, isError ? Colours::error : Colours::textDim);
        message.setText (text, juce::dontSendNotification);
    }

    void update()
    {
        auto typed = name.getText().trim();
        auto problem = XpnEditor::nameProblem (typed);
        okButton.setEnabled (problem.isEmpty() && typed != oldName);
        if (problem.isNotEmpty() && typed.isNotEmpty())
            showMessage (problem, true);
        else
            showMessage ("Changes the program inside " + packFile.getFileName() + ". Its preview and star stay with it; the sounds don't change.", false);
    }

    void run()
    {
        working = true;
        progress = 0.0f;
        name.setVisible (false);
        okButton.setEnabled (false);
        cancelButton.setEnabled (false);
        showMessage ("Rewriting " + packFile.getFileName() + ". Please wait: the expansion isn't changed until the new file is complete.", false);
        repaint();

        juce::Thread::launch ([file = packFile, program = entry, newName = name.getText(), safe = juce::Component::SafePointer<RenamePanel> (this)]
        {
            juce::String newEntry, error;
            auto lastShown = std::make_shared<std::atomic<int>> (-1);
            bool ok = XpnEditor::renameProgram (file, program, newName, newEntry, error, [safe, lastShown] (float f)
            {
                auto percent = (int) (f * 100.0f);
                if (lastShown->exchange (percent) != percent)
                    juce::MessageManager::callAsync ([safe, f] { if (safe != nullptr) { safe->progress = f; safe->repaint(); } });
            });
            juce::MessageManager::callAsync ([safe, ok, newEntry, error]
            {
                if (safe == nullptr)
                {
                    // The editor was closed meanwhile: others may still show the old name
                    if (auto service = juce::SharedResourcePointer<LibraryService>::getSharedObjectWithoutCreating(); ok && service)
                        (*service)->rescan();
                    return;
                }
                safe->finished (ok, newEntry, error);
            });
        });
    }

    void finished (bool ok, const juce::String& newEntry, const juce::String& error)
    {
        if (ok)
        {
            browser.processor.programRenamed (packFile, entry, newEntry);
            browser.library->rescan();
            close();
            return;
        }
        // Another name may work
        working = false;
        name.setVisible (true);
        cancelButton.setEnabled (true);
        update();
        showMessage (error, true);
        repaint();
        startTyping();
    }

    void close()
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<LibraryBrowser> (&browser)]
        {
            if (safe != nullptr)
                safe->renamePanel = nullptr;
        });
        setVisible (false);
    }

    LibraryBrowser& browser;
    juce::File packFile;
    juce::String entry, oldName;
    bool working = false;
    float progress = 0.0f;

    juce::Rectangle<int> box;
    juce::Label title, message;
    juce::TextEditor name;
    juce::TextButton cancelButton { "Cancel" }, okButton { "Rename" };
};

//==============================================================================
class LibraryBrowser::RootItem : public juce::TreeViewItem
{
public:
    bool mightContainSubItems() override { return true; }
    juce::String getUniqueName() const override { return "root"; }
};

//==============================================================================
// Heading that groups a flat list (presets, search results). Result headings open by themselves,
// "My presets" starts closed; what the user chose is kept across rebuilds. A click opens or closes one on release, like the other items
// (see LibraryBrowser::mouseUp).
class LibraryBrowser::HeadingItem : public juce::TreeViewItem
{
public:
    HeadingItem (LibraryBrowser& b, juce::String t) : browser (b), text (std::move (t)) {}

    bool mightContainSubItems() override        { return true; }
    bool canBeSelected() const override         { return false; }
    int getItemHeight() const override          { return 26; }
    juce::String getUniqueName() const override { return "h:" + text; }

    void itemClicked (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu())
            browser.pendingClick = getItemIdentifierString();
    }

    void itemOpennessChanged (bool isNowOpen) override
    {
        browser.headingOpen[text] = isNowOpen;
    }

    void paintItem (juce::Graphics& g, int width, int height) override
    {
        g.setColour (Colours::textDim);
        g.setFont (uiFont (11.5f, true));
        g.drawText (text.toUpperCase(), 4, 0, width - 8, height, juce::Justification::centredLeft);
    }

    LibraryBrowser& browser;
    const juce::String text;
};

//==============================================================================
// Packs as cover-art tiles. Covers are read and scaled on background threads, only for tiles on
// screen; each tile is drawn once into an image at the screen's pixel scale, so scrolling only
// copies images.
class LibraryBrowser::TileView : public juce::Component
{
public:
    explicit TileView (LibraryBrowser& b) : browser (b)
    {
        viewport.setViewedComponent (&grid, false);
        viewport.setScrollBarsShown (false, false, false, false);
        addAndMakeVisible (viewport);
        bar.setAutoHide (true);
        addAndMakeVisible (bar);
        scroller = std::make_unique<KineticScroller> (viewport, viewport, &bar);
    }

    ~TileView() override
    {
        pool.removeAllJobs (true, 2000);
    }

    void setPacks (std::shared_ptr<const LibraryIndex> newIndex, std::vector<int> newPacks)
    {
        if (newIndex == index && newPacks == packs)
            return;
        ++shared->generation;        // queued cover loads refer to the old positions
        index = std::move (newIndex);
        for (auto& entry : artwork)
            entry.second.tile = {};     // redrawn with the current colours
        packs = std::move (newPacks);
        layout();
        grid.repaint();
    }

    void setColumns (int n)
    {
        columns = juce::jlimit (2, 4, n);
        layout();
        grid.repaint();
    }

    void setFling (float f)              { scroller->setFling (f); }
    void syncScrollBar()                 { scroller->syncScrollBar(); }
    bool isEmpty() const                 { return packs.empty(); }

    void resized() override
    {
        auto r = getLocalBounds();
        bar.setBounds (r.removeFromRight (10));
        r.removeFromRight (2);
        viewport.setBounds (r);
        layout();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Colours::panel);
    }

private:
    static constexpr int kGap = 12, kCaption = 46;

    struct Art
    {
        enum State { unrequested, loading, ready, none };
        State state = unrequested;
        juce::Image source;                     // cover, at most kSourceSize pixels
        juce::Image tile;                       // the whole tile, at the screen's pixel scale
        int tileWidth = 0;
        float tileScale = 0.0f;
        juce::uint32 lastUsed = 0;
    };
    static constexpr int kSourceSize = 512;

    int tileWidth() const    { return juce::jmax (40, (grid.getWidth() - kGap * (columns - 1)) / columns); }
    int rowHeight() const    { return tileWidth() + kCaption + kGap; }

    void layout()
    {
        auto w = viewport.getMaximumVisibleWidth();
        auto rows = ((int) packs.size() + columns - 1) / columns;
        grid.setSize (w, juce::jmax (viewport.getHeight(), rows * rowHeight()));
        scroller->syncScrollBar();
    }

    const LibraryPack* packAt (int position) const
    {
        if (index == nullptr || position < 0 || position >= (int) packs.size())
            return nullptr;
        return &index->packs[(size_t) packs[(size_t) position]];
    }

    juce::Rectangle<int> tileBounds (int position) const
    {
        auto w = tileWidth();
        return { (position % columns) * (w + kGap), (position / columns) * rowHeight(), w, w + kCaption };
    }

    int positionAt (juce::Point<int> p) const
    {
        auto col = p.x / (tileWidth() + kGap);
        auto pos = (p.y / rowHeight()) * columns + col;
        return col < columns && tileBounds (pos).contains (p) && pos < (int) packs.size() ? pos : -1;
    }

    //==========================================================================
    class Grid : public juce::Component
    {
    public:
        explicit Grid (TileView& v) : view (v) { setOpaque (true); }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Colours::panel);
            view.paintTiles (g);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            // Taps only: not the end of a scroll, nor the press that stopped a fling
            if (view.scroller->pressIsScrolling() || e.getDistanceFromDragStart() > 12 || e.mods.isPopupMenu())
                return;
            auto pos = view.positionAt (e.getMouseDownPosition());
            if (auto* pack = view.packAt (pos); pack != nullptr && ! pack->isProtected)
                view.browser.pickPack (view.packs[(size_t) pos]);
        }

    private:
        TileView& view;
    };

    void paintTiles (juce::Graphics& g)
    {
        auto clip = g.getClipBounds();
        auto rowH = rowHeight();
        auto first = juce::jmax (0, clip.getY() / rowH) * columns;
        auto last = juce::jmin ((int) packs.size() - 1, (clip.getBottom() / rowH + 1) * columns - 1);
        auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        auto current = browser.processor.getPackFile();
        ++paintCount;

        // Covers for the tiles on screen and a row either side
        auto visibleTop = viewport.getViewPositionY();
        shared->wantedFirst = juce::jmax (0, visibleTop / rowH - 1) * columns;
        shared->wantedLast = ((visibleTop + viewport.getViewHeight()) / rowH + 2) * columns - 1;

        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        for (int pos = first; pos <= last; ++pos)
        {
            auto* pack = packAt (pos);
            auto bounds = tileBounds (pos);
            if (pack == nullptr || ! bounds.intersects (clip))
                continue;

            auto& art = artFor (*pack, pos);
            art.lastUsed = paintCount;
            if (! art.tile.isValid() || art.tileWidth != bounds.getWidth() || ! juce::approximatelyEqual (art.tileScale, scale))
                renderTile (art, *pack, bounds.getWidth(), scale);
            g.drawImage (art.tile, bounds.toFloat());

            if (pack->file == current || pack->file == browser.packToReveal)
            {
                g.setColour (Colours::accent);
                g.drawRoundedRectangle (bounds.toFloat().reduced (1.0f), 6.0f, 2.0f);
            }
        }
        evictOldArt();
    }

    Art& artFor (const LibraryPack& pack, int position)
    {
        auto key = pack.file.getFullPathName();
        auto& art = artwork[key];
        if (art.state == Art::unrequested && ! pack.isProtected)
        {
            art.state = Art::loading;
            pool.addJob ([safe = juce::Component::SafePointer<TileView> (this), shared = shared, key, file = pack.file, position,
                          generation = shared->generation.load()]
            {
                // Scrolled past before its turn came: forget it, it is asked for again when seen
                if (shared->generation.load() != generation || position < shared->wantedFirst.load() || position > shared->wantedLast.load())
                {
                    finishLoad (safe, key, {}, Art::unrequested);
                    return;
                }
                juce::MemoryBlock data;
                juce::Image image;
                if (KitLoader::readPackArtwork (file, data))
                    image = juce::ImageFileFormat::loadFrom (data.getData(), data.getSize());
                if (image.isValid() && juce::jmax (image.getWidth(), image.getHeight()) > kSourceSize)
                {
                    auto s = (float) kSourceSize / (float) juce::jmax (image.getWidth(), image.getHeight());
                    image = image.rescaled (juce::roundToInt ((float) image.getWidth() * s), juce::roundToInt ((float) image.getHeight() * s),
                                            juce::Graphics::highResamplingQuality);
                }
                finishLoad (safe, key, image, image.isValid() ? Art::ready : Art::none);
            });
        }
        return art;
    }

    static void finishLoad (juce::Component::SafePointer<TileView> safe, juce::String key, juce::Image image, Art::State state)
    {
        juce::MessageManager::callAsync ([safe, key, image, state]
        {
            if (safe == nullptr)
                return;
            auto it = safe->artwork.find (key);
            if (it == safe->artwork.end())
                return;
            it->second.state = state;
            it->second.source = image;
            it->second.tile = {};
            safe->grid.repaint();       // also asks again for covers skipped while still on screen
        });
    }

    void evictOldArt()
    {
        constexpr size_t kMaxCovers = 160;
        if (artwork.size() <= kMaxCovers)
            return;
        std::vector<std::pair<juce::uint32, juce::String>> ages;
        for (auto& [key, art] : artwork)
            if (art.state != Art::loading && art.lastUsed != paintCount)
                ages.push_back ({ art.lastUsed, key });
        std::sort (ages.begin(), ages.end());
        for (size_t i = 0; i < ages.size() && artwork.size() > kMaxCovers * 3 / 4; ++i)
            artwork.erase (ages[i].second);
    }

    void renderTile (Art& art, const LibraryPack& pack, int width, float scale)
    {
        auto height = width + kCaption;
        art.tileWidth = width;
        art.tileScale = scale;
        art.tile = juce::Image (juce::Image::RGB, juce::jmax (1, juce::roundToInt ((float) width * scale)),
                                juce::jmax (1, juce::roundToInt ((float) height * scale)), false);
        juce::Graphics g (art.tile);
        g.addTransform (juce::AffineTransform::scale (scale));
        g.fillAll (Colours::panel);

        auto cover = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) width);
        juce::Path clip;
        clip.addRoundedRectangle (cover, 6.0f);
        g.setColour (Colours::panelRaised);
        g.fillPath (clip);

        if (art.source.isValid())
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (clip);
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImage (art.source, cover, juce::RectanglePlacement::fillDestination);
        }
        else
        {
            // No cover: the pack's initials
            auto words = juce::StringArray::fromTokens (pack.title, " _-", "");
            words.removeEmptyStrings();
            juce::String initials;
            for (int i = 0; i < juce::jmin (2, words.size()); ++i)
                initials << words[i].substring (0, 1).toUpperCase();
            g.setColour (pack.isProtected ? Colours::textDim : Colours::accent.withAlpha (0.8f));
            g.setFont (uiFont ((float) width * 0.22f, true));
            g.drawText (initials, cover, juce::Justification::centred, false);
        }
        g.setColour (Colours::outline);
        g.strokePath (clip, juce::PathStrokeType (1.0f));

        auto caption = juce::Rectangle<int> (0, width + 4, width, kCaption - 4).reduced (2, 0);
        g.setColour (pack.isProtected ? Colours::textDim : Colours::text);
        g.setFont (uiFont (14.0f, true));
        g.drawText (pack.title, caption.removeFromTop (22), juce::Justification::centredLeft, true);

        juce::StringArray parts;
        if (pack.isProtected)
            parts.add ("copy-protected");
        if (! pack.programs.isEmpty()) parts.add (juce::String (pack.programs.size()) + (pack.programs.size() == 1 ? " program" : " programs"));
        if (! pack.samples.isEmpty())  parts.add (juce::String (pack.samples.size()) + (pack.samples.size() == 1 ? " sample" : " samples"));
        g.setColour (Colours::textDim);
        g.setFont (uiFont (12.0f));
        g.drawText (parts.joinIntoString (", "), caption.removeFromTop (18), juce::Justification::centredLeft, true);
    }

    LibraryBrowser& browser;
    Grid grid { *this };
    juce::Viewport viewport;
    juce::ScrollBar bar { true };
    std::unique_ptr<KineticScroller> scroller;

    std::shared_ptr<const LibraryIndex> index;
    std::vector<int> packs;                 // indices into index->packs, in display order
    int columns = 3;

    std::map<juce::String, Art> artwork;    // by pack path
    juce::uint32 paintCount = 0;
    struct Shared                           // read by the cover loading jobs
    {
        std::atomic<int> wantedFirst { 0 }, wantedLast { 0 }, generation { 0 };
    };
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    juce::ThreadPool pool { 2 };
};

//==============================================================================
LibraryBrowser::LibraryBrowser (KaiaProcessor& p) : processor (p)
{
    search.setTextToShowWhenEmpty ("Search programs and samples", Colours::textDim);
    search.onTextChange = [this] { rebuildTree(); };
    addAndMakeVisible (search);

    tree.setRootItemVisible (false);
    tree.setDefaultOpenness (false);
    tree.setIndentSize (32);         // also the width of the open/close triangle's click area
    tree.setColour (juce::TreeView::backgroundColourId, Colours::panel);
    tree.setColour (juce::TreeView::linesColourId, Colours::outline);
    tree.setColour (juce::TreeView::selectedItemBackgroundColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (tree);

    // Scrolling: drag anywhere (touch screens) with momentum, and the wheel glides instead of
    // jumping (KineticScroller). The tree's own scroll bars are hidden; scrollBar replaces them.
    tree.getViewport()->setScrollBarsShown (false, false, false, false);
    scrollBar.setAutoHide (true);
    addAndMakeVisible (scrollBar);
    scroller = std::make_unique<KineticScroller> (*tree.getViewport(), tree, &scrollBar);
    tree.addMouseListener (this, true);
    tree.setMultiSelectEnabled (true);

    tiles = std::make_unique<TileView> (*this);
    addChildComponent (*tiles);
    tilesButton.setTooltip ("Show the packs as cover art, or as the list");
    tilesButton.onClick = [this] { setTileMode (! tileMode, true); };
    addAndMakeVisible (tilesButton);
    for (int n = 2; n <= 4; ++n)
    {
        auto* b = columnButtons.add (new juce::TextButton (juce::String (n)));
        b->setTooltip (juce::String (n) + " columns");
        b->setClickingTogglesState (true);
        b->setRadioGroupId (0x4b41);
        b->setConnectedEdges ((n > 2 ? juce::Button::ConnectedOnLeft : 0) | (n < 4 ? juce::Button::ConnectedOnRight : 0));
        b->onClick = [this, n] { setTileColumns (n, true); };
        addChildComponent (b);
    }

    closeButton.onClick = [this] { if (onClose) onClose(); };
    rescanButton.setTooltip ("Scan the library folder again");
    rescanButton.onClick = [this] { library->rescan(); };
    folderButton.setTooltip ("Your library folders (expansions, program folders, samples): add one, or remove one");
    folderButton.onClick = [this] { if (onChooseFolder) onChooseFolder(); };
    for (auto* b : { &closeButton, &rescanButton, &folderButton })
        addAndMakeVisible (b);

    favouritesButton.setShape (starShape ({ 0.0f, 0.0f, 20.0f, 20.0f }), false, true, false);
    favouritesButton.setOutline (Colours::textDim, 1.3f);
    favouritesButton.setColours (juce::Colours::transparentBlack, Colours::textDim.withAlpha (0.3f), Colours::accent.withAlpha (0.5f));
    favouritesButton.setOnColours (Colours::accent, Colours::accent.brighter (0.2f), Colours::accent.withAlpha (0.5f));
    favouritesButton.shouldUseOnColours (true);
    favouritesButton.setBorderSize (juce::BorderSize<int> (4));
    favouritesButton.setTooltip ("Show only your favourites (star programs and samples to add them)");
    favouritesButton.onClick = [this] { setFavouritesOnly (! favouritesOnly); };
    addAndMakeVisible (favouritesButton);
    collapseButton.setTooltip ("Open or close every pack in the list");
    collapseButton.onClick = [this]
    {
        bool anyOpen = false;
        for (int i = 0; root != nullptr && i < root->getNumSubItems(); ++i)
            anyOpen = anyOpen || root->getSubItem (i)->isOpen();
        setAllOpen (! anyOpen);
    };
    addAndMakeVisible (collapseButton);
    favourites = Favourites::load();

    autoPreview.setToggleState (true, juce::dontSendNotification);
    autoPreview.setTooltip ("Play samples and pads when you select them");
    addAndMakeVisible (autoPreview);

    hint.setFont (uiFont (12.0f));
    hint.setColour (juce::Label::textColourId, Colours::textDim);
    hint.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (hint);

    {
        juce::SharedResourcePointer<SharedSettings> settings;
        setTileColumns (settings->get().getIntValue ("libraryColumns", 3), false);
        setTileMode (settings->get().getValue ("libraryView") == "tiles", false);
    }

    library->addChangeListener (this);
    refresh();
}

LibraryBrowser::~LibraryBrowser()
{
    tree.removeMouseListener (this);
    scroller = nullptr;
    library->removeChangeListener (this);
    tree.setRootItem (nullptr);
}

juce::String LibraryBrowser::targetPadName() const
{
    return padName (processor.selectedPad);
}

void LibraryBrowser::visibilityChanged()
{
    if (isVisible())
    {
        auto fling = KineticScroller::flingFromSettings();     // may have changed in Settings
        scroller->setFling (fling);
        tiles->setFling (fling);
        library->ensureScanned();
        refresh();
        startTimerHz (20);
    }
    else
    {
        stopTimer();
        processor.stopPreview();
        previewKey.clear();
    }
}

void LibraryBrowser::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (library->getIndex() != index)
        refresh();
    else
        repaint (headerArea);
}

void LibraryBrowser::refresh()
{
    index = library->getIndex();
    parsedPrograms.clear();
    previewSamples.clear();
    favourites = Favourites::load();      // another instance may have changed them
    rebuildTree();
    repaint();
}

void LibraryBrowser::rebuildTree()
{
    auto openness = root != nullptr ? tree.getOpennessState (true) : nullptr;
    tree.setRootItem (nullptr);
    root = std::make_unique<RootItem>();

    auto filter = search.getText().trim();
    auto presets = Presets::list();

    if (filter.isEmpty() && ! favouritesOnly)
    {
        if (! presets.empty())
        {
            auto* h = new HeadingItem (*this, "My presets");
            for (auto& pr : presets)
                h->addSubItem (new PresetItem (*this, pr));
            root->addSubItem (h);
        }
        for (int i = 0; index != nullptr && i < (int) index->packs.size(); ++i)
            root->addSubItem (new PackItem (*this, index, i));
    }
    else
    {
        // Flat search results: every word must match (name, pack title or folder); with the
        // favourites filter on, only starred programs and samples
        auto words = juce::StringArray::fromTokens (filter, " ", "\"");
        words.removeEmptyStrings();
        auto matches = [&words] (const juce::String& a, const juce::String& b)
        {
            for (auto& w : words)
                if (! a.containsIgnoreCase (w) && ! b.containsIgnoreCase (w))
                    return false;
            return true;
        };

        constexpr int kMaxResults = 400;
        auto starred = [this] (const char* kind, const LibraryPack& pack, const juce::String& path)
        {
            return ! favouritesOnly || favourites.count (favouriteKey (kind, pack, path)) > 0;
        };

        auto* presetHeading = new HeadingItem (*this, "Presets");
        for (auto& pr : presets)
            if (! favouritesOnly && matches (pr.name, {}))
                presetHeading->addSubItem (new PresetItem (*this, pr));

        auto* programHeading = new HeadingItem (*this, "Programs");
        auto* sampleHeading = new HeadingItem (*this, "Samples");
        if (index != nullptr)
        {
            for (int pi = 0; pi < (int) index->packs.size(); ++pi)
            {
                auto& pack = index->packs[(size_t) pi];
                for (int i = 0; i < pack.programs.size() && programHeading->getNumSubItems() < kMaxResults; ++i)
                    if (matches (pack.programs[i], pack.title) && starred ("program", pack, pack.programs[i]))
                        programHeading->addSubItem (new ProgramItem (*this, index, pi, i, true));
                for (int i = 0; i < pack.samples.size() && sampleHeading->getNumSubItems() < kMaxResults; ++i)
                    if (matches (pack.samples[i], pack.title) && starred ("sample", pack, pack.samples[i]))
                        sampleHeading->addSubItem (new SampleItem (*this, index, pi, i, true));
            }
        }

        for (auto* h : { presetHeading, programHeading, sampleHeading })
        {
            if (h->getNumSubItems() == 0)
            {
                delete h;
                continue;
            }
            root->addSubItem (h);
        }
    }

    tree.setRootItem (root.get());
    root->setOpen (true);
    if (openness != nullptr && filter.isEmpty() && ! favouritesOnly)
        tree.restoreOpennessState (*openness, true);
    for (int i = 0; i < root->getNumSubItems(); ++i)
        if (auto* h = dynamic_cast<HeadingItem*> (root->getSubItem (i)))
        {
            auto it = headingOpen.find (h->text);
            h->setOpen (it != headingOpen.end() ? it->second : h->text != "My presets");
        }

    // Tiles: every pack whose title or path matches all the words
    {
        auto words = juce::StringArray::fromTokens (filter, " ", "\"");
        words.removeEmptyStrings();
        std::vector<int> packs;
        for (int i = 0; index != nullptr && i < (int) index->packs.size(); ++i)
        {
            auto& pack = index->packs[(size_t) i];
            bool ok = true;
            for (auto& w : words)
                ok = ok && (pack.title.containsIgnoreCase (w) || pack.relativePath.containsIgnoreCase (w));
            if (ok)
                packs.push_back (i);
        }
        tiles->setPacks (index, std::move (packs));
    }

    updateHint();
}

void LibraryBrowser::updateHint()
{
    hintPad = processor.selectedPad;
    auto filter = search.getText().trim();
    juce::String text;
    if (library->getRoot() == juce::File())
        text = "Add your library folders (Folders...) to browse all your expansions and samples here.";
    else if (favouritesOnly && ! tileMode && root != nullptr && root->getNumSubItems() == 0)
        text = filter.isEmpty() ? "No favourites yet: click the star next to a program or sample to add it."
                                : "No favourite matches \"" + filter + "\".";
    else if (filter.isNotEmpty() && (tileMode ? tiles->isEmpty() : (root != nullptr && root->getNumSubItems() == 0)))
        text = "Nothing matches \"" + filter + "\".";
    else if (tileMode)
        text = "Tap a pack to load it. Switch to List to see its programs, pads and samples.";
    else
        text = "Click a sample to hear it, a program to load it. Double-click a sample (or drag it onto a pad) to put it on pad "
               + targetPadName() + ".";
    hint.setText (text, juce::dontSendNotification);
}

std::shared_ptr<const Kit> LibraryBrowser::programKit (const ProgramLocation& location)
{
    auto key = location.toString();
    auto it = parsedPrograms.find (key);
    if (it != parsedPrograms.end())
        return it->second;

    auto kit = std::make_shared<Kit>();
    juce::StringArray warnings;
    juce::String error;
    if (! KitLoader::parseProgram (location, *kit, warnings, error))
        kit = nullptr;
    parsedPrograms[key] = kit;
    return kit;
}

bool LibraryBrowser::isLibraryDrag (const juce::var& d)
{
    return d.getProperty ("kaiaLibrary", {}).toString().isNotEmpty();
}

bool LibraryBrowser::dropOnPad (const juce::var& d, int padIndex, bool asLayer)
{
    auto kind = d.getProperty ("kaiaLibrary", {}).toString();
    if (kind == "sample")
    {
        processor.assignSamplesToPad (padIndex, std::vector<SampleRef> { SampleRef::fromString (d.getProperty ("ref", {}).toString()) },
                                      asLayer ? KaiaProcessor::AssignMode::Append : KaiaProcessor::AssignMode::Replace);
        return true;
    }
    if (kind == "pad")
    {
        auto kit = programKit (ProgramLocation::fromString (d.getProperty ("program", {}).toString()));
        auto src = (int) d.getProperty ("pad", -1);
        if (kit == nullptr || src < 0 || src >= (int) kit->pads.size())
            return false;
        processor.importPad (padIndex, kit->pads[(size_t) src]);
        return true;
    }
    return false;
}

bool LibraryBrowser::dropAsInstrument (const juce::var& d)
{
    auto kind = d.getProperty ("kaiaLibrary", {}).toString();
    if (kind == "sample")
    {
        processor.setInstrumentFromSample (SampleRef::fromString (d.getProperty ("ref", {}).toString()));
        return true;
    }
    if (kind == "pad")
    {
        auto location = ProgramLocation::fromString (d.getProperty ("program", {}).toString());
        auto kit = programKit (location);
        auto src = (int) d.getProperty ("pad", -1);
        if (kit == nullptr || src < 0 || src >= (int) kit->pads.size())
            return false;
        auto& pad = kit->pads[(size_t) src];
        auto name = pad.name.isNotEmpty() ? pad.name : (pad.layers.empty() ? padName (src) : pad.layers.front().name.trim());
        processor.setInstrumentFromPad (pad, location.displayName() + " " + name);
        return true;
    }
    return false;
}

void LibraryBrowser::resized()
{
    auto r = getLocalBounds().reduced (12);
    headerArea = r.removeFromTop (52);
    auto buttons = headerArea.withHeight (26).withTrimmedTop (2);
    closeButton.setBounds (buttons.removeFromRight (64));
    buttons.removeFromRight (6);
    rescanButton.setBounds (buttons.removeFromRight (72));
    buttons.removeFromRight (6);
    folderButton.setBounds (buttons.removeFromRight (84));
    buttons.removeFromRight (6);
    tilesButton.setBounds (buttons.removeFromRight (60));

    r.removeFromTop (6);
    auto row = r.removeFromTop (28);
    auto right = row.removeFromRight (118);
    autoPreview.setBounds (right);
    auto columnsArea = right.withSizeKeepingCentre (3 * 34, 26).withRightX (right.getRight());
    for (auto* b : columnButtons)
        b->setBounds (columnsArea.removeFromLeft (34));
    row.removeFromRight (8);
    if (! tileMode)
    {
        collapseButton.setBounds (row.removeFromRight (96).withSizeKeepingCentre (96, 26));
        row.removeFromRight (6);
        favouritesButton.setBounds (row.removeFromRight (30));
        row.removeFromRight (6);
    }
    search.setBounds (row);
    r.removeFromTop (6);
    hint.setBounds (r.removeFromBottom (20));
    r.removeFromBottom (4);
    tiles->setBounds (r);
    scrollBar.setBounds (r.removeFromRight (10));
    r.removeFromRight (2);
    tree.setBounds (r);
    scroller->syncScrollBar();
    if (deletePanel != nullptr)
        deletePanel->setBounds (getLocalBounds());
    if (renamePanel != nullptr)
        renamePanel->setBounds (getLocalBounds());
}

bool LibraryBrowser::keyPressed (const juce::KeyPress& key)
{
    if (tileMode || deletePanel != nullptr || renamePanel != nullptr)
        return false;
    if (key == juce::KeyPress::F2Key)
    {
        auto* item = dynamic_cast<ProgramItem*> (tree.getSelectedItem (0));
        if (item != nullptr && item->pack().isArchive && ! item->pack().isProtected)
        {
            showRenameProgram (item->packNumber(), item->programNumber());
            return true;
        }
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        if (auto* item = dynamic_cast<ProgramItem*> (tree.getSelectedItem (0)))
        {
            auto selected = selectedProgramsOf (item->pack().file);
            if (item->pack().isArchive && ! item->pack().isProtected && ! selected.isEmpty())
            {
                showDeletePrograms (item->packNumber(), selected);
                return true;
            }
        }
    }
    return false;
}

juce::StringArray LibraryBrowser::selectedProgramsOf (const juce::File& packFile) const
{
    juce::StringArray list;
    for (int i = 0; i < tree.getNumSelectedItems(); ++i)
        if (auto* item = dynamic_cast<ProgramItem*> (tree.getSelectedItem (i)))
            if (item->pack().file == packFile)
                list.addIfNotAlreadyThere (item->pack().programs[item->programNumber()]);
    return list;
}

void LibraryBrowser::showDeletePrograms (int packIndex, const juce::StringArray& preselected)
{
    if (index == nullptr || packIndex < 0 || packIndex >= (int) index->packs.size())
        return;
    auto& pack = index->packs[(size_t) packIndex];
    if (! pack.isArchive || pack.isProtected)
        return;
    processor.stopPreview();
    previewKey.clear();
    deletePanel = std::make_unique<DeletePanel> (*this, pack, preselected);
    addAndMakeVisible (*deletePanel);
    deletePanel->setBounds (getLocalBounds());
}

void LibraryBrowser::showRenameProgram (int packIndex, int programIndex)
{
    if (index == nullptr || packIndex < 0 || packIndex >= (int) index->packs.size())
        return;
    auto& pack = index->packs[(size_t) packIndex];
    if (! pack.isArchive || pack.isProtected || programIndex < 0 || programIndex >= pack.programs.size())
        return;
    processor.stopPreview();
    previewKey.clear();
    renamePanel = std::make_unique<RenamePanel> (*this, pack, pack.programs[programIndex]);
    addAndMakeVisible (*renamePanel);
    renamePanel->setBounds (getLocalBounds());
    renamePanel->startTyping();
}

void LibraryBrowser::setTileMode (bool shouldShowTiles, bool save)
{
    tileMode = shouldShowTiles;
    tilesButton.setButtonText (tileMode ? "List" : "Tiles");
    tiles->setVisible (tileMode);
    tree.setVisible (! tileMode);
    scrollBar.setVisible (! tileMode);
    autoPreview.setVisible (! tileMode);
    favouritesButton.setVisible (! tileMode);
    collapseButton.setVisible (! tileMode);
    resized();
    for (auto* b : columnButtons)
        b->setVisible (tileMode);
    search.setTextToShowWhenEmpty (tileMode ? "Search packs" : favouritesOnly ? "Search favourites" : "Search programs and samples", Colours::textDim);
    scroller->stop();

    if (save)
    {
        juce::SharedResourcePointer<SharedSettings> settings;
        settings->get().setValue ("libraryView", tileMode ? "tiles" : "list");
        settings->get().saveIfNeeded();
        rebuildTree();
    }
    if (! tileMode && packToReveal != juce::File())
    {
        if (search.getText().isNotEmpty() || favouritesOnly)
        {
            search.reset();         // the search results don't show packs
            setFavouritesOnly (false);
            rebuildTree();
        }
        revealPack (std::exchange (packToReveal, juce::File()));
    }
    repaint();
}

void LibraryBrowser::setTileColumns (int columns, bool save)
{
    tileColumns = juce::jlimit (2, 4, columns);
    columnButtons[tileColumns - 2]->setToggleState (true, juce::dontSendNotification);
    tiles->setColumns (tileColumns);
    if (save)
    {
        juce::SharedResourcePointer<SharedSettings> settings;
        settings->get().setValue ("libraryColumns", tileColumns);
        settings->get().saveIfNeeded();
    }
}

void LibraryBrowser::pickPack (int packIndex)
{
    if (index == nullptr || packIndex < 0 || packIndex >= (int) index->packs.size())
        return;
    auto& pack = index->packs[(size_t) packIndex];
    processor.openPack (pack.file);
    packToReveal = pack.file;           // shown open when the list comes back
    tiles->repaint();
}

void LibraryBrowser::revealPack (const juce::File& packFile)
{
    // The pack in the list (when the search shows it): open, selected and scrolled to
    if (root == nullptr)
        return;
    for (int i = 0; i < root->getNumSubItems(); ++i)
    {
        auto* item = root->getSubItem (i);
        if (item->getUniqueName() != "k:" + packFile.getFullPathName())
            continue;
        item->setOpen (true);
        item->setSelected (true, true, juce::dontSendNotification);
        // Positions are worked out asynchronously after opening
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<LibraryBrowser> (this), id = item->getItemIdentifierString()]
        {
            if (safe == nullptr)
                return;
            if (auto* it = safe->tree.findItemFromIdentifierString (id))
                safe->scroller->scrollTo (it->getItemPosition (false).getY() - 8);
        });
        return;
    }
}

//==============================================================================
void LibraryBrowser::mouseUp (const juce::MouseEvent& e)
{
    // Single clicks act on release; the second click of a double-click is left to itemDoubleClicked,
    // and the end of a scroll (or a touch that stopped one) does nothing
    // (a row button takes every click, so play / stop can be clicked quickly in turn)
    auto pending = std::exchange (pendingClick, juce::String());
    auto button = (Item::Button) std::exchange (pendingButton, 0);
    if (pending.isEmpty() || scroller->pressIsScrolling() || e.getDistanceFromDragStart() >= 12
        || (e.getNumberOfClicks() > 1 && button == Item::noButton))
        return;
    if (button == Item::noButton && (e.mods.isCommandDown() || e.mods.isShiftDown()))
        return;     // ctrl/shift-click only changes the selection (several programs, to delete them)
    if (auto* treeItem = tree.findItemFromIdentifierString (pending))
    {
        if (auto* item = dynamic_cast<Item*> (treeItem))
        {
            if (button != Item::noButton)
                item->buttonClicked (button);
            else
                item->clicked();
        }
        else
            treeItem->setOpen (! treeItem->isOpen());     // HeadingItem
    }
}

void LibraryBrowser::timerCallback()
{
    // Keeps the scroll bars in step with opening folders and so on
    if (! scroller->isMoving())
        scroller->syncScrollBar();
    tiles->syncScrollBar();
    if (tileMode && processor.getPackFile() != shownPackFile)
    {
        shownPackFile = processor.getPackFile();     // the loaded pack's tile is highlighted
        tiles->repaint();
    }
    if (processor.selectedPad != hintPad)
        updateHint();      // a pad was picked on the pad grid
    updatePreviewState();

    bool anyOpen = false;
    for (int i = 0; root != nullptr && i < root->getNumSubItems(); ++i)
        anyOpen = anyOpen || root->getSubItem (i)->isOpen();
    collapseButton.setButtonText (anyOpen ? "Collapse all" : "Expand all");
}

//==============================================================================
void LibraryBrowser::setAllOpen (bool open)
{
    if (root == nullptr)
        return;

    // Closing closes everything below as well, except the Programs / Samples headings of a pack,
    // so opening a pack again shows its programs straight away
    std::function<void (juce::TreeViewItem&)> closeAll = [&] (juce::TreeViewItem& item)
    {
        for (int i = 0; i < item.getNumSubItems(); ++i)
            closeAll (*item.getSubItem (i));
        auto* it = dynamic_cast<Item*> (&item);
        if (it == nullptr || ! it->isHeading())
            item.setOpen (false);
    };

    for (int i = 0; i < root->getNumSubItems(); ++i)
    {
        auto* item = root->getSubItem (i);
        if (! open)
            closeAll (*item);
        else if (item->mightContainSubItems())
            item->setOpen (true);       // a pack opens its Programs and Samples headings itself
    }
    scroller->syncScrollBar();
}

void LibraryBrowser::setFavouritesOnly (bool only)
{
    favouritesOnly = only;
    favouritesButton.setToggleState (only, juce::dontSendNotification);
    search.setTextToShowWhenEmpty (tileMode ? "Search packs" : only ? "Search favourites" : "Search programs and samples", Colours::textDim);
    rebuildTree();
}

juce::String LibraryBrowser::favouriteKey (const char* kind, const LibraryPack& pack, const juce::String& path)
{
    return juce::String (kind) + "\t" + pack.file.getFullPathName() + "\t" + path;
}

void LibraryBrowser::toggleFavourite (const juce::String& key)
{
    favourites = Favourites::load();      // keeps what another instance added meanwhile
    if (! favourites.erase (key))
        favourites.insert (key);
    Favourites::save (favourites);
    tree.repaint();
    if (favouritesOnly)       // the item may go: rebuild once its click has been handled
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<LibraryBrowser> (this)]
        {
            if (safe != nullptr)
                safe->rebuildTree();
        });
}

int LibraryBrowser::previewSampleFor (int packIndex, int programIndex)
{
    // MPC expansions ship a render of each program as "[Previews]/<program>.xpm.wav"
    // (sometimes without the .xpm, or in a "Previews" folder)
    if (index == nullptr || packIndex < 0 || packIndex >= (int) index->packs.size())
        return -1;
    auto& pack = index->packs[(size_t) packIndex];
    auto it = previewSamples.find (packIndex);
    if (it == previewSamples.end())
    {
        std::map<juce::String, int> names;
        for (int i = 0; i < pack.samples.size(); ++i)
        {
            auto& path = pack.samples.getReference (i);
            if (! LibraryPack::folderOf (path).containsIgnoreCase ("previews"))
                continue;
            auto name = LibraryPack::displayName (path);
            if (isProgramFileName (name))
                name = name.upToLastOccurrenceOf (".", false, false);
            names.emplace (name.toLowerCase(), i);
        }
        it = previewSamples.emplace (packIndex, std::move (names)).first;
    }
    auto found = it->second.find (LibraryPack::displayName (pack.programs[programIndex]).toLowerCase());
    return found != it->second.end() ? found->second : -1;
}

void LibraryBrowser::togglePreview (const juce::String& key, const SampleRef& preview)
{
    if (previewKey == key)
    {
        processor.stopPreview();
        previewKey.clear();
    }
    else
    {
        previewKey = key;
        previewIdAtClick = processor.getEngine().getSoundingPreview();
        previewSoundId = 0;
        previewClickTime = juce::Time::getMillisecondCounter();
        processor.previewSample (preview);
    }
    tree.repaint();
}

void LibraryBrowser::updatePreviewState()
{
    // The stop button stays until the preview has finished (or another sound replaced it)
    if (previewKey.isEmpty())
        return;
    auto sounding = processor.getEngine().getSoundingPreview();
    bool finished = false;
    if (previewSoundId == 0)
    {
        if (sounding != 0 && sounding != previewIdAtClick)
            previewSoundId = sounding;
        else
            finished = juce::Time::getMillisecondCounter() - previewClickTime > 5000;   // never started
    }
    else
        finished = sounding != previewSoundId;

    if (finished)
    {
        previewKey.clear();
        tree.repaint();
    }
}

void LibraryBrowser::paint (juce::Graphics& g)
{
    paintPanel (g, getLocalBounds().toFloat());

    auto h = headerArea;
    h.removeFromRight (300);
    g.setColour (Colours::text);
    g.setFont (uiFont (17.0f, true));
    g.drawText ("Library", h.removeFromTop (26), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (uiFont (12.5f));
    auto roots = library->getRoots();
    auto status = library->getStatus();
    juce::String where = roots.isEmpty() ? juce::String()
                       : roots.size() == 1 ? roots.getFirst().getFullPathName()
                                           : juce::String (roots.size()) + " folders";
    g.drawText ((where.isEmpty() ? juce::String() : where + "   ") + status,
                h.removeFromTop (18), juce::Justification::centredLeft, true);
}

}
