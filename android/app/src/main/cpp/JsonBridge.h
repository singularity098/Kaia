#pragma once

#include "PluginProcessor.h"
#include "Model/LoopTemplates.h"

namespace kaia::json
{

// What the Kotlin UI reads. Kit and loop as JSON (parsed with org.json), small enough to send on
// every change; the per-frame values (pad activity, loop position) go through primitive arrays.
juce::var pad (const KaiaProcessor&, int padIndex);
juce::var kit (const KaiaProcessor&);
juce::var state (const KaiaProcessor&);           // status, programs, selection, trigger map, settings...
juce::var loop (const Loop&);
juce::var triggerMap (const TriggerMap&);
juce::var drumModules();                          // built-in + custom
juce::var loopTemplates();
juce::var keys (const KaiaProcessor&);            // Keys mode: settings, the pads' notes, the instrument

// Edits from the UI: only the properties present in `patch` change
void applyPadPatch (Pad&, const juce::var& patch);
void applyLayerPatch (Layer&, const juce::var& patch);
void applyKitPatch (Kit&, const juce::var& patch);
void applyLoopPatch (Loop&, const juce::var& patch);
void applyKeysPatch (Keys&, const juce::var& patch);

juce::String toString (const juce::var&);

}
