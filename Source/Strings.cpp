// FH Talk Box: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: PB Kit\I18N.md.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        // Parameter
        { "param.carrier",    "Carrier",     "Träger" },
        { "param.wave",       "Wave",        "Welle" },
        { "param.voices",     "Voices",      "Stimmen" },
        { "param.octave",     "Octave",      "Oktave" },
        { "param.glide",      "Glide",       "Glide" },
        { "param.resonance",  "Resonance",   "Resonanz" },
        { "param.vowel",      "Vowel",       "Vokal" },
        { "param.tube",       "Tube",        "Schlauch" },
        { "param.consonants", "Consonants",  "Konsonanten" },
        { "param.drive",      "Drive",       "Drive" },
        { "param.mix",        "Mix",         "Mix" },
        { "param.output",     "Output",      "Ausgang" },

        // Auswahl
        { "choice.carrier.synth",     "Synth",     "Synth" },
        { "choice.carrier.sidechain", "Sidechain", "Sidechain" },
        { "choice.wave.saw",          "Saw",       "Säge" },
        { "choice.wave.square",       "Square",    "Rechteck" },
        { "choice.wave.pulse",        "Pulse",     "Puls" },
        { "choice.wave.brass",        "Brass",     "Brass" },
        { "choice.voices.mono",       "Mono",      "Mono" },
        { "choice.voices.poly",       "Poly",      "Poly" },

        // Oberfläche (Handoff Voice FX)
        { "ui.rig",         "Talk box",               "Talkbox" },
        { "ui.source",      "Source",                 "Quelle" },
        { "ui.carrier",     "Carrier",                "Träger" },
        { "ui.mouth",       "Mouth",                  "Mund" },
        { "ui.output",      "Output",                 "Ausgang" },
        { "ui.mouthShape",  "Mouth shape",            "Mundform" },
        { "ui.vowel",       "Vowel",                  "Vokal" },
        { "ui.sing",        "Sing or talk into the mic", "Sing oder sprich ins Mikro" },
        { "ui.hint",        "Sing vowels – the mouth follows your voice", "Vokale singen – der Mund folgt deiner Stimme" },
        { "ui.eMidiTitle",  "Play MIDI notes or chords", "MIDI-Noten oder Akkorde spielen" },
        { "ui.eMidiSub",    "MIDI Out channel in the Channel Rack → port of the plugin wrapper",
                            "MIDI-Out-Kanal im Channel Rack → Port des Plugin-Wrappers" },
        { "ui.eScTitle",    "No sidechain signal", "Kein Sidechain-Signal" },
        { "ui.eScSub",      "Route an instrument to the sidechain input, then pick it as input 2",
                            "Instrument auf den Sidechain-Eingang routen, dann als Eingang 2 wählen" },
        { "route.voice",    "Voice",                  "Stimme" },
        { "route.midi",     "MIDI",                   "MIDI" },
        { "route.sc",       "Sidechain",              "Sidechain" },
        { "inout",          "In · Out",               "Ein · Aus" },

        // Presets
        { "cat.synth",             "Synth",          "Synth" },
        { "cat.guitar",            "Guitar & keys",  "Gitarre & Keys" },
        { "preset.funkTalkBox",    "Funk Talk Box",  "Funk-Talkbox" },
        { "preset.eighties",       "80s Poly",       "80er Poly" },
        { "preset.smoothRnb",      "Smooth R&B",     "Smooth R&B" },
        { "preset.bassMouth",      "Bass Mouth",     "Bass-Mund" },
        { "preset.guitarTalkBox",  "Guitar Talk Box", "Gitarren-Talkbox" },
        { "preset.keysTalkBox",    "Keys Talk Box",  "Keys-Talkbox" },
    };
    return table;
}
