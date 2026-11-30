#pragma once
// Take lanes and comping. Recording over a clip adds a take; the comp picks
// which take plays in each part of the clip ("swipe" a range of a take lane to
// use it there). Joins between takes get a short equal-power crossfade.
// Best Takes builds a comp automatically: it cuts at the pauses that all takes
// share and picks, for each phrase, the take that is in tune with the song's
// scale, complete and not clipped.

#include "ohm/Engine.h"
#include "ohm/Project.h"

#include <vector>

namespace ohm {

// Adds `take` to the clip and makes it the one that plays everywhere (newest on top).
// A plain clip becomes take 1, the new one take 2.
void addTake(AudioClip& clip, const Take& take);

// Use take `take` from `from` to `to` (beats from the clip start).
void swipeComp(AudioClip& clip, double from, double to, int take);

// Removes a take (and its comp parts, which go to the take before it).
// A clip left with one take becomes a plain clip again.
void removeTake(AudioClip& clip, int take);

// The take playing at `at` beats from the clip start (0 for a plain clip).
int takeAt(const AudioClip& clip, double at) noexcept;

// What plays: one entry per comp segment, in beats from the clip start,
// widened by half the crossfade on each inner join.
struct CompPlay {
    double from = 0, to = 0;         // beats from the clip start
    double offsetSeconds = 0;        // position in the take's file at `from`
    double fadeIn = 0, fadeOut = 0;  // beats
    int take = 0;                    // -1 = the clip's own file
    const std::string& file(const AudioClip& c) const { return take < 0 ? c.file : c.takes[static_cast<size_t>(take)].file; }
};
constexpr double kCompCrossfadeSeconds = 0.012;
std::vector<CompPlay> compPlays(const AudioClip& clip, double bpm);

// Equal-power fade gain at `beat` beats into a CompPlay (1 outside the fades).
float compFadeGain(const CompPlay& play, double beatFromStart) noexcept;

// The clip as one piece of audio from its start, comp and crossfades included.
AudioData renderClip(const AudioClip& clip, const AudioPool& pool, double bpm);

// Automatic comp (see the top of this file). `steps` are scale steps in cents
// (scaleStepsCents); empty = judge without pitch.
std::vector<CompSegment> bestTakes(const AudioClip& clip, const AudioPool& pool, double bpm, const std::vector<double>& steps);

// Keep file/offset equal to the take that starts the comp (older readers play that).
void syncCompHead(AudioClip& clip);

} // namespace ohm
