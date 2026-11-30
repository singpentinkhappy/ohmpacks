// Headless smoke test of the app layer, run by CI on every platform:
//   OHMPACKS --self-test
// Saves a project with a recorded clip as .ohm, opens it again, imports a
// prototype .ohm.json and exports a WAV, checking the results each time.

#include "Session.h"

#include <cmath>
#include <iostream>

namespace {
int failures = 0;
void check(bool ok, const char* what)
{
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
    if (!ok) ++failures;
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
        Session a;
        a.engine.prepare(48000.0, 512);
        check(a.project.tracks.size() == 4 && a.project.scale == "pelog", "demo song loads (Pelog gamelan)");
        a.addAudioTrack();
        auto data = std::make_shared<ohm::AudioData>();
        data->sampleRate = 48000.0;
        data->left.resize(48000);
        for (size_t i = 0; i < data->left.size(); ++i) data->left[i] = 0.5f * static_cast<float>(std::sin(i * 0.05));
        a.pool["audio/rec-1.wav"] = data;
        const int t = a.selected;
        a.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(t)].clips.push_back({"audio/rec-1.wav", 2.0, 1.5, 0.0, 1.0}); });
        a.edit([&](ohm::Project& p) { p.tracks[0].notes.push_back({3.5, 0.5, 9, 0.7, ""}); });
        a.undo();
        check(a.project.tracks[0].notes.size() == 16, "undo removes the last note");
        a.redo();
        check(a.project.tracks[0].notes.size() == 17, "redo puts it back");

        const juce::File f = dir.getChildFile("song.ohm");
        check(a.save(f, err), ("save .ohm " + err).toRawUTF8());
        check(f.getSize() > 1000 && !a.dirty, "file written, project clean");

        Session b;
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

        // Autosave and crash recovery (keeps any real autosave of the user's aside).
        const juce::File autosave = Session::autosaveFile();
        const juce::File kept = autosave.getSiblingFile("autosave-selftest-backup.ohm");
        if (autosave.existsAsFile()) autosave.moveFileTo(kept);
        b.edit([](ohm::Project& p) { p.title = "Unsaved idea"; });
        b.autosave();
        check(autosave.existsAsFile(), "autosave writes unsaved work");
        Session d;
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
        Session s;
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
        Session r;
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
        Session s;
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
        // Ensemble parts from the demo's saron melody, undone in one step.
        Session s;
        const size_t before = s.project.tracks.size();
        s.generateEnsemble(0, ohm::EnsembleStyle::Kotekan);
        check(s.project.tracks.size() == before + 2 && s.project.tracks[1].name == "Kotekan Polos" && !s.project.tracks[2].notes.empty(),
              "kotekan polos and sangsih added under the melody");
        s.undo();
        check(s.project.tracks.size() == before, "one undo removes the ensemble parts");
    }

    {
        // A project saved by the web prototype.
        const juce::File j = dir.getChildFile("proto.ohm.json");
        j.replaceWithText(R"({"format":"ohm","version":1,"bpm":100,"key":0,"scale":"slendro","bars":2,"master":0.8,
            "rig":{"amp":{"gain":0.4}},"tracks":[{"id":"t1","name":"Kacapi","inst":"kacapi","notes":[{"t":0,"d":1,"deg":3,"v":0.8}]}]})");
        Session c;
        check(c.load(j, err), ("open prototype .ohm.json " + err).toRawUTF8());
        check(c.project.scale == "slendro" && c.project.tracks.size() == 1 && c.project.extra.has("rig"), "prototype fields kept");
        check(c.file == juce::File(), "prototype JSON opens as a new unsaved song");
    }

    dir.deleteRecursively();
    std::cout << (failures == 0 ? "All self-tests passed" : "Self-test FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
