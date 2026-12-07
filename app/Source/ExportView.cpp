#include "ExportView.h"
#include "Mp3Encoder.h"
#include "Platform.h"

#include "ohm/Assist.h"
#include "ohm/Export.h"

#include <cmath>

namespace {
const double rates[] = {44100, 48000, 88200, 96000, 176400, 192000};
const char* formats[] = {"wav", "aiff", "flac", "ogg", "mp3"};
const int bitRates[] = {128, 192, 256, 320};
} // namespace

ExportView::ExportView(Session& s) : session(s)
{
    for (auto* l : {&whatLabel, &formatLabel, &bitsLabel, &rateLabel, &loudLabel}) {
        l->setColour(juce::Label::textColourId, theme::mute);
        addAndMakeVisible(l);
    }
    what.addItem("Song (mixdown)", 1);
    what.addItem("Stems (one file per track)", 2);
    what.addItem("MIDI", 3);
    what.addItem("Export for GarageBand (stems + MIDI + readme)", 4);
    what.addItem("Kepatihan notation (gamelan)", 5);
    what.addItem("Score (MusicXML for MuseScore, Sibelius, Dorico)", 6);
    what.setItemEnabled(5, session.hasKepatihan());
    what.setItemEnabled(6, session.hasScore());
    format.addItem("WAV", 1);
    format.addItem("AIFF", 2);
    format.addItem("FLAC (lossless)", 3);
    format.addItem("OGG Vorbis", 4);
    format.addItem(mp3::available() ? juce::String("MP3") : juce::String("MP3 (needs the LAME library, not on this device)"), 5);
    format.setItemEnabled(5, mp3::available());
    for (int k : bitRates) kbps.addItem(juce::String(k) + " kbps" + (k == 320 ? " (best)" : k == 128 ? " (small)" : ""), k);
    kbps.setSelectedId(320, juce::dontSendNotification);
    addChildComponent(kbps);
    bits.addItem("16-bit", 16);
    bits.addItem("24-bit", 24);
    bits.addItem("32-bit float", 32);
    for (int i = 0; i < 6; ++i) rate.addItem(juce::String(rates[i] / 1000.0, std::fmod(rates[i], 1000.0) > 1.0 ? 1 : 0) + " kHz", i + 1);
    loudness.addItem("As mixed (no change)", 1);
    int id = 2;
    for (const auto& t : ohm::masterTargets())
        loudness.addItem(theme::utf8(t.name) + "  (" + juce::String(t.lufs, 0) + " LUFS, " + juce::String(t.truePeak, 1) + " dBTP)", id++);
    what.setSelectedId(1, juce::dontSendNotification);
    format.setSelectedId(1, juce::dontSendNotification);
    bits.setSelectedId(24, juce::dontSendNotification);
    rate.setSelectedId(2, juce::dontSendNotification);
    loudness.setSelectedId(1, juce::dontSendNotification);
    dither.setToggleState(true, juce::dontSendNotification);
    stemFx.setToggleState(true, juce::dontSendNotification);
    kbps.onChange = [this] { refresh(); };
    for (auto* c : {&what, &format, &bits, &rate, &loudness}) {
        c->onChange = [this] { refresh(); };
        addAndMakeVisible(c);
    }
    for (auto* b : {&dither, &stemFx, &oneTrack}) {
        b->onClick = [this] { refresh(); };
        addAndMakeVisible(b);
    }
    info.setColour(juce::Label::textColourId, theme::mute);
    info.setJustificationType(juce::Justification::topLeft);
    info.setMinimumHorizontalScale(1.0f);
    addAndMakeVisible(info);
    exportButton.setColour(juce::TextButton::buttonColourId, theme::brass);
    exportButton.setColour(juce::TextButton::textColourOffId, theme::bg);
    exportButton.onClick = [this] { chooseAndExport(); };
    addAndMakeVisible(exportButton);
    setSize(520, 420);
    refresh();
}

void ExportView::setKind(Session::ExportKind k) { what.setSelectedId(static_cast<int>(k) + 1); }

Session::ExportOptions ExportView::options() const
{
    Session::ExportOptions o;
    o.kind = static_cast<Session::ExportKind>(std::max(0, what.getSelectedId() - 1));
    o.format = formats[std::clamp(format.getSelectedId() - 1, 0, 4)];
    o.bits = bits.getSelectedId();
    o.mp3Kbps = kbps.getSelectedId();
    o.sampleRate = rates[std::clamp(rate.getSelectedId() - 1, 0, 5)];
    const int l = loudness.getSelectedId() - 2;
    if (l >= 0 && l < static_cast<int>(ohm::masterTargets().size())) o.loudness = ohm::masterTargets()[static_cast<size_t>(l)].id;
    o.dither = dither.getToggleState();
    o.stemEffects = stemFx.getToggleState();
    o.midiOneTrack = oneTrack.getToggleState();
    return o;
}

void ExportView::refresh()
{
    const auto o = options();
    const bool audio = o.kind == Session::ExportKind::Mixdown || o.kind == Session::ExportKind::Stems;
    const bool gb = o.kind == Session::ExportKind::GarageBand;
    format.setEnabled(audio);
    const bool mp3 = o.format == "mp3";
    bits.setVisible(!mp3);
    kbps.setVisible(mp3);
    kbps.setEnabled(audio);
    bitsLabel.setText(mp3 ? "Bit rate" : "Bit depth", juce::dontSendNotification);
    bits.setEnabled(audio && o.format != "ogg");
    bits.setItemEnabled(32, o.format == "wav" || o.format == "aiff");
    if (o.format == "flac" && o.bits == 32) bits.setSelectedId(24, juce::dontSendNotification);
    rate.setEnabled(audio || gb);
    loudness.setEnabled(o.kind == Session::ExportKind::Mixdown || gb);
    dither.setEnabled((audio && o.format != "ogg" && !mp3 && o.bits < 32) || gb);
    stemFx.setEnabled(o.kind == Session::ExportKind::Stems || gb);
    oneTrack.setEnabled(o.kind == Session::ExportKind::Midi);
    info.setText(describe(), juce::dontSendNotification);
}

juce::String ExportView::describe() const
{
    const auto o = options();
    const auto& p = session.project;
    const double secs = ohm::songSeconds(p);
    switch (o.kind) {
    case Session::ExportKind::Mixdown:
        return "The whole song as it plays, master chain included, " + juce::String(secs, 1) + " s with the tail." +
               (o.loudness.empty() ? juce::String() : "\nGain is set to the loudness target, without limiting: if the peak would pass the ceiling, the gain stops there."
                                                       "\nFor a louder master use Assistant > Master (it adds a limiter).") +
               (o.format == "ogg" ? "\nOGG is compressed (about 256 kbps); keep a WAV or FLAC master." : juce::String()) +
               (o.format == "mp3" ? "\nMP3 at " + juce::String(o.mp3Kbps) + " kbps, " + juce::String(mp3::outputRate(o.sampleRate) / 1000.0, 1) +
                                        " kHz (MP3 stops at 48 kHz), encoded by LAME. Keep a WAV or FLAC master." : juce::String());
    case Session::ExportKind::Stems: {
        int n = 0;
        for (const auto& t : p.tracks) n += t.mute ? 0 : 1;
        return juce::String(n) + " files in a folder, every one from bar 1 and the same length, so they line up in any DAW."
               "\nNo master chain on stems. Muted tracks are left out.";
    }
    case Session::ExportKind::Midi:
        return "Notes, tempo, key, track names and sections. Drums go to channel 10 with General MIDI notes."
               "\nSongs in pelog, slendro or maqam keep the nearest notes; one-voice parts carry pitch bends (range 2 semitones).";
    case Session::ExportKind::GarageBand:
        return "A folder with Stems/ (24-bit WAV), MIDI/, Mix.wav and README.txt with the tempo, key and how to drop them in."
               "\nSet GarageBand to " + juce::String(p.bpm, 0) + " BPM first, then drag the stems in at bar 1.";
    case Session::ExportKind::MusicXml:
        return "The melodic parts as a score: key, tempo, sections, lyrics, notes on a 1/16 grid tied across bar lines."
               "\nSteps between the 12 notes (pelog, maqam) keep their cents as a decimal alteration. Drums are left out.";
    case Session::ExportKind::Kepatihan:
        return "Cipher notation of the gamelan parts: one line per gongan, gatra of 4 beats, gong strokes in ( ), kenong with ^.";
    }
    return {};
}

void ExportView::paint(juce::Graphics& g) { g.fillAll(theme::panel); }

void ExportView::resized()
{
    auto r = getLocalBounds().reduced(16);
    auto row = [&](juce::Label& l, juce::Component& c) {
        auto line = r.removeFromTop(28);
        l.setBounds(line.removeFromLeft(100));
        c.setBounds(line);
        r.removeFromTop(8);
    };
    row(whatLabel, what);
    row(formatLabel, format);
    row(bitsLabel, bits);
    kbps.setBounds(bits.getBounds());
    row(rateLabel, rate);
    row(loudLabel, loudness);
    for (auto* b : {&dither, &stemFx, &oneTrack}) {
        auto line = r.removeFromTop(24);
        line.removeFromLeft(100);
        b->setBounds(line);
    }
    exportButton.setBounds(r.removeFromBottom(32).removeFromRight(140));
    r.removeFromTop(8);
    info.setBounds(r);
}

void ExportView::chooseAndExport()
{
    const auto o = options();
    const juce::String ext = Session::exportExtension(o);
    const juce::String base = session.displayName().upToFirstOccurrenceOf(" *", false, false);
    const juce::String name = o.kind == Session::ExportKind::Stems ? base + " Stems"
                              : o.kind == Session::ExportKind::GarageBand ? base + " GarageBand" : base + ext;
    if constexpr (platform::isMobile) {
        // No save dialog on phones and tablets: write into the app's Documents and
        // hand the result to the share sheet (folders travel as one .zip).
        const juce::File target = ext.isEmpty() ? platform::documentsFolder().getNonexistentChildFile(name, {}, false)
                                                : platform::freshDocument(name);
        exportTo(target, o);
        return;
    }
    const juce::File start = juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile(name);
    chooser = std::make_unique<juce::FileChooser>("Export", start, ext.isEmpty() ? juce::String() : "*" + ext);
    juce::Component::SafePointer<ExportView> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [safe, o, ext](const juce::FileChooser& fc) {
        if (!safe) return;
        auto f = fc.getResult();
        if (f == juce::File()) return;
        if (ext.isNotEmpty()) f = f.withFileExtension(ext);
        safe->exportTo(f, o);
    });
}

void ExportView::exportTo(const juce::File& f, const Session::ExportOptions& o)
{
    juce::String err;
    juce::Array<juce::File> files;
    juce::MouseCursor::showWaitCursor();
    const bool ok = session.exportSong(f, o, err, &files);
    juce::MouseCursor::hideWaitCursor();
    if (!ok) {
        juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon)
                                         .withTitle("Export failed").withMessage(err).withButton("OK"), nullptr);
        return;
    }
    if constexpr (platform::isMobile) {
        auto* top = getTopLevelComponent();
        juce::Array<juce::File> toShare;
        if (f.isDirectory()) { if (auto zip = platform::zipFolder(f); zip.existsAsFile()) toShare.add(zip); }
        else toShare = files;
        if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState(0);
        platform::share(toShare, top);
        return;
    }
    if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState(0);
    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::InfoIcon)
                                     .withTitle("Exported")
                                     .withMessage(juce::String(files.size()) + (files.size() == 1 ? " file" : " files") + " written to\n" +
                                                  f.getFullPathName())
                                     .withButton("OK"), nullptr);
    f.revealToUser();
}
