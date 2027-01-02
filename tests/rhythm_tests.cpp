// Beatmap files, timing windows, hold orbs and the clock of the song.
#include "game/rhythm/auto_map.h"
#include "game/rhythm/rhythm_game.h"
#include "game/rhythm/spectrum.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
static int failures = 0;

static void verifies(const char* n, bool ok) {
    std::printf("%s %s\n", ok ? "ok   " : "FAIL", n);
    failures += !ok;
}

// A made up song: 128 BPM from 0.35 s, with a drum on every beat, and between 10 and 20 s a voice with notes of 1.5 beats.
static SoundTrack madeUpSong() {
    SoundTrack s;
    s.rate = 24000;
    s.middle.resize(size_t(s.rate) * 40);
    s.side = s.middle;
    unsigned random = 1;
    double turn = 0;
    const double beat = 60. / 128;
    for (size_t i = 0; i < s.middle.size(); i++) {
        const double t = double(i) / s.rate, b = (t - .35) / beat, in = (b - std::floor(b)) * beat;
        random = random * 1103515245 + 12345;
        const double noise = double(random >> 16) / 32768 - 1;
        double v = noise * .003;
        if (b >= 0) v += .5 * std::sin(6.2832 * 60 * in) * std::exp(-in * 18) + .15 * noise * std::exp(-in * 60);
        if (const double note = b / 2; t > 10 && t < 20 && note - std::floor(note) < .75) {
            turn += 6.2832 * (int(note) % 2 ? 330 : 262) * (1 + .01 * std::sin(t * 35)) / s.rate;
            for (int h = 1; h <= 5; h++) v += .12 / h * std::sin(turn * h);
        }
        s.middle[i] = float(v);
    }
    return s;
}

static void testAutoMap() {
    const Beatmap look;
    const AutoMap a = listenToSong(madeUpSong(), look);
    std::printf("     %.3f BPM from %.3f s, %d orbs\n", a.bpm, a.firstBeat, int(a.orbs.size()));
    verifies("finds the BPM", std::fabs(a.bpm - 128) < .05);
    verifies("finds the first beat", std::fabs(std::remainder(a.firstBeat - .35, 60. / 128)) < .015);
    int holds = 0, holdsInVoice = 0, onBeat = 0, taps = 0;
    bool apart = true, inside = true;
    for (size_t i = 0; i < a.orbs.size(); i++) {
        const Orb& o = a.orbs[i];
        inside &= o.x > .04f && o.x < .96f && o.y > .08f && o.y < .92f;
        if (i) apart &= o.time - a.orbs[i - 1].end() > .25;
        if (o.type == OrbType::Hold) {
            holds++;
            holdsInVoice += o.time > 9.9 && o.end() < 20.1;
        } else {
            taps++;
            onBeat += std::fabs(std::remainder(o.time - .35, 60. / 128)) < .03;
        }
    }
    std::printf("     %d taps, %d on the beat; %d holds, %d in the voice\n", taps, onBeat, holds, holdsInVoice);
    verifies("taps on the drum", taps > 50 && onBeat > taps * 9 / 10);
    verifies("holds on the voice", holds >= 5 && holdsInVoice == holds);
    verifies("there is time between orbs, all on the screen", apart && inside);
    SoundTrack silence;
    silence.rate = 24000;
    silence.middle.resize(240000);
    silence.side = silence.middle;
    verifies("silence and no sound give nothing", listenToSong(silence, look).orbs.empty() && listenToSong({}, look).orbs.empty());
}

static void testCut() {
    Beatmap m;
    for (const double t : {1., 5., 9.}) m.add({OrbType::Tap, t});
    m.add({OrbType::Hold, 7.5, .5f, .5f, 1000});
    verifies("without a cut everything is played", m.played() == m);
    m.startAt(4);
    m.endAt(8);
    const Beatmap p = m.played();
    verifies("only the orbs of the cut, and the hold ends with it", p.orbs.size() == 2 && p.orbs[0].time == 5
        && p.orbs[1].hold == 500 && m.orbs.size() == 4 && p.played() == p);
    m.startAt(20);
    verifies("the end gives way to a start after it", m.start == 20 && m.end == 0);
    m.endAt(6);
    verifies("and the start to an end before it", m.start == 0 && m.end == 6);
    const auto file = std::filesystem::temp_directory_path() / "val_rhythm_cut" / "song.beatmap";
    m.startAt(2.5);
    Beatmap r;
    std::string e;
    verifies("the cut is saved", saveBeatmap(file, m) && loadBeatmap(file, r, e) && r.start == 2.5 && r.end == 6 && r.orbs.size() == 4);
    std::filesystem::remove_all(file.parent_path());
}

int main() {
    testAutoMap();
    testCut();
    Beatmap m;
    m.title = "Canção de teste";
    m.video = pathOf("C:\\Vídeos\\a b.mp4");
    m.bpm = 120;
    m.division = 2;
    m.add({OrbType::Hold, 5, .5f, .5f, 1000});
    m.add({OrbType::Tap, 2, .25f, .5f});
    m.add({OrbType::Tap, 3, .75f, .5f});
    m.add({OrbType::Tap, 8, .5f, .5f});
    verifies("orbs stay in time order", m.orbs[0].time == 2 && m.orbs[3].time == 8);
    verifies("snap to half beats", std::fabs(m.snap(2.13) - 2.25) < 1e-9 && std::fabs(m.snap(2.12) - 2) < 1e-9);

    const auto folder = std::filesystem::temp_directory_path() / "val_rhythm_tests";
    const auto file = folder / "song.beatmap";
    Beatmap r;
    std::string e;
    verifies("saves and reads the same", saveBeatmap(file, m) && loadBeatmap(file, r, e) && r.title == m.title && r.video == m.video
        && r.orbs.size() == 4 && r.orbs[2].type == OrbType::Hold && r.orbs[2].hold == 1000 && r.orbs[1].x == .75f);
    const auto writes = [&](const char* text) { std::ofstream(file, std::ios::binary) << text; };
    writes("\xEF\xBB\xBFVALBEAT1\r\nvideo clip.mp4\r\nhold 4 0.5 0.5 700\r\nnonsense\r\ntap 1 2 0.5\r\ntap x\r\n");
    verifies("reads a file written by hand", loadBeatmap(file, r, e) && r.title == "song" && r.video == folder / "clip.mp4"
        && r.orbs.size() == 2 && r.orbs[0].x == 1 && r.orbs[1].hold == 700);
    writes("VALBEAT1\nvideo C:\\V\xED" "deo.mp4\n");
    verifies("another text encoding is an error, not a crash", !loadBeatmap(file, r, e) && !e.empty());
    for (const char* away : {"\\\\val.invalid\\songs\\clip.mp4", "//val.invalid/songs/clip.mp4", "\\\\?\\UNC\\val.invalid\\songs\\clip.mp4", "\\\\.\\pipe\\clip.mp4"}) {
        writes((std::string("VALBEAT1\nvideo ") + away + "\n").c_str());
        verifies("a video of another computer is only looked for beside the beatmap", loadBeatmap(file, r, e) && r.video == folder / "clip.mp4");
    }
    std::filesystem::remove_all(folder);
    verifies("refuses another file", !loadBeatmap(file, r, e) && !e.empty());

    RhythmGame g;
    g.start(m);
    g.update(1);
    verifies("not there yet", g.shoot(1, .25f, .5f, .1) == Judgement::None);
    verifies("shot outside does nothing", g.shoot(2, .5f, .5f, .1) == Judgement::None && g.combo == 0);
    verifies("perfect", g.shoot(2.07, .25f, .5f, .1) == Judgement::Perfect && g.score == 300);
    verifies("ok when early", g.shoot(2.5, .75f, .5f, .1) == Judgement::Ok && g.score == 400 && g.combo == 2);
    verifies("the orb is gone", g.shoot(2.6, .75f, .5f, .1) == Judgement::None);
    verifies("hold starts", g.shoot(5, .5f, .5f, .1) == Judgement::Perfect && g.states()[2].holding());
    for (double t = 5.1; t < 5.95; t += .1) g.shoot(t, .5f, .5f, .1);
    g.update(5.9);
    verifies("hold still open", g.states()[2].holding());
    g.update(6.01);
    verifies("full hold is worth double", g.states()[2].points == 600 && g.combo == 3);
    g.update(8.2);
    verifies("waits after the timing", g.states()[3].result == Judgement::None);
    g.update(8.3);
    verifies("nobody shot: miss", g.states()[3].result == Judgement::Miss && g.combo == 0 && g.bestCombo == 3);
    verifies("accuracy", std::fabs(g.accuracy() - 1000.f / 1500) < 1e-4f);

    g.start(m);
    g.update(3.4);
    g.shoot(5, .5f, .5f, .1);
    g.update(6.1);
    verifies("abandoned hold is a miss", g.states()[2].result == Judgement::Miss && g.score == 0);
    g.start(m, 4);
    g.update(4.5);
    verifies("starting in the middle skips the rest", g.count(Judgement::Miss) == 0);
    g.shoot(5, .5f, .5f, .25);
    for (double t = 5.25; t < 6; t += .25) g.shoot(t, .5f, .5f, .25);
    g.update(6.1);
    verifies("slow weapon can hold", g.states()[2].points == 600);

    SongClock c;
    c.restart(0);
    c.update(.01, 0);
    verifies("waits for the video", c.time == 0);
    c.update(.01, .02);
    double before = c.time;
    bool forward = true;
    for (int i = 1; i < 1000; i++) {
        c.update(.005, .02 + std::floor(i * .005 / .03) * .03);  // the video only tells the time every 30 ms
        forward &= c.time >= before && c.time - before < .02;
        before = c.time;
    }
    verifies("smooth and close to the video", forward && std::fabs(c.time - 5.0) < .03);
    c.update(.005, 20);
    verifies("follows a jump", c.time == 20);
    // one second of bass, one of treble, one of silence
    SoundTrack tones{24000, std::vector<float>(72000), {}};
    for (size_t i = 0; i < 48000; i++) tones.middle[i] = .5f * float(std::sin(6.2831853 * (i < 24000 ? 80. : 5000.) * double(i) / 24000));
    const Spectrum heard = measureSpectrum(tones);
    const auto strongest = [&](double t) {
        const Spectrum::Levels l = heard.at(t);
        return int(std::max_element(l.begin(), l.end()) - l.begin());
    };
    verifies("bass on one side, treble on the other", strongest(.5) < 6 && strongest(1.5) > 24 && heard.at(.5)[size_t(strongest(1.5))] < .1f);
    verifies("silence and outside the song", heard.at(2.5)[2] < .02f && heard.at(-1)[2] == 0 && heard.at(99)[2] == 0);
    verifies("no sound, no bars", measureSpectrum({}).at(0)[0] == 0);
    std::printf("%d failure(s)\n", failures);
    return failures != 0;
}
