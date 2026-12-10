#pragma once

#include "SidechainProcessor.h"
#include "TalkBoxDsp.h"

/** FH Talk Box: Stimme am Haupteingang formt den Träger (Synth über MIDI oder Instrument am Sidechain). */
class TalkBoxProcessor : public vox::SidechainProcessor
{
public:
    TalkBoxProcessor() : vox::SidechainProcessor (createLayout()) {}

    static const juce::StringArray& waveKeys()
    {
        static const juce::StringArray k { "choice.wave.saw", "choice.wave.square", "choice.wave.pulse", "choice.wave.brass" };
        return k;
    }

    static pb::Layout createLayout()
    {
        pb::Layout l;
        l.add (pb::choiceParam ("carrier", "param.carrier", { "choice.carrier.synth", "choice.carrier.sidechain" }, 0));
        l.add (pb::choiceParam ("wave", "param.wave", waveKeys(), 3));
        l.add (pb::choiceParam ("voices", "param.voices", { "choice.voices.mono", "choice.voices.poly" }, 0));
        l.add (pb::floatParam ("octave", "param.octave", -2.0f, 2.0f, 0.0f, {}, 0.0f, 0));
        l.add (pb::floatParam ("glide", "param.glide", 0.0f, 500.0f, 40.0f, "ms", 80.0f, 0));
        l.add (pb::percentParam ("resonance", "param.resonance", 0.6f));
        l.add (pb::percentParam ("vowel", "param.vowel", 0.35f));
        l.add (pb::percentParam ("tube", "param.tube", 0.35f));
        l.add (pb::percentParam ("consonants", "param.consonants", 0.2f));
        l.add (pb::percentParam ("drive", "param.drive", 0.25f));
        l.add (pb::percentParam ("mix", "param.mix", 1.0f));
        l.add (pb::dbParam ("output", "param.output", -24.0f, 12.0f, 0.0f));
        return l;
    }

    juce::StringArray getEditorParameters() const override { return { "mix" }; }
    juce::Colour getPluginColour() const override { return juce::Colour (0xffff8a2a); }
    juce::AudioProcessorEditor* createEditor() override;

    std::vector<pb::Preset> getFactoryPresets() const override
    {
        return {
            { "cat.synth",  "preset.funkTalkBox", { { "wave", 3 }, { "voices", 0 }, { "glide", 70 }, { "drive", 35 }, { "tube", 40 }, { "resonance", 65 }, { "vowel", 45 } } },
            { "cat.synth",  "preset.eighties",    { { "wave", 1 }, { "voices", 1 }, { "glide", 0 }, { "drive", 15 }, { "tube", 25 }, { "resonance", 55 }, { "vowel", 30 } } },
            { "cat.synth",  "preset.smoothRnb",   { { "wave", 0 }, { "voices", 0 }, { "glide", 140 }, { "drive", 8 }, { "tube", 30 }, { "resonance", 50 }, { "vowel", 25 }, { "consonants", 30 } } },
            { "cat.synth",  "preset.bassMouth",   { { "wave", 2 }, { "voices", 0 }, { "octave", -1 }, { "glide", 50 }, { "drive", 55 }, { "tube", 50 }, { "resonance", 70 }, { "vowel", 50 } } },
            { "cat.guitar", "preset.guitarTalkBox", { { "carrier", 1 }, { "drive", 50 }, { "tube", 55 }, { "resonance", 70 }, { "vowel", 40 }, { "consonants", 30 } } },
            { "cat.guitar", "preset.keysTalkBox", { { "carrier", 1 }, { "drive", 10 }, { "tube", 30 }, { "resonance", 60 }, { "vowel", 30 } } },
        };
    }

    void prepareDsp (double newSampleRate, int maxBlockSize, int numChannels) override
    {
        dsp.prepare (newSampleRate, maxBlockSize, numChannels);
    }
    void resetDsp() override { dsp.reset(); }

    void processDsp (juce::AudioBuffer<float>& buffer) override
    {
        noteSidechain();
        dsp.process (buffer, sidechain, midiIn, settings());
    }

    TalkBoxDsp::Settings settings() const
    {
        static const fhvox::Wave waves[] { fhvox::Wave::saw, fhvox::Wave::square, fhvox::Wave::pulse, fhvox::Wave::brass };
        TalkBoxDsp::Settings s;
        s.carrier = juce::roundToInt (param ("carrier")) == 1 ? TalkBoxDsp::Carrier::sidechain : TalkBoxDsp::Carrier::synth;
        s.synth.wave = waves[juce::jlimit (0, 3, juce::roundToInt (param ("wave")))];
        s.synth.mono = juce::roundToInt (param ("voices")) == 0;
        s.synth.octave = juce::roundToInt (param ("octave"));
        s.synth.glideMs = param ("glide");
        s.resonance = param ("resonance");
        s.vowel = param ("vowel");
        s.tube = param ("tube");
        s.consonants = param ("consonants");
        s.drive = param ("drive");
        s.mix = param ("mix");
        s.outputDb = param ("output");
        return s;
    }

    const TalkBoxDsp& getDsp() const noexcept { return dsp; }

private:
    TalkBoxDsp dsp;
};
