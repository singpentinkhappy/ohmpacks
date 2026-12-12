#pragma once
// Capture an Amp: teaches the Amp Capture effect how a real amp sounds.
// 1. Make Test Signal adds a track with a test signal (or use any dry guitar
//    recording). 2. Play it through the amp and record the amp (a mic or the
//    amp's line out) onto another track. 3. Pick the two tracks and Capture:
//    the model trains in the background (about a minute) and lands as an Amp
//    Capture effect on the chosen track, saved inside the song.

#include "Session.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace capturedialog {
void open(Session& session);
void closeAll();
std::unique_ptr<juce::Component> make(Session& session); // for the self-test
} // namespace capturedialog
