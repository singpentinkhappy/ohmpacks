#include "CaptureDialog.h"

#include "Theme.h"

#include <atomic>
#include <mutex>
#include <thread>

namespace capturedialog {
namespace {

std::vector<juce::Component::SafePointer<juce::DialogWindow>>& windows()
{
    static std::vector<juce::Component::SafePointer<juce::DialogWindow>> w;
    return w;
}

class Dialog final : public juce::Component, private juce::Timer, private juce::ChangeListener {
public:
    explicit Dialog(Session& s) : session(s)
    {
        auto label = [this](juce::Label& l, const char* text) {
            l.setText(text, juce::dontSendNotification);
            l.setColour(juce::Label::textColourId, theme::mute);
            addAndMakeVisible(l);
        };
        label(dryLabel, "Dry guitar");
        label(ampLabel, "Through the amp");
        label(nameLabel, "Name");
        label(qualityLabel, "Training");
        for (auto* b : {&dryBox, &ampBox}) addAndMakeVisible(*b);
        dryBox.setTooltip("The guitar straight from the instrument (or the test signal)");
        ampBox.setTooltip("The same performance recorded from the amp (mic or line out)");
        name.setText("My Amp", juce::dontSendNotification);
        addAndMakeVisible(name);
        quality.addItem("Quick (about 20 s)", 1);
        quality.addItem("Good (about 1 min)", 2);
        quality.addItem("Best (about 3 min)", 3);
        quality.setSelectedId(2, juce::dontSendNotification);
        addAndMakeVisible(quality);
        testButton.setTooltip("Adds a track with a 40-second test signal. Play it through your amp and record the amp on another track.");
        testButton.onClick = [this] {
            const int t = session.addCaptureTestTrack();
            if (t >= 0) { fillTracks(); dryBox.setSelectedId(t + 1, juce::dontSendNotification); }
            status.setText("Test signal added. Send it to the amp and record the amp onto a new audio track, then pick that track above.",
                           juce::dontSendNotification);
        };
        captureButton.onClick = [this] { if (worker.joinable()) cancel(); else start(); };
        for (auto* b : {&testButton, &captureButton}) addAndMakeVisible(*b);
        addAndMakeVisible(progress);
        status.setColour(juce::Label::textColourId, theme::mute);
        status.setJustificationType(juce::Justification::topLeft);
        status.setText("Record the same guitar part twice at once: dry, and through the amp. 30 s or more works best "
                       "(the test signal has every kind of playing).", juce::dontSendNotification);
        addAndMakeVisible(status);
        fillTracks();
        session.addChangeListener(this);
        setSize(600, 300);
    }

    ~Dialog() override
    {
        session.removeChangeListener(this);
        stopWorker();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(12);
        auto row = [&r] { auto x = r.removeFromTop(26); r.removeFromTop(6); return x; };
        auto a = row(); dryLabel.setBounds(a.removeFromLeft(120)); testButton.setBounds(a.removeFromRight(150)); a.removeFromRight(6); dryBox.setBounds(a);
        auto b = row(); ampLabel.setBounds(b.removeFromLeft(120)); ampBox.setBounds(b);
        auto c = row(); nameLabel.setBounds(c.removeFromLeft(120)); qualityBox(c);
        auto d = row(); progress.setBounds(d.removeFromLeft(d.getWidth() - 130)); d.removeFromLeft(6); captureButton.setBounds(d);
        status.setBounds(r);
    }

    void paint(juce::Graphics& g) override { g.fillAll(theme::bg); }

private:
    void qualityBox(juce::Rectangle<int> c)
    {
        quality.setBounds(c.removeFromRight(170));
        c.removeFromRight(6);
        qualityLabel.setBounds(c.removeFromRight(64));
        c.removeFromRight(6);
        name.setBounds(c);
    }

    void changeListenerCallback(juce::ChangeBroadcaster*) override { fillTracks(); }

    void fillTracks()
    {
        std::string sig;
        for (const auto& t : session.project.tracks) sig += t.id + (t.kind == ohm::Track::Kind::Audio ? "a" : "i") + t.name + "|";
        if (sig == shownTracks) return;
        shownTracks = sig;
        const int dry = dryBox.getSelectedId(), amp = ampBox.getSelectedId();
        dryBox.clear(juce::dontSendNotification);
        ampBox.clear(juce::dontSendNotification);
        int audio = 0;
        for (size_t i = 0; i < session.project.tracks.size(); ++i) {
            const auto& t = session.project.tracks[i];
            if (t.kind != ohm::Track::Kind::Audio) continue;
            const juce::String label = juce::String(static_cast<int>(i) + 1) + ". " + theme::utf8(t.name);
            dryBox.addItem(label, static_cast<int>(i) + 1);
            ampBox.addItem(label, static_cast<int>(i) + 1);
            ++audio;
        }
        if (dry > 0 && dryBox.indexOfItemId(dry) >= 0) dryBox.setSelectedId(dry, juce::dontSendNotification);
        if (amp > 0 && ampBox.indexOfItemId(amp) >= 0) ampBox.setSelectedId(amp, juce::dontSendNotification);
        if (dryBox.getSelectedId() == 0 && audio > 0) dryBox.setSelectedItemIndex(0, juce::dontSendNotification);
        if (ampBox.getSelectedId() == 0 && audio > 1) ampBox.setSelectedItemIndex(1, juce::dontSendNotification);
    }

    void start()
    {
        juce::String error;
        std::vector<float> dry, amp;
        double sr = 0;
        const int dryTrack = dryBox.getSelectedId() - 1, ampTrack = ampBox.getSelectedId() - 1;
        if (!session.captureSources(dryTrack, ampTrack, dry, amp, sr, error)) { status.setText(error, juce::dontSendNotification); return; }
        targetId = session.project.tracks[static_cast<size_t>(dryTrack)].id;
        modelName = name.getText().trim().substring(0, 40).toStdString();
        ohm::CaptureOptions options;
        options.seconds = quality.getSelectedId() == 1 ? 20.0 : (quality.getSelectedId() == 3 ? 180.0 : 60.0);
        stop = false;
        done = false;
        fraction = 0;
        captureButton.setButtonText("Cancel");
        status.setText("Learning the amp... you can keep working.", juce::dontSendNotification);
        worker = std::thread([this, dry = std::move(dry), amp = std::move(amp), sr, options] {
            auto model = ohm::trainCapture(dry, amp, sr, options, [this](double f) { fraction = f; return !stop.load(); });
            {
                const std::lock_guard<std::mutex> lock(resultLock);
                result = std::move(model);
            }
            done = true;
        });
        startTimerHz(10);
    }

    void cancel() { stopWorker(); captureButton.setButtonText("Capture"); status.setText("Cancelled.", juce::dontSendNotification); fraction = 0; }

    void stopWorker()
    {
        stopTimer();
        stop = true;
        if (worker.joinable()) worker.join();
    }

    void timerCallback() override
    {
        progressValue = fraction.load();
        if (!done) return;
        stopWorker();
        captureButton.setButtonText("Capture");
        ohm::CaptureModel model;
        {
            const std::lock_guard<std::mutex> lock(resultLock);
            model = std::move(result);
        }
        if (!model.valid()) { status.setText("The capture did not work. Check that both tracks play the same part.", juce::dontSendNotification); return; }
        model.name = modelName.empty() ? std::string("My Amp") : modelName;
        int track = -1;
        for (size_t i = 0; i < session.project.tracks.size(); ++i) if (session.project.tracks[i].id == targetId) track = static_cast<int>(i);
        const std::string stored = session.storeCapture(model, track);
        const double esr = model.trainError;
        const juce::String verdict = esr < 0.02 ? "very close" : (esr < 0.08 ? "close" : (esr < 0.2 ? "rough" : "far off (try Best, or a longer recording)"));
        status.setText("Captured \"" + theme::utf8(stored) + "\": " + verdict + " (error " + juce::String(esr * 100.0, 1) + "%). "
                       "It is on the dry track as an Amp Capture effect; add it to any track from + Add Effect > Amp.",
                       juce::dontSendNotification);
    }

    Session& session;
    juce::Label dryLabel, ampLabel, nameLabel, qualityLabel, status;
    juce::ComboBox dryBox, ampBox, quality;
    juce::TextEditor name;
    juce::TextButton testButton{"Make Test Signal"}, captureButton{"Capture"};
    double progressValue = 0;
    juce::ProgressBar progress{progressValue};
    std::string shownTracks, targetId, modelName;
    std::thread worker;
    std::atomic<bool> stop{false}, done{false};
    std::atomic<double> fraction{0};
    std::mutex resultLock;
    ohm::CaptureModel result;
};

} // namespace

void open(Session& session)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(new Dialog(session));
    o.dialogTitle = "Capture an Amp";
    o.dialogBackgroundColour = theme::bg;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    if (auto* w = o.launchAsync()) {
        w->setResizeLimits(480, 260, 2000, 1200);
        windows().push_back(w);
    }
}

void closeAll()
{
    for (auto& w : windows()) if (w != nullptr) delete w.getComponent();
    windows().clear();
}

std::unique_ptr<juce::Component> make(Session& session) { return std::make_unique<Dialog>(session); }

} // namespace capturedialog
