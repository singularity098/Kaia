#include "PluginEditor.h"

#include <KaiaLogo.h>

namespace kaia
{

KaiaEditor::KaiaEditor (KaiaProcessor& p)
    : AudioProcessorEditor (p),
      processor (p),
      masterAttachment (p.getParameters(), "master", masterSlider),
      padGrid (p),
      padEditor (p),
      browser (p),
      library (p),
      files (p),
      settingsPanel (p),
      loopEditor (p)
{
    setLookAndFeel (&lookAndFeel);
    setWantsKeyboardFocus (true);
    addAndMakeVisible (content);
   #if JUCE_LINUX
    addMouseListener (&cursorRefresher, true);
   #endif

    loadWordmark();

    openButton.setTooltip ("Open an MPC program (.xpm, .pgm), an expansion (.xpn), a folder, or audio files");
    openButton.onClick = [this] { showOpenMenu(); };
    browseButton.setTooltip ("Show the programs of the open expansion or folder");
    browseButton.onClick = [this] { togglePanel (Panel::Programs); };
    loopButton.setTooltip ("Drum loop: light up steps on a grid to make a pattern with the pads");
    loopButton.onClick = [this] { togglePanel (Panel::Loop); };
    filesButton.setTooltip ("Explore a folder on disk as it is: hear samples, drag them onto pads, load programs");
    filesButton.onClick = [this] { togglePanel (Panel::Files); };
    libraryButton.setTooltip ("Browse your whole library: presets, expansions, programs, pads and samples");
    libraryButton.onClick = [this] { togglePanel (Panel::Library); };
    settingsButton.setTooltip ("Drum module, library folder, theme");
    settingsButton.onClick = [this] { togglePanel (Panel::Settings); };
    prevButton.setTooltip ("Previous program");
    nextButton.setTooltip ("Next program");
    prevButton.onClick = [this] { processor.stepProgram (-1); };
    nextButton.onClick = [this] { processor.stepProgram (1); };
    panicButton.setTooltip ("Stop all sounds (and the loop)");
    panicButton.onClick = [this]
    {
        processor.setLoopPlaying (false);
        processor.getEngine().allSoundOff();
    };
    relinkButton.setTooltip ("Find missing samples in a folder you choose");
    relinkButton.onClick = [this] { chooseRelinkFolder(); };
    routingButton.setTooltip ("Route pads to the plugin's aux outputs for multi-track mixing");
    routingButton.onClick = [this] { showRoutingMenu(); };

    for (auto* b : { &openButton, &loopButton, &filesButton, &libraryButton, &browseButton, &prevButton, &nextButton, &panicButton, &relinkButton, &routingButton, &settingsButton })
        content.addAndMakeVisible (b);

    kitLabel.setFont (uiFont (19.0f, true));
    kitLabel.setColour (juce::Label::textColourId, Colours::text);
    kitLabel.setMinimumHorizontalScale (0.6f);
    kitLabel.getProperties().set (inkLabelProperty, Colours::gradient);
    formatLabel.setFont (uiFont (12.0f));
    formatLabel.setColour (juce::Label::textColourId, Colours::textDim);
    statusLabel.setFont (uiFont (13.0f));
    statusLabel.setMinimumHorizontalScale (0.7f);
    voicesLabel.setFont (uiFont (12.0f));
    voicesLabel.setColour (juce::Label::textColourId, Colours::textDim);
    voicesLabel.setJustificationType (juce::Justification::centredRight);
    for (auto* l : { &kitLabel, &formatLabel, &statusLabel, &voicesLabel })
        content.addAndMakeVisible (l);

    coverButton.setTooltip ("Show the programs of this expansion");
    coverButton.onClick = [this] { togglePanel (Panel::Programs); };
    content.addChildComponent (coverButton);

    logoLink.setTooltip ("Kaia on GitHub: github.com/singularity098/kaia");
    logoLink.setWantsKeyboardFocus (false);
    content.addAndMakeVisible (logoLink);

    masterSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    masterSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    masterSlider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    masterSlider.setDoubleClickReturnValue (true, 0.0);
    masterSlider.setTooltip ("Master volume");
    masterSlider.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
    masterSlider.setPopupDisplayEnabled (true, true, &content);
    content.addAndMakeVisible (masterSlider);

    padGrid.onPadSelected = [this] (int pad)
    {
        processor.selectedPad = pad;
        padGrid.refresh();
        padEditor.refresh();
    };
    padGrid.onPadMenu = [this] (int pad, juce::Point<int> pos) { showPadMenu (pad, pos); };
    padGrid.isInterestedInDrag = [] (const juce::var& d) { return LibraryBrowser::isLibraryDrag (d); };
    padGrid.onDrop = [this] (int pad, const juce::var& d, bool asLayer)
    {
        if (processor.isKeysMode())
        {
            library.dropAsInstrument (d);
            return;
        }
        processor.selectedPad = pad;
        library.dropOnPad (d, pad, asLayer);
        padGrid.refresh();
    };
    padGrid.onChooseInstrumentProgram = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a keygroup program", lastFolder(), "*.xpm;*.XPM");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (file.existsAsFile())
                processor.loadInstrumentProgram ({ file, {} });
        });
    };
    content.addAndMakeVisible (padGrid);

    padEditor.onLoadSampleRequest = [this] (int pad) { chooseSamplesForPad (pad, KaiaProcessor::AssignMode::Append, 0); };
    padEditor.onReplaceLayerRequest = [this] (int pad, int layer) { chooseSamplesForPad (pad, KaiaProcessor::AssignMode::ReplaceLayer, layer); };
    content.addAndMakeVisible (padEditor);

    browser.onClose = [this] { showPanel (Panel::PadEditor); };
    content.addChildComponent (browser);
    library.onClose = [this] { showPanel (Panel::PadEditor); };
    library.onChooseFolder = [this] { chooseLibraryFolder(); };
    content.addChildComponent (library);
    files.onClose = [this] { showPanel (Panel::PadEditor); };
    files.onChooseFolder = [this] { chooseFilesFolder(); };
    content.addChildComponent (files);
    loopEditor.onPadSelected = [this] (int pad)
    {
        processor.selectedPad = pad;
        padGrid.refresh();
        padEditor.refresh();
    };
    content.addChildComponent (loopEditor);
    settingsPanel.onClose = [this] { showPanel (Panel::PadEditor); };
    settingsPanel.onChooseLibraryFolder = [this] { chooseLibraryFolder(); };
    settingsPanel.onChooseFilesFolder = [this] { chooseFilesFolder(); };
    settingsPanel.onThemeChanged = [this] { themeChanged(); };
    content.addChildComponent (settingsPanel);
    content.addChildComponent (updateNotice);
    settings().addChangeListener (this);

    processor.addChangeListener (this);

    // Any size a host or the window manager asks for (free aspect ratio, full screen): the content
    // zooms to fit, so only a floor against unusably small windows is needed
    constrainer.setMinimumSize (kMinLayoutWidth / 2, kMinLayoutHeight / 2);
    constrainer.setMaximumSize (16384, 16384);
    int savedWidth = processor.editorWidth.load(), savedHeight = processor.editorHeight.load();
    setConstrainer (&constrainer);
    setResizable (true, true);
    setSize (juce::jlimit (kMinLayoutWidth / 2, 16384, savedWidth), juce::jlimit (kMinLayoutHeight / 2, 16384, savedHeight));
    sizeRestored = true;

    refreshAll();
    startTimerHz (15);
}

KaiaEditor::~KaiaEditor()
{
   #if JUCE_LINUX
    removeMouseListener (&cursorRefresher);
   #endif
    processor.cancelMidiLearn();
    settings().removeChangeListener (this);
    processor.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

//==============================================================================
void KaiaEditor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    // Settings changed (maybe by another instance): pick up a new theme or pad tint
    if (source == &settings())
    {
        // Compared with what this window shows: the Colours are shared by every open editor, so the one
        // the theme was changed in has already set them
        if (savedTheme() != shownTheme || savedTintPads() != shownTint)
            themeChanged();
        if (zoomForSize (getWidth(), getHeight(), savedZoomWithWindow()) != zoom)
            resized();
        return;
    }
    refreshAll();
}

void KaiaEditor::themeChanged()
{
    applyTheme (savedTheme(), savedTintPads());
    lookAndFeel.applyColours();
    restyleComponents (*this, shownColours);
    shownTheme = Colours::theme;
    shownTint = Colours::tintPads;
    shownColours = ThemeSnapshot::current();
    kitLabel.getProperties().set (inkLabelProperty, Colours::gradient);
    loadWordmark();
    sendLookAndFeelChange();
    settingsPanel.refresh();
    refreshAll();
}

void KaiaEditor::loadWordmark()
{
    wordmark = juce::Drawable::createFromSVGString (juce::String::fromUTF8 (KaiaLogoData::kaiawordmark_svg, KaiaLogoData::kaiawordmark_svgSize));
    if (wordmark != nullptr)
        wordmark->replaceColour (juce::Colours::white, Colours::text);
}

void KaiaEditor::updateCover()
{
    // Decoding the artwork only when the pack changes
    auto& info = processor.getPackInfo();
    auto key = processor.getPackFile().getFullPathName() + ":" + juce::String ((juce::int64) info.image.getSize());
    if (key == shownCoverKey)
        return;
    shownCoverKey = key;

    auto image = info.image.isEmpty() ? juce::Image()
                                      : juce::ImageFileFormat::loadFrom (info.image.getData(), info.image.getSize());
    if (image.isValid())
        coverButton.setImages (false, true, true, image, 1.0f, {}, image, 0.85f, {}, image, 0.7f, {});
    coverButton.setVisible (image.isValid());
}

void KaiaEditor::refreshAll()
{
    updateCover();
    auto& kit = processor.getKit();
    kitLabel.setText (kit.name.isNotEmpty() ? kit.name : "Untitled", juce::dontSendNotification);

    juce::String info = kit.formatName;
    auto& programs = processor.getPrograms();
    if (! programs.empty() && processor.getCurrentProgramIndex() >= 0)
        info << (info.isNotEmpty() ? "   " : "") << (processor.getCurrentProgramIndex() + 1) << " / " << (int) programs.size()
             << "  in  " << processor.getPackInfo().title;
    formatLabel.setText (info, juce::dontSendNotification);

    statusLabel.setText (processor.getStatusMessage(), juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, processor.lastLoadFailed() ? Colours::error : Colours::textDim);
    statusLabel.setTooltip (processor.getWarnings().joinIntoString ("\n"));

    prevButton.setEnabled (programs.size() > 1);
    nextButton.setEnabled (programs.size() > 1);
    browseButton.setEnabled (! programs.empty());
    relinkButton.setVisible (kit.countMissing() > 0);

    padGrid.refresh();
    padEditor.refresh();
    if (browser.isVisible())
        browser.refresh();
    if (loopEditor.isVisible())
        loopEditor.refresh();
    layoutContent();
    content.repaint();
}

void KaiaEditor::timerCallback()
{
    auto& engine = processor.getEngine();
    auto voices = engine.getActiveVoiceCount();
    voicesLabel.setText (juce::String (voices) + (voices == 1 ? " voice" : " voices"), juce::dontSendNotification);

    // Incoming MIDI notes: the footer shows the last one and flashes on every hit
    auto lastNote = engine.getLastInputNote();
    if (lastNote != shownInputNote)
    {
        shownInputNote = lastNote;
        midiFlash = 1.0f;
        content.repaint (midiArea);
    }
    else if (midiFlash > 0.0f)
    {
        midiFlash = midiFlash < 0.05f ? 0.0f : midiFlash * 0.7f;
        content.repaint (midiArea);
    }

    auto loading = processor.isLoading();
    auto progress = loading ? processor.getLoadProgress() : 0.0f;
    if (loading != wasLoading || std::abs (progress - shownProgress) > 0.01f)
    {
        wasLoading = loading;
        shownProgress = progress;
        content.repaint (progressArea);
    }
}

//==============================================================================
static constexpr int kLogoWidth = 196;     // the logo at the left of the header

float KaiaEditor::zoomForSize (int width, int height, bool zoomWithWindow)
{
    if (width <= 0 || height <= 0)
        return 1.0f;
    // Larger than the default size in both directions: zoom up (keeps the default proportions of
    // text to space; the longer side gets the extra room)
    auto up = juce::jmin ((float) width / (float) kDesignWidth, (float) height / (float) kDesignHeight);
    if (zoomWithWindow && up > 1.0f)
        return up;
    // Below the smallest layout: shrink so everything still fits
    auto down = juce::jmin ((float) width / (float) kMinLayoutWidth, (float) height / (float) kMinLayoutHeight);
    return juce::jlimit (0.25f, 1.0f, down);
}

void KaiaEditor::resized()
{
    auto w = getWidth(), h = getHeight();
    zoom = zoomForSize (w, h, savedZoomWithWindow());
    content.setTransform (juce::AffineTransform::scale (zoom));
    content.setBounds (0, 0, (int) std::ceil ((float) w / zoom), (int) std::ceil ((float) h / zoom));
    // Remembered per instance (and with the project), so the window reopens at this size
    if (sizeRestored)
    {
        processor.editorWidth = w;
        processor.editorHeight = h;
    }
}

void KaiaEditor::parentSizeChanged()
{
    // Only directly inside a plugin wrapper's window: the standalone app lays the editor out in its
    // own window itself (with room for its notice bar)
    auto* parent = getParentComponent();
    if (parent == nullptr || ! parent->isOnDesktop()
        || processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        return;
    auto area = getLocalArea (parent, parent->getLocalBounds());
    if (area.getWidth() > 0 && area.getHeight() > 0
        && (area.getWidth() != getWidth() || area.getHeight() != getHeight()))
        setBoundsConstrained (getBounds().withSize (area.getWidth(), area.getHeight()));
}

bool KaiaEditor::keyPressed (const juce::KeyPress& key)
{
    return padGrid.keyDown (key);
}

bool KaiaEditor::keyStateChanged (bool isKeyDown)
{
    if (! isKeyDown)
        padGrid.releaseLiftedKeys();
    return false;
}

void KaiaEditor::focusOfChildComponentChanged (FocusChangeType)
{
    if (! hasKeyboardFocus (true))
        padGrid.releaseAllKeys();
}

void KaiaEditor::parentHierarchyChanged()
{
    // The app plays from the keyboard right away; in a host the window has to be clicked first, so
    // opening Kaia doesn't take the keyboard from the host
    if (processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<KaiaEditor> (this)]
        {
            if (safe != nullptr && safe->isShowing() && ! safe->hasKeyboardFocus (true))
                safe->grabKeyboardFocus();
        });
}

void KaiaEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);      // only seen in the rounding gap at the right/bottom edge
}

void KaiaEditor::paintContent (juce::Graphics& g)
{
    g.fillAll (Colours::background);

    if (Colours::gradient)
    {
        // Gradient themes: faint glows in two corners instead of filled header and footer bars
        auto& theme = themes()[(size_t) Colours::theme];
        auto w = (float) content.getWidth(), h = (float) content.getHeight();
        auto glow = [&g] (juce::uint32 argb, juce::Point<float> centre, float radius)
        {
            if ((argb >> 24) == 0)
                return;
            juce::Colour c (argb);
            g.setGradientFill (juce::ColourGradient (c, centre, c.withAlpha (0.0f), centre.translated (radius, 0.0f), true));
            g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre));
        };
        glow (theme.glowA, { w * 0.85f, 0.0f }, w * 0.62f);
        glow (theme.glowB, { 0.0f, h }, w * 0.5f);
    }
    else
    {
        g.setColour (Colours::panel);
        g.fillRect (headerArea);
        g.fillRect (footerArea);
    }
    g.setColour (Colours::outline);
    g.drawHorizontalLine (headerArea.getBottom(), 0.0f, (float) content.getWidth());
    g.drawHorizontalLine (footerArea.getY(), 0.0f, (float) content.getWidth());

    // Logo: a K made of pads (the arms lit in the accent colour) and the wordmark
    // (Resources/Logo, tools/make_logo.py: a 4x5 grid of 24-unit pads on a 28-unit pitch, 136 units tall)
    {
        auto logo = headerArea.withWidth (kLogoWidth).reduced (16, 0).toFloat();
        const float height = 40.0f, unit = height / 136.0f;
        auto icon = logo.removeFromLeft (108.0f * unit).withSizeKeepingCentre (108.0f * unit, height);
        static const char* const padK[] = { "X..X", "X.X.", "XX..", "X.X.", "X..X" };
        for (int row = 0; row < 5; ++row)
        {
            for (int col = 0; col < 4; ++col)
            {
                auto on = padK[row][col] == 'X';
                // Gradient themes: the arms run along the gradient, top right to bottom right
                g.setColour (! on ? Colours::panelRaised : col == 0 ? Colours::text
                                  : Colours::gradient ? inkAt ((float) row / 4.0f) : Colours::accent);
                g.fillRoundedRectangle (icon.getX() + (float) col * 28.0f * unit, icon.getY() + (float) row * 28.0f * unit,
                                        24.0f * unit, 24.0f * unit, 5.0f * unit);
            }
        }

        if (wordmark != nullptr)
        {
            logo.removeFromLeft (40.0f * unit);
            auto capHeight = 56.0f * unit;      // a little larger than in the SVG logo: thin strokes at this size
            auto bounds = wordmark->getDrawableBounds();
            wordmark->drawWithin (g, logo.withSizeKeepingCentre (logo.getWidth(), capHeight)
                                         .withWidth (bounds.getWidth() * capHeight / bounds.getHeight()),
                                  juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid, 1.0f);
        }
    }

    if (wasLoading)
    {
        auto r = progressArea.toFloat();
        g.setColour (Colours::panelRaised);
        g.fillRoundedRectangle (r, 3.0f);
        setInk (g, r);
        g.fillRoundedRectangle (r.withWidth (juce::jmax (6.0f, r.getWidth() * shownProgress)), 3.0f);
    }

    // Last MIDI note received
    {
        auto r = midiArea.toFloat();
        g.setColour (Colours::panelRaised.interpolatedWith (Colours::accent, (Colours::gradient ? 0.25f : 0.45f) * midiFlash));
        g.fillRoundedRectangle (r, 5.0f);
        if (Colours::gradient)
        {
            drawInkOutline (g, r.reduced (0.5f), 5.0f);
        }
        else
        {
            g.setColour (midiFlash > 0.0f ? Colours::accent : Colours::outline);
            g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
        }

        // One line: "MIDI  38  D1  vel 100"
        auto inner = midiArea.reduced (8, 2);
        g.setColour (Colours::textDim);
        g.setFont (uiFont (10.0f, true));
        g.drawText ("MIDI", inner.removeFromLeft (28), juce::Justification::centredLeft);

        bool any = shownInputNote != 0;
        auto note = (int) (shownInputNote & 0x7f);
        auto numberArea = inner.removeFromLeft (30);
        g.setColour (any ? Colours::text : Colours::textDim);
        g.setFont (uiFont (17.0f, true));
        if (any && Colours::gradient)
            drawInkText (g, juce::String (note), numberArea, juce::Justification::centred);
        else
            g.drawText (any ? juce::String (note) : juce::String ("--"), numberArea, juce::Justification::centred);

        if (any)
        {
            g.setFont (uiFont (11.0f));
            g.setColour (Colours::textDim);
            auto velocity = "vel " + juce::String (processor.getEngine().getLastInputVelocity());
            g.drawText (juce::MidiMessage::getMidiNoteName (note, true, true, 3) + "  " + velocity, inner,
                        juce::Justification::centredRight, true);
        }
    }

    g.setColour (Colours::textDim);
    g.setFont (uiFont (11.0f));
    g.drawText ("MASTER", masterSlider.getBounds().translated (0, 0).withY (headerArea.getBottom() - 14).withHeight (12),
                juce::Justification::centred);
}

void KaiaEditor::paintContentOver (juce::Graphics& g)
{
    // Phosphor: faint CRT scanlines over everything (only the rows being repainted)
    if (! themes()[(size_t) Colours::theme].scanlines)
        return;
    auto clip = g.getClipBounds();
    g.setColour (juce::Colours::black.withAlpha (0.16f));
    for (int y = clip.getY() - clip.getY() % 3; y < clip.getBottom(); y += 3)
        g.fillRect (clip.getX(), y, clip.getWidth(), 1);
}

void KaiaEditor::layoutContent()
{
    auto r = content.getLocalBounds();
    headerArea = r.removeFromTop (64);
    footerArea = r.removeFromBottom (40);

    auto h = headerArea.reduced (12, 10);
    logoLink.setBounds (headerArea.withWidth (kLogoWidth).reduced (12, 10));
    h.removeFromLeft (kLogoWidth - 20);
    auto nav = [&h] (juce::Component& c, int w) { c.setBounds (h.removeFromLeft (w).withSizeKeepingCentre (w, 38)); };
    // Tabs; the program arrows sit next to Programs, which they step through
    nav (openButton, 66);
    h.removeFromLeft (6);
    nav (loopButton, 60);
    h.removeFromLeft (6);
    nav (filesButton, 62);
    h.removeFromLeft (6);
    nav (libraryButton, 74);
    h.removeFromLeft (6);
    nav (browseButton, 88);
    h.removeFromLeft (4);
    nav (prevButton, 34);
    h.removeFromLeft (4);
    nav (nextButton, 34);
    h.removeFromLeft (14);

    masterSlider.setBounds (h.removeFromRight (52).withTrimmedBottom (10).expanded (0, 6));
    h.removeFromRight (12);

    if (coverButton.isVisible() && h.getWidth() >= 220)
    {
        coverButton.setBounds (h.removeFromLeft (h.getHeight() + 6).expanded (0, 4).withTrimmedRight (6));
        h.removeFromLeft (8);
    }
    else
    {
        coverButton.setBounds ({});
    }
    kitLabel.setBounds (h.removeFromTop (22));
    formatLabel.setBounds (h);

    // Footer: Stop and the last MIDI note on the left, status in the middle, tools on the right
    auto f = footerArea.reduced (12, 5);
    auto narrow = f.getWidth() < 860;     // near the minimum editor width
    panicButton.setBounds (f.removeFromLeft (58));
    f.removeFromLeft (8);
    midiArea = f.removeFromLeft (narrow ? 132 : 158);
    f.removeFromLeft (12);
    routingButton.setBounds (f.removeFromRight (84));
    f.removeFromRight (6);
    settingsButton.setBounds (f.removeFromRight (84));
    f.removeFromRight (6);
    if (relinkButton.isVisible())
    {
        relinkButton.setBounds (f.removeFromRight (84));
        f.removeFromRight (6);
    }
    progressArea = f.removeFromRight (narrow ? 80 : 120).reduced (0, 11);
    f.removeFromRight (10);
    voicesLabel.setBounds (f.removeFromRight (70));
    f.removeFromRight (10);
    statusLabel.setBounds (f);

    auto body = r.reduced (12, 12);
    auto gridW = juce::jmin ((int) (body.getWidth() * 0.44), body.getHeight() - 38 + 0);
    auto left = body.removeFromLeft (juce::jmax (360, gridW));
    padGrid.setBounds (left);
    body.removeFromLeft (14);
    padEditor.setBounds (body);
    browser.setBounds (body);
    library.setBounds (body);
    files.setBounds (body);
    settingsPanel.setBounds (body);
    loopEditor.setBounds (body);

    // Over the bottom of the body, above the footer
    updateNotice.setBounds (content.getLocalBounds().withSizeKeepingCentre (juce::jmin (440, content.getWidth() - 24), 40)
                                .withBottomY (footerArea.getY() - 10));
    updateNotice.setAlwaysOnTop (true);
}

//==============================================================================
void KaiaEditor::showPanel (Panel panel)
{
    currentPanel = panel;
    padEditor.setVisible (panel == Panel::PadEditor);
    browser.setVisible (panel == Panel::Programs);
    library.setVisible (panel == Panel::Library);
    files.setVisible (panel == Panel::Files);
    settingsPanel.setVisible (panel == Panel::Settings);
    loopEditor.setVisible (panel == Panel::Loop);
    loopButton.setToggleState (panel == Panel::Loop, juce::dontSendNotification);
    browseButton.setToggleState (panel == Panel::Programs, juce::dontSendNotification);
    libraryButton.setToggleState (panel == Panel::Library, juce::dontSendNotification);
    filesButton.setToggleState (panel == Panel::Files, juce::dontSendNotification);
    settingsButton.setToggleState (panel == Panel::Settings, juce::dontSendNotification);
}

void KaiaEditor::chooseLibraryFolder()
{
    // The library folders: add one, or remove or open one of them. No folder yet: straight to the chooser.
    juce::SharedResourcePointer<LibraryService> service;
    auto roots = service->getRoots();
    if (roots.isEmpty())
    {
        addLibraryFolder();
        return;
    }

    juce::PopupMenu m;
    m.addSectionHeader ("Library folders (Kaia only reads them)");
    for (int i = 0; i < roots.size(); ++i)
    {
        juce::PopupMenu folder;
        folder.addItem (1000 + i, "Remove from the library");
        folder.addItem (2000 + i, "Show in file manager", roots[i].isDirectory());
        m.addSubMenu (roots[i].getFullPathName() + (roots[i].isDirectory() ? juce::String() : "  (not found)"), folder);
    }
    m.addSeparator();
    m.addItem (1, "Add folder...");
    juce::Component::SafePointer<KaiaEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, roots] (int r)
    {
        if (safe == nullptr)
            return;
        juce::SharedResourcePointer<LibraryService> lib;
        if (r == 1)
            safe->addLibraryFolder();
        else if (r >= 1000 && r < 1000 + roots.size())
            lib->removeRoot (roots[r - 1000]);
        else if (r >= 2000 && r < 2000 + roots.size())
            roots[r - 2000].revealToUser();
    });
}

void KaiaEditor::addLibraryFolder()
{
    juce::SharedResourcePointer<LibraryService> service;
    auto roots = service->getRoots();
    auto start = ! roots.isEmpty() && roots.getLast().isDirectory() ? roots.getLast().getParentDirectory() : lastFolder();
    chooser = std::make_unique<juce::FileChooser> ("Add a library folder (expansions, program folders, samples)", start);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
    {
        auto dir = fc.getResult();
        if (! dir.isDirectory())
            return;
        juce::SharedResourcePointer<LibraryService> lib;
        lib->addRoot (dir);
        showPanel (Panel::Library);
    });
}

void KaiaEditor::chooseFilesFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose the folder the Files tab starts in", FileBrowser::rootFolder());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
    {
        auto dir = fc.getResult();
        if (! dir.isDirectory())
            return;
        FileBrowser::setRootFolder (dir);
        settingsPanel.refresh();
        files.refresh();
        showPanel (Panel::Files);
    });
}

void KaiaEditor::savePresetDialog()
{
    presetDialog = std::make_unique<juce::AlertWindow> ("Save preset",
                                                        "Saved in " + UserFiles::presetsDirectory().getFullPathName()
                                                        + ".\nThe preset refers to the samples where they are; nothing in your library is changed.",
                                                        juce::MessageBoxIconType::NoIcon, this);
    presetDialog->addTextEditor ("name", processor.getKit().name, "Name");
    presetDialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    presetDialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    // The callback also runs after the editor was closed with the dialog open
    presetDialog->enterModalState (true, juce::ModalCallbackFunction::create ([this, safeThis = juce::Component::SafePointer<KaiaEditor> (this)] (int result)
    {
        if (safeThis == nullptr)
            return;
        auto name = presetDialog != nullptr ? presetDialog->getTextEditorContents ("name").trim() : juce::String();
        presetDialog.reset();
        if (result != 1 || name.isEmpty())
            return;

        auto save = [this, name]
        {
            juce::String error;
            processor.savePreset (name, error);
            if (library.isVisible())
                library.refresh();
        };

        if (! Presets::fileFor (name).existsAsFile())
        {
            save();
            return;
        }
        auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, "Replace preset",
                                                                    "A preset called \"" + name + "\" already exists. Replace it?",
                                                                    "Replace", "Cancel", this);
        juce::AlertWindow::showAsync (options, [save, safe = juce::Component::SafePointer<KaiaEditor> (this)] (int r)
        {
            if (r == 1 && safe != nullptr)
                save();
        });
    }), false);
}

juce::File KaiaEditor::lastFolder()
{
    juce::File f (settings().getValue ("lastFolder"));
    return f.isDirectory() ? f : juce::File::getSpecialLocation (juce::File::userHomeDirectory);
}

juce::StringArray KaiaEditor::getRecents()
{
    return Recents::list (settings());
}

void KaiaEditor::addRecent (const juce::File& f)
{
    settings().setValue ("lastFolder", (f.isDirectory() ? f : f.getParentDirectory()).getFullPathName());
    Recents::add (settings(), f);
}

void KaiaEditor::showOpenMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Open program, expansion or samples...");
    menu.addItem (2, "Open folder...");
    menu.addSeparator();

    auto recents = getRecents();
    juce::PopupMenu recentMenu;
    for (int i = 0; i < recents.size(); ++i)
    {
        juce::File f (recents[i]);
        recentMenu.addItem (100 + i, f.getFileName() + "   (" + f.getParentDirectory().getFullPathName() + ")", f.exists());
    }
    menu.addSubMenu ("Recent", recentMenu, ! recents.isEmpty());

    auto presets = Presets::list();
    juce::PopupMenu presetMenu;
    for (int i = 0; i < (int) presets.size(); ++i)
        presetMenu.addItem (1000 + i, presets[(size_t) i].name);
    menu.addSubMenu ("Presets", presetMenu, ! presets.empty());
    menu.addSeparator();
    menu.addItem (4, "Save preset...");
    menu.addItem (3, "New empty kit");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (openButton),
                        [this, safe = juce::Component::SafePointer<KaiaEditor> (this), recents, presets] (int result)
    {
        if (safe == nullptr)
            return;
        if (result == 1) chooseFiles (false);
        else if (result == 2) chooseFiles (true);
        else if (result == 3) processor.newEmptyKit();
        else if (result == 4) savePresetDialog();
        else if (result >= 1000 && result - 1000 < (int) presets.size())
            processor.loadPreset (presets[(size_t) (result - 1000)].file);
        else if (result >= 100 && result - 100 < recents.size())
        {
            juce::File f (recents[result - 100]);
            addRecent (f);
            processor.openPack (f);
        }
    });
}

void KaiaEditor::chooseFiles (bool folders)
{
    auto chooserFlags = juce::FileBrowserComponent::openMode
                      | (folders ? juce::FileBrowserComponent::canSelectDirectories
                                 : juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems);

    chooser = std::make_unique<juce::FileChooser> (folders ? "Open a folder of MPC programs or samples" : "Open an MPC program, expansion or samples",
                                                   lastFolder(), folders ? juce::String() : KitLoader::fileFilter());
    chooser->launchAsync (chooserFlags, [this] (const juce::FileChooser& fc)
    {
        auto results = fc.getResults();
        if (results.isEmpty())
            return;
        addRecent (results[0]);
        if (results.size() == 1)
            processor.openPack (results[0]);
        else
            processor.loadAudioFiles (results);
    });
}

void KaiaEditor::chooseSamplesForPad (int pad, KaiaProcessor::AssignMode mode, int layer)
{
    chooser = std::make_unique<juce::FileChooser> ("Choose samples", lastFolder(), "*.wav;*.WAV;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.snd;*.SND");
    auto chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                      | (mode == KaiaProcessor::AssignMode::ReplaceLayer ? 0 : juce::FileBrowserComponent::canSelectMultipleItems);
    chooser->launchAsync (chooserFlags, [this, pad, mode, layer] (const juce::FileChooser& fc)
    {
        auto results = fc.getResults();
        if (results.isEmpty())
            return;
        settings().setValue ("lastFolder", results[0].getParentDirectory().getFullPathName());
        processor.assignSamplesToPad (pad, results, mode, layer);
    });
}

void KaiaEditor::chooseRelinkFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose the folder that contains the missing samples", lastFolder());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
    {
        if (fc.getResult().isDirectory())
            processor.relinkMissingSamples (fc.getResult());
    });
}

void KaiaEditor::showRoutingMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Pad outputs");
    menu.addItem (1, "All pads to Main");
    menu.addItem (2, "Pads 1-16 of each bank to Aux 1-16");
    menu.addItem (3, "Each loaded pad to its own Aux output");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (routingButton),
                        [this, safe = juce::Component::SafePointer<KaiaEditor> (this)] (int result)
    {
        if (safe != nullptr && result > 0)
            processor.routeOutputs (result - 1);
    });
}

void KaiaEditor::showPadMenu (int pad, juce::Point<int>)
{
    auto& kit = processor.getKit();
    if (pad < 0 || pad >= (int) kit.pads.size())
        return;
    bool hasLayers = ! kit.pads[(size_t) pad].layers.empty();

    juce::PopupMenu menu;
    menu.addSectionHeader (kit.pads[(size_t) pad].isKeygroup() ? "Keygroup " + juce::String (pad + 1) : "Pad " + padName (pad));
    menu.addItem (1, "Load sample(s)...");
    menu.addItem (2, "Add layer(s)...", (int) kit.pads[(size_t) pad].layers.size() < kMaxLayers);
    menu.addSeparator();
    menu.addItem (3, "Copy pad", hasLayers);
    menu.addItem (4, "Paste pad", processor.hasCopiedPad());
    {
        // Clone: every other pad with samples, by bank (ids 100 + pad index)
        juce::PopupMenu clone;
        for (int b = 0; b < kNumBanks; ++b)
        {
            juce::PopupMenu bank;
            for (int i = b * kPadsPerBank; i < juce::jmin ((b + 1) * kPadsPerBank, (int) kit.pads.size()); ++i)
            {
                auto& src = kit.pads[(size_t) i];
                if (i == pad || src.layers.empty())
                    continue;
                auto name = src.name.isNotEmpty() && ! src.isKeygroup() ? src.name : src.layers.front().name.trim();
                if (name.isEmpty())
                    name = src.layers.front().sample.displayName();
                bank.addItem (100 + i, (src.isKeygroup() ? "KG " + juce::String (i + 1) : padName (i)) + "   " + name);
            }
            if (bank.getNumItems() > 0)
                clone.addSubMenu (kit.isKeygroupProgram ? "Keygroups " + juce::String (b * kPadsPerBank + 1) + "-" + juce::String ((b + 1) * kPadsPerBank)
                                                        : "Bank " + juce::String::charToString ((juce::juce_wchar) ('A' + b)),
                                  bank);
        }
        menu.addSubMenu ("Clone pad from", clone, clone.getNumItems() > 0);
    }
    menu.addItem (5, "Clear pad", hasLayers);
    menu.addSeparator();
    bool keygroups = kit.isKeygroupProgram;
    if (processor.getMidiLearnPad() == pad)
        menu.addItem (6, "Cancel MIDI Learn");
    else
        menu.addItem (6, "MIDI Learn (hit a drum to assign it)", ! keygroups);
    auto& learned = processor.getTriggerMap().learned;
    bool hasLearned = std::any_of (learned.begin(), learned.end(), [pad] (const auto& kv) { return kv.second == pad; });
    menu.addItem (7, "Forget learned notes", hasLearned);

    menu.showMenuAsync (juce::PopupMenu::Options(), [this, safe = juce::Component::SafePointer<KaiaEditor> (this), pad] (int result)
    {
        if (safe == nullptr)
            return;
        if (result >= 100)
        {
            processor.clonePad (pad, result - 100);
            padGrid.refresh();
            padEditor.refresh();
            return;
        }
        switch (result)
        {
            case 6:
                if (processor.getMidiLearnPad() == pad)
                    processor.cancelMidiLearn();
                else
                    processor.startMidiLearn (pad);
                padGrid.refresh();
                break;
            case 7:
            {
                auto map = processor.getTriggerMap();
                map.forgetPad (pad);
                processor.setTriggerMap (map);
                break;
            }
            case 1: chooseSamplesForPad (pad, KaiaProcessor::AssignMode::Replace, 0); break;
            case 2: chooseSamplesForPad (pad, KaiaProcessor::AssignMode::Append, 0); break;
            case 3: processor.copyPad (pad); break;
            case 4: processor.pastePad (pad); break;
            case 5: processor.editPad (pad, [] (Pad& p) { clearPad (p); }); break;
            default: break;
        }
    });
}

//==============================================================================
bool KaiaEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
    {
        juce::File file (f);
        if (file.isDirectory() || isAudioFileName (file.getFileName()) || isProgramFileName (file.getFileName())
             || file.hasFileExtension ("xpn") || Presets::isPresetFile (file))
            return true;
    }
    return false;
}

void KaiaEditor::fileDragMove (const juce::StringArray& files, int x, int y)
{
    bool audioOnly = true;
    for (auto& f : files)
        audioOnly = audioOnly && isAudioFileName (f);

    auto posInGrid = padGrid.getLocalPoint (&content, juce::Point<int> (x, y));
    padGrid.setDropHighlight (audioOnly ? padGrid.padIndexAt (posInGrid) : -1);
}

void KaiaEditor::fileDragExit (const juce::StringArray&)
{
    padGrid.setDropHighlight (-1);
}

void KaiaEditor::filesDropped (const juce::StringArray& paths, int x, int y)
{
    padGrid.setDropHighlight (-1);

    juce::Array<juce::File> files;
    bool audioOnly = true;
    for (auto& p : paths)
    {
        files.add (juce::File (p));
        audioOnly = audioOnly && isAudioFileName (p);
    }
    if (files.isEmpty())
        return;

    if (audioOnly)
    {
        // Onto a pad: assign. Onto a layer row: replace that layer. Elsewhere on the editor: the selected pad.
        auto padIndex = padGrid.padIndexAt (padGrid.getLocalPoint (&content, juce::Point<int> (x, y)));
        if (padIndex >= 0 && processor.isKeysMode())
        {
            processor.setInstrumentFromSample ({ files[0].getFullPathName(), {} });
            return;
        }
        if (padIndex >= 0)
        {
            processor.selectedPad = padIndex;
            processor.assignSamplesToPad (padIndex, files);
            return;
        }

        if (padEditor.isVisible() && padEditor.getBounds().contains (x, y))
        {
            auto layer = padEditor.layerIndexAt (padEditor.getLocalPoint (&content, juce::Point<int> (x, y)));
            if (layer >= 0)
                processor.assignSamplesToPad (processor.selectedPad, files, KaiaProcessor::AssignMode::ReplaceLayer, layer);
            else
                processor.assignSamplesToPad (processor.selectedPad, files, KaiaProcessor::AssignMode::Append);
            return;
        }

        // Dropped on the header/background: make a new kit from the files
        processor.loadAudioFiles (files);
        return;
    }

    addRecent (files[0]);
    processor.openPack (files[0]);
}

}
