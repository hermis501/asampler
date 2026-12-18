// Pitch and tempo handling: Pitch on sounding notes, pitch and tempo
// commands, tap tempo, the beat grid for Start and End, key matching, and
// musical knob steps and keys in the window.

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "PluginEditor.h"
#include "ParameterPanel.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>

using namespace asampler;
using Catch::Approx;

namespace
{
    constexpr double kRate = 44100.0;

    void setParam (ASamplerProcessor& proc, const juce::String& id, float value)
    {
        auto* p = proc.getState().getParameter (id);
        REQUIRE (p != nullptr);
        proc.getState().getParameterAsValue (id).setValue (p->getNormalisableRange().snapToLegalValue (value));
    }

    float getParam (ASamplerProcessor& proc, const juce::String& id)
    {
        auto* p = proc.getState().getParameter (id);
        REQUIRE (p != nullptr);
        return p->convertFrom0to1 (p->getValue());
    }

    juce::File writeWav (const juce::String& name, const juce::AudioBuffer<float>& buffer)
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("asampler_pitchtempo");
        dir.createDirectory();
        auto file = dir.getChildFile (name);
        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::FileOutputStream> os (file.createOutputStream());
        REQUIRE (os != nullptr);
        std::unique_ptr<juce::AudioFormatWriter> writer (
            wav.createWriterFor (os.get(), kRate, (unsigned) buffer.getNumChannels(), 24, {}, 0));
        REQUIRE (writer != nullptr);
        os.release();
        writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
        return file;
    }

    juce::File writeSine (const juce::String& name, double hz, double seconds)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * kRate));
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / kRate));
        return writeWav (name, b);
    }

    juce::File writeRamp (const juce::String& name, double seconds)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * kRate));
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.5f * (float) i / (float) b.getNumSamples());
        return writeWav (name, b);
    }

    // Triads with an octave below, one second each.
    juce::File writeChords (const juce::String& name, std::initializer_list<std::initializer_list<int>> chords)
    {
        const int per = (int) kRate;
        juce::AudioBuffer<float> b (1, per * (int) chords.size());
        b.clear();
        int c = 0;
        for (const auto& chord : chords)
        {
            for (int note : chord)
                for (int octave : { 0, -12 })
                {
                    const double hz = 440.0 * std::pow (2.0, (note + octave - 69) / 12.0);
                    for (int i = 0; i < per; ++i)
                        b.addSample (0, c * per + i, 0.08f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / kRate));
                }
            ++c;
        }
        return writeWav (name, b);
    }

    // Frequency of the left channel from its zero crossings.
    double frequencyOf (const juce::AudioBuffer<float>& b, int from, int count)
    {
        int crossings = 0;
        const float* d = b.getReadPointer (0);
        for (int i = from + 1; i < from + count; ++i)
            if ((d[i - 1] < 0.0f) != (d[i] < 0.0f))
                ++crossings;
        return crossings * 0.5 * kRate / count;
    }

    bool press (juce::Component* c, int keyCode, juce::ModifierKeys mods = {})
    {
        REQUIRE (c != nullptr);
        return c->keyPressed (juce::KeyPress (keyCode, mods, 0));
    }
}

TEST_CASE ("Pitch moves a note that is already sounding", "[pitchtempo][plugin]")
{
    ASamplerProcessor proc;
    proc.prepareToPlay (kRate, 4096);
    REQUIRE (proc.loadSampleForPad (0, writeSine ("live_pitch.wav", 220.0, 3.0)) == ASamplerProcessor::LoadResult::Success);
    setParam (proc, param_ids::padSustain (1), 1.0f);
    setParam (proc, param_ids::padAttack (1), 0.0f);

    juce::AudioBuffer<float> buf (2, 4096);
    juce::MidiBuffer on;
    on.addEvent (juce::MidiMessage::noteOn (1, 36, 0.8f), 0);
    proc.processBlock (buf, on);
    // The built-in pad's sample plays at its own pitch on its root note.
    const double before = frequencyOf (buf, 1024, 3072);
    CHECK (before == Approx (220.0).margin (12.0));

    setParam (proc, param_ids::padPitch (1), 12.0f);
    juce::MidiBuffer none;
    proc.processBlock (buf, none);
    CHECK (frequencyOf (buf, 1024, 3072) == Approx (440.0).margin (16.0));

    setParam (proc, param_ids::padPitch (1), 0.0f);
    proc.processBlock (buf, none);
    CHECK (frequencyOf (buf, 1024, 3072) == Approx (220.0).margin (12.0));
    proc.releaseResources();
}

TEST_CASE ("Pitch steps by semitones, octaves and cents, and resets", "[pitchtempo][plugin]")
{
    ASamplerProcessor proc;
    REQUIRE (proc.nudgePadPitch (2, 1.0f));
    REQUIRE (proc.nudgePadPitch (2, 1.0f));
    CHECK (getParam (proc, param_ids::padPitch (3)) == Approx (2.0f));
    CHECK (proc.getLastStatusMessage() == "Pad 3 Pitch +2 semitones");

    REQUIRE (proc.nudgePadPitch (2, -12.0f));
    CHECK (getParam (proc, param_ids::padPitch (3)) == Approx (-10.0f));
    REQUIRE (proc.nudgePadPitch (2, 0.1f));
    CHECK (getParam (proc, param_ids::padPitch (3)) == Approx (-9.9f));
    CHECK (proc.getLastStatusMessage() == "Pad 3 Pitch -9.90 semitones");

    REQUIRE (proc.undoLastAction());
    CHECK (getParam (proc, param_ids::padPitch (3)) == Approx (-10.0f));

    REQUIRE (proc.resetPadPitch (2));
    CHECK (getParam (proc, param_ids::padPitch (3)) == 0.0f);

    setParam (proc, param_ids::padPitch (3), 24.0f);
    CHECK_FALSE (proc.nudgePadPitch (2, 1.0f));
    CHECK (proc.getLastStatusMessage().contains ("already at its highest"));
}

TEST_CASE ("Original BPM doubles or halves, and Speed sets double or half time", "[pitchtempo][tempo][plugin]")
{
    ASamplerProcessor proc;
    REQUIRE (proc.scaleOriginalBpm (0, 0.5));
    CHECK (getParam (proc, param_ids::padOriginalBpm (1)) == Approx (60.0f));
    REQUIRE (proc.scaleOriginalBpm (0, 2.0));
    REQUIRE (proc.scaleOriginalBpm (0, 2.0));
    CHECK (getParam (proc, param_ids::padOriginalBpm (1)) == Approx (240.0f));
    CHECK_FALSE (proc.scaleOriginalBpm (0, 2.0));   // 480 is out of range
    CHECK (getParam (proc, param_ids::padOriginalBpm (1)) == Approx (240.0f));

    REQUIRE (proc.setPadSpeedPercent (0, 100.0f));
    CHECK (getParam (proc, param_ids::padSpeed (1)) == Approx (100.0f));
    CHECK (proc.getLastStatusMessage() == "Pad 1 plays at double time, keeping its pitch");
    REQUIRE (proc.setPadSpeedPercent (0, -100.0f));
    CHECK (proc.getLastStatusMessage().contains ("half time"));
    REQUIRE (proc.setPadSpeedPercent (0, 0.0f));
    CHECK (getParam (proc, param_ids::padSpeed (1)) == Approx (0.0f));
}

TEST_CASE ("Tap tempo sets Original BPM from the taps", "[pitchtempo][tempo][plugin]")
{
    ASamplerProcessor proc;
    REQUIRE (proc.startTapTempo (0));
    CHECK (proc.isTapTempoActive());

    proc.tapTempoTap (1000.0);
    proc.tapTempoTap (1600.0);
    CHECK_FALSE (proc.finishTapTempo());   // two taps are not a tempo yet
    CHECK (proc.isTapTempoActive());

    proc.tapTempoTap (2210.0);   // a little late: the median ignores it
    proc.tapTempoTap (2800.0);
    proc.tapTempoTap (3400.0);
    CHECK (proc.getTapTempoBpm() == Approx (100.0).margin (0.5));
    CHECK (proc.getLastStatusMessage() == "100.0 BPM");

    REQUIRE (proc.finishTapTempo());
    CHECK_FALSE (proc.isTapTempoActive());
    CHECK (getParam (proc, param_ids::padOriginalBpm (1)) == Approx (100.0f));

    SECTION ("a long pause starts counting again")
    {
        REQUIRE (proc.startTapTempo (0));
        proc.tapTempoTap (0.0);
        proc.tapTempoTap (500.0);
        proc.tapTempoTap (1000.0);
        CHECK (proc.tapTempoTap (5000.0) == 1);
        proc.cancelTapTempo();
        CHECK (getParam (proc, param_ids::padOriginalBpm (1)) == Approx (100.0f));
    }
}

TEST_CASE ("End can be placed on the beat grid from Start", "[pitchtempo][grid][plugin]")
{
    ASamplerProcessor proc;
    REQUIRE (proc.loadSampleForPad (0, writeRamp ("grid.wav", 4.0)) == ASamplerProcessor::LoadResult::Success);
    setParam (proc, param_ids::padOriginalBpm (1), 120.0f);   // a beat is 0.5 s, 1/8 of the sample
    setParam (proc, param_ids::padStart (1), 0.25f);

    REQUIRE (proc.setPadLengthInBeats (0, 4.0));
    CHECK (getParam (proc, param_ids::padEnd (1)) == Approx (0.75f).margin (1e-4));
    CHECK (proc.getLastStatusMessage() == "Pad 1 End at 1 bar from Start, at 120.00 BPM");

    CHECK_FALSE (proc.setPadLengthInBeats (0, 16.0));   // runs past the end of the sample
    CHECK (getParam (proc, param_ids::padEnd (1)) == Approx (0.75f).margin (1e-4));

    CHECK (proc.describeLengthInBeats (0, 0.25f, 0.25f + 6.0f / 8.0f) == "1 bar and 2 beats from Start");
    CHECK (proc.describeLengthInBeats (0, 0.0f, 1.0f / 8.0f) == "1 beat from Start");
    CHECK (proc.describeLengthInBeats (0, 0.0f, 1.5f / 8.0f) == "1.50 beats from Start");

    // 1/4-note grid: 0.45 of a 4 s sample after Start is 3.6 beats, so End goes to 4.
    setParam (proc, param_ids::chopGrid, (float) (int) ChopGrid::Quarter);
    setParam (proc, param_ids::padEnd (1), 0.7f);
    REQUIRE (proc.snapPadEndToGrid (0));
    CHECK (getParam (proc, param_ids::padEnd (1)) == Approx (0.75f).margin (1e-4));
    REQUIRE (proc.undoLastAction());
    CHECK (getParam (proc, param_ids::padEnd (1)) == Approx (0.7f).margin (1e-4));

    ASamplerProcessor empty;
    CHECK_FALSE (empty.setPadLengthInBeats (0, 1.0));
    CHECK_FALSE (empty.snapPadEndToGrid (0));
}

TEST_CASE ("A sample is transposed into the project key", "[pitchtempo][key][plugin]")
{
    ASamplerProcessor proc;
    // A minor: Am, Dm, Em, Am.
    const auto wav = writeChords ("aminor.wav", { { 69, 72, 76 }, { 62, 65, 69 }, { 64, 67, 71 }, { 69, 72, 76 } });
    REQUIRE (proc.loadSampleForPad (0, wav) == ASamplerProcessor::LoadResult::Success);
    setParam (proc, param_ids::scaleKey, 0.0f);   // C

    SECTION ("into C minor: up 3 semitones")
    {
        setParam (proc, param_ids::scaleType, (float) (int) Scale::NaturalMinor);
        REQUIRE (proc.matchPadToProjectKey (0, false));
        CHECK (getParam (proc, param_ids::padPitch (1)) == Approx (3.0f));
        CHECK (getParam (proc, param_ids::padFormant (1)) == Approx (0.0f));
        CHECK (proc.getLastStatusMessage().contains ("Pitch +3 semitones"));

        REQUIRE (proc.matchPadToProjectKey (0, true));
        CHECK (getParam (proc, param_ids::padFormant (1)) == Approx (-3.0f));
        REQUIRE (proc.undoLastAction());
        CHECK (getParam (proc, param_ids::padFormant (1)) == Approx (0.0f));
    }

    SECTION ("into C major: the relative minor, already in key")
    {
        setParam (proc, param_ids::scaleType, (float) (int) Scale::Major);
        REQUIRE (proc.matchPadToProjectKey (0, false));
        CHECK (getParam (proc, param_ids::padPitch (1)) == Approx (0.0f));
        CHECK (proc.getLastStatusMessage().contains ("already in key"));
    }

    SECTION ("a pad without a sample says so")
    {
        CHECK_FALSE (proc.matchPadToProjectKey (5, false));
    }
}

TEST_CASE ("Knobs move Pitch, Formant, Original BPM and Cutoff in musical steps", "[pitchtempo][editor][settings]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    ASamplerProcessor proc;
    ASamplerEditor editor (proc);
    auto& panel = editor.getSettingsPanel();

    panel.showSection (panel.getSections().indexOf ("Main"));
    auto* pitch = panel.findControl ("Pitch");
    REQUIRE (press (pitch, juce::KeyPress::upKey));
    CHECK (getParam (proc, param_ids::padPitch (1)) == Approx (1.0f));
    REQUIRE (press (pitch, juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier));
    CHECK (getParam (proc, param_ids::padPitch (1)) == Approx (13.0f));
    REQUIRE (press (pitch, juce::KeyPress::downKey, juce::ModifierKeys::commandModifier));
    CHECK (getParam (proc, param_ids::padPitch (1)) == Approx (12.9f));
    REQUIRE (press (pitch, juce::KeyPress::downKey));
    CHECK (getParam (proc, param_ids::padPitch (1)) == Approx (12.0f));

    panel.showSection (panel.getSections().indexOf ("Time and Formant"));
    auto* bpm = panel.findControl ("Original BPM");
    REQUIRE (press (bpm, juce::KeyPress::upKey));
    CHECK (getParam (proc, param_ids::padOriginalBpm (1)) == Approx (121.0f));
    REQUIRE (press (bpm, juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier));
    CHECK (getParam (proc, param_ids::padOriginalBpm (1)) == Approx (111.0f));

    auto* formant = panel.findControl ("Formant");
    REQUIRE (press (formant, juce::KeyPress::downKey));
    CHECK (getParam (proc, param_ids::padFormant (1)) == Approx (-1.0f));

    panel.showSection (panel.getSections().indexOf ("Filter"));
    auto* cutoff = panel.findControl ("Filter Cutoff");
    REQUIRE (press (cutoff, juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier));
    CHECK (getParam (proc, param_ids::padFilterCutoff (1)) == Approx (10000.0f).margin (1.0f));

    // Settings without a musical unit keep their percent steps.
    panel.showSection (panel.getSections().indexOf ("Main"));
    auto* pan = panel.findControl ("Pan");
    REQUIRE (press (pan, juce::KeyPress::rightKey));
    const float panValue = getParam (proc, param_ids::padPan (1));
    CHECK (panValue > 0.0f);
    CHECK (panValue < 0.05f);
}

TEST_CASE ("Bracket keys change Pitch and Page keys step End by the grid", "[pitchtempo][editor]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    ASamplerProcessor proc;
    proc.prepareToPlay (kRate, 512);
    ASamplerEditor editor (proc);

    REQUIRE (editor.keyPressed (juce::KeyPress (']', {}, ']')));
    CHECK (getParam (proc, param_ids::padPitch (1)) == Approx (1.0f));
    REQUIRE (editor.keyPressed (juce::KeyPress ('[', juce::ModifierKeys::shiftModifier, '{')));
    CHECK (getParam (proc, param_ids::padPitch (1)) == Approx (-11.0f));
    REQUIRE (editor.keyPressed (juce::KeyPress (']', juce::ModifierKeys::commandModifier, 0)));
    CHECK (getParam (proc, param_ids::padPitch (1)) == Approx (-10.9f));
    REQUIRE (editor.keyPressed (juce::KeyPress ('\\', {}, '\\')));
    CHECK (getParam (proc, param_ids::padPitch (1)) == 0.0f);

    REQUIRE (proc.loadSampleForPad (0, writeRamp ("grid_keys.wav", 4.0)) == ASamplerProcessor::LoadResult::Success);
    setParam (proc, param_ids::padOriginalBpm (1), 120.0f);
    setParam (proc, param_ids::chopGrid, (float) (int) ChopGrid::Quarter);
    setParam (proc, param_ids::padEnd (1), 0.5f);

    REQUIRE (editor.keyPressed (juce::KeyPress ('o', {}, 'o')));
    CHECK (editor.getMode() == ASamplerEditor::Mode::EditEnd);
    REQUIRE (editor.keyPressed (juce::KeyPress (juce::KeyPress::pageUpKey)));
    CHECK (editor.getLastAnnouncement().endsWith ("1 bar and 1 beat from Start"));
    REQUIRE (editor.keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    CHECK (getParam (proc, param_ids::padEnd (1)) == Approx (0.625f).margin (1e-3));
    proc.releaseResources();
}

namespace fake_midi
{
    // 120 BPM throughout: a quarter note is half a second.
    double cursor = 3.0, selStart = 0.0, selEnd = 0.0;
    double itemStart = -1.0, itemEnd = -1.0, noteStartPpq = -1.0, noteEndPpq = -1.0;
    int    notePitch = -1, undoBlocks = 0;
    int    trackToken = 1, itemToken = 2;

    void*  parent (int which) { return which == 1 ? (void*) &trackToken : nullptr; }
    void*  createItem (void* track, double s, double e, const bool*)
    {
        if (track != &trackToken) return nullptr;
        itemStart = s; itemEnd = e;
        return &itemToken;
    }
    void*  activeTake (void* item) { return item; }
    double ppq (void*, double t) { return (t - itemStart) * 960.0 * 2.0; }
    bool   insertNote (void*, bool, bool, double s, double e, int, int pitch, int, const bool*)
    {
        noteStartPpq = s; noteEndPpq = e; notePitch = pitch;
        return true;
    }
    double cursorPos (void*) { return cursor; }
    void   loopRange (void*, bool, bool, double* s, double* e, bool) { *s = selStart; *e = selEnd; }
    double toQn (void*, double t) { return t * 2.0; }
    double toTime (void*, double qn) { return qn / 2.0; }
    void   beginBlock (void*) {}
    void   endBlock (void*, const char*, int) { ++undoBlocks; }

    void install (ASamplerProcessor& proc)
    {
        auto& api = proc.getReaperApi();
        api.createNewMidiItemInProj   = createItem;
        api.midiGetPpqPosFromProjTime = ppq;
        api.midiInsertNote            = insertNote;
        api.getCursorPositionEx       = cursorPos;
        api.getSetLoopTimeRange2      = loopRange;
        api.timeMap2TimeToQn          = toQn;
        api.timeMap2QnToTime          = toTime;
        api.undoBeginBlock2           = beginBlock;
        api.undoEndBlock2             = endBlock;
        api.getActiveTake             = activeTake;
        api.getParent                 = parent;
    }
}

TEST_CASE ("REAPER: a MIDI item a number of bars long plays the pad, with the sample fitted to it",
           "[pitchtempo][reaper][plugin]")
{
    ASamplerProcessor proc;
    CHECK_FALSE (proc.insertReaperMidiItem (0, 2.0, true));
    CHECK (proc.getLastStatusMessage().contains ("works only when ASampler runs in REAPER"));

    fake_midi::install (proc);
    fake_midi::undoBlocks = 0;
    REQUIRE (proc.loadSampleForPad (2, writeRamp ("midiitem.wav", 3.0)) == ASamplerProcessor::LoadResult::Success);

    // 2 bars = 8 beats from the cursor at 3 s; 3 s of sample in 8 beats = 160 BPM.
    REQUIRE (proc.insertReaperMidiItem (2, 2.0, true));
    CHECK (fake_midi::itemStart == Approx (3.0));
    CHECK (fake_midi::itemEnd == Approx (7.0));
    CHECK (fake_midi::noteStartPpq == Approx (0.0));
    CHECK (fake_midi::noteEndPpq == Approx (4.0 * 1920.0));
    CHECK (fake_midi::notePitch == proc.getPadPlayNote (2));
    CHECK (fake_midi::undoBlocks == 1);
    CHECK (getParam (proc, param_ids::padOriginalBpm (3)) == Approx (160.0f));
    CHECK (getParam (proc, param_ids::padTempoSync (3)) == 1.0f);
    CHECK (proc.getLastStatusMessage().startsWith ("Inserted a MIDI item of 2 bars for Pad 3"));

    SECTION ("the time selection, item only")
    {
        setParam (proc, param_ids::padOriginalBpm (3), 90.0f);
        fake_midi::selStart = fake_midi::selEnd = 0.0;
        CHECK_FALSE (proc.insertReaperMidiItem (2, 0.0, false));
        CHECK (proc.getLastStatusMessage().contains ("no time selection"));

        fake_midi::selStart = 1.0; fake_midi::selEnd = 2.5;   // 3 beats
        REQUIRE (proc.insertReaperMidiItem (2, 0.0, false));
        CHECK (fake_midi::itemStart == Approx (1.0));
        CHECK (fake_midi::itemEnd == Approx (2.5));
        CHECK (getParam (proc, param_ids::padOriginalBpm (3)) == Approx (90.0f));
        CHECK (proc.getLastStatusMessage().contains ("3 beats"));
    }

    SECTION ("a fit outside 40 to 300 BPM inserts nothing")
    {
        fake_midi::itemStart = -1.0;
        CHECK_FALSE (proc.insertReaperMidiItem (2, 16.0, true));   // 64 beats in 3 s
        CHECK (fake_midi::itemStart == Approx (-1.0));
        CHECK (proc.getLastStatusMessage().contains ("No MIDI item was inserted"));
    }
}
