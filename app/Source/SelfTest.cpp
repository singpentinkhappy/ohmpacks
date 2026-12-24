// Headless smoke test of the app layer, run by CI on every platform:
//   OHMPACKS --self-test
// Saves a project with a recorded clip as .ohm, opens it again, imports a
// prototype .ohm.json and exports a WAV, checking the results each time.

#include "AssistantView.h"
#include "LiveLoopsView.h"
#include "TouchView.h"
#include "TimelineView.h"
#include "ComposeView.h"
#include "EffectsView.h"
#include "Mp3Encoder.h"
#include "Session.h"
#include "ExportView.h"
#include "VocalEditors.h"
#include "CaptureDialog.h"
#include "SyncFolder.h"
#include "UpdateChecker.h"
#include "UpdateInstaller.h"

#include <juce_cryptography/juce_cryptography.h>
#include "ohm/Assist.h"
#include "ohm/Delta.h"
#include "ohm/AmpCapture.h"
#include "ohm/Export.h"
#include "ohm/Effects.h"
#include "ohm/Instruments.h"
#include "ohm/SoundPacks.h"
#include "ohm/Loudness.h"
#include "ohm/Takes.h"
#include "ohm/Vocal.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#if JUCE_MAC || JUCE_IOS
 #include <mach/mach.h>
#elif JUCE_LINUX || JUCE_ANDROID
 #include <unistd.h>
#endif
#include <cmath>
#include <iostream>
#include <memory>

namespace {
int failures = 0;
// Resident memory in MB (-1 = unknown), printed now and then: the iOS simulator
// ends an app that uses too much without leaving a crash report.
long residentMegabytes()
{
#if JUCE_MAC || JUCE_IOS
    mach_task_basic_info info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
        return static_cast<long>(info.resident_size / (1024 * 1024));
#elif JUCE_LINUX || JUCE_ANDROID
    long pages = 0, resident = 0;
    if (FILE* f = std::fopen("/proc/self/statm", "r")) {
        if (std::fscanf(f, "%ld %ld", &pages, &resident) != 2) resident = -1;
        std::fclose(f);
        if (resident >= 0) return resident * (sysconf(_SC_PAGESIZE) / 1024) / 1024;
    }
#endif
    return -1;
}
void check(bool ok, const char* what)
{
    static int count = 0;
    if (++count % 10 == 0) std::cout << "  [memory " << residentMegabytes() << " MB]" << std::endl;
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
    if (!ok) ++failures;
}
ohm::AudioClip clipOf(const std::string& file, double start, double length)
{
    ohm::AudioClip c;
    c.file = file;
    c.start = start;
    c.length = length;
    return c;
}
} // namespace

int runSelfTest()
{
    std::cout << "OHMPACKS self-test" << std::endl;
    const juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ohmpacks-self-test");
    dir.deleteRecursively();
    dir.createDirectory();
    juce::String err;

    {
        auto aOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& a = *aOwned;
        a.engine.prepare(48000.0, 512);
        check(a.project.tracks.size() == 4 && a.project.scale == "pelog", "demo song loads (Pelog gamelan)");
        a.addAudioTrack();
        auto data = std::make_shared<ohm::AudioData>();
        data->sampleRate = 48000.0;
        data->left.resize(48000);
        for (size_t i = 0; i < data->left.size(); ++i) data->left[i] = 0.5f * static_cast<float>(std::sin(i * 0.05));
        a.pool["audio/rec-1.wav"] = data;
        const int t = a.selected;
        a.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(t)].clips.push_back(clipOf("audio/rec-1.wav", 2.0, 1.5)); });
        a.edit([&](ohm::Project& p) { p.tracks[0].notes.push_back({3.5, 0.5, 9, 0.7, ""}); });
        a.undo();
        check(a.project.tracks[0].notes.size() == 16, "undo removes the last note");
        a.redo();
        check(a.project.tracks[0].notes.size() == 17, "redo puts it back");

        const juce::File f = dir.getChildFile("song.ohm");
        check(a.save(f, err), ("save .ohm " + err).toRawUTF8());
        check(f.getSize() > 1000 && !a.dirty, "file written, project clean");

        auto bOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& b = *bOwned;
        check(b.load(f, err), ("open .ohm " + err).toRawUTF8());
        check(b.project.toJson() == a.project.toJson(), "project round-trips exactly");
        auto it = b.pool.find("audio/rec-1.wav");
        const bool audioOk = it != b.pool.end() && it->second->frames() == 48000
                             && std::fabs(it->second->left[1000] - data->left[1000]) < 1e-5f;
        check(audioOk, "recorded audio round-trips (24-bit WAV inside .ohm)");

        const juce::File wav = dir.getChildFile("song.wav");
        check(b.exportWav(wav, err), ("export WAV " + err).toRawUTF8());
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(wav));
        const double expectSeconds = b.project.lengthInBeats() * 60.0 / b.project.bpm + 3.0;
        check(r && r->numChannels == 2 && r->bitsPerSample == 24 && std::abs(r->lengthInSamples / r->sampleRate - expectSeconds) < 0.01,
              "WAV is stereo 24-bit with the song length plus tail");
        if (r) {
            juce::AudioBuffer<float> buf(2, static_cast<int>(r->lengthInSamples));
            r->read(&buf, 0, buf.getNumSamples(), 0, true, true);
            const float peak = buf.getMagnitude(0, buf.getNumSamples());
            check(peak > 0.05f && peak < 1.0f, "WAV has sound and does not clip");
        }

        // Arrange view zoom: the whole song fits at 1; zoomed in, a beat stays under the mouse and scrolling stops at the end.
        {
            TimelineView view(b);
            view.setSize(1236, 400);
            const double fit = view.pixelsPerBeat();
            check(std::fabs(view.visibleBeats() - b.project.lengthInBeats()) < 1e-6 && std::fabs(view.beatAtX(view.xAtBeat(5.0)) - 5.0) < 1e-6,
                  "arrange zoom: the whole song fits");
            const float x = view.xAtBeat(6.0);
            view.setZoom(8.0, 6.0, x);
            check(std::fabs(view.pixelsPerBeat() - fit * 8.0) < 1e-6 && std::fabs(view.xAtBeat(6.0) - x) < 0.01f,
                  "arrange zoom: zoom in keeps the beat under the mouse");
            view.scrollTo(1.0e6);
            check(std::fabs(view.beatAtX(static_cast<float>(TimelineView::kHeaderWidth)) + view.visibleBeats() - b.project.lengthInBeats()) < 1e-6,
                  "arrange zoom: scrolling stops at the end of the song");
            view.setZoom(1000.0, 0.0, TimelineView::kHeaderWidth);
            check(std::fabs(view.zoomLevel() - TimelineView::kMaxZoom) < 1e-9, "arrange zoom: limited");
        }

        // Arrange view region editing: copy and paste a bar, duplicate and split a clip, undo.
        {
            auto countIn = [&](double from, double to) {
                int n = 0;
                for (const auto& note : b.project.tracks[0].notes) if (note.start >= from && note.start < to) ++n;
                return n;
            };
            const size_t notes0 = b.project.tracks[0].notes.size();
            const int firstBar = countIn(0.0, 4.0);
            b.setRegion({0, 0, 0.0, 4.0});
            b.copyRegion();
            b.pasteAt(0, 16.0);
            check(firstBar > 0 && countIn(16.0, 20.0) == firstBar && b.hasRegion && std::fabs(b.region.from - 16.0) < 1e-9 && std::fabs(b.region.to - 20.0) < 1e-9,
                  "arrange: copy a bar and paste it at bar 5");
            b.undo();
            check(b.project.tracks[0].notes.size() == notes0, "arrange: undo the paste");
            const int at = static_cast<int>(b.project.tracks.size()) - 1;
            b.setRegion({at, at, 2.0, 3.5});
            b.duplicateRegion();
            const auto& clips = b.project.tracks[static_cast<size_t>(at)].clips;
            check(clips.size() == 2 && std::fabs(clips[1].start - 3.5) < 1e-9 && std::fabs(b.region.from - 3.5) < 1e-9, "arrange: duplicate a clip right after itself");
            b.clearRegion();
            b.setPosition(2.5);
            check(b.splitAtPlayhead() == 1 && b.project.tracks[static_cast<size_t>(at)].clips.size() == 3, "arrange: split a clip at the playhead");
            {
                const double overlap = b.crossfade(at, 2.5, 0.5);
                const auto& xc = b.project.tracks[static_cast<size_t>(at)].clips;
                double fadeOut = 0, fadeIn = 0;
                for (const auto& cl : xc) {
                    if (std::fabs(cl.start + cl.length - (2.5 + overlap / 2)) < 1e-6) fadeOut = cl.fadeOut;
                    if (std::fabs(cl.start - (2.5 - overlap / 2)) < 1e-6) fadeIn = cl.fadeIn;
                }
                check(overlap >= 0 && fadeOut > 0 && fadeIn > 0, ("arrange: crossfade at a cut, overlap " + juce::String(overlap, 3) + " beats").toRawUTF8());
                b.undo();
                b.setRegion({0, 0, 0.0, 4.0});
                b.nameSelection("Intro riff");
                check(b.project.tracks[0].regions.size() == 1 && b.project.tracks[0].regions[0].name == "Intro riff", "arrange: name a region on an instrument track");
                b.selectNamedRegion(0, 0);
                b.duplicateRegion();
                check(b.project.tracks[0].regions.size() == 2 && std::fabs(b.project.tracks[0].regions[1].start - 4.0) < 1e-9, "arrange: duplicating a named region copies its name");
                b.undo();
                b.undo();
                b.clearRegion();
            }
            b.undo();
            b.undo();
            check(b.project.toJson() == a.project.toJson(), "arrange: undo back to the saved song");
            b.dirty = false;
        }

        // Autosave and crash recovery (keeps any real autosave of the user's aside).
        const juce::File autosave = Session::autosaveFile();
        const juce::File kept = autosave.getSiblingFile("autosave-selftest-backup.ohm");
        if (autosave.existsAsFile()) autosave.moveFileTo(kept);
        b.edit([](ohm::Project& p) { p.title = "Unsaved idea"; });
        b.autosave();
        check(autosave.existsAsFile(), "autosave writes unsaved work");
        auto dOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& d = *dOwned;
        check(d.recoverAutosave(err) && d.project.toJson() == b.project.toJson() && d.dirty && d.file == juce::File(),
              ("recovered song matches and still needs saving " + err).toRawUTF8());
        check(b.save(f, err) && !autosave.existsAsFile(), "a real save removes the autosave");
        if (kept.existsAsFile()) kept.moveFileTo(autosave);
    }

    {
        // A sampler made from the user's own files, saved inside the song.
        auto writeSine = [&](const juce::String& name, double hz, float amp) {
            const juce::File f = dir.getChildFile(name);
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(new juce::FileOutputStream(f), 44100.0, 1, 16, {}, 0));
            juce::AudioBuffer<float> b(1, 44100);
            for (int i = 0; i < b.getNumSamples(); ++i) b.setSample(0, i, amp * static_cast<float>(std::sin(6.283185307179586 * hz * i / 44100.0)));
            if (w) w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
            return f;
        };
        juce::Array<juce::File> files{writeSine("Bowl C3 pp.wav", 130.81, 0.2f), writeSine("Bowl C3 ff.wav", 130.81, 0.7f),
                                      writeSine("Bowl G3 ff.wav", 196.0, 0.7f)};
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        juce::String why;
        check(s.createSampler(files, why), ("make a sampler from three files " + why).toRawUTF8());
        const ohm::SamplerDef* def = s.project.samplers.empty() ? nullptr : &s.project.samplers.back();
        check(def && def->zones.size() == 3 && std::lround(def->zones[0].rootKey) == 48 && std::lround(def->zones[2].rootKey) == 55
                  && def->zones[0].hiVel < def->zones[1].loVel && def->zones[0].hiKey == 51 && def->zones[2].loKey == 52,
              "notes and dynamics read from the file names");
        const ohm::Track& t = s.project.tracks.back();
        check(t.instrument == def->instrumentId() && s.instrumentFor(t).engine == ohm::SoundEngine::Sampler, "a track plays the new sampler");
        s.edit([](ohm::Project& p) { p.tracks.back().notes.push_back({0.0, 1.0, 0, 0.9, ""}); });
        const juce::File f = dir.getChildFile("sampler.ohm");
        check(s.save(f, why), ("save sampler song " + why).toRawUTF8());
        auto rOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& r = *rOwned;
        check(r.load(f, why) && r.project.samplers.size() == s.project.samplers.size(), ("open sampler song " + why).toRawUTF8());
        const juce::File wav = dir.getChildFile("sampler.wav");
        check(r.exportWav(wav, why), ("export sampler song " + why).toRawUTF8());
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(wav));
        float peak = 0;
        if (rd) {
            juce::AudioBuffer<float> buf(2, static_cast<int>(rd->lengthInSamples));
            rd->read(&buf, 0, buf.getNumSamples(), 0, true, true);
            peak = buf.getMagnitude(0, buf.getNumSamples());
        }
        check(peak > 0.05f && peak < 1.0f, "the samples are inside the .ohm and play after reopening");
    }

    {
        // Capture Anything: a recording of three glass hits becomes a playable instrument.
        const juce::File f = dir.getChildFile("glasses.wav");
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(new juce::FileOutputStream(f), 48000.0, 1, 24, {}, 0));
            juce::AudioBuffer<float> b(1, 48000 * 3);
            b.clear();
            const double hz[] = {523.25, 523.25, 783.99};
            const float amp[] = {0.2f, 0.8f, 0.5f};
            for (int h = 0; h < 3; ++h)
                for (int i = 0; i < 24000; ++i) {
                    const double t = i / 48000.0;
                    b.setSample(0, 12000 + h * 42000 + i, amp[h] * static_cast<float>(std::exp(-5.0 * t) * std::sin(6.283185307179586 * hz[h] * t)));
                }
            if (w) w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
        }
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        juce::String why;
        const size_t before = s.project.tracks.size();
        check(s.captureFromFile(f, why), ("capture an instrument from a recording " + why).toRawUTF8());
        const ohm::SamplerDef* def = s.project.samplers.empty() ? nullptr : &s.project.samplers.back();
        check(def && def->zones.size() == 3 && !def->oneShot && s.project.tracks.size() == before + 1
                  && s.instrumentFor(s.project.tracks.back()).engine == ohm::SoundEngine::Sampler,
              "three hits found, pitched, on a new track");
        if (def) {
            int c5 = 0;
            for (const auto& z : def->zones) if (std::lround(z.rootKey) == 72) ++c5;
            check(c5 == 2, "the two C5 hits became velocity layers of one note");
        }
        s.undo();
        check(s.project.tracks.size() == before && s.project.samplers.empty(), "one undo removes the captured instrument");
    }

    {
        // Vocal Fix, harmony and double on a sung clip, in Pelog.
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        s.edit([](ohm::Project& p) { p.scale = "pelog"; p.key = 2; p.bpm = 120; });
        const auto steps = ohm::scaleStepsCents(ohm::projectTuning(s.project), s.project.key);
        const double target = steps[steps.size() / 2];
        auto sung = std::make_shared<ohm::AudioData>();
        sung->sampleRate = 48000.0;
        sung->left.assign(48000 * 2, 0.0f);
        double ph = 0;
        for (size_t i = 0; i < sung->left.size(); ++i) {
            const double t = static_cast<double>(i) / 48000.0;
            ph += 440.0 * std::exp2((target + 30.0 + 25.0 * std::sin(6.283185307179586 * 5.0 * t)) / 1200.0) / 48000.0;
            double x = 0;
            for (int k = 1; k <= 10; ++k) x += std::sin(6.283185307179586 * k * ph) / k;
            sung->left[i] = static_cast<float>(0.3 * x * std::min(1.0, t / 0.05) * std::min(1.0, (2.0 - t) / 0.05));
        }
        s.pool["audio/sung.wav"] = sung;
        s.addAudioTrack();
        const int track = static_cast<int>(s.project.tracks.size()) - 1;
        s.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(track)].clips.push_back(clipOf("audio/sung.wav", 0.0, 4.0)); });
        juce::String why;
        check(s.vocalFix(track, 0, Session::VocalFix::Natural, why), ("vocal fix " + why).toRawUTF8());
        const std::string fixedFile = s.project.tracks[static_cast<size_t>(track)].clips[0].file;
        double mean = 0;
        int count = 0;
        if (auto it = s.pool.find(fixedFile); it != s.pool.end()) {
            const auto tr = ohm::trackPitch(*it->second);
            for (double t = 0.4; t < 1.6; t += tr.hopSeconds)
                if (const float hz = tr.hz[tr.frameAt(t)]; hz > 0) { mean += 1200.0 * std::log2(hz / 440.0) - target; ++count; }
        }
        mean /= std::max(1, count);
        check(fixedFile != "audio/sung.wav" && count > 100 && std::abs(mean) < 8.0, "vocal fix moves the note onto the Pelog step");
        s.undo();
        check(s.project.tracks[static_cast<size_t>(track)].clips[0].file == "audio/sung.wav", "one undo gives the original take back");
        const size_t before = s.project.tracks.size();
        check(s.addHarmony(track, 0, 2, why) && s.doubleVocal(track, 0, why) && s.project.tracks.size() == before + 2,
              ("harmony and double added as new tracks " + why).toRawUTF8());
        const juce::File f = dir.getChildFile("vocal.ohm");
        auto rOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& r = *rOwned;
        check(s.save(f, why) && r.load(f, why) && r.project.tracks.size() == s.project.tracks.size()
                  && r.pool.count(r.project.tracks.back().clips[0].file) == 1,
              ("vocal song with harmony and double saves and opens " + why).toRawUTF8());
    }

    {
        // Takes, comping, clean-up and the pitch editor on recorded vocals.
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        s.engine.prepare(48000.0, 512);
        s.edit([](ohm::Project& p) { p.scale = "major"; p.key = 0; p.bpm = 120; });
        // Two passes of the same two phrases: pass 1 sings phrase 2 sharp, pass 2 sings phrase 1 flat.
        auto pass = [](double cents1, double cents2) {
            auto d = std::make_shared<ohm::AudioData>();
            d->sampleRate = 48000.0;
            d->left.assign(48000 * 4, 0.0f);
            double ph = 0;
            for (size_t i = 0; i < d->left.size(); ++i) {
                const double t = static_cast<double>(i) / 48000.0;
                const bool first = t > 0.1 && t < 1.6, second = t > 2.2 && t < 3.8;
                if (!first && !second) continue;
                ph += (first ? 440.0 * std::exp2(cents1 / 1200.0) : 493.883 * std::exp2(cents2 / 1200.0)) / 48000.0;
                double x = 0;
                for (int k = 1; k <= 10; ++k) x += std::sin(6.283185307179586 * k * ph) / k;
                const double edge = std::min({1.0, (t - (first ? 0.1 : 2.2)) / 0.02, ((first ? 1.6 : 3.8) - t) / 0.02});
                d->left[i] = static_cast<float>(0.3 * x * edge + 0.004 * std::sin(i * 1.3));
            }
            return d;
        };
        s.addAudioTrack();
        const int track = static_cast<int>(s.project.tracks.size()) - 1;
        s.addRecording(track, pass(0.0, 40.0), 0.0);
        s.addRecording(track, pass(-35.0, 0.0), 0.0);
        auto clip0 = [&]() -> const ohm::AudioClip& { return s.project.tracks[static_cast<size_t>(track)].clips[0]; };
        check(s.project.tracks[static_cast<size_t>(track)].clips.size() == 1 && clip0().isComped() && clip0().takes.size() == 2 && clip0().comp[0].take == 1,
              "recording over a clip adds a take (newest plays)");
        check(s.applyBestTakes(track, 0) && clip0().comp.size() == 2 && clip0().comp[0].take == 0 && clip0().comp[1].take == 1,
              "Best Takes picks the in-tune take for each phrase");
        s.swipeTake(track, 0, 0.0, 8.0, 1);
        check(clip0().comp.size() == 1 && clip0().comp[0].take == 1, "swiping a take across the whole clip");
        s.undo();
        check(clip0().comp.size() == 2, "one undo gives the comp back");
        {
            auto takesView = vocaleditors::makeTakesEditor(s, track, 0);
            takesView->setSize(900, 260);
            juce::Image img(juce::Image::RGB, 900, 260, true);
            juce::Graphics g(img);
            takesView->paintEntireComponent(g, true);
            check(true, "takes window draws");
        }
        juce::String why, summary;
        check(s.cleanUp(track, 0, Session::CleanUp::All, why, summary) && !clip0().isComped() && summary.contains("noise"),
              ("Clean Up Vocal renders the comp and cleans it: " + summary + why).toRawUTF8());
        check(s.cleanUp(track, 0, Session::CleanUp::DeEsser, why, summary) && s.pool.count(clip0().file) == 1, "de-esser on a clip");
        // Pitch editor: move every note up one scale step.
        Session::PitchEdit pe;
        check(s.beginPitchEdit(track, 0, pe, why) && pe.notes.size() >= 2 && pe.edits.size() == pe.notes.size(),
              ("pitch editor finds the sung notes " + why).toRawUTF8());
        {
            auto pitchView = vocaleditors::makePitchEditor(s, track, 0, why);
            check(pitchView != nullptr, "pitch editor window opens");
            if (pitchView) {
                pitchView->setSize(1000, 520);
                juce::Image img(juce::Image::RGB, 1000, 520, true);
                juce::Graphics g(img);
                pitchView->paintEntireComponent(g, true);
            }
        }
        const std::string before = clip0().file;
        for (auto& e : pe.edits) e.shiftCents = 200.0;
        check(s.applyPitchEdit(track, 0, pe, why) && clip0().unedited == before && clip0().noteEdits.size() == pe.notes.size(),
              ("pitch edits render into the clip and are kept " + why).toRawUTF8());
        Session::PitchEdit again;
        check(s.beginPitchEdit(track, 0, again, why) && again.source == before && std::fabs(again.edits[0].shiftCents - 200.0) < 1e-9,
              "reopening the pitch editor starts from the unedited take with the edits");
        // Timing and voice: note 2 a little earlier, the male preset on the whole clip.
        again.edits[1].moveSeconds = -0.05;
        again.voice = ohm::voicePresets()[1].voice;
        check(s.applyPitchEdit(track, 0, again, why) && clip0().unedited == before && std::fabs(clip0().voice.formantSemitones - again.voice.formantSemitones) < 1e-9
                  && s.pool.count(clip0().file) == 1 && s.pool[clip0().file]->frames() == s.pool[before]->frames(),
              ("timing and formant edits render at the same length " + why).toRawUTF8());
        {
            Session::PitchEdit third;
            check(s.beginPitchEdit(track, 0, third, why) && std::fabs(third.voice.pitchCents - again.voice.pitchCents) < 1e-9
                      && std::fabs(third.edits[1].moveSeconds + 0.05) < 1e-9,
                  "reopening keeps the voice and the timing edits");
        }
        // Align to a guide: a harmony made from the edited clip carries note 2's 50 ms move.
        if (s.addHarmony(track, 0, 2, why)) {
            const int guide = static_cast<int>(s.project.tracks.size()) - 1;
            const auto guides = s.guideTracks(track, 0);
            check(std::find(guides.begin(), guides.end(), guide) != guides.end(), "the harmony track is offered as a guide");
            Session::PitchEdit fourth;
            ohm::AudioData guideAudio;
            if (s.beginPitchEdit(track, 0, fourth, why) && s.guideAudio(track, 0, guide, fourth, guideAudio, why)) {
                for (auto& e : fourth.edits) { e.moveSeconds = 0; e.stretchSeconds = 0; }
                const auto aligned = ohm::alignToGuide(*fourth.audio, fourth.pitch, fourth.notes, fourth.edits, guideAudio);
                double worst = 0;
                for (size_t i = 0; i < aligned.size(); ++i) if (i != 1) worst = std::max(worst, std::fabs(aligned[i].moveSeconds));
                std::printf("        align: note 2 moved %.3f s, others at most %.3f s\n", aligned.size() > 1 ? aligned[1].moveSeconds : 0.0, worst);
                check(aligned.size() > 1 && std::fabs(aligned[1].moveSeconds + 0.05) < 0.03 && worst < 0.03, "aligning to the guide finds the moved note");
            } else {
                check(false, ("guide audio for the pitch editor " + why).toRawUTF8());
            }
            s.undo();
        } else {
            check(false, ("harmony for the guide test " + why).toRawUTF8());
        }
        const juce::File f = dir.getChildFile("takes.ohm");
        auto rOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& r = *rOwned;
        s.undo(); s.undo(); s.undo(); s.undo(); // back to the comp with its takes
        check(s.project.tracks[static_cast<size_t>(track)].clips[0].isComped(), "undo goes back to the takes");
        check(s.save(f, why) && r.load(f, why) && r.project.tracks.back().clips[0].takes.size() == 2
                  && r.pool.count(r.project.tracks.back().clips[0].takes[0].file) == 1 && r.pool.count(r.project.tracks.back().clips[0].takes[1].file) == 1,
              ("takes are saved inside the .ohm " + why).toRawUTF8());
    }

    {
        // Lyrics typed on a vocal track become one syllable per note, and are sung.
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        s.addInstrumentTrack("vpopf");
        const int v = static_cast<int>(s.project.tracks.size()) - 1;
        s.edit([&](ohm::Project& p) { for (int i = 0; i < 6; ++i) p.tracks[static_cast<size_t>(v)].notes.push_back({i * 1.0, 0.9, i % 5, 0.8, ""}); });
        s.setLyrics(v, "Indonesia raya");
        const auto& n = s.project.tracks[static_cast<size_t>(v)].notes;
        check(n.size() == 6 && n[0].lyric == "In" && n[3].lyric == "si" && n[5].lyric == "ra", "lyrics split into syllables on the notes");
        s.undo();
        check(s.project.tracks[static_cast<size_t>(v)].notes[0].lyric.empty(), "one undo removes the lyrics");
        s.setLyrics(v, "mi coraz\xc3\xb3n", ohm::Language::Spanish);
        const auto& n2 = s.project.tracks[static_cast<size_t>(v)].notes;
        check(n2[2].lyric == "ra" && n2[3].lyric == "son" && s.lyricsLanguage(v) == ohm::Language::Spanish, "Spanish lyrics are respelled and the language is kept");
        {
            auto dialog = vocaleditors::makeSpeechDialog(s);
            dialog->setSize(620, 360);
            juce::Image img(juce::Image::RGB, 620, 360, true);
            juce::Graphics g(img);
            dialog->paintEntireComponent(g, true);
        }
        // Text-to-speech as a new track at the playhead.
        juce::String why;
        const size_t tracksBefore = s.project.tracks.size();
        ohm::SpeechSettings st;
        st.voice = ohm::SpeechVoice::Man;
        s.engine.setPosition(4.0);
        check(s.addSpeech("Selamat datang di OHMPACKS. Apa kabar?", st, why) && s.project.tracks.size() == tracksBefore + 1,
              ("Speak Text adds a speech track " + why).toRawUTF8());
        const auto& sp = s.project.tracks.back();
        check(sp.kind == ohm::Track::Kind::Audio && sp.clips.size() == 1 && std::fabs(sp.clips[0].start - 4.0) < 1e-6 && s.pool.count(sp.clips[0].file) == 1
                  && std::fabs(s.pool[sp.clips[0].file]->seconds() - sp.clips[0].length * 60.0 / s.project.bpm) < 0.01
                  && sp.extra["speech"]["text"].string() == "Selamat datang di OHMPACKS. Apa kabar?",
              "the speech clip starts at the playhead and keeps its text");
        check(!s.addSpeech(" ... ", st, why), "nothing to say gives an error");
        const juce::File f = dir.getChildFile("speech.ohm");
        auto rOwned = std::make_unique<Session>();
        check(s.save(f, why) && rOwned->load(f, why) && rOwned->project.tracks.back().extra["speech"]["voice"].string() == "Man"
                  && rOwned->lyricsLanguage(v) == ohm::Language::Spanish && rOwned->pool.count(rOwned->project.tracks.back().clips[0].file) == 1,
              ("speech track and lyric language saved in the .ohm " + why).toRawUTF8());
        s.undo();
        check(s.project.tracks.size() == tracksBefore, "one undo removes the speech track");
    }

    {
        // Natural voices: what must hold with nothing downloaded.
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        const auto none = dir.getChildFile("no-voices");
        juce::String why;
        check(s.naturalVoices.speakNow(none, "Selamat pagi.", {}, {}, why) == nullptr && why.isNotEmpty(), "no natural speech without the download, and it says why");
        const std::atomic<bool> stop{false};
        const auto junk = dir.getChildFile("junk.tar.bz2");
        junk.replaceWithText("not an archive");
        why.clear();
        check(!NaturalVoices::install(junk, none, stop, why) && why.isNotEmpty() && !none.exists(), "a damaged voices download is refused");
        // CI (OHM_TEST_VOICES=1) downloads the voices with the app's own code and speaks.
        if (NaturalVoices::supported() && juce::SystemStats::getEnvironmentVariable("OHM_TEST_VOICES", {}) == "1") {
            const auto home = dir.getChildFile("voices");
            bool ok = false;
            for (int attempt = 0; attempt < 3 && !ok; ++attempt) {
                if (attempt > 0) juce::Thread::sleep(5000);
                why.clear();
                ok = s.naturalVoices.downloadNow(home, [](float) {}, why);
            }
            check(ok && NaturalVoices::installedIn(home), ("natural voices download and install " + why).toRawUTF8());
            auto speak = [&](const char* text, const char* language, const char* voice, double rate, double pitch) {
                NaturalSpeechSettings st;
                st.language = language;
                st.voice = voice;
                st.rate = rate;
                st.pitch = pitch;
                why.clear();
                return s.naturalVoices.speakNow(home, text, st, {}, why);
            };
            auto hz = [](const ohm::AudioData& a) {
                auto f = ohm::trackPitch(a).hz;
                f.erase(std::remove_if(f.begin(), f.end(), [](float x) { return x <= 0; }), f.end());
                if (f.empty()) return 0.0f;
                std::nth_element(f.begin(), f.begin() + static_cast<long>(f.size() / 2), f.end());
                return f[f.size() / 2];
            };
            const char* line = "Selamat pagi, hari ini kita merekam 2 lagu baru.";
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            const auto woman = speak(line, "id", "woman-1", 1.0, 0.0);
            const double took = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
            const auto man = speak(line, "id", "man-1", 1.0, 0.0);
            const auto fast = speak(line, "id", "woman-1", 1.6, 0.0);
            const auto high = speak(line, "id", "woman-1", 1.0, 4.0);
            const auto again = speak(line, "id", "woman-1", 1.0, 0.0);
            check(woman && man && fast && high && again, ("natural voices speak " + why).toRawUTF8());
            if (woman && man && fast && high && again) {
                std::printf("  natural voice: %.1f s of speech in %.1f s, woman %.0f Hz, man %.0f Hz, +4 st %.0f Hz\n",
                            woman->seconds(), took, static_cast<double>(hz(*woman)), static_cast<double>(hz(*man)), static_cast<double>(hz(*high)));
                check(woman->seconds() > 2.0 && woman->seconds() < 7.0 && fast->seconds() < woman->seconds() * 0.75, "natural speech has a sensible length and follows Speed");
                check(hz(*woman) > hz(*man) * 1.2f, "the woman speaks higher than the man");
                check(std::fabs(hz(*high) / hz(*woman) - std::exp2(4.0f / 12.0f)) < 0.08f, "Pitch moves the natural voice");
                check(again->left == woman->left, "the same text gives the same take");
            }
            check(speak("Good morning! How are you?", "en", "man-2", 1.0, 0.0) != nullptr && speak("\xe3\x81\x8a\xe3\x81\xaf\xe3\x82\x88\xe3\x81\x86\xe3\x80\x82", "ja", "woman-2", 1.0, 0.0) != nullptr,
                  ("English and Japanese " + why).toRawUTF8());
            check(speak(" ... ", "id", "woman-1", 1.0, 0.0) == nullptr && speak("Halo", "xx", "woman-1", 1.0, 0.0) == nullptr, "nothing to say and unknown languages give an error");
            if (const auto keep = juce::SystemStats::getEnvironmentVariable("OHM_KEEP_VOICES", {}); keep.isNotEmpty()) home.copyDirectoryTo(juce::File(keep));
            s.naturalVoices.unload();
            home.deleteRecursively();
        }
        // Natural speech on a track, saved with the song.
        const size_t before = s.project.tracks.size();
        auto tone = std::make_shared<ohm::AudioData>();
        tone->sampleRate = 44100.0;
        tone->left.assign(44100, 0.25f);
        ohm::Json details = ohm::Json::object();
        details.set("engine", "natural");
        details.set("voice", "woman-1");
        why.clear();
        check(s.addSpeechAudio("Halo", tone, "Woman 1", details, why) && s.project.tracks.size() == before + 1, "natural speech adds a track");
        const juce::File f = dir.getChildFile("natural.ohm");
        auto r = std::make_unique<Session>();
        check(s.save(f, why) && r->load(f, why) && r->project.tracks.back().extra["speech"]["engine"].string() == "natural"
                  && r->project.tracks.back().extra["speech"]["text"].string() == "Halo" && r->project.tracks.back().name == "Speech (Woman 1)",
              ("natural speech saved in the .ohm " + why).toRawUTF8());
        s.undo();
        check(s.project.tracks.size() == before, "one undo removes the natural speech");
    }

    {
        // Ensemble parts from the demo's saron melody, undone in one step.
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        const size_t before = s.project.tracks.size();
        s.generateEnsemble(0, ohm::EnsembleStyle::Kotekan);
        check(s.project.tracks.size() == before + 2 && s.project.tracks[1].name == "Kotekan Polos" && !s.project.tracks[2].notes.empty(),
              "kotekan polos and sangsih added under the melody");
        s.undo();
        check(s.project.tracks.size() == before, "one undo removes the ensemble parts");
    }

    {
        // Effects: a guitar track gets the amp rig, the Effects panel adds and loads chains,
        // knobs change sound without rebuilding, and the chain is saved in the .ohm.
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        s.engine.prepare(48000.0, 512);
        s.addInstrumentTrack("eguitar");
        const size_t g = s.project.tracks.size() - 1;
        check(s.project.tracks[g].effects.size() >= 3 && s.project.tracks[g].effects[1].type == "amp", "a guitar track starts with the amp rig");
        EffectsView view(s);
        view.setSize(1100, 340);
        check(view.pedalCount() == static_cast<int>(s.project.tracks[g].effects.size()), "the Effects panel shows one pedal per effect");
        view.addEffect("delay");
        check(s.project.tracks[g].effects.back().type == "delay", "+ Add Effect puts a Delay at the end of the chain");
        s.undo();
        check(s.project.tracks[g].effects.back().type != "delay", "undo removes it");
        int presetIndex = -1;
        for (size_t i = 0; i < ohm::fxPresets().size(); ++i) if (ohm::fxPresets()[i].name == "High Gain Lead") presetIndex = static_cast<int>(i);
        view.loadPreset(presetIndex);
        check(presetIndex >= 0 && s.project.tracks[g].effects.size() == ohm::fxPresets()[static_cast<size_t>(presetIndex)].chain.size(),
              "a preset replaces the chain");
        s.edit([&](ohm::Project& p) { for (int i = 0; i < 8; ++i) p.tracks[g].notes.push_back({i * 0.5, 0.45, i % 5, 0.9, ""}); });
        const juce::File wav = dir.getChildFile("fx.wav");
        check(s.exportWav(wav, err) && wav.getSize() > 10000, ("export through the effects " + err).toRawUTF8());
        const juce::File f = dir.getChildFile("fx.ohm");
        auto rOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& r = *rOwned;
        check(s.save(f, err) && r.load(f, err) && r.project.tracks.back().effects.size() == s.project.tracks[g].effects.size()
                  && r.project.tracks.back().effects[0].type == s.project.tracks[g].effects[0].type,
              ("effect chains are saved in the .ohm " + err).toRawUTF8());
    }

    {
        // Mixing and mastering: the master chain, modulators and MIDI learn.
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        s.engine.prepare(48000.0, 512);
        EffectsView view(s);
        view.setSize(1280, 360);
        view.showMaster(true);
        check(view.target() == "master" && view.pedalCount() == 0, "the Effects tab switches to the master");
        int presetIndex = -1;
        for (size_t i = 0; i < ohm::fxPresets().size(); ++i) if (ohm::fxPresets()[i].name == "Master Polish") presetIndex = static_cast<int>(i);
        view.loadPreset(presetIndex);
        check(!s.project.masterEffects.empty() && s.project.masterEffects.back().type == "limiter", "Master Polish puts a limiter last on the master");
        const std::string lfo = s.addModulator(ohm::Modulator::Kind::Lfo);
        const std::string follower = s.addModulator(ohm::Modulator::Kind::Follower);
        check(!lfo.empty() && !follower.empty() && s.project.modulators.size() == 2 && s.project.modulators[1].source == s.project.tracks[0].id,
              "an LFO and a follower are added");
        s.edit([&](ohm::Project& p) { p.masterEffects[0].mods.push_back({"tilt", lfo, 0.3}); });
        const Session::KnobRef ref{"master", 0, "tilt"};
        s.beginMidiLearn(ref);
        s.midiController(1, 21, 64);
        check(s.midiCcFor(ref) == 21, "MIDI learn maps the controller that moves");
        s.midiController(1, 21, 127);
        check(std::fabs(ohm::fxParam(s.project.masterEffects[0], "tilt") - 6.0) < 1e-6, "the controller turns the knob");
        s.removeModulator(lfo);
        check(s.project.modulators.size() == 1 && s.project.masterEffects[0].mods.empty(), "removing a modulator removes its routes");
        const juce::File wav = dir.getChildFile("master.wav");
        check(s.exportWav(wav, err) && wav.getSize() > 10000, ("export through the master chain " + err).toRawUTF8());
    }

    {
        // Phase 4c: the rig view, a user impulse response saved in the .ohm, and the tuner.
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        s.engine.prepare(48000.0, 512);
        s.addInstrumentTrack("eguitar");
        const size_t g = s.project.tracks.size() - 1;
        EffectsView view(s);
        view.setSize(1400, 420);
        view.addEffect("delay");
        view.showRig(true);
        view.rigView().layoutNow();
        check(view.showingRig() && view.rigView().hasAmp() && view.rigView().hasCabinet() && view.rigView().stompboxCount() >= 2,
              "the rig shows the amp head, the cabinet and the pedals");
        view.addEffect("ircab");
        const int slot = static_cast<int>(s.project.tracks[g].effects.size()) - 1;
        juce::AudioBuffer<float> ir(1, 4800);
        ir.clear();
        for (int i = 0; i < 2000; ++i) ir.setSample(0, i, static_cast<float>(std::exp(-i / 300.0) * ((i * 7919) % 13 - 6) / 6.0));
        const juce::File irFile = dir.getChildFile("my cab.wav");
        {
            std::unique_ptr<juce::OutputStream> os = irFile.createOutputStream();
            juce::WavAudioFormat wavFormat;
            std::unique_ptr<juce::AudioFormatWriter> w(wavFormat.createWriterFor(os.get(), 48000.0, 1, 24, {}, 0));
            if (w) { os.release(); w->writeFromAudioSampleBuffer(ir, 0, ir.getNumSamples()); }
        }
        check(s.importImpulse(irFile, s.project.tracks[g].id, slot, err), ("import an impulse response " + err).toRawUTF8());
        const auto& irSlot = s.project.tracks[g].effects[static_cast<size_t>(slot)];
        check(irSlot.file.rfind("ir/", 0) == 0 && std::fabs(ohm::fxParam(irSlot, "model") - static_cast<double>(ohm::kIrCabUser)) < 0.5,
              "the IR Cabinet switches to User IR");
        s.edit([&](ohm::Project& p) { for (int i = 0; i < 8; ++i) p.tracks[g].notes.push_back({i * 0.5, 0.45, i % 5, 0.9, ""}); });
        const juce::File f = dir.getChildFile("rig.ohm");
        auto rOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& r = *rOwned;
        check(s.save(f, err) && r.load(f, err), ("save and open a song with an IR " + err).toRawUTF8());
        const std::string irName = r.project.tracks.back().effects.back().file;
        check(!irName.empty() && r.pool.count(irName) == 1, "the impulse response is saved inside the .ohm");
        const juce::File wav = dir.getChildFile("rig.wav");
        check(r.exportWav(wav, err) && wav.getSize() > 10000, ("export through the user IR " + err).toRawUTF8());
        view.showTuner(true);
        check(view.showingTuner() && s.engine.tunerOn(), "the tuner listens to the input");
        std::vector<float> a(8192);
        for (size_t i = 0; i < a.size(); ++i) a[i] = static_cast<float>(0.4 * std::sin(2 * 3.14159265 * 110.0 * static_cast<double>(i) / 48000.0));
        view.tunerView().feed(a.data(), a.size(), 48000.0);
        check(view.tunerView().shownNote() == "A2" && std::fabs(view.tunerView().shownHz() - 110.0) < 0.5, "the tuner reads A2 at 110 Hz");
        view.showTuner(false);
        check(!s.engine.tunerOn(), "closing the tuner stops listening");
    }

    {
        // Amp captures: test signal, dry + amp tracks, training, the Amp Capture effect, save/open, undo, rack view.
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        s.engine.prepare(48000.0, 512);
        const int dryTrack = s.addCaptureTestTrack();
        check(dryTrack >= 0 && s.project.tracks[static_cast<size_t>(dryTrack)].clips.size() == 1, "Make Test Signal adds a track with the test signal");
        // "Record" an amp: soft clipping, a darker tone and 37 samples of latency.
        std::vector<float> dryAudio;
        double sr = 0;
        check(s.trackAudioMono(dryTrack, dryAudio, sr, err) && dryAudio.size() > static_cast<size_t>(30 * sr), "read the test signal back");
        juce::AudioBuffer<float> ampBuf(1, static_cast<int>(dryAudio.size()));
        ampBuf.clear();
        float lp = 0;
        for (size_t i = 0; i + 37 < dryAudio.size(); ++i) {
            lp += 0.35f * (std::tanh(5.0f * dryAudio[i]) * 0.5f - lp);
            ampBuf.setSample(0, static_cast<int>(i + 37), lp);
        }
        const juce::File ampFile = dir.getChildFile("amp.wav");
        {
            std::unique_ptr<juce::OutputStream> os = ampFile.createOutputStream();
            juce::WavAudioFormat wavFormat;
            std::unique_ptr<juce::AudioFormatWriter> w(wavFormat.createWriterFor(os.get(), sr, 1, 24, {}, 0));
            if (w) { os.release(); w->writeFromAudioSampleBuffer(ampBuf, 0, ampBuf.getNumSamples()); }
        }
        check(s.importAudioTracks(juce::Array<juce::File>{ampFile}, err), ("add the amp recording " + err).toRawUTF8());
        const int ampTrack = static_cast<int>(s.project.tracks.size()) - 1;
        std::vector<float> dry, amp;
        check(!s.captureSources(dryTrack, dryTrack, dry, amp, sr, err), "capturing needs two different tracks");
        check(s.captureSources(dryTrack, ampTrack, dry, amp, sr, err) && dry.size() == amp.size() && dry.size() > static_cast<size_t>(20 * sr),
              ("line up the dry and amp recordings " + err).toRawUTF8());
        ohm::CaptureOptions options;
        options.seconds = 4.0;
        auto model = ohm::trainCapture(dry, amp, sr, options);
        std::printf("  amp capture in the app: error %.4f\n", model.trainError);
        check(model.valid() && model.trainError < 0.15, "train a capture of the recorded amp");
        model.name = "Test Amp";
        const std::string name = s.storeCapture(model, dryTrack);
        const auto& fx = s.project.tracks[static_cast<size_t>(dryTrack)].effects;
        check(name == "Test Amp" && !fx.empty() && fx.back().type == "ampcapture" && fx.back().file == name && ohm::findCapture(name) != nullptr,
              "the capture lands as an Amp Capture effect on the dry track");
        check(s.storeCapture(model, -1) == "Test Amp 2" && s.captureNames().size() == 2, "a second capture gets a fresh name");
        s.undo();
        check(s.captureNames().size() == 1 && ohm::findCapture("Test Amp 2") == nullptr, "undo takes the capture back");
        // Through the effect, the test signal sounds like the amp.
        {
            ohm::FxChain chain({s.project.tracks[static_cast<size_t>(dryTrack)].effects.back()}, sr);
            std::vector<float> l(dry.begin(), dry.begin() + static_cast<long>(4 * sr)), r = l;
            ohm::processOffline(chain, l, r);
            double e = 0, p = 0;
            for (size_t i = 0; i < l.size(); ++i) { const double d = l[i] - amp[i]; e += d * d; p += static_cast<double>(amp[i]) * amp[i]; }
            std::printf("  amp capture effect vs the amp: %.4f\n", e / std::max(p, 1e-9));
            check(e / std::max(p, 1e-9) < 0.25, "the Amp Capture effect sounds like the amp");
        }
        const juce::File f = dir.getChildFile("capture.ohm");
        auto rOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& r = *rOwned;
        check(s.save(f, err) && r.load(f, err), ("save and open a song with a capture " + err).toRawUTF8());
        check(r.captureNames().size() == 1 && ohm::findCapture("Test Amp") != nullptr, "the capture is saved inside the .ohm");
        const juce::File wav = dir.getChildFile("capture.wav");
        check(r.exportWav(wav, err) && wav.getSize() > 10000, ("export through the capture " + err).toRawUTF8());

        s.select(dryTrack);
        EffectsView view(s);
        view.setSize(1200, 460);
        view.addEffect("compressor");
        view.showRig(true);
        view.showRack(true);
        view.rackView().layoutNow();
        const int units = static_cast<int>(s.project.tracks[static_cast<size_t>(dryTrack)].effects.size());
        check(view.showingRack() && !view.showingRig() && view.rackView().unitCount() == units && view.rackView().knobCount() >= 4,
              "the rack shows every effect as a unit with knobs");
        const double before = ohm::fxParam(s.project.tracks[static_cast<size_t>(dryTrack)].effects[0], "input");
        check(view.rackView().dragKnob(0, "input", 60.0f)
                  && ohm::fxParam(s.project.tracks[static_cast<size_t>(dryTrack)].effects[0], "input") > before + 1.0,
              "dragging a rack knob up turns it up");
        if (const char* shots = std::getenv("OHM_SNAPSHOTS")) { // a picture of the rack, for a person to look at
            view.setBounds(0, 0, 1200, 460);
            view.resized();
            const auto img = view.createComponentSnapshot(view.getLocalBounds(), true, 2.0f);
            juce::File out = juce::File(shots).getChildFile("rack.png");
            out.deleteFile();
            if (auto os = out.createOutputStream()) juce::PNGImageFormat().writeImageToStream(img, *os);
        }
        view.setCapture(0, "nobody");
        check(s.project.tracks[static_cast<size_t>(dryTrack)].effects[0].file == "nobody", "pick another capture for the unit");
        view.showRack(false);
        check(!view.showingRack() && !view.showingRig(), "back to the pedals");
        auto dialog = capturedialog::make(s);
        dialog->setSize(600, 300);
        check(dialog != nullptr, "the Capture an Amp dialog opens");
    }

    {
        // Cloud sync through a synced folder: songs list, conflict copies, locks, never overwriting a newer save.
        err.clear();
        SyncFolder sync;
        const juce::File old = sync.folder();
        const juce::File cloud = dir.getChildFile("My Cloud Drive");
        cloud.deleteRecursively();
        cloud.createDirectory();
        sync.setFolder(cloud);
        check(sync.enabled() && sync.songsFolder() == cloud.getChildFile("OHMPACKS") && sync.songsFolder().isDirectory(), "pick a sync folder");
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        s.project.title = "Lagu Hujan";
        const juce::File f = sync.fileFor(s.project.title, s.file);
        check(f.getFileName() == "Lagu Hujan.ohm" && s.save(f, err), ("save to the sync folder " + err).toRawUTF8());
        check(sync.fileFor(s.project.title, s.file) == f, "saving again goes to the same song");
        check(sync.fileFor(s.project.title, {}).getFileName() == "Lagu Hujan 2.ohm", "a new song never replaces another");
        f.copyFileTo(f.getSiblingFile("Lagu Hujan (1).ohm"));
        auto songs = sync.songs();
        bool listed = false, conflict = false;
        for (const auto& song : songs) {
            listed = listed || song.name == "Lagu Hujan";
            conflict = conflict || (song.name == "Lagu Hujan (1)" && song.conflictOf == "Lagu Hujan");
        }
        check(songs.size() == 2 && listed && conflict, "the sync folder lists songs and marks the service's conflict copies");
        // Locks.
        SyncFolder::writeLock(f);
        ohm::SyncLock lock;
        check(SyncFolder::readLock(f, lock) && lock.device == SyncFolder::deviceName().toStdString()
                  && !lock.heldElsewhere(lock.device, juce::Time::currentTimeMillis()), "this device's lock");
        SyncFolder::lockFile(f).replaceWithText(juce::String(ohm::SyncLock{"Studio PC", juce::Time::currentTimeMillis()}.toJson()));
        check(SyncFolder::readLock(f, lock) && lock.heldElsewhere(SyncFolder::deviceName().toStdString(), juce::Time::currentTimeMillis()),
              "a song open on another device shows up");
        SyncFolder::releaseLock(f);
        check(SyncFolder::lockFile(f).existsAsFile(), "another device's lock is left alone");
        SyncFolder::lockFile(f).deleteFile();
        // Another device saves while this one has the song open.
        check(!s.changedOnDisk(), "nothing changed yet");
        juce::Thread::sleep(1100); // file times have one-second steps on some file systems
        {
            auto otherOwned = std::make_unique<Session>();
            Session& other = *otherOwned;
            check(other.load(f, err), "the other device opens it");
            other.addInstrumentTrack("piano");
            check(other.save(f, err), "the other device saves");
        }
        check(s.changedOnDisk(), "this device sees the song changed elsewhere");
        const juce::File saved = s.saveKeepingOthers("Laptop", err);
        check(saved.getFileName() == "Lagu Hujan (from Laptop).ohm" && s.file == saved && f.existsAsFile(),
              "saving keeps the other device's version and writes a copy");
        auto r = std::make_unique<Session>();
        check(r->load(f, err) && r->project.tracks.size() == s.project.tracks.size() + 1, "the other device's save is untouched");
        check(s.saveKeepingOthers("Laptop", err) == saved, "the copy then saves normally");
        sync.setFolder(old);
        check(sync.folder() == old, "the sync setting is restored");
        SyncFolder::candidates(); // finds nothing here, but must not fail
    }

    {
        // Phase 5a: AI Compose from a prompt, sections, hybrid (locked tracks), regenerate.
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        s.engine.prepare(48000.0, 512);
        s.addInstrumentTrack("piano");
        s.edit([&](ohm::Project& p) { p.tracks.back().notes.push_back({0, 2, 4, 0.8, ""}); p.tracks.back().name = "My Piano"; p.tracks.back().locked = true; });
        ComposeView view(s);
        view.setSize(620, 470);
        view.setPrompt("dangdut koplo 140 bpm sedih, suling lead, 24 bars");
        check(view.request().genre == "dangdut" && view.request().bars == 24, "the prompt sets the genre and the length");
        view.compose();
        bool hasKendang = false, hasSuling = false, keptMine = false;
        for (const auto& t : s.project.tracks) {
            hasKendang = hasKendang || t.instrument == "kendang";
            hasSuling = hasSuling || t.instrument == "suling";
            keptMine = keptMine || t.name == "My Piano";
        }
        check(hasKendang && hasSuling && keptMine && s.project.bars == 24,
              "AI Compose writes kendang and suling parts and keeps the user's locked track");
        check(!s.project.sections.empty() && s.project.sections.back().end() <= s.project.lengthInBeats() + 1e-6, "the song gets its sections");
        int lead = -1;
        for (size_t i = 0; i < s.project.tracks.size(); ++i) if (ohm::trackRole(s.project.tracks[i]) == "lead") lead = static_cast<int>(i);
        const auto before = s.project.tracks[static_cast<size_t>(lead)].notes.size();
        check(s.regeneratePart(lead), "a part gets a new variation");
        s.undo();
        check(s.project.tracks[static_cast<size_t>(lead)].notes.size() == before, "undo brings the old part back");
        check(s.regenerateSection(1), "a section is written again");
        s.setLocked(lead, true);
        const auto leadNotes = s.project.tracks[static_cast<size_t>(lead)].notes.size();
        const double tempoBefore = s.project.bpm;
        view.setPrompt("pop happy");
        view.compose();
        bool lockedKept = false;
        for (const auto& t : s.project.tracks) lockedKept = lockedKept || (t.locked && t.notes.size() == leadNotes);
        check(lockedKept && std::fabs(s.project.bpm - tempoBefore) < 1e-9, "composing again keeps the locked track and the song's tempo");
        const juce::File f = dir.getChildFile("composed.ohm");
        auto rOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& r = *rOwned;
        check(s.save(f, err) && r.load(f, err) && r.project.sections.size() == s.project.sections.size(), ("sections are saved " + err).toRawUTF8());
        const juce::File wav = dir.getChildFile("composed.wav");
        check(s.exportWav(wav, err) && wav.getSize() > 100000, ("export the composed song " + err).toRawUTF8());
    }

    {
        // Phase 5b: the Assistant: commands, autocorrection, mix and master.
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        s.engine.prepare(48000.0, 512);
        ComposeView compose(s);
        compose.setPrompt("pop happy 16 bars");
        compose.compose();
        AssistantView view(s);
        view.setSize(1200, 420);
        const size_t tracks = s.project.tracks.size();
        view.runCommand("tambah gong setiap 4 bar");
        check(s.project.tracks.size() == tracks + 1 && s.project.tracks.back().instrument == "gong", "a command adds a gong on every 4th bar");
        s.undo();
        check(s.project.tracks.size() == tracks, "one undo removes what the command did");
        view.runCommand("make the chorus louder then tempo 100");
        check(std::fabs(s.project.bpm - 100.0) < 1e-9, "two commands in one line");
        const juce::String no = view.runCommand("please do a backflip");
        check(no.startsWith("Not understood"), "an unknown command changes nothing and says so");
        int lead = -1;
        for (size_t i = 0; i < s.project.tracks.size(); ++i) if (ohm::trackRole(s.project.tracks[i]) == "lead") lead = static_cast<int>(i);
        s.select(lead);
        // A long note outside the chord at bar 1 (the composed song's first chord changes with its seed).
        for (int d : {3, 1, 5, 6, 2, 4, 0}) {
            s.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(lead)].notes.push_back({0, 2, d, 0.8, ""}); });
            view.findWrongNotes();
            if (view.suggestionCount() >= 1) break;
            s.undo();
        }
        check(view.suggestionCount() >= 1, "the clashing note is found");
        check(view.applyChecked() >= 1 && view.suggestionCount() == 0, "fixing it leaves no clashes");
        view.suggestReharm(1);
        check(view.suggestionCount() >= 1, "reharmonization ideas for a section");
        view.analyseMix(false);
        check(view.suggestionCount() >= 1, "the mix assistant has suggestions for a new song");
        check(view.applyChecked() >= 1, "mix suggestions apply");
        view.master("spotify", false);
        check(!s.project.masterEffects.empty() && s.project.masterEffects.back().type == "limiter", "the master assistant builds a chain");
        std::vector<float> L, R;
        ohm::Engine::renderOffline(ohm::compileSong(s.project, s.pool, &s.customInstruments(), nullptr, 44100.0), 44100.0, s.project.lengthInBeats() * 60.0 / s.project.bpm + 1.5, L, R);
        const double lufs = ohm::integratedLufs(L, R, 44100.0), tp = ohm::truePeakDb(L, R);
        check(std::fabs(lufs + 14.0) < 1.0 && tp < -0.5,
              ("the master reaches -14 LUFS for Spotify, got " + juce::String(lufs, 1) + " LUFS, " + juce::String(tp, 1) + " dBTP").toRawUTF8());
    }

    {
        // Phase 6a: Touch Instruments and Live Loops.
        auto sOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& s = *sOwned;
        s.engine.prepare(48000.0, 512);
        s.addInstrumentTrack("saron");
        s.select(static_cast<int>(s.project.tracks.size()) - 1);
        s.edit([](ohm::Project& p) { p.scale = "slendro"; });
        TouchView touch(s);
        touch.setSize(900, 400);
        check(touch.layout().kind == ohm::TouchKind::Bars && touch.layout().pads.size() == 6, "a saron gets six bars in Slendro");
        auto tap = [&](juce::Component& c, juce::Point<float> at, bool up, juce::ModifierKeys mods) {
            auto src = juce::Desktop::getInstance().getMainMouseSource();
            juce::MouseEvent e(src, at, mods, juce::MouseInputSource::defaultPressure, 0, 0, 0, 0, &c, &c, juce::Time::getCurrentTime(), at,
                               juce::Time::getCurrentTime(), 1, false);
            if (up) c.mouseUp(e); else c.mouseDown(e);
        };
        tap(touch, touch.padBounds(2).getCentre(), false, {});
        tap(touch, touch.padBounds(2).getCentre(), true, {});
        check(touch.ringingCount() == 1, "a struck bar keeps ringing after the finger lifts");
        tap(touch, touch.padBounds(2).getCentre(), false, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier));
        tap(touch, touch.padBounds(2).getCentre(), true, {});
        check(touch.ringingCount() == 0, "damping stops the bar");
        // Angklung: a held bar rattles when the phone is shaken, and on its own while held.
        s.addInstrumentTrack("angklung");
        s.select(static_cast<int>(s.project.tracks.size()) - 1);
        s.dispatchPendingMessages();
        check(touch.layout().kind == ohm::TouchKind::Bars && touch.layout().rattles, "an angklung gets bars that rattle");
        check(touch.rattle(0.8f) == 0, "nothing held, nothing rattles");
        tap(touch, touch.padBounds(1).getCentre(), false, {});
        int shaken = 0;
        for (int i = 0; i < 60; ++i) { // one second of a 6 Hz shake, 60 readings
            const double t = 100.0 + i / 60.0;
            shaken += touch.motionReading(t, static_cast<float>(1.5 * std::sin(6.283185307179586 * 6.0 * t)), 0.0f, 1.0f);
        }
        check(shaken >= 8 && shaken <= 14, ("shaking rattles the held angklung bar: " + juce::String(shaken) + " rattles").toRawUTF8());
        tap(touch, touch.padBounds(1).getCentre(), true, {});
        check(touch.rattle(0.8f) == 0, "lifting the finger stops the rattle");
        s.addInstrumentTrack("aguitar");
        s.edit([](ohm::Project& p) { p.scale = "major"; });
        const int gtr = static_cast<int>(s.project.tracks.size()) - 1;
        s.select(gtr);
        s.dispatchPendingMessages(); // the views hear about it (asynchronous in the app)
        check(touch.layout().kind == ohm::TouchKind::Strings && touch.chordCount() == 6,
              ("a guitar gets strings and the chord strip (" + juce::String(ohm::touchKindName(touch.layout().kind)) + ", " + juce::String(touch.chordCount()) +
               " chords, track " + juce::String(s.selected) + " " + s.project.tracks[static_cast<size_t>(s.selected)].instrument + ")").toRawUTF8());
        // Rec Notes: a strum while the song plays is written into the track.
        touch.recordNotes = true;
        s.engine.play();
        touch.playChord(0, true);
        s.engine.stop();
        check(!s.project.tracks[static_cast<size_t>(gtr)].notes.empty(), "a strum is recorded into the track");

        // Live Loops on a composed song.
        ComposeView compose(s);
        compose.setPrompt("pop happy 16 bars");
        compose.compose();
        LiveLoopsView loops(s);
        loops.setSize(900, 400);
        const std::string drums = s.project.tracks[0].id;
        loops.toggleCell(2, 0);
        check(!ohm::sceneTrackOn(s.project, 2, drums), "a cell switches a track off in a scene");
        loops.launch(2);
        check(s.engine.isPlaying() && s.project.loop && std::fabs(s.project.loopStart - s.project.sections[2].start) < 1e-9 && s.project.tracks[0].mute,
              "launching a scene loops its section without the switched-off track");
        loops.launch(1);
        check(loops.queuedScene() == 1, "while playing, the next scene waits for the bar line");
        s.engine.stop();
        const juce::File f = dir.getChildFile("loops.ohm");
        auto rOwned = std::make_unique<Session>();
        Session& r = *rOwned;
        check(s.save(f, err) && r.load(f, err) && !ohm::sceneTrackOn(r.project, 2, drums), ("Live Loops scenes are saved in the song " + err).toRawUTF8());
    }

    {
        // Phase 7a: export (mixdown formats, loudness, stems, MIDI, GarageBand, Kepatihan).
        auto sOwned = std::make_unique<Session>(); // the gamelan demo song
        Session& s = *sOwned;
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        auto readBack = [&](const juce::File& f, double& sr, juce::int64& frames, int& bitsOut) {
            std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(f));
            if (!rd) return false;
            sr = rd->sampleRate;
            frames = rd->lengthInSamples;
            bitsOut = static_cast<int>(rd->bitsPerSample);
            return rd->numChannels == 2;
        };
        const double secs = ohm::songSeconds(s.project);
        struct Case { const char* fmt; int bits; double sr; };
        for (const Case c : {Case{"wav", 16, 44100}, Case{"wav", 32, 96000}, Case{"aiff", 24, 48000}, Case{"flac", 24, 88200}, Case{"ogg", 16, 48000}}) {
            Session::ExportOptions o;
            o.format = c.fmt;
            o.bits = c.bits;
            o.sampleRate = c.sr;
            const juce::File f = dir.getChildFile(juce::String("mix-") + c.fmt + juce::String(c.bits) + Session::exportExtension(o));
            double sr = 0;
            juce::int64 frames = 0;
            int b = 0;
            const bool ok = s.exportSong(f, o, err) && readBack(f, sr, frames, b);
            check(ok && std::fabs(sr - c.sr) < 1 && std::fabs(static_cast<double>(frames) - secs * c.sr) < c.sr * 0.1 &&
                      (std::string(c.fmt) == "ogg" || b == c.bits),
                  ("export " + juce::String(c.fmt) + " " + juce::String(c.bits) + "-bit " + juce::String(c.sr) + " Hz " + err).toRawUTF8());
        }
        {
            // MP3 through the LAME library that ships beside the app (a framework on iOS).
           #if JUCE_WINDOWS || JUCE_MAC || JUCE_LINUX || JUCE_IOS
            check(mp3::available(), ("the LAME library for MP3 is found " + mp3::libraryPath() + " " + mp3::version()).toRawUTF8());
           #endif
            if (mp3::available()) {
                Session::ExportOptions o;
                o.format = "mp3";
                o.mp3Kbps = 320;
                o.sampleRate = 96000; // above what MP3 carries: LAME resamples to 48 kHz
                const juce::File f = dir.getChildFile("mix" + Session::exportExtension(o));
                juce::MemoryBlock bytes;
                const bool ok = s.exportSong(f, o, err) && f.loadFileAsData(bytes);
                const auto* d = static_cast<const unsigned char*>(bytes.getData());
                size_t at = 0; // skip the ID3v2 tag
                if (bytes.getSize() > 10 && d[0] == 'I' && d[1] == 'D' && d[2] == '3')
                    at = 10 + ((size_t(d[6]) << 21) | (size_t(d[7]) << 14) | (size_t(d[8]) << 7) | size_t(d[9]));
                const bool frame = bytes.getSize() > at + 200 && d[at] == 0xFF && (d[at + 1] & 0xE0) == 0xE0 &&
                                   ((d[at + 2] >> 2) & 3) == 1;  // MPEG-1 sample rate index 1 = 48 kHz
                const char tagId[] = "Info"; // the LAME tag of a constant bit rate file
                const bool infoTag = bytes.getSize() > at + 200 && std::search(d + at, d + at + 200, tagId, tagId + 4) != d + at + 200;
                const double expected = secs * 320000.0 / 8.0;
                const double size = static_cast<double>(bytes.getSize());
                check(ok && frame && infoTag && size > expected * 0.85 && size < expected * 1.15,
                      ("export mp3 320 kbps, 48 kHz with a LAME tag (" + juce::String(juce::roundToInt(size / 1024.0)) + " KB) " + err).toRawUTF8());
            }
        }
        {
            Session::ExportOptions o;
            o.loudness = "spotify";
            o.bits = 32;
            const juce::File f = dir.getChildFile("loud.wav");
            std::unique_ptr<juce::AudioFormatReader> rd;
            if (s.exportSong(f, o, err)) rd.reset(fm.createReaderFor(f));
            std::vector<float> l, r;
            if (rd) {
                juce::AudioBuffer<float> buf(2, static_cast<int>(rd->lengthInSamples));
                rd->read(&buf, 0, buf.getNumSamples(), 0, true, true);
                l.assign(buf.getReadPointer(0), buf.getReadPointer(0) + buf.getNumSamples());
                r.assign(buf.getReadPointer(1), buf.getReadPointer(1) + buf.getNumSamples());
            }
            const double lufs = l.empty() ? -100 : ohm::integratedLufs(l, r, rd->sampleRate);
            const double tp = l.empty() ? 10 : ohm::truePeakDb(l, r);
            check(!l.empty() && tp <= -0.9 && (std::fabs(lufs + 14) < 0.6 || tp > -1.2),
                  ("loudness target on export: " + juce::String(lufs, 1) + " LUFS, " + juce::String(tp, 1) + " dBTP " + err).toRawUTF8());
        }
        {
            Session::ExportOptions o;
            o.kind = Session::ExportKind::Stems;
            o.sampleRate = 44100;
            const juce::File folder = dir.getChildFile("stems");
            juce::Array<juce::File> files;
            const bool ok = s.exportSong(folder, o, err, &files);
            bool same = ok && files.size() == static_cast<int>(s.project.tracks.size());
            juce::int64 first = -1;
            for (const auto& f : files) {
                double sr = 0;
                juce::int64 frames = 0;
                int b = 0;
                same = same && readBack(f, sr, frames, b) && (first < 0 || frames == first);
                first = frames;
            }
            check(same, ("stems: one file per track, all the same length " + err).toRawUTF8());
        }
        {
            Session::ExportOptions o;
            o.kind = Session::ExportKind::Midi;
            const juce::File f = dir.getChildFile("song.mid");
            juce::MidiFile mf;
            bool ok = s.exportSong(f, o, err);
            if (ok) {
                juce::FileInputStream in(f);
                ok = in.openedOk() && mf.readFrom(in);
            }
            int notes = 0, expected = 0;
            for (int t = 0; ok && t < mf.getNumTracks(); ++t)
                for (const auto* e : *mf.getTrack(t)) notes += e->message.isNoteOn() ? 1 : 0;
            for (const auto& t : s.project.tracks) expected += static_cast<int>(t.notes.size());
            check(ok && mf.getNumTracks() == static_cast<int>(s.project.tracks.size()) + 1 && notes == expected,
                  ("MIDI export opens in JUCE with every note (" + juce::String(notes) + "/" + juce::String(expected) + ") " + err).toRawUTF8());
        }
        {
            Session::ExportOptions o;
            o.kind = Session::ExportKind::GarageBand;
            const juce::File folder = dir.getChildFile("gb");
            juce::Array<juce::File> files;
            const bool ok = s.exportSong(folder, o, err, &files);
            check(ok && folder.getChildFile("README.txt").loadFileAsString().contains("BPM") && folder.getChildFile("Mix.wav").existsAsFile() &&
                      folder.getChildFile("Stems").getNumberOfChildFiles(juce::File::findFiles) == static_cast<int>(s.project.tracks.size()) &&
                      folder.getChildFile("MIDI").getNumberOfChildFiles(juce::File::findFiles) > 0 && folder.getChildFile("Kepatihan.txt").existsAsFile(),
                  ("GarageBand package " + err).toRawUTF8());
        }
        {
            Session::ExportOptions o;
            o.kind = Session::ExportKind::Kepatihan;
            const juce::File f = dir.getChildFile("song.txt");
            check(s.hasKepatihan() && s.exportSong(f, o, err) && f.loadFileAsString().contains("("), ("Kepatihan notation " + err).toRawUTF8());
            ExportView view(s);
            view.setKind(Session::ExportKind::Midi);
            check(view.options().kind == Session::ExportKind::Midi, "the export dialog picks what to export");
        }
    }

    {
        // Phase 7b: MIDI import, stems back in as audio tracks, MusicXML.
        auto sOwned = std::make_unique<Session>();
        Session& s = *sOwned;
        Session::ExportOptions o;
        o.kind = Session::ExportKind::Midi;
        const juce::File mid = dir.getChildFile("round.mid");
        check(s.exportSong(mid, o, err), ("MIDI for the round trip " + err).toRawUTF8());
        auto rOwned = std::make_unique<Session>();
        Session& r = *rOwned;
        r.edit([](ohm::Project& p) { p.tracks.clear(); p.bpm = 140; });
        juce::String report;
        const bool ok = r.importMidi(mid, err, &report);
        bool same = ok && r.project.tracks.size() == s.project.tracks.size() && std::fabs(r.project.bpm - s.project.bpm) < 0.01;
        for (size_t i = 0; same && i < s.project.tracks.size(); ++i) {
            const auto& a = s.project.tracks[i].notes;
            const auto& b = r.project.tracks[i].notes;
            same = a.size() == b.size();
            if (!ohm::instrumentOrDefault(s.project.tracks[i].instrument).isDrum())
                for (size_t k = 0; same && k < a.size(); ++k) same = a[k].degree == b[k].degree && std::fabs(a[k].start - b[k].start) < 1e-3;
        }
        check(same, ("MIDI import brings the gamelan song back on the same pelog steps: " + report + " " + err).toRawUTF8());
        r.undo();
        check(r.project.tracks.empty(), "MIDI import is one undo step");

        o = {};
        o.kind = Session::ExportKind::Stems;
        juce::Array<juce::File> stems;
        const juce::File folder = dir.getChildFile("stems7b");
        s.exportSong(folder, o, err, &stems);
        r.edit([](ohm::Project& p) { p.tracks.clear(); });
        check(r.importAudioTracks(stems, err) && static_cast<int>(r.project.tracks.size()) == stems.size() &&
                  r.project.tracks[0].kind == ohm::Track::Kind::Audio && r.project.tracks[0].name == s.project.tracks[0].name &&
                  r.project.tracks[0].clips.size() == 1 && std::fabs(r.project.tracks[0].clips[0].start) < 1e-9,
              ("stems come back as audio tracks at bar 1, named after the track " + err).toRawUTF8());

        o = {};
        o.kind = Session::ExportKind::MusicXml;
        const juce::File xml = dir.getChildFile("score.musicxml");
        std::unique_ptr<juce::XmlElement> doc;
        if (s.hasScore() && s.exportSong(xml, o, err)) doc = juce::XmlDocument::parse(xml);
        check(doc && doc->hasTagName("score-partwise") && doc->getChildByName("part") != nullptr, ("MusicXML score parses " + err).toRawUTF8());
        check(Session::exportExtension(o) == ".musicxml", "MusicXML file extension");
    }

    {
        // A project saved by the web prototype.
        const juce::File j = dir.getChildFile("proto.ohm.json");
        j.replaceWithText(R"({"format":"ohm","version":1,"bpm":100,"key":0,"scale":"slendro","bars":2,"master":0.8,
            "rig":{"amp":{"gain":0.4}},"tracks":[{"id":"t1","name":"Kacapi","inst":"kacapi","notes":[{"t":0,"d":1,"deg":3,"v":0.8}]}]})");
        auto cOwned = std::make_unique<Session>(); // on the heap: a Session holds the whole audio engine
        Session& c = *cOwned;
        check(c.load(j, err), ("open prototype .ohm.json " + err).toRawUTF8());
        check(c.project.scale == "slendro" && c.project.tracks.size() == 1 && c.project.extra.has("rig"), "prototype fields kept");
        check(c.file == juce::File(), "prototype JSON opens as a new unsaved song");
    }

    {
        // Recorded instruments: the sound packs that come with the app are found,
        // decode, and play in an export (desktop installs always carry them).
        auto sOwned = std::make_unique<Session>();
        Session& s = *sOwned;
        auto& lib = ohm::SoundLibrary::get();
        const bool any = !lib.packs().empty();
       #if JUCE_WINDOWS || JUCE_MAC || JUCE_LINUX
        check(any, "the sound packs installed with the app are found");
       #endif
        if (any) {
            const bool was = s.soundPacks.useRecorded();
            lib.setEnabled(true);
            s.soundPacks.loadNow({"piano", "drums", "saron", "erhu", "qanun", "tabla", "suling", "koto", "water", "kacapi", "kacapi-rincik"});
            const auto* piano = ohm::findInstrument("piano");
            check(piano && piano->sampled && piano->zones.size() > 50, "the piano plays recorded samples");
            const auto* drums = ohm::findInstrument("drums");
            check(drums && drums->sampled && drums->rows.size() >= 14, "the drum kit plays recorded samples");
            check(!ohm::recordedCabinetImpulse(0, 48000.0).empty(), "a recorded speaker cabinet loads");
            const auto* saron = ohm::findInstrument("saron");
            check(saron && saron->sampled && saron->zones.size() >= 14, "the gamelan saron plays recorded samples");
            const auto* erhu = ohm::findInstrument("erhu");
            check(erhu && erhu->sampled, "the erhu plays recorded samples");
            const auto* qanun = ohm::findInstrument("qanun");
            check(qanun && qanun->sampled && qanun->zones.size() >= 24, "the qanun plays recorded samples");
            const auto* tabla = ohm::findInstrument("tabla");
            check(tabla && tabla->sampled && tabla->rows.size() >= 11, "the tabla plays recorded strokes");
            const auto* suling = ohm::findInstrument("suling");
            check(suling && suling->sampled && suling->zones.size() >= 10, "the suling plays recorded notes");
            const auto* koto = ohm::findInstrument("koto");
            check(koto && koto->sampled && koto->zones.size() >= 10, "the koto plays recorded notes");
            const auto* water = ohm::findInstrument("water");
            check(water && water->sampled, "the water drops are recorded");
            const auto* kacapi = ohm::findInstrument("kacapi");
            check(kacapi && kacapi->sampled && kacapi->zones.size() >= 20, "the kacapi plays recorded notes");
            const auto* rincik = ohm::findInstrument("kacapi-rincik");
            check(rincik && rincik->sampled && rincik->zones.size() >= 12, "the kacapi rincik plays recorded notes");
            s.edit([](ohm::Project& p) {
                p.tracks.resize(2);
                p.tracks[0].instrument = "piano";
                p.tracks[1].instrument = "drums";
            });
            const juce::File wav = dir.getChildFile("recorded.wav");
            check(s.exportWav(wav, err), ("export with recorded instruments " + err).toRawUTF8());
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(wav));
            float peak = 0;
            if (r) {
                juce::AudioBuffer<float> b(static_cast<int>(r->numChannels), static_cast<int>(r->lengthInSamples));
                r->read(&b, 0, b.getNumSamples(), 0, true, true);
                peak = b.getMagnitude(0, b.getNumSamples());
            }
            check(peak > 0.02f && peak < 1.0f, "recorded instruments sound in the export and do not clip");
            lib.setEnabled(was);
        }
    }

    dir.deleteRecursively();
    {
        check(std::string(ohm::installerAssetName(UpdateChecker::platformName())).size() > 4, "update check knows this platform's installer");
        // The network part runs only when asked (CI runners share GitHub's rate limit).
        if (juce::SystemStats::getEnvironmentVariable("OHM_SELFTEST_NETWORK", {}) == "1") {
            int status = 0;
            auto in = juce::URL(UpdateChecker::latestReleaseApi).createInputStream(
                juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders("User-Agent: OHMPACKS-update-check").withConnectionTimeoutMs(10000).withStatusCode(&status));
            check(in != nullptr && (status == 200 || status == 404), "GitHub latest-release request answers");
        }
    }

    {
        // In-app update: the download is kept only when it matches GitHub's SHA-256.
        const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ohm-update-test");
        tmp.createDirectory();
        const juce::File source = tmp.getChildFile("source.bin"), got = tmp.getChildFile("got.bin");
        juce::MemoryBlock data;
        for (int i = 0; i < 300000; ++i) data.append(&i, 1);
        source.replaceWithData(data.getData(), data.getSize());
        const juce::String sha = juce::SHA256(source).toHexString();
        juce::String e1, e2;
        float last = 0;
        const bool good = UpdateInstaller::downloadAndVerify(juce::URL(source), sha, source.getSize(), got,
                                                             [&](float p) { last = p; return true; }, e1);
        check(good && got.getSize() == source.getSize() && last > 0.99f, ("an update download passes its checksum " + e1).toRawUTF8());
        const bool bad = UpdateInstaller::downloadAndVerify(juce::URL(source), juce::String::repeatedString("0", 64), 0, got, {}, e2);
        check(!bad && !got.exists() && e2.contains("checksum"), "a download with the wrong checksum is thrown away");
        ohm::ReleaseInfo noDigest;
        noDigest.downloadUrl = "https://example.com/x";
        check(!UpdateInstaller::canInstall(noDigest), "no checksum, no in-place install");
        // The SHA-256 in JUCE and in the core agree (the core checks delta updates).
        check(sha == juce::String(ohm::sha256File(source.getFullPathName().toStdString())), "the core's SHA-256 matches JUCE's");
       #if JUCE_LINUX
        // A delta update for an AppImage: the new version is built next to it, then checked.
        {
            const juce::File image = tmp.getChildFile("OHMPACKS.AppImage"), next = tmp.getChildFile("next.AppImage");
            juce::MemoryBlock nextData(data);
            for (size_t i = 1000; i < nextData.getSize(); i += 4096) static_cast<char*>(nextData.getData())[i] ^= 0x33;
            image.replaceWithData(data.getData(), data.getSize());
            next.replaceWithData(nextData.getData(), nextData.getSize());
            const juce::File delta = tmp.getChildFile("u.ohmdelta");
            std::string err;
            check(ohm::makeTreeDelta(image.getFullPathName().toStdString(), next.getFullPathName().toStdString(), JUCE_APPLICATION_VERSION_STRING,
                                     "99.0.0", "linux", delta.getFullPathName().toStdString(), nullptr, err), ("make a delta update " + err).c_str());
            const juce::String before = juce::SystemStats::getEnvironmentVariable("APPIMAGE", {});
            setenv("APPIMAGE", image.getFullPathName().toRawUTF8(), 1);
            juce::String stageError;
            const juce::File staged = UpdateInstaller::stageDelta(delta, {}, stageError);
            check(UpdateInstaller::isStaged(staged) && staged.getSize() == next.getSize()
                      && juce::SHA256(staged).toHexString() == juce::SHA256(next).toHexString(), ("a delta update builds the new AppImage " + stageError).toRawUTF8());
            image.replaceWithText("changed by hand");
            const juce::File refused = UpdateInstaller::stageDelta(delta, {}, stageError);
            check(refused == juce::File() && stageError.isNotEmpty(), "a changed AppImage gets the full installer instead");
            if (before.isEmpty()) unsetenv("APPIMAGE"); else setenv("APPIMAGE", before.toRawUTF8(), 1);
        }
       #endif
        tmp.deleteRecursively();
    }

    std::cout << (failures == 0 ? "All self-tests passed" : "Self-test FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
