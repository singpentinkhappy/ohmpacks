#pragma once
// Editing helpers shared by every UI: undo history, musical typing map,
// snapping and note-name display.

#include "ohm/Project.h"
#include "ohm/Tuning.h"

#include <deque>
#include <vector>
#include <string>

namespace ohm {

// Snapshot undo history. Call push(before) right before every edit.
class History {
public:
    explicit History(size_t limit = 200) : limit_(limit) {}
    void push(const Project& before)
    {
        undo_.push_back(before);
        if (undo_.size() > limit_) undo_.pop_front();
        redo_.clear();
    }
    bool undo(Project& current)
    {
        if (undo_.empty()) return false;
        redo_.push_back(current);
        current = std::move(undo_.back());
        undo_.pop_back();
        return true;
    }
    bool redo(Project& current)
    {
        if (redo_.empty()) return false;
        undo_.push_back(current);
        current = std::move(redo_.back());
        redo_.pop_back();
        return true;
    }
    bool canUndo() const noexcept { return !undo_.empty(); }
    bool canRedo() const noexcept { return !redo_.empty(); }
    void clear() { undo_.clear(); redo_.clear(); }
private:
    size_t limit_;
    std::deque<Project> undo_, redo_;
};

// Musical typing: the computer keyboard plays scale steps.
//   home row  A S D F G H J K L ; '  = steps 0..10 from the tonic
//   top row   Q W E R T Y U I O P    = the same steps one octave higher
//   Z / X     octave down / up,  C / V  velocity down / up
// Returns the step relative to the current octave, or INT_MIN when the key
// is not a note key. notesPerOctave is the tuning size (7 for Pelog, 5 for Slendro).
int typingStep(char key, int notesPerOctave) noexcept;
constexpr int kNoStep = -100000;

// Snap a beat position to a grid (grid in beats, e.g. 0.25 = sixteenth).
double snapBeat(double beat, double grid) noexcept;

// Name of a scale step for display: Kepatihan numbers for gamelan tunings
// (e.g. "5" or "5'" one octave up), otherwise a note name like "D4" or "E½b4".
std::string stepName(const Tuning& tuning, int key, int degree);

const char* keyName(int key) noexcept; // 0..11 -> "C" .. "B"

// Draw Music: turns a freehand line into notes. Each point is (beat, step)
// where step may be fractional (the mouse height). For every grid cell the
// line passes through, the average height is rounded to a scale step; equal
// neighbouring steps join into one longer note. Notes start at startBeat + cell.
struct StrokePoint { double beat; double step; };
std::vector<Note> notesFromStroke(const std::vector<StrokePoint>& points, double grid, int lowestStep, int highestStep,
                                  double velocity = 0.8);

// MIDI keyboards: the scale step whose pitch is nearest to a MIDI note, for a
// tuning, key and instrument/track octave. Lets a piano keyboard play Pelog,
// Slendro or Maqam (several keys may map to the same step).
int stepForMidiNote(const Tuning& tuning, int key, int octave, int midiNote);

} // namespace ohm
