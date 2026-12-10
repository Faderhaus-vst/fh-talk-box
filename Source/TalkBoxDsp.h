#pragma once

// FH Talk Box: der Träger (Synth über MIDI oder Gitarre/Keys am Sidechain) geht durch einen Lautsprecher, einen
// Schlauch und "den Mund" der Stimme. Der Mund ist ein Allpol-Filter aus der LPC-Analyse der Stimme
// (Formant-Tracking alle ~4 ms, Lattice-Synthese mit geglätteten Reflexionskoeffizienten, immer stabil).
// Anders als der Vocoder (Filterbank) bildet das die Resonanzen des Vokaltrakts als Ganzes nach - der typische,
// "nasse" Talkbox-Klang. Ohne JUCE-Processor - das Messprogramm prüft die Klasse direkt.

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>
#include "VoiceSynth.h"
#include "Svf.h"

class TalkBoxDsp
{
public:
    static constexpr int maxOrder = 40;

    enum class Carrier { synth = 0, sidechain };

    struct Settings
    {
        Carrier carrier = Carrier::synth;
        fhvox::SynthSettings synth;
        float resonance = 0.6f;      // Mund: Schärfe der Formanten (0 weich .. 1 scharf)
        float vowel = 0.3f;          // Vokal-Betonung: Formant-Spitzen gegenüber den Tälern (0..1)
        float tube = 0.35f;          // Schlauch: Resonanzen + Höhenverlust (0..1)
        float drive = 0.25f;         // Treiber-Verzerrung vor dem Schlauch (0..1)
        float consonants = 0.2f;     // Mikrofon-Übersprechen: S/T/K der Stimme (0..1)
        float mix = 1.0f;            // 0 = trocken (bitgenau)
        float outputDb = 0.0f;
    };

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    void process (juce::AudioBuffer<float>& io, const juce::AudioBuffer<float>* sidechain,
                  const juce::MidiBuffer* midi, const Settings&);

    int getOrder() const noexcept { return order; }

    //--- Anzeige ------------------------------------------------------------------------------
    /** Mundform (Allpol-Koeffizienten a1..aP der aktuellen Analyse, mit Bandbreite der Resonanz) und Pegel. */
    struct Shape
    {
        std::array<float, maxOrder + 1> a {};
        int order = 0;
        float gain = 0.0f;
    };
    /** Kopie der letzten Analyse (Editor). */
    Shape getShape() const;
    float getVoiceLevel() const noexcept     { return voiceLevel.load(); }
    float getCarrierLevel() const noexcept   { return carrierLevelShown.load(); }
    float getOutputLevel() const noexcept    { return outLevelShown.load(); }
    bool isNoteHeld (int note) const noexcept
    {
        note = juce::jlimit (0, 127, note);
        return (heldMask[(size_t) (note >> 5)].load() >> (note & 31)) & 1u;
    }

    /** Hüllkurve |1/A| in dB bei hz für eine Mundform (Anzeige und Messprogramm). */
    static float envelopeDb (const Shape&, double hz, double sampleRate);

    /** Analyse eines Signalabschnitts (Messprogramm): Autokorrelation mit Lag-Fenster, Levinson-Durbin. */
    static bool analyse (const float* x, int n, int order, double lagBwHz, double sampleRate,
                         double* aOut, double* kOut, double& errOut);

private:
    void runAnalysis (const Settings&);
    void stepUp (const double* k, double* a) const;

    double sr = 48000.0;
    int order = 32, hop = 192, window = 1200;

    // Analyse
    std::vector<float> ring, frame, win;
    int ringPos = 0, hopCount = 0;
    float preMod = 0.0f;
    std::array<double, maxOrder + 1> kTarget {}, kNow {}, aNow {}, aPostNum {}, aPostDen {};
    double gainTarget = 0.0, gainNow = 0.0;
    int subCount = 0;

    // Synthese
    std::array<double, maxOrder + 1> latB {};     // b_0..b_{P-1} vom letzten Sample
    std::array<double, maxOrder + 1> postX {}, postY {};
    float preCar = 0.0f, deEmph = 0.0f, carRms = 0.0f;

    // Schlauch: Kammfilter mit Dämpfung
    std::vector<float> tubeLine;
    int tubePos = 0, tubeLen = 1;
    float tubeLp = 0.0f, tubeHi = 0.0f;
    Svf tubeTone;

    Svf consHp1, consHp2;
    juce::AudioBuffer<float> carrierBuf, wetBuf;
    fhvox::VoiceSynth synth;
    juce::SmoothedValue<float> mixSmooth { 1.0f }, outSmooth { 1.0f };
    bool firstBlock = true;
    float lastTube = -1.0f;

    // Anzeige
    mutable juce::SpinLock shapeLock;
    Shape shape;
    std::atomic<float> voiceLevel { 0.0f }, carrierLevelShown { 0.0f }, outLevelShown { 0.0f };
    std::array<std::atomic<juce::uint32>, 4> heldMask {};
};
