// Renders the real plugin editor to PNG files (for documentation and visual checks).
// Usage: KaiaUiSnapshot <program/pack/folder> <out dir> [pad index] [library folder]
// With a library folder it also shows the Files tab over it; KAIA_SNAPSHOT_FILTER=<text> adds a
// shot of the Files tab filtered by that text (files-filter.png).
// Set KAIA_CONFIG_DIR to keep it away from your own settings.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "UI/PluginEditor.h"
#include "UI/PadGrid.h"
#include "Model/LoopTemplates.h"

using namespace kaia;

static void pump (int ms)
{
    auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
}

static void save (juce::Component& c, const juce::File& f)
{
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
    f.deleteFile();
    juce::FileOutputStream out (f);
    juce::PNGImageFormat png;
    png.writeImageToStream (img, out);
    std::cout << "wrote " << f.getFullPathName() << "\n";
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 3)
        return 2;

    juce::File target { juce::String (argv[1]) };
    juce::File outDir { juce::String (argv[2]) };
    int pad = argc > 3 ? juce::String (argv[3]).getIntValue() : 0;
    juce::File libraryDir { argc > 4 ? juce::String (argv[4]) : juce::String() };
    outDir.createDirectory();

    KaiaProcessor processor;
    processor.enableAllBuses();
    processor.setRateAndBufferSizeDetails (48000.0, 256);
    processor.prepareToPlay (48000.0, 256);

    processor.openPack (target);
    pump (300);
    for (int i = 0; i < 300 && processor.isLoading(); ++i)
        pump (50);
    pump (200);
    std::cout << "status: " << processor.getStatusMessage() << "\n";

    processor.selectedPad = pad;
    processor.selectedBank = pad / kPadsPerBank;

    // KAIA_SNAPSHOT_DISABLED_PADS=<indices>: switch pads off ("0,1,12": pads 1, 2, 13 of every bank)
    processor.setDisabledSlots (slotsFromPadList (juce::SystemStats::getEnvironmentVariable ("KAIA_SNAPSHOT_DISABLED_PADS", {})));

    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditorAndMakeActive());
    // KAIA_SNAPSHOT_SIZE=WxH: another window size (the interface zooms to fit)
    {
        auto size = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("KAIA_SNAPSHOT_SIZE", "1120x720"), "x", {});
        editor->setSize (juce::jmax (1, size[0].getIntValue()), juce::jmax (1, size[1].getIntValue()));
    }
    editor->setVisible (true);
    pump (300);

    // Play a few pads in the background so some of them light up
    std::atomic<bool> running { true };
    std::thread audio ([&]
    {
        juce::AudioBuffer<float> buffer (processor.getTotalNumOutputChannels(), 256);
        juce::MidiBuffer midi;
        int block = 0;
        std::vector<int> notes;
        for (auto& p : processor.getKit().pads)
            if (p.hasAnySample() && ! p.isKeygroup())
                notes.push_back (p.note);
        while (running)
        {
            midi.clear();
            if (! notes.empty() && block % 18 == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, notes[(size_t) (block / 18) % notes.size()], (juce::uint8) 115), 0);
            ++block;
            processor.processBlock (buffer, midi);
            std::this_thread::sleep_for (std::chrono::milliseconds (5));
        }
    });

    pump (900);
    save (*editor, outDir.getChildFile ("editor.png"));

    // KAIA_SNAPSHOT_KEYS=<seconds>: puts the editor on the screen (Xvfb) and prints every pad hit, with how
    // many voices it has a moment later, to check playing from the keyboard with injected key events
    if (auto seconds = juce::SystemStats::getEnvironmentVariable ("KAIA_SNAPSHOT_KEYS", {}).getIntValue(); seconds > 0)
    {
        running = false;       // no other hits: only blocks without notes from here
        audio.join();
        editor->addToDesktop (0);
        editor->setTopLeftPosition (0, 0);
        pump (300);
        editor->grabKeyboardFocus();
        auto& engine = processor.getEngine();
        std::array<juce::uint32, kMaxPads> hits {};
        std::array<int, kMaxPads> voices {};
        for (int i = 0; i < kMaxPads; ++i)
            hits[(size_t) i] = engine.getPadHitCount (i);
        std::cout << "ready" << std::endl;
        juce::AudioBuffer<float> buffer (processor.getTotalNumOutputChannels(), 256);
        juce::MidiBuffer midi;
        for (auto end = juce::Time::getMillisecondCounter() + (juce::uint32) seconds * 1000; juce::Time::getMillisecondCounter() < end;)
        {
            pump (5);
            midi.clear();
            processor.processBlock (buffer, midi);
            for (int i = 0; i < kMaxPads; ++i)
            {
                if (auto h = engine.getPadHitCount (i); h != std::exchange (hits[(size_t) i], h))
                    std::cout << "hit " << padName (i) << std::endl;
                if (auto v = engine.getPadVoiceCount (i); v != std::exchange (voices[(size_t) i], v))
                    std::cout << padName (i) << " voices " << v << std::endl;
            }
        }
        return 0;
    }

    // KAIA_SNAPSHOT_PAD_SWITCH=1: the pad grid's on/off mode (pads-switch.png)
    if (juce::SystemStats::getEnvironmentVariable ("KAIA_SNAPSHOT_PAD_SWITCH", {}).isNotEmpty())
    {
        std::function<PadGrid* (juce::Component&)> findGrid = [&] (juce::Component& c) -> PadGrid*
        {
            if (auto* g = dynamic_cast<PadGrid*> (&c))
                return g;
            for (auto* child : c.getChildren())
                if (auto* g = findGrid (*child))
                    return g;
            return nullptr;
        };
        if (auto* grid = findGrid (*editor))
        {
            grid->setSwitchMode (true);
            pump (300);
            save (*editor, outDir.getChildFile ("pads-switch.png"));
            grid->setSwitchMode (false);
            pump (200);
        }
    }

    // KAIA_SNAPSHOT_THEMES=1: the editor in every colour theme (theme-NN-<name>.png), then with the
    // pad tint on (theme-NN-<name>-tint.png); the settings go back to the Default theme afterwards
    if (juce::SystemStats::getEnvironmentVariable ("KAIA_SNAPSHOT_THEMES", {}).isNotEmpty())
    {
        if (auto* kaiaEditor = dynamic_cast<KaiaEditor*> (editor.get()))
        {
            juce::SharedResourcePointer<SharedSettings> settings;
            for (auto tint : { false, true })
            {
                settings->get().setValue ("tintPads", tint);
                for (int i = 0; i < (int) themes().size(); ++i)
                {
                    settings->get().setValue ("theme", themes()[(size_t) i].name);
                    kaiaEditor->themeChanged();
                    pump (500);
                    auto name = juce::String (themes()[(size_t) i].name).removeCharacters (" ");
                    save (*editor, outDir.getChildFile ("theme-" + juce::String (i).paddedLeft ('0', 2) + "-" + name
                                                        + (tint ? "-tint" : "") + ".png"));
                }
            }
            settings->get().setValue ("tintPads", false);
            settings->get().setValue ("theme", themes().front().name);
            kaiaEditor->themeChanged();
            pump (300);
        }
    }




    auto click = [&editor] (const juce::String& text)
    {
        auto* kaia = dynamic_cast<KaiaEditor*> (editor.get());
        for (auto* c : (kaia != nullptr ? kaia->getContent() : *editor).getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*> (c))
                if (b->getButtonText() == text)
                    b->triggerClick();
        pump (400);
    };
    // The Loop tab with a template beat playing (loop.png): pattern 1 from the "Funk" template with
    // a little swing, pattern 2 used too, the hi-hat's velocities in the lane
    if (processor.getLoop().pattern().isEmpty())
    {
        auto pads = findDrumPads (processor.getKit(), processor.getTriggerMap(), processor.selectedBank);
        const LoopTemplate* funk = nullptr;
        for (auto& t : loopTemplates())
            if (juce::String (t.name) == "Funk")
                funk = &t;
        processor.editLoop ([&] (Loop& l)
        {
            l.current = 1;
            applyLoopTemplate (l, loopTemplates().front(), pads);
            l.current = 0;
            applyLoopTemplate (l, *funk, pads);
            l.swing = 56;
        });
        if (pads.hat >= 0)
            processor.selectedPad = pads.hat;
        processor.sendChangeMessage();
    }
    processor.setLoopPlaying (true);
    click ("Loop");
    pump (700);
    save (*editor, outDir.getChildFile ("loop.png"));

    // Keys mode over the playing loop (keys.png): a pad of the kit as the instrument (one named like
    // a bass or a tonal sound if there is one), in D minor, a chord held
    {
        auto& kit = processor.getKit();
        int source = -1;
        for (int i = 0; i < (int) kit.pads.size() && source < 0; ++i)
            for (auto word : { "bass", "808", "tom", "synth", "key", "pluck" })
                if (kit.pads[(size_t) i].hasAnySample()
                     && (kit.pads[(size_t) i].name + " " + (kit.pads[(size_t) i].layers.empty() ? juce::String() : kit.pads[(size_t) i].layers.front().name))
                            .containsIgnoreCase (word))
                    source = i;
        if (source < 0)
            source = processor.selectedPad;
        if (source >= 0 && source < (int) kit.pads.size() && kit.pads[(size_t) source].hasAnySample())
        {
            auto& pad = kit.pads[(size_t) source];
            processor.setInstrumentFromPad (pad, pad.name.isNotEmpty() ? pad.name : pad.layers.front().name);
            auto keys = processor.getKeys();
            keys.root = 2;
            keys.scale = findScale ("Minor");
            processor.setKeys (keys);
            processor.setKeysMode (true);
            pump (300);
            for (auto slot : { 0, 2, 4 })
                processor.playKey (keys.noteForSlot (slot), 100);
            pump (500);
            save (*editor, outDir.getChildFile ("keys.png"));
            for (auto slot : { 0, 2, 4 })
                processor.releaseKey (keys.noteForSlot (slot));
            processor.setKeysMode (false);
            pump (200);
        }
    }
    processor.setLoopPlaying (false);

    // Program browser view
    if (! processor.getPrograms().empty())
    {
        click ("Programs");
        save (*editor, outDir.getChildFile ("browser.png"));
    }

    // Library and settings
    if (libraryDir.isDirectory())
    {
        juce::SharedResourcePointer<LibraryService> library;
        library->setRoot (libraryDir);
        // KAIA_SNAPSHOT_LIBRARY2=<dir>: a second library folder
        if (auto second = juce::SystemStats::getEnvironmentVariable ("KAIA_SNAPSHOT_LIBRARY2", {}); juce::File::isAbsolutePath (second))
            library->addRoot (juce::File (second));
        for (int i = 0; i < 100 && library->isScanning(); ++i)
            pump (50);
        click ("Library");
        // Open the first pack so the shot shows programs and samples
        std::function<juce::TreeView* (juce::Component&)> findTree = [&findTree] (juce::Component& c) -> juce::TreeView*
        {
            if (auto* t = dynamic_cast<juce::TreeView*> (&c))
                if (t->isVisible() && t->getParentComponent()->isVisible())
                    return t;
            for (auto* child : c.getChildren())
                if (auto* t = findTree (*child))
                    return t;
            return nullptr;
        };
        if (auto* tree = findTree (*editor))
            if (auto* rootItem = tree->getRootItem())
                for (int i = 0; i < rootItem->getNumSubItems(); ++i)
                    if (auto* pack = rootItem->getSubItem (i); pack->getUniqueName().startsWith ("k:"))
                    {
                        pack->setOpen (true);       // opens its programs and samples too
                        break;
                    }
        pump (300);
        save (*editor, outDir.getChildFile ("library.png"));

        // KAIA_SNAPSHOT_BENCH=1: how long one frame of the scrolling list takes to paint
        if (auto* tree = findTree (*editor); tree != nullptr && juce::SystemStats::getEnvironmentVariable ("KAIA_SNAPSHOT_BENCH", {}) == "1")
        {
            auto* vp = tree->getViewport();
            for (auto scale : { 1.0f, 2.0f })
            {
                juce::Image frame (juce::Image::RGB, juce::roundToInt ((float) tree->getWidth() * scale), juce::roundToInt ((float) tree->getHeight() * scale), true);
                auto maxY = juce::jmax (1, vp->getViewedComponent()->getHeight() - vp->getViewHeight());
                auto start = juce::Time::getMillisecondCounterHiRes();
                constexpr int frames = 200;
                for (int i = 0; i < frames; ++i)
                {
                    vp->setViewPosition (0, (i * 7) % maxY);
                    juce::Graphics g (frame);
                    g.addTransform (juce::AffineTransform::scale (scale));
                    tree->paintEntireComponent (g, true);
                }
                std::cout << "library list: " << (juce::Time::getMillisecondCounterHiRes() - start) / frames
                          << " ms per frame at scale " << scale << "\n";
            }
            vp->setViewPosition (0, 0);
        }

        // The tile view (covers load in the background)
        std::function<juce::Button* (juce::Component&, const juce::String&)> findButton
            = [&findButton] (juce::Component& c, const juce::String& text) -> juce::Button*
        {
            if (auto* b = dynamic_cast<juce::Button*> (&c))
                if (b->getButtonText() == text)
                    return b;
            for (auto* child : c.getChildren())
                if (child->isVisible())
                    if (auto* b = findButton (*child, text))
                        return b;
            return nullptr;
        };
        // KAIA_SNAPSHOT_DELETE=1: deleting programs from the first pack (an .xpn): the first two programs
        // selected, Delete pressed (library-delete.png), then the warning (library-delete-confirm.png)
        // and the rename panel (library-rename.png), all cancelled: nothing is changed
        if (auto* tree = findTree (*editor); tree != nullptr && juce::SystemStats::getEnvironmentVariable ("KAIA_SNAPSHOT_DELETE", {}) == "1")
        {
            std::vector<juce::TreeViewItem*> programs;
            std::function<void (juce::TreeViewItem&)> collect = [&] (juce::TreeViewItem& item)
            {
                for (int i = 0; i < item.getNumSubItems(); ++i)
                {
                    auto* sub = item.getSubItem (i);
                    if (sub->getUniqueName().startsWith ("g:"))
                        programs.push_back (sub);
                    else if (sub->isOpen())
                        collect (*sub);
                }
            };
            collect (*tree->getRootItem());
            for (size_t i = 0; i < programs.size() && i < 2; ++i)
                programs[i]->setSelected (true, i == 0);
            if (auto* browser = tree->findParentComponentOfClass<LibraryBrowser>(); browser != nullptr && ! programs.empty())
            {
                browser->keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
                pump (200);
                save (*editor, outDir.getChildFile ("library-delete.png"));
                if (auto* next = findButton (*editor, "Delete 2..."))
                {
                    next->triggerClick();
                    for (int i = 0; i < 100 && findButton (*editor, "Delete") == nullptr; ++i)
                        pump (50);
                    pump (100);
                    save (*editor, outDir.getChildFile ("library-delete-confirm.png"));
                }
                if (auto* cancel = findButton (*editor, "Cancel"))
                    cancel->triggerClick();
                pump (200);

                // F2: renaming the selected program (library-rename.png), cancelled too
                browser->keyPressed (juce::KeyPress (juce::KeyPress::F2Key));
                pump (200);
                save (*editor, outDir.getChildFile ("library-rename.png"));
                if (auto* cancel = findButton (*editor, "Cancel"))
                    cancel->triggerClick();
                pump (200);
            }
        }

        // The favourites filter (stars come from favourites.txt in the config folder)
        if (auto* favourites = findButton (*editor, "Favourites"))
        {
            favourites->triggerClick();
            pump (200);
            save (*editor, outDir.getChildFile ("library-favourites.png"));
            favourites->triggerClick();
            pump (200);
        }

        if (auto* tilesButton = findButton (*editor, "Tiles"))
        {
            tilesButton->triggerClick();
            for (int i = 0; i < 5; ++i)
            {
                editor->createComponentSnapshot (editor->getLocalBounds());    // painting asks for the covers
                pump (300);
            }
            save (*editor, outDir.getChildFile ("library-tiles.png"));
            if (auto* b = findButton (*editor, "List"))
                b->triggerClick();
            pump (200);
        }

        // The Files tab over the same folder: the first folder open, then filtered
        FileBrowser::setRootFolder (libraryDir);
        click ("Files");
        if (auto* tree = findTree (*editor))
            if (auto* rootItem = tree->getRootItem(); rootItem != nullptr && rootItem->getNumSubItems() > 0)
                rootItem->getSubItem (0)->setOpen (true);
        pump (300);
        save (*editor, outDir.getChildFile ("files.png"));
        if (auto filter = juce::SystemStats::getEnvironmentVariable ("KAIA_SNAPSHOT_FILTER", {}); filter.isNotEmpty())
        {
            std::function<SearchBox* (juce::Component&)> findBox = [&findBox] (juce::Component& c) -> SearchBox*
            {
                if (auto* box = dynamic_cast<SearchBox*> (&c); box != nullptr && box->getParentComponent()->isVisible())
                    return box;
                for (auto* child : c.getChildren())
                    if (auto* box = findBox (*child))
                        return box;
                return nullptr;
            };
            if (auto* box = findBox (*editor))
            {
                box->setText (filter, true);
                pump (2000);
                save (*editor, outDir.getChildFile ("files-filter.png"));
                box->setText ({}, true);
                pump (300);
            }
        }
    }
    click ("Settings");
    save (*editor, outDir.getChildFile ("settings.png"));

    // The end of the settings (themes): settings-themes.png
    std::function<juce::Viewport* (juce::Component&)> findViewport = [&findViewport] (juce::Component& c) -> juce::Viewport*
    {
        if (auto* v = dynamic_cast<juce::Viewport*> (&c))
            if (dynamic_cast<SettingsPanel*> (v->getParentComponent()) != nullptr && v->getParentComponent()->isVisible())
                return v;
        for (auto* child : c.getChildren())
            if (auto* v = findViewport (*child))
                return v;
        return nullptr;
    };
    if (auto* viewport = findViewport (*editor))
    {
        viewport->setViewPosition (0, viewport->getViewedComponent()->getHeight());
        pump (300);
        save (*editor, outDir.getChildFile ("settings-themes.png"));
        // The About card over the settings: about.png
        if (auto* settings = dynamic_cast<SettingsPanel*> (viewport->getParentComponent()))
        {
            settings->showAbout (true);
            pump (300);
            save (*editor, outDir.getChildFile ("about.png"));
            settings->showAbout (false);
        }
        viewport->setViewPosition (0, 0);
    }

    running = false;
    audio.join();
    editor.reset();
    processor.releaseResources();
    return 0;
}
