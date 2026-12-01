#include "LiveLoopsView.h"

namespace {
constexpr int kNameW = 140, kHeadH = 54, kRowH = 44;
}

LiveLoopsView::LiveLoopsView(Session& s) : session(s)
{
    stopButton.setWantsKeyboardFocus(false);
    stopButton.setTooltip("Stop, and go back to the whole song (loop off, every track on)");
    stopButton.onClick = [this] {
        queued = -1;
        if (session.engine.isPlaying()) session.togglePlay();
        if (ohm::playingScene(session.project) >= 0)
            session.edit([](ohm::Project& p) {
                p.loop = false;
                for (auto& t : p.tracks) t.mute = false;
            });
        repaint();
    };
    addAndMakeVisible(stopButton);
    session.addChangeListener(this);
    startTimerHz(30);
}

LiveLoopsView::~LiveLoopsView() { session.removeChangeListener(this); }

void LiveLoopsView::resized() { stopButton.setBounds(8, 8, kNameW - 16, kHeadH - 16); }

juce::Rectangle<int> LiveLoopsView::launchBounds(int scene) const
{
    const int n = juce::jmax(1, ohm::sceneCount(session.project));
    const int w = juce::jmax(70, (getWidth() - kNameW - 8) / n);
    return {kNameW + scene * w + 3, 8, w - 6, kHeadH - 16};
}

juce::Rectangle<int> LiveLoopsView::cellBounds(int scene, int track) const
{
    const auto l = launchBounds(scene);
    return {l.getX(), kHeadH + track * kRowH + 3, l.getWidth(), kRowH - 6};
}

void LiveLoopsView::paint(juce::Graphics& g)
{
    g.fillAll(theme::bg);
    const auto& p = session.project;
    const int scenes = ohm::sceneCount(p);
    if (scenes == 0) {
        g.setColour(theme::mute);
        g.setFont(juce::FontOptions(14.0f));
        g.drawFittedText("Live Loops plays the song's sections as scenes. Compose a song with AI Compose, or add sections on the ruler.",
                         getLocalBounds().reduced(40), juce::Justification::centred, 3);
        return;
    }
    const int playing = session.engine.isPlaying() ? ohm::playingScene(p) : -1;
    const double pos = session.engine.position();
    for (int s = 0; s < scenes; ++s) {
        const auto& sec = p.sections[static_cast<size_t>(s)];
        auto b = launchBounds(s);
        const bool on = s == playing, wait = s == queued;
        g.setColour(on ? theme::green.withAlpha(0.8f) : (wait ? theme::brass.withAlpha(0.6f) : theme::panel2));
        g.fillRoundedRectangle(b.toFloat(), 6);
        // A play triangle, then the name.
        auto icon = b.removeFromLeft(26).toFloat().reduced(7, b.getHeight() * 0.3f);
        juce::Path tri;
        tri.addTriangle(icon.getX(), icon.getY(), icon.getX(), icon.getBottom(), icon.getRight(), icon.getCentreY());
        g.setColour(on ? theme::bg : theme::ink);
        g.fillPath(tri);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawFittedText(theme::utf8(sec.name), b.reduced(2, 0), juce::Justification::centredLeft, 1);
        if (on) { // progress through the loop
            const double f = juce::jlimit(0.0, 1.0, (pos - sec.start) / juce::jmax(1e-6, sec.length));
            const auto lb = launchBounds(s);
            g.setColour(theme::bg.withAlpha(0.5f));
            g.fillRect(lb.getX() + 4, lb.getBottom() - 5, static_cast<int>((lb.getWidth() - 8) * f), 3);
        }
    }
    for (int t = 0; t < static_cast<int>(p.tracks.size()); ++t) {
        const auto& tr = p.tracks[static_cast<size_t>(t)];
        const juce::Colour c = theme::fromHex(tr.color);
        g.setColour(c);
        g.fillRect(8, kHeadH + t * kRowH + 6, 4, kRowH - 12);
        g.setColour(theme::ink);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawFittedText(theme::utf8(tr.name), 18, kHeadH + t * kRowH, kNameW - 24, kRowH, juce::Justification::centredLeft, 1);
        for (int s = 0; s < scenes; ++s) {
            const auto b = cellBounds(s, t).toFloat();
            const bool on = ohm::sceneTrackOn(p, s, tr.id);
            const auto& sec = p.sections[static_cast<size_t>(s)];
            g.setColour(on ? c.withAlpha(s == playing ? 0.85f : 0.45f) : theme::panel);
            g.fillRoundedRectangle(b, 6);
            if (!on) continue;
            // The part's notes in this section, drawn small.
            int lo = 1 << 30, hi = -(1 << 30);
            for (const auto& n : tr.notes)
                if (n.start >= sec.start && n.start < sec.end()) { lo = std::min(lo, n.degree); hi = std::max(hi, n.degree); }
            if (lo > hi) continue;
            g.setColour(theme::bg.withAlpha(0.7f));
            const float range = static_cast<float>(juce::jmax(1, hi - lo));
            for (const auto& n : tr.notes) {
                if (n.start < sec.start || n.start >= sec.end()) continue;
                const float x = b.getX() + 4 + static_cast<float>((n.start - sec.start) / sec.length) * (b.getWidth() - 8);
                const float y = b.getBottom() - 6 - static_cast<float>(n.degree - lo) / range * (b.getHeight() - 12);
                g.fillRect(x, y, juce::jmax(1.5f, static_cast<float>(n.length / sec.length) * (b.getWidth() - 8)), 2.0f);
            }
        }
    }
}

void LiveLoopsView::mouseDown(const juce::MouseEvent& e)
{
    const auto& p = session.project;
    for (int s = 0; s < ohm::sceneCount(p); ++s) {
        if (launchBounds(s).contains(e.getPosition())) { launch(s); return; }
        for (int t = 0; t < static_cast<int>(p.tracks.size()); ++t)
            if (cellBounds(s, t).contains(e.getPosition())) { toggleCell(s, t); return; }
    }
}

void LiveLoopsView::toggleCell(int scene, int track)
{
    if (track < 0 || track >= static_cast<int>(session.project.tracks.size())) return;
    const std::string id = session.project.tracks[static_cast<size_t>(track)].id;
    const bool playingThis = session.engine.isPlaying() && ohm::playingScene(session.project) == scene;
    session.edit([&](ohm::Project& p) {
        const bool on = ohm::sceneTrackOn(p, scene, id);
        ohm::setSceneTrackOn(p, scene, id, !on);
        if (playingThis || ohm::playingScene(p) == scene) p.tracks[static_cast<size_t>(track)].mute = on; // takes effect right away
    });
}

void LiveLoopsView::apply(int scene)
{
    session.edit([&](ohm::Project& p) { ohm::launchScene(p, scene); });
    session.setPosition(session.project.loopStart);
    queued = -1;
}

void LiveLoopsView::launch(int scene)
{
    if (scene < 0 || scene >= ohm::sceneCount(session.project)) return;
    if (!session.engine.isPlaying()) {
        apply(scene);
        session.togglePlay();
    } else {
        queued = scene; // at the next bar line
        queuedBar = std::floor(session.engine.position() / 4.0);
    }
    repaint();
}

void LiveLoopsView::timerCallback()
{
    if (queued >= 0) {
        if (!session.engine.isPlaying()) apply(queued);
        else if (std::fabs(std::floor(session.engine.position() / 4.0) - queuedBar) > 0.5) apply(queued);
    }
    if (isShowing() && session.engine.isPlaying()) repaint();
}
