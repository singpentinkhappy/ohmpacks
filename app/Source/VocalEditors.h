#pragma once
// Vocal editing windows for one audio clip:
//  - Takes: every take as a lane; drag across a lane to use that take there
//    (quick-swipe comping), Best Takes to comp automatically.
//  - Pitch Editor: the sung notes as blobs over the song's scale; drag a note
//    to move it (snaps to the scale, Alt = free), flatten its drift, change its
//    vibrato and level.
//  - Speak Text: text-to-speech in the lyric languages, added as a new track.

#include "Session.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace vocaleditors {

void openTakes(Session& session, int track, int clip);
void openPitchEditor(Session& session, int track, int clip);
void openSpeech(Session& session); // text-to-speech onto a new track
void closeAll(); // before the Session goes away

// For the self-test: the editors as plain components (no window).
std::unique_ptr<juce::Component> makeSpeechDialog(Session& session);
std::unique_ptr<juce::Component> makeTakesEditor(Session& session, int track, int clip);
std::unique_ptr<juce::Component> makePitchEditor(Session& session, int track, int clip, juce::String& error);

} // namespace vocaleditors
