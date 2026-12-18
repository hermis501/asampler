// Chopping a part of a sample, chop destinations and counts, beat-grid and tap
// chops, tempo from a sample, 16 Levels, section edits, export of all pads,
// and the ladder filter with drive.

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "PluginProcessor.h"
#include "engine/LadderFilter.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>

using namespace asampler;
using Catch::Approx;

namespace
{
    constexpr double kRate = 44100.0;

    // Through the parameter tree, as the plugin's own actions write: a value
    // set on the parameter object reaches the tree only on APVTS's timer, and
    // an undo restores the tree's value.
    void setParam (ASamplerProcessor& proc, const juce::String& id, float value)
    {
        auto* p = proc.getState().getParameter (id);
        REQUIRE (p != nullptr);
        proc.getState().getParameterAsValue (id).setValue (p->getNormalisableRange().snapToLegalValue (value));
        REQUIRE (p->convertFrom0to1 (p->getValue()) == Approx (p->getNormalisableRange().snapToLegalValue (value)));
    }

    float getParam (ASamplerProcessor& proc, const juce::String& id)
    {
        auto* p = proc.getState().getParameter (id);
        REQUIRE (p != nullptr);
        return p->convertFrom0to1 (p->getValue());
    }

    juce::File tempFile (const juce::String& name)
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("asampler_chopping");
        dir.createDirectory();
        return dir.getChildFile (name);
    }

    juce::File writeWav (const juce::String& name, const juce::AudioBuffer<float>& buffer)
    {
        auto file = tempFile (name);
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

    // A rising ramp 0..0.9: every position in it has its own value, so an
    // edit can be checked sample by sample.
    juce::File writeRamp (const juce::String& name, double seconds)
    {
        const int n = (int) (seconds * kRate);
        juce::AudioBuffer<float> b (1, n);
        for (int i = 0; i < n; ++i)
            b.setSample (0, i, 0.9f * (float) i / (float) n);
        return writeWav (name, b);
    }

    // Decaying noise bursts at the given times.
    juce::File writeHits (const juce::String& name, double seconds, std::initializer_list<double> times)
    {
        const int n = (int) (seconds * kRate);
        juce::AudioBuffer<float> b (1, n);
        b.clear();
        juce::Random rng (7);
        for (double t : times)
        {
            const int start = (int) (t * kRate);
            for (int i = 0; i < 2000 && start + i < n; ++i)
                b.setSample (0, start + i, (rng.nextFloat() * 2.0f - 1.0f) * std::exp (-(float) i / 300.0f) * 0.8f);
        }
        return writeWav (name, b);
    }

    juce::File writeClickTrack (const juce::String& name, double bpm, double seconds)
    {
        std::vector<double> times;
        for (double t = 0.0; t < seconds; t += 60.0 / bpm)
            times.push_back (t);
        const int n = (int) (seconds * kRate);
        juce::AudioBuffer<float> b (1, n);
        b.clear();
        juce::Random rng (42);
        for (double t : times)
        {
            const int start = (int) (t * kRate);
            for (int i = 0; i < 2000 && start + i < n; ++i)
                b.setSample (0, start + i, (rng.nextFloat() * 2.0f - 1.0f) * std::exp (-(float) i / 300.0f) * 0.8f);
        }
        return writeWav (name, b);
    }

    float startOf (ASamplerProcessor& proc, int pad) { return getParam (proc, param_ids::padStart (pad)); }
    float endOf   (ASamplerProcessor& proc, int pad) { return getParam (proc, param_ids::padEnd (pad)); }
    bool  holds   (ASamplerProcessor& proc, int padIndex, const juce::File& f)
    {
        return proc.getPadSampleDisplayName (padIndex) == f.getFileName();
    }
}

// ---------------- Region, count, destination ----------------

TEST_CASE ("Chop slices only the part between Start and End", "[chop][plugin]")
{
    ASamplerProcessor proc;
    const auto wav = writeRamp ("region.wav", 4.0);
    REQUIRE (proc.loadSampleForPad (0, wav) == ASamplerProcessor::LoadResult::Success);
    setParam (proc, param_ids::padStart (1), 0.5f);
    setParam (proc, param_ids::padEnd (1), 1.0f);

    REQUIRE (proc.chopAcrossPads (0, 4, ChopMode::Equal) == ASamplerProcessor::ChopResult::Success);
    CHECK (startOf (proc, 1) == Approx (0.5f).margin (1e-3));
    CHECK (startOf (proc, 2) == Approx (0.625f).margin (1e-3));
    CHECK (endOf (proc, 2)   == Approx (0.75f).margin (1e-3));
    CHECK (endOf (proc, 4)   == Approx (1.0f).margin (1e-3));
    CHECK (proc.getLastStatusMessage().contains ("2.00 s to 4.00 s"));
    CHECK (proc.getPadName (1) == "region slice 2");

    SECTION ("chopping a chopped pad again re-cuts the same region")
    {
        REQUIRE (proc.chopAcrossPads (0, 2, ChopMode::Equal) == ASamplerProcessor::ChopResult::Success);
        CHECK (startOf (proc, 1) == Approx (0.5f).margin (1e-3));
        CHECK (startOf (proc, 2) == Approx (0.75f).margin (1e-3));
        CHECK (endOf (proc, 2)   == Approx (1.0f).margin (1e-3));
    }

    SECTION ("but a window moved since then is chopped as it now is")
    {
        setParam (proc, param_ids::padEnd (1), 0.75f);
        REQUIRE (proc.chopAcrossPads (0, 2, ChopMode::Equal) == ASamplerProcessor::ChopResult::Success);
        CHECK (startOf (proc, 2) == Approx (0.625f).margin (1e-3));
        CHECK (endOf (proc, 2)   == Approx (0.75f).margin (1e-3));
    }

    SECTION ("and one undo brings the overwritten pads back, samples included")
    {
        REQUIRE (proc.undoLastAction());
        CHECK (proc.getPadSampleDisplayName (2) == "default");
        CHECK (proc.getPadName (2).isEmpty());
        CHECK (startOf (proc, 1) == Approx (0.5f).margin (1e-3));
        CHECK (endOf (proc, 1)   == Approx (1.0f).margin (1e-3));
    }
}

TEST_CASE ("Chop Count takes any number from 2 to 32", "[chop][plugin]")
{
    ASamplerProcessor proc;
    const auto wav = writeRamp ("count.wav", 2.0);
    REQUIRE (proc.loadSampleForPad (0, wav) == ASamplerProcessor::LoadResult::Success);
    setParam (proc, param_ids::chopCount, 5.0f);
    REQUIRE (proc.getCurrentChopCount() == 5);
    CHECK (proc.getState().getParameter (param_ids::chopCount)->getCurrentValueAsText() == "5 slices");

    REQUIRE (proc.chopAcrossPads (0) == ASamplerProcessor::ChopResult::Success);
    CHECK (holds (proc, 4, wav));
    CHECK (proc.getPadSampleDisplayName (5) == "default");
    CHECK (startOf (proc, 2) == Approx (0.2f).margin (1e-3));
}

TEST_CASE ("Chop Destination puts slices after the selected pad, or on empty pads", "[chop][plugin]")
{
    ASamplerProcessor proc;
    const auto wav   = writeRamp ("dest.wav", 2.0);
    const auto other = writeRamp ("other.wav", 1.0);

    SECTION ("selected pad onwards")
    {
        REQUIRE (proc.loadSampleForPad (4, wav) == ASamplerProcessor::LoadResult::Success);
        setParam (proc, param_ids::chopDestination, (float) (int) ChopDestination::FromSelected);
        setParam (proc, param_ids::chopCount, 4.0f);
        CHECK (proc.describeChop (4) == "Chop Pad 5 into 4, replacing pads 5 to 8");

        REQUIRE (proc.chopAcrossPads (4) == ASamplerProcessor::ChopResult::Success);
        CHECK (proc.getPadSampleDisplayName (0) == "default");
        CHECK (holds (proc, 4, wav));
        CHECK (holds (proc, 7, wav));
        CHECK (proc.getPadSampleDisplayName (8) == "default");
        CHECK (startOf (proc, 6) == Approx (0.25f).margin (1e-3));
    }

    SECTION ("empty pads skip pads that hold a sample")
    {
        REQUIRE (proc.loadSampleForPad (0, wav) == ASamplerProcessor::LoadResult::Success);
        REQUIRE (proc.loadSampleForPad (2, other) == ASamplerProcessor::LoadResult::Success);
        setParam (proc, param_ids::chopDestination, (float) (int) ChopDestination::EmptyPads);
        setParam (proc, param_ids::chopCount, 3.0f);
        CHECK (proc.describeChop (0) == "Chop Pad 1 into 3, replacing pads 2, 4 and 5");

        REQUIRE (proc.chopAcrossPads (0) == ASamplerProcessor::ChopResult::Success);
        CHECK (holds (proc, 1, wav));
        CHECK (holds (proc, 2, other));
        CHECK (holds (proc, 3, wav));
        CHECK (holds (proc, 4, wav));
        CHECK (proc.getLastStatusMessage().contains ("pads 2, 4 and 5"));
    }

    SECTION ("fewer pads than slices: the slices that fit, and it says so")
    {
        REQUIRE (proc.loadSampleForPad (29, wav) == ASamplerProcessor::LoadResult::Success);
        setParam (proc, param_ids::chopDestination, (float) (int) ChopDestination::FromSelected);
        setParam (proc, param_ids::chopCount, 8.0f);
        REQUIRE (proc.chopAcrossPads (29) == ASamplerProcessor::ChopResult::Success);
        CHECK (holds (proc, 31, wav));
        // Equal mode splits the whole region across the pads it has.
        CHECK (endOf (proc, 32) == Approx (1.0f).margin (1e-3));
        CHECK (startOf (proc, 31) == Approx (1.0f / 3.0f).margin (1e-3));
        CHECK (proc.getLastStatusMessage().contains ("Only 3 of the 8"));
    }
}

TEST_CASE ("Pad lists are spoken as ranges", "[chop]")
{
    CHECK (ASamplerProcessor::describePadList ({ 0 }) == "Pad 1");
    CHECK (ASamplerProcessor::describePadList ({ 0, 1 }) == "pads 1 and 2");
    CHECK (ASamplerProcessor::describePadList ({ 0, 1, 2, 3 }) == "pads 1 to 4");
    CHECK (ASamplerProcessor::describePadList ({ 2, 4, 8, 9, 10, 11 }) == "pads 3, 5 and 9 to 12");
}

TEST_CASE ("Beat grid chops at the pad's Original BPM", "[chop][plugin]")
{
    ASamplerProcessor proc;
    const auto wav = writeRamp ("grid.wav", 4.0);
    REQUIRE (proc.loadSampleForPad (0, wav) == ASamplerProcessor::LoadResult::Success);
    setParam (proc, param_ids::padOriginalBpm (1), 120.0f);
    setParam (proc, param_ids::chopMode, (float) (int) ChopMode::BeatGrid);

    SECTION ("quarter notes: 8 slices of half a second")
    {
        setParam (proc, param_ids::chopGrid, (float) (int) ChopGrid::Quarter);
        CHECK (proc.describeChop (0).startsWith ("Chop Pad 1 into 8 1/4 note (beat) slices at 120.0 BPM"));
        REQUIRE (proc.chopAcrossPads (0) == ASamplerProcessor::ChopResult::Success);
        CHECK (startOf (proc, 2) == Approx (0.125f).margin (1e-3));
        CHECK (endOf (proc, 8)   == Approx (1.0f).margin (1e-3));
        CHECK (proc.getPadSampleDisplayName (8) == "default");
    }

    SECTION ("when the pads run out, the last slice keeps its grid length")
    {
        setParam (proc, param_ids::chopGrid, (float) (int) ChopGrid::Sixteenth);   // 32 slices of 0.125 s
        REQUIRE (proc.loadSampleForPad (19, wav) == ASamplerProcessor::LoadResult::Success);
        setParam (proc, param_ids::padOriginalBpm (20), 120.0f);
        setParam (proc, param_ids::chopDestination, (float) (int) ChopDestination::FromSelected);
        REQUIRE (proc.chopAcrossPads (19) == ASamplerProcessor::ChopResult::Success);
        CHECK (startOf (proc, 32) == Approx (12.0f / 32.0f).margin (1e-3));
        CHECK (endOf (proc, 32)   == Approx (13.0f / 32.0f).margin (1e-3));
        CHECK (proc.getLastStatusMessage().contains ("Only 13 of the 32"));
    }
}

TEST_CASE ("An old project's Chop Count choice comes back as the same number", "[chop][state][plugin]")
{
    ASamplerProcessor proc;
    juce::MemoryBlock block;
    proc.getStateInformation (block);
    auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
    REQUIRE (xml != nullptr);

    // Turn the saved state into what 1.2 wrote: the choice, index 2 = "8".
    for (auto* child : xml->getChildIterator())
        if (child->getStringAttribute ("id") == param_ids::chopCount)
        {
            child->setAttribute ("id", param_ids::legacyChopCount);
            child->setAttribute ("value", 2.0);
        }

    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary (*xml, old);

    ASamplerProcessor restored;
    restored.setStateInformation (old.getData(), (int) old.getSize());
    CHECK (restored.getCurrentChopCount() == 8);
}

// ---------------- Tap chop ----------------

TEST_CASE ("Tap chop slices at the marks, snapped to the hits", "[chop][tapchop][plugin]")
{
    ASamplerProcessor proc;
    const auto wav = writeHits ("taps.wav", 2.0, { 0.0, 0.5, 1.0, 1.5 });
    REQUIRE (proc.loadSampleForPad (0, wav) == ASamplerProcessor::LoadResult::Success);

    REQUIRE (proc.startTapChop (0));
    CHECK (proc.isTapChopping());

    // Taps land a little late; each snaps back onto its hit.
    CHECK (proc.tapChopMarkAt (0.53) == 1);
    CHECK (proc.tapChopMarkAt (1.02) == 2);
    CHECK (proc.tapChopMarkAt (1.04) == 2);   // the same hit again: no new slice
    CHECK (proc.tapChopMarkAt (1.55) == 3);
    CHECK (proc.getTapChopMarks()[0] == Approx (0.5).margin (0.015));

    SECTION ("Enter chops there")
    {
        REQUIRE (proc.finishTapChop() == ASamplerProcessor::ChopResult::Success);
        CHECK_FALSE (proc.isTapChopping());
        CHECK (startOf (proc, 1) == Approx (0.0f).margin (1e-3));
        CHECK (startOf (proc, 2) == Approx (0.25f).margin (0.008));
        CHECK (startOf (proc, 3) == Approx (0.5f).margin (0.008));
        CHECK (startOf (proc, 4) == Approx (0.75f).margin (0.008));
        CHECK (endOf (proc, 4)   == Approx (1.0f).margin (1e-3));
        CHECK (proc.getPadSampleDisplayName (4) == "default");
    }

    SECTION ("marks can be reviewed, moved and removed")
    {
        // The mark just placed is the selected one; Up goes back from it.
        CHECK (proc.getTapChopSelected() == 2);
        REQUIRE (proc.tapChopSelect (-1));
        REQUIRE (proc.tapChopSelect (-1));
        CHECK (proc.getTapChopSelected() == 0);
        REQUIRE (proc.tapChopNudge (0.1));
        CHECK (proc.getTapChopMarks()[0] == Approx (0.6).margin (0.015));
        REQUIRE (proc.tapChopRemove());
        CHECK (proc.getTapChopMarks().size() == 2);
        REQUIRE (proc.finishTapChop() == ASamplerProcessor::ChopResult::Success);
        CHECK (startOf (proc, 2) == Approx (0.5f).margin (0.008));
        CHECK (proc.getPadSampleDisplayName (3) == "default");
    }

    SECTION ("Escape changes nothing")
    {
        proc.cancelTapChop();
        CHECK_FALSE (proc.isTapChopping());
        CHECK (proc.getPadSampleDisplayName (1) == "default");
        CHECK (endOf (proc, 1) == Approx (1.0f));
    }
}

TEST_CASE ("Tap chop with no marks keeps waiting", "[chop][tapchop][plugin]")
{
    ASamplerProcessor proc;
    const auto wav = writeHits ("taps_none.wav", 1.0, { 0.0 });
    REQUIRE (proc.loadSampleForPad (0, wav) == ASamplerProcessor::LoadResult::Success);
    REQUIRE (proc.startTapChop (0));
    CHECK (proc.finishTapChop() == ASamplerProcessor::ChopResult::InvalidSliceCount);
    CHECK (proc.isTapChopping());
    CHECK (proc.getLastStatusMessage().startsWith ("No marks yet"));

    ASamplerProcessor empty;
    CHECK_FALSE (empty.startTapChop (0));
    CHECK_FALSE (empty.isTapChopping());
}

// ---------------- Tempo ----------------

TEST_CASE ("Original BPM can come from the sample, or from its length in bars", "[tempo][plugin]")
{
    ASamplerProcessor proc;

    SECTION ("detected")
    {
        const auto wav = writeClickTrack ("click96.wav", 96.0, 8.0);
        REQUIRE (proc.loadSampleForPad (0, wav) == ASamplerProcessor::LoadResult::Success);
        REQUIRE (proc.setOriginalBpmFromSample (0));
        CHECK (getParam (proc, param_ids::padOriginalBpm (1)) == Approx (96.0f).margin (1.0f));
        REQUIRE (proc.undoLastAction());
        CHECK (getParam (proc, param_ids::padOriginalBpm (1)) == Approx (120.0f));
    }

    SECTION ("from bars")
    {
        const auto wav = writeRamp ("bars.wav", 4.0);
        REQUIRE (proc.loadSampleForPad (0, wav) == ASamplerProcessor::LoadResult::Success);
        REQUIRE (proc.fitPadToBars (0, 2));
        CHECK (getParam (proc, param_ids::padOriginalBpm (1)) == Approx (120.0f).margin (0.01f));
        CHECK (getParam (proc, param_ids::padTempoSync (1)) == 1.0f);

        // 16 bars in 4 s would be 960 BPM: refused, nothing changed.
        setParam (proc, param_ids::padOriginalBpm (1), 100.0f);
        CHECK_FALSE (proc.fitPadToBars (0, 16));
        CHECK (getParam (proc, param_ids::padOriginalBpm (1)) == Approx (100.0f));
        CHECK (proc.getLastStatusMessage().contains ("Try fewer bars"));
    }

    SECTION ("a pad without a sample says so")
    {
        CHECK_FALSE (proc.setOriginalBpmFromSample (3));
        CHECK_FALSE (proc.fitPadToBars (3, 1));
    }
}

// ---------------- 16 Levels ----------------

TEST_CASE ("16 Levels copies a pad across 16 pads in steps", "[levels][plugin]")
{
    ASamplerProcessor proc;
    const auto wav = writeRamp ("levels.wav", 1.0);
    REQUIRE (proc.loadSampleForPad (0, wav) == ASamplerProcessor::LoadResult::Success);
    setParam (proc, param_ids::padRelease (1), 0.7f);
    const float note5 = getParam (proc, param_ids::padNote (5));

    SECTION ("pitch")
    {
        REQUIRE (proc.sixteenLevels (0, ASamplerProcessor::LevelsType::Pitch));
        CHECK (getParam (proc, param_ids::padPitch (1))  == Approx (0.0f));
        CHECK (getParam (proc, param_ids::padPitch (5))  == Approx (4.0f));
        CHECK (getParam (proc, param_ids::padPitch (16)) == Approx (15.0f));
        CHECK (getParam (proc, param_ids::padRelease (9)) == Approx (0.7f).margin (1e-3));
        CHECK (getParam (proc, param_ids::padNote (5)) == note5);   // each pad keeps its note
        CHECK (holds (proc, 15, wav));
        CHECK (proc.getPadSampleDisplayName (16) == "default");
        CHECK (proc.getPadName (4) == "levels +4 st");

        REQUIRE (proc.undoLastAction());
        CHECK (proc.getPadSampleDisplayName (4) == "default");
        CHECK (proc.getPadName (4).isEmpty());
        CHECK (getParam (proc, param_ids::padPitch (5)) == Approx (0.0f));
    }

    SECTION ("volume, filter and decay")
    {
        REQUIRE (proc.sixteenLevels (0, ASamplerProcessor::LevelsType::Volume));
        CHECK (getParam (proc, param_ids::padVolume (16)) == Approx (0.0f).margin (0.01f));
        CHECK (getParam (proc, param_ids::padVolume (8)) == Approx (20.0f * std::log10 (0.5f)).margin (0.01f));

        REQUIRE (proc.sixteenLevels (0, ASamplerProcessor::LevelsType::Filter));
        CHECK (getParam (proc, param_ids::padFilterMode (3)) == (float) (int) FilterMode::LowPass);
        CHECK (getParam (proc, param_ids::padFilterCutoff (1))  == Approx (200.0f).margin (1.0f));
        CHECK (getParam (proc, param_ids::padFilterCutoff (16)) == Approx (20000.0f).margin (1.0f));

        REQUIRE (proc.sixteenLevels (0, ASamplerProcessor::LevelsType::Decay));
        CHECK (getParam (proc, param_ids::padSustain (2)) == Approx (0.0f));
        CHECK (getParam (proc, param_ids::padDecay (1))  == Approx (0.03f).margin (0.002f));
        CHECK (getParam (proc, param_ids::padDecay (16)) == Approx (3.0f).margin (0.01f));
    }

    SECTION ("an empty pad cannot be spread")
    {
        CHECK_FALSE (proc.sixteenLevels (6, ASamplerProcessor::LevelsType::Pitch));
    }
}

// ---------------- Section edits ----------------

TEST_CASE ("Editing between Start and End makes a new sample and Undo restores the old", "[sectionedit][plugin]")
{
    ASamplerProcessor proc;
    const auto wav = writeRamp ("section.wav", 1.0);
    REQUIRE (proc.loadSampleForPad (0, wav) == ASamplerProcessor::LoadResult::Success);
    setParam (proc, param_ids::padStart (1), 0.5f);
    setParam (proc, param_ids::padEnd (1), 1.0f);

    const auto before = proc.getPadDisplaySample (0);
    REQUIRE (before != nullptr);
    const int n = before->getNumSamples();
    const float firstOfSection = before->getReadPointer (0)[n / 2];
    const float lastSample     = before->getReadPointer (0)[n - 1];

    SECTION ("reverse")
    {
        REQUIRE (proc.editSampleSection (0, ASamplerProcessor::SectionEdit::Reverse));
        const auto after = proc.getPadDisplaySample (0);
        REQUIRE (after->getNumSamples() == n);
        CHECK (after->getReadPointer (0)[0] == Approx (before->getReadPointer (0)[0]).margin (1e-5));
        CHECK (after->getReadPointer (0)[n / 2] == Approx (lastSample).margin (1e-5));
        CHECK (after->getReadPointer (0)[n - 1] == Approx (firstOfSection).margin (1e-5));
        CHECK (proc.getPadSampleFile (0).getParentDirectory() == ASamplerProcessor::getEditsFolder());
        CHECK (startOf (proc, 1) == Approx (0.5f));   // the window stays on the section

        REQUIRE (proc.undoLastAction());
        CHECK (proc.getPadSampleFile (0) == wav);
    }

    SECTION ("silence and fades")
    {
        REQUIRE (proc.editSampleSection (0, ASamplerProcessor::SectionEdit::Silence));
        CHECK (proc.getPadDisplaySample (0)->getReadPointer (0)[n * 3 / 4] == 0.0f);
        REQUIRE (proc.undoLastAction());

        REQUIRE (proc.editSampleSection (0, ASamplerProcessor::SectionEdit::FadeOut));
        CHECK (std::abs (proc.getPadDisplaySample (0)->getReadPointer (0)[n - 1]) < 0.01f);
        CHECK (proc.getPadDisplaySample (0)->getReadPointer (0)[n / 4] == Approx (before->getReadPointer (0)[n / 4]).margin (1e-5));
    }

    SECTION ("crop and cut change the length and reset the window")
    {
        REQUIRE (proc.editSampleSection (0, ASamplerProcessor::SectionEdit::Crop));
        CHECK (proc.getPadDisplaySample (0)->getNumSamples() == n - n / 2);
        CHECK (startOf (proc, 1) == 0.0f);
        CHECK (endOf (proc, 1) == 1.0f);
        REQUIRE (proc.undoLastAction());
        CHECK (startOf (proc, 1) == Approx (0.5f));
        CHECK (proc.getPadDisplaySample (0)->getNumSamples() == n);

        setParam (proc, param_ids::padStart (1), 0.25f);
        setParam (proc, param_ids::padEnd (1), 0.5f);
        REQUIRE (proc.editSampleSection (0, ASamplerProcessor::SectionEdit::Cut));
        CHECK (proc.getPadDisplaySample (0)->getNumSamples() == Approx (n * 0.75).margin (2));
    }

    SECTION ("cutting everything is refused")
    {
        setParam (proc, param_ids::padStart (1), 0.0f);
        CHECK_FALSE (proc.editSampleSection (0, ASamplerProcessor::SectionEdit::Cut));
        CHECK (proc.getPadSampleFile (0) == wav);
    }

    SECTION ("the built-in tone cannot be edited")
    {
        CHECK_FALSE (proc.editSampleSection (3, ASamplerProcessor::SectionEdit::Reverse));
    }
}

// ---------------- Export ----------------

TEST_CASE ("Export all pads writes one WAV per pad holding a sample", "[export][plugin]")
{
    ASamplerProcessor proc;
    proc.prepareToPlay (kRate, 512);
    const auto wav = writeRamp ("export.wav", 0.5);
    REQUIRE (proc.loadSampleForPad (0, wav) == ASamplerProcessor::LoadResult::Success);
    REQUIRE (proc.loadSampleForPad (5, wav) == ASamplerProcessor::LoadResult::Success);

    auto folder = tempFile ("export_all");
    folder.deleteRecursively();
    CHECK (proc.exportAllPads (folder) == 2);
    CHECK (folder.getNumberOfChildFiles (juce::File::findFiles, "*.wav") == 2);
    CHECK (folder.getChildFile (proc.getPadAudioFileStem (5) + ".wav").existsAsFile());
    proc.releaseResources();
}

// ---------------- Ladder filter ----------------

namespace
{
    float sineLevelThrough (LadderFilter& f, float hz, int n = 44100)
    {
        f.reset();
        float peak = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float x = 0.25f * std::sin (2.0f * juce::MathConstants<float>::pi * hz * (float) i / (float) kRate);
            const float y = f.processSample (0, x);
            if (i > n / 2) peak = juce::jmax (peak, std::abs (y));
        }
        return juce::Decibels::gainToDecibels (peak / 0.25f, -120.0f);
    }
}

TEST_CASE ("The ladder filter falls at 24 dB an octave", "[ladder][filter]")
{
    LadderFilter f;
    f.prepare (kRate);
    f.setCutoff (500.0f);
    f.setResonanceFromQ (0.707f);
    f.setDrive (0.0f);

    SECTION ("low-pass")
    {
        f.setType (LadderFilter::Type::LowPass);
        CHECK (sineLevelThrough (f, 50.0f) == Approx (0.0f).margin (1.0f));
        // Two octaves above cutoff: about -48 dB for four poles (a two-pole
        // filter would only reach about -24).
        CHECK (sineLevelThrough (f, 2000.0f) < -40.0f);
    }

    SECTION ("high-pass")
    {
        f.setType (LadderFilter::Type::HighPass);
        CHECK (sineLevelThrough (f, 8000.0f) == Approx (0.0f).margin (1.0f));
        CHECK (sineLevelThrough (f, 125.0f) < -40.0f);
    }

    SECTION ("resonance peaks at the cutoff")
    {
        f.setType (LadderFilter::Type::LowPass);
        const float flat = sineLevelThrough (f, 500.0f);
        f.setResonanceFromQ (8.0f);
        CHECK (sineLevelThrough (f, 500.0f) > flat + 6.0f);
    }

    SECTION ("drive changes the sound and stays bounded")
    {
        f.setType (LadderFilter::Type::LowPass);
        f.setCutoff (5000.0f);
        auto run = [&f]
        {
            f.reset();
            std::vector<float> out;
            for (int i = 0; i < 4410; ++i)
                out.push_back (f.processSample (0, 0.25f * std::sin (2.0f * juce::MathConstants<float>::pi
                                                                     * 100.0f * (float) i / (float) kRate)));
            return out;
        };
        const auto clean = run();
        f.setDrive (1.0f);
        const auto driven = run();
        float diff = 0.0f, peak = 0.0f;
        for (std::size_t i = 0; i < clean.size(); ++i)
        {
            REQUIRE (std::isfinite (driven[i]));
            diff = juce::jmax (diff, std::abs (driven[i] - clean[i]));
            peak = juce::jmax (peak, std::abs (driven[i]));
        }
        CHECK (diff > 0.02f);    // squarer: audibly different
        CHECK (peak < 0.5f);     // and not much louder
    }
}

TEST_CASE ("Ladder modes and Filter Drive reach a playing pad", "[ladder][filter][plugin]")
{
    ASamplerProcessor proc;
    proc.prepareToPlay (kRate, 512);

    // Bright noise, so a low cutoff has plenty to remove.
    juce::AudioBuffer<float> noise (1, (int) kRate);
    juce::Random rng (3);
    for (int i = 0; i < noise.getNumSamples(); ++i)
        noise.setSample (0, i, rng.nextFloat() * 1.0f - 0.5f);
    REQUIRE (proc.loadSampleForPad (0, writeWav ("noise.wav", noise)) == ASamplerProcessor::LoadResult::Success);
    setParam (proc, param_ids::padSustain (1), 1.0f);

    auto render = [&proc]
    {
        juce::MidiBuffer on;
        on.addEvent (juce::MidiMessage::noteOn (1, 36, 0.8f), 0);
        juce::AudioBuffer<float> buf (2, 4096);
        proc.processBlock (buf, on);
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::noteOff (1, 36), 0);
        juce::AudioBuffer<float> tail (2, 512);
        proc.processBlock (tail, off);
        for (int i = 0; i < 80; ++i) { juce::MidiBuffer none; proc.processBlock (tail, none); }
        return buf;
    };
    auto rms = [] (const juce::AudioBuffer<float>& b) { return b.getRMSLevel (0, 1024, 3072); };

    const auto open = render();
    setParam (proc, param_ids::padFilterMode (1), (float) (int) FilterMode::LadderLowPass);
    setParam (proc, param_ids::padFilterCutoff (1), 300.0f);
    const auto ladder = render();
    CHECK (rms (ladder) < rms (open) * 0.3f);

    setParam (proc, param_ids::padFilterDrive (1), 1.0f);
    const auto driven = render();
    juce::AudioBuffer<float> diff;
    diff.makeCopyOf (driven);
    diff.addFrom (0, 0, ladder, 0, 0, diff.getNumSamples(), -1.0f);
    CHECK (std::isfinite (rms (driven)));
    CHECK (rms (diff) > rms (ladder) * 0.05f);

    // The Filter Mode list still reads by name in the window and host.
    auto* fm = proc.getState().getParameter (param_ids::padFilterMode (1));
    CHECK (fm->getCurrentValueAsText() == "Ladder low-pass 24 dB");
    proc.releaseResources();
}

namespace
{
    // Level of the left channel at `at` samples after a note-on at 0.
    float levelAfterNote (ASamplerProcessor& proc, int note, int at)
    {
        juce::AudioBuffer<float> buf (2, 4096);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
        proc.processBlock (buf, midi);
        const float v = std::abs (buf.getSample (0, at));
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::noteOff (1, note), 0);
        proc.processBlock (buf, off);
        juce::MidiBuffer none;
        proc.processBlock (buf, none);
        return v;
    }
}

TEST_CASE ("Chopping onto the pad's keys plays one slice per key", "[chop][slices][plugin]")
{
    ASamplerProcessor proc;
    proc.prepareToPlay (kRate, 4096);
    REQUIRE (proc.loadSampleForPad (0, writeRamp ("slices.wav", 4.0)) == ASamplerProcessor::LoadResult::Success);
    setParam (proc, param_ids::padAttack (1), 0.0f);
    setParam (proc, param_ids::padSustain (1), 1.0f);
    setParam (proc, param_ids::padRelease (1), 0.0f);
    setParam (proc, param_ids::chopDestination, (float) (int) ChopDestination::PadKeys);

    CHECK (proc.describeChop (0) == "Chop Pad 1 into 16 onto its keys, C1 to D#2");

    REQUIRE (proc.chopAcrossPads (0, 4, ChopMode::Equal) == ASamplerProcessor::ChopResult::Success);
    CHECK (getParam (proc, param_ids::padMode (1)) == (float) (int) PadMode::Slices);
    const auto bounds = proc.getPadSlices (0);
    REQUIRE (bounds.size() == 5);
    CHECK (bounds[1] == Approx (0.25f));
    CHECK (proc.getLastStatusMessage().startsWith ("Chopped Pad 1 into 4 slices on its keys, C1 to D#1"));
    CHECK (proc.describePadTrigger (0) == "4 slices on keys C1 to D#1");
    // Other pads are untouched.
    CHECK (proc.getPadContent (1) != ASamplerProcessor::PadContent::Loaded);

    // Each key starts its own slice of the ramp: twice as far in, twice as loud.
    const float s2 = levelAfterNote (proc, 37, 2000);
    const float s3 = levelAfterNote (proc, 38, 2000);
    REQUIRE (s2 > 0.05f);
    CHECK (s3 / s2 == Approx (2.0f).margin (0.1f));
    CHECK (levelAfterNote (proc, 36, 2000) < s2 * 0.2f);

    SECTION ("undo puts the pad back")
    {
        REQUIRE (proc.undoLastAction());
        CHECK (proc.getPadSlices (0).empty());
        CHECK (getParam (proc, param_ids::padMode (1)) == (float) (int) PadMode::Fixed);
    }

    SECTION ("the slices are saved with the project")
    {
        juce::MemoryBlock block;
        proc.getStateInformation (block);
        ASamplerProcessor restored;
        restored.setStateInformation (block.getData(), (int) block.getSize());
        const auto again = restored.getPadSlices (0);
        REQUIRE (again.size() == bounds.size());
        CHECK (again[2] == Approx (bounds[2]));
    }

    SECTION ("a key a loaded pad is assigned to stays that pad's")
    {
        REQUIRE (proc.loadSampleForPad (1, writeRamp ("other.wav", 1.0)) == ASamplerProcessor::LoadResult::Success);
        REQUIRE (proc.chopAcrossPads (0, 4, ChopMode::Equal) == ASamplerProcessor::ChopResult::Success);
        CHECK (proc.getLastStatusMessage().contains ("1 key plays Pad 2 instead"));
    }

    SECTION ("copy and paste carry the slices")
    {
        REQUIRE (proc.copyPad (0));
        REQUIRE (proc.pastePad (5));
        CHECK (proc.getPadSlices (5) == bounds);
    }

    SECTION ("Clear All removes them")
    {
        proc.clearAllPads();
        CHECK (proc.getPadSlices (0).empty());
    }
    proc.releaseResources();
}

TEST_CASE ("Tap chop can put its slices on the pad's keys", "[chop][slices][tapchop][plugin]")
{
    ASamplerProcessor proc;
    REQUIRE (proc.loadSampleForPad (2, writeRamp ("tapkeys.wav", 4.0)) == ASamplerProcessor::LoadResult::Success);
    setParam (proc, param_ids::chopDestination, (float) (int) ChopDestination::PadKeys);
    REQUIRE (proc.chopAtPoints (2, { 0.3f, 0.6f }) == ASamplerProcessor::ChopResult::Success);
    const auto b = proc.getPadSlices (2);
    REQUIRE (b.size() == 4);
    CHECK (b[1] == Approx (0.3f));
    CHECK (b[3] == Approx (1.0f));
    CHECK (getParam (proc, param_ids::padMode (3)) == (float) (int) PadMode::Slices);
    CHECK (proc.getPadContent (3) != ASamplerProcessor::PadContent::Loaded);
}
