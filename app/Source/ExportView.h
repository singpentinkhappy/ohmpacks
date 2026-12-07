#pragma once
// File > Export...: what to export (mixdown, stems, MIDI, a GarageBand package,
// Kepatihan notation) and how (format, bit depth, sample rate, loudness, dither).

#include "Session.h"
#include "Theme.h"

class ExportView final : public juce::Component {
public:
    explicit ExportView(Session& session);
    void resized() override;
    void paint(juce::Graphics&) override;

    Session::ExportOptions options() const;
    void setKind(Session::ExportKind kind); // also used by the self-test

private:
    void refresh();
    void chooseAndExport();
    void exportTo(const juce::File& target, const Session::ExportOptions& o);
    juce::String describe() const;

    Session& session;
    juce::Label whatLabel{{}, "Export"}, formatLabel{{}, "Format"}, bitsLabel{{}, "Bit depth"}, rateLabel{{}, "Sample rate"},
        loudLabel{{}, "Loudness"}, info;
    juce::ComboBox what, format, bits, kbps, rate, loudness;
    juce::ToggleButton dither{"Dither"}, stemFx{"Stems keep track effects"}, oneTrack{"MIDI as one track (type 0)"};
    juce::TextButton exportButton{"Export..."};
    std::unique_ptr<juce::FileChooser> chooser;
};
