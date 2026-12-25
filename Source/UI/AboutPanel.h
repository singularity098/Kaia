#pragma once

#include "LookAndFeel.h"
#include "UpdateNotice.h"

namespace kaia
{

// Lunar Magma's logo (who makes Kaia), in the theme's highlight: gradient themes use their gradient,
// the Default theme a lighter to full accent. `width` wide from the top left corner of `area`.
void drawLunarMagmaLogo (juce::Graphics&, juce::Point<float> topLeft, float width);
float lunarMagmaLogoHeight (float width);

// What Kaia is, its version, who makes it, the licences and the update check: a card over the Settings, opened
// from the button at their end. A click outside it, Close or Esc close it.
class AboutPanel : public juce::Component,
                   private juce::Timer
{
public:
    AboutPanel();
    std::function<void()> onClose;

    void resized() override;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    juce::Rectangle<int> card() const;
    void close();
    void showUpdate();
    void timerCallback() override { showUpdate(); }

    // The update check: on or off, which builds, and Check Now with what it answered
    juce::SharedResourcePointer<SharedSettings> settings;
    juce::SharedResourcePointer<UpdateFetcher> fetcher;
    juce::TextButton updateButton, releaseButton { "Releases" }, devButton { "Dev builds" },
                     checkNowButton { "Check Now" }, getBuildButton { "Get it" };
    juce::Label checkStatus;

    juce::TextButton closeButton { "Close" }, githubButton { "Kaia on GitHub" };
};

}
