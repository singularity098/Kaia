#include "UpdateNotice.h"
#include "../Model/UpdateCheck.h"

namespace kaia
{

void UpdateFetcher::poll (juce::PropertiesFile& s)
{
    if (isThreadRunning())
        return;

    juce::String got;
    bool gotDev = false, done = false;
    {
        const juce::ScopedLock sl (lock);
        got.swapWith (answer);
        gotDev = dev;
        std::swap (done, finished);
    }
    if (done)
    {
        auto p = Update::parse (got);
        if (p)
            Update::store (s, gotDev, *p);
        if (running && askedState == Update::Asked::checking && gotDev == askedDev)
            askedState = p ? Update::Asked::answered : Update::Asked::failed;
        running = false;
    }

    const auto now = juce::Time::currentTimeMillis() / 1000;
    if (wanted)
        Update::markChecked (s, now);
    else if (! Update::takeTurn (s, now))
        return;
    {
        const juce::ScopedLock sl (lock);
        url = Update::jsonUrl (s);
        dev = Update::devChannel (s);
    }
    running = wanted;
    wanted = false;
    startThread (juce::Thread::Priority::background);
}

void UpdateFetcher::checkNow (juce::PropertiesFile& s)
{
    if (asked (s) == Update::Asked::checking)
        return;
    askedState = Update::Asked::checking;
    askedDev = Update::devChannel (s);
    wanted = true;          // after a check already running
    poll (s);
}

Update::Asked UpdateFetcher::asked (juce::PropertiesFile& s) const
{
    return askedDev == Update::devChannel (s) ? askedState : Update::Asked::no;
}

void UpdateFetcher::run()
{
    juce::String from;
    {
        const juce::ScopedLock sl (lock);
        from = url;
    }
    const juce::ScopeGuard done { [this] { const juce::ScopedLock sl (lock); finished = true; } };
    juce::ChildProcess curl;
    if (! curl.start ({ "curl", "-fsSL", "--max-time", "10", "--max-filesize", "65536", "--proto", "=https", from },
                      juce::ChildProcess::wantStdOut))
        return;
    while (curl.isRunning())
    {
        if (threadShouldExit())
        {
            curl.kill();
            return;
        }
        wait (50);
    }
    if (curl.getExitCode() != 0)
        return;         // offline, or no release yet: say nothing
    auto body = curl.readAllProcessOutput();
    const juce::ScopedLock sl (lock);
    answer = body;
}

//==============================================================================
UpdateNotice::UpdateNotice()
{
    text.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (text);
    addAndMakeVisible (openButton);
    addAndMakeVisible (dismissButton);
    openButton.onClick = [this] { juce::URL (Update::pageUrl (settings->get())).launchInDefaultBrowser(); };
    dismissButton.onClick = [this]
    {
        Update::dismiss (settings->get());
        refresh();
    };
    setVisible (false);
    startTimer (500);
}

void UpdateNotice::timerCallback()
{
    startTimer (5000);
    fetcher->poll (settings->get());
    refresh();
}

void UpdateNotice::refresh()
{
    auto notice = Update::notice (settings->get(), Update::build(), KAIA_VERSION_STRING);
    if (notice.isNotEmpty())
        text.setText (notice, juce::dontSendNotification);
    setVisible (notice.isNotEmpty());
}

void UpdateNotice::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (Colours::outline);
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
}

void UpdateNotice::resized()
{
    auto r = getLocalBounds().reduced (8, 6);
    dismissButton.setBounds (r.removeFromRight (80));
    r.removeFromRight (6);
    openButton.setBounds (r.removeFromRight (64));
    r.removeFromRight (8);
    text.setFont (uiFont (13.0f));
    text.setBounds (r);
}

}
