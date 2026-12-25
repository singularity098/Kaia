#pragma once

#include "LookAndFeel.h"
#include "../Model/UpdateCheck.h"
#include "../Model/UserFiles.h"

namespace kaia
{

// Reads build.json with the system's curl (JUCE is built without libcurl) on its own thread.
// One for all open editors; it never runs on the audio thread.
class UpdateFetcher : private juce::Thread
{
public:
    UpdateFetcher() : juce::Thread ("Kaia update check") {}
    ~UpdateFetcher() override { stopThread (15000); }

    void poll (juce::PropertiesFile&);      // message thread: starts a due check, stores an answer
    void checkNow (juce::PropertiesFile&);  // asks at once, whatever the day's limit and the on/off say
    Update::Asked asked (juce::PropertiesFile&) const;      // how that went, for the channel picked

private:
    void run() override;

    juce::CriticalSection lock;
    juce::String url, answer;
    bool dev = false, finished = false;

    // Message thread only
    Update::Asked askedState = Update::Asked::no;
    bool askedDev = false, wanted = false, running = false;
};

// The small "a newer build is out" card over the editor, with Open and Dismiss.
class UpdateNotice : public juce::Component,
                     private juce::Timer
{
public:
    UpdateNotice();
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();

private:
    void timerCallback() override;

    juce::SharedResourcePointer<SharedSettings> settings;
    juce::SharedResourcePointer<UpdateFetcher> fetcher;
    juce::Label text;
    juce::TextButton openButton { "Open" }, dismissButton { "Dismiss" };
};

}
