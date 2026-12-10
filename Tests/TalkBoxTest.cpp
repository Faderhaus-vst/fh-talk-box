// Messprogramm für FH Talk Box - prüft die DSP-Klasse direkt (ohne Host).
#include "TalkBoxDsp.h"
#include "PbTest.h"

using namespace juce;

namespace
{
    constexpr double sr = 48000.0;
    constexpr int block = 512;

    void run (TalkBoxDsp& dsp, pbtest::Buffer& io, const pbtest::Buffer* sc, const MidiBuffer& midi, const TalkBoxDsp::Settings& s)
    {
        const int n = io.getNumSamples();
        for (int start = 0; start < n; start += block)
        {
            const int len = jmin (block, n - start);
            AudioBuffer<float> view (io.getArrayOfWritePointers(), io.getNumChannels(), start, len);
            AudioBuffer<float> scView;
            if (sc != nullptr)
                scView.setDataToReferTo (const_cast<float**> (sc->getArrayOfReadPointers()), sc->getNumChannels(), start, len);
            MidiBuffer empty;
            dsp.process (view, sc != nullptr ? &scView : nullptr, start == 0 ? &midi : &empty, s);
        }
    }

    MidiBuffer notes (std::initializer_list<int> list)
    {
        MidiBuffer m;
        for (int n : list)
            m.addEvent (MidiMessage::noteOn (1, n, 0.8f), 0);
        return m;
    }

    float hz (int note) { return (float) (440.0 * std::pow (2.0, (note - 69) / 12.0)); }

    /** Künstlicher Vokal: Pulsfolge 120 Hz durch drei Formant-Resonatoren. */
    pbtest::Buffer vowel (float f1, float f2, float f3, double seconds)
    {
        auto b = pbtest::silence (seconds, sr);
        Svf r1, r2, r3;
        r1.set (Svf::Mode::bandpass, f1, 8.0, 0.0, sr);
        r2.set (Svf::Mode::bandpass, f2, 10.0, 0.0, sr);
        r3.set (Svf::Mode::bandpass, f3, 12.0, 0.0, sr);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float p = (i % 400 == 0) ? 1.0f : 0.0f;
            const float y = 0.8f * (r1.process (p) + 0.7f * r2.process (p) + 0.3f * r3.process (p));
            b.setSample (0, i, y);
            b.setSample (1, i, y);
        }
        return b;
    }

    float bandEnergy (const pbtest::Buffer& b, float lo, float hi, int start)
    {
        float e = 0.0f;
        for (float f = lo; f <= hi; f *= 1.03f)
            e += std::pow (pbtest::magnitudeAt (b, f, sr, 0, start), 2.0f);
        return e;
    }
}

int main()
{
    pbtest::Report r ("FH Talk Box");

    //--- 1. keine NaN/Inf -----------------------------------------------------------------------
    {
        bool finite = true;
        for (float res : { 0.0f, 1.0f })
            for (float vow : { 0.0f, 1.0f })
                for (float tube : { 0.0f, 1.0f })
                    for (int wave = 0; wave < 6; ++wave)
                    {
                        TalkBoxDsp dsp;
                        dsp.prepare (sr, block, 2);
                        TalkBoxDsp::Settings s;
                        s.resonance = res; s.vowel = vow; s.tube = tube; s.drive = 1.0f; s.consonants = 1.0f;
                        s.synth.wave = (fhvox::Wave) wave;
                        s.synth.mono = (wave & 1) != 0;
                        s.synth.glideMs = 300.0f;
                        s.outputDb = 12.0f;
                        auto x = pbtest::noise (0.3, sr, 1.0f, 2, wave + 1);
                        run (dsp, x, nullptr, notes ({ 24, 60, 64, 67, 120 }), s);
                        auto v = vowel (300.0f, 2300.0f, 3000.0f, 0.3);
                        run (dsp, v, nullptr, {}, s);
                        finite = finite && pbtest::allFinite (x) && pbtest::allFinite (v);
                    }
        // auch bei 44,1 und 96 kHz
        for (double rate : { 44100.0, 96000.0 })
        {
            TalkBoxDsp dsp;
            dsp.prepare (rate, block, 2);
            TalkBoxDsp::Settings s;
            auto x = pbtest::noise (0.3, rate, 0.8f);
            run (dsp, x, nullptr, notes ({ 48 }), s);
            finite = finite && pbtest::allFinite (x);
        }
        r.check (finite, "keine NaN/Inf: 48 Einstellungen (Resonanz, Vokal, Schlauch, alle Wellen, Drive 100 %), 44,1/96 kHz");
    }

    //--- 2. Stille ------------------------------------------------------------------------------
    {
        TalkBoxDsp dsp;
        dsp.prepare (sr, block, 2);
        TalkBoxDsp::Settings s;
        auto x = pbtest::silence (0.5, sr);
        run (dsp, x, nullptr, notes ({ 48 }), s);
        r.check (pbtest::peak (x) < 1.0e-4f, "Stimme still + Note gehalten: Ausgang still (" + pbtest::fmt (pbtest::peakDb (x), 1) + " dB)");
    }

    //--- 3. LPC findet die Formanten ---------------------------------------------------------
    {
        auto a = vowel (730.0f, 1100.0f, 2500.0f, 0.2);
        std::vector<float> frame (1200);
        float pre = 0.0f;
        for (int i = 0; i < 1200; ++i)
        {
            const float x = a.getSample (0, 4000 + i);
            frame[(size_t) i] = (x - 0.9f * pre) * (0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / 1199.0f));
            pre = x;
        }
        std::array<double, TalkBoxDsp::maxOrder + 1> coef {}, k {};
        double err = 0.0;
        const bool ok = TalkBoxDsp::analyse (frame.data(), 1200, 32, 40.0, sr, coef.data(), k.data(), err);
        TalkBoxDsp::Shape sh;
        sh.order = 32;
        sh.gain = 1.0f;
        for (int i = 0; i <= 32; ++i) sh.a[(size_t) i] = (float) coef[(size_t) i];
        const float at730 = TalkBoxDsp::envelopeDb (sh, 730.0, sr), at400 = TalkBoxDsp::envelopeDb (sh, 400.0, sr);
        const float at1800 = TalkBoxDsp::envelopeDb (sh, 1800.0, sr);
        bool stable = true;
        for (int i = 1; i <= 32; ++i) stable = stable && std::abs (k[(size_t) i]) < 1.0;
        r.check (ok && stable, "Analyse stabil (alle |k| < 1)");
        r.check (at730 > at400 + 6.0f && at730 > at1800 + 6.0f, "Hüllkurve hat F1 bei 730 Hz (+" + pbtest::fmt (at730 - at400, 1)
                                                                     + " dB gegen 400 Hz, +" + pbtest::fmt (at730 - at1800, 1) + " dB gegen 1,8 kHz)");
    }

    //--- 4. Der Träger bekommt die Formanten der Stimme -------------------------------------
    {
        TalkBoxDsp::Settings s;
        s.tube = 0.0f; s.drive = 0.0f; s.consonants = 0.0f; s.vowel = 0.3f;
        s.synth.wave = fhvox::Wave::saw;
        TalkBoxDsp dA, dI;
        dA.prepare (sr, block, 2);
        dI.prepare (sr, block, 2);
        auto a = vowel (750.0f, 1150.0f, 2500.0f, 1.0);
        const float inRmsDb = pbtest::rmsDb (a, (int) (0.3 * sr));
        auto i = vowel (290.0f, 2300.0f, 3000.0f, 1.0);
        run (dA, a, nullptr, notes ({ 43 }), s);   // G2, 98 Hz
        run (dI, i, nullptr, notes ({ 43 }), s);
        const int start = (int) (0.3 * sr);
        const float ratioA = bandEnergy (a, 600.0f, 900.0f, start) / (bandEnergy (a, 2000.0f, 2600.0f, start) + 1.0e-12f);
        const float ratioI = bandEnergy (i, 600.0f, 900.0f, start) / (bandEnergy (i, 2000.0f, 2600.0f, start) + 1.0e-12f);
        r.check (ratioA > 8.0f * ratioI, "Vokal A gegen I: Verhältnis 700 Hz / 2,3 kHz um " + pbtest::fmt (pbtest::toDb (std::sqrt (ratioA / ratioI)) * 2.0f, 1) + " dB anders");
        // Ausgang ist harmonisch zum Träger (G2), nicht zur Stimme (120 Hz)
        const float onNote = pbtest::magnitudeAt (a, hz (43) * 7.0f, sr, 0, start);   // 7. Harmonische ~686 Hz (im F1)
        const float onVoice = pbtest::magnitudeAt (a, 720.0, sr, 0, start);            // 6. Harmonische der Stimme
        r.check (onNote > onVoice * 3.0f, "Tonhöhe kommt vom Träger (G2-Obertöne), nicht von der Stimme");
        const float outRmsDb = pbtest::rmsDb (a, start);
        r.check (std::abs (outRmsDb - inRmsDb) < 9.0f, "Pegel etwa wie die Stimme (Stimme " + pbtest::fmt (inRmsDb, 1) + " dB, Ausgang " + pbtest::fmt (outRmsDb, 1) + " dB RMS)");
    }

    //--- 5. MIDI-Akkord (poly) ergibt die erwarteten Tonhöhen ---------------------------------
    {
        TalkBoxDsp dsp;
        dsp.prepare (sr, block, 2);
        TalkBoxDsp::Settings s;
        s.synth.mono = false;
        s.synth.wave = fhvox::Wave::saw;
        s.tube = 0.0f; s.consonants = 0.0f; s.resonance = 0.0f; s.vowel = 0.0f;
        auto x = pbtest::noise (1.5, sr, 0.3f);
        run (dsp, x, nullptr, notes ({ 60, 64, 67 }), s);
        const int start = (int) (0.5 * sr);
        float onMin = 1.0e9f, offMax = 0.0f;
        for (int n : { 60, 64, 67 }) onMin = jmin (onMin, pbtest::magnitudeAt (x, hz (n), sr, 0, start));
        for (int n : { 61, 62, 63, 65, 66, 68, 69 }) offMax = jmax (offMax, pbtest::magnitudeAt (x, hz (n), sr, 0, start));
        r.check (onMin > offMax * 6.0f, "Poly: C-Dur-Akkord (60/64/67) " + pbtest::fmt (pbtest::toDb (onMin), 1) + " dB, Nachbarn höchstens "
                                           + pbtest::fmt (pbtest::toDb (offMax), 1) + " dB");

        // Mono: nur die letzte Note klingt
        TalkBoxDsp mono;
        mono.prepare (sr, block, 2);
        s.synth.mono = true;
        auto y = pbtest::noise (1.5, sr, 0.3f);
        run (mono, y, nullptr, notes ({ 60, 67 }), s);
        r.check (pbtest::magnitudeAt (y, hz (67), sr, 0, start) > 6.0f * pbtest::magnitudeAt (y, hz (60), sr, 0, start),
                 "Mono: letzte Note (G4) klingt, C4 nicht");
    }

    //--- 6. Glide ------------------------------------------------------------------------------
    {
        fhvox::VoiceSynth synth;
        synth.prepare (sr);
        fhvox::SynthSettings s;
        s.mono = true;
        s.glideMs = 100.0f;
        s.wave = fhvox::Wave::saw;
        std::vector<float> out ((size_t) (sr * 0.6));
        MidiBuffer m;
        m.addEvent (MidiMessage::noteOn (1, 48, 0.8f), 0);
        m.addEvent (MidiMessage::noteOn (1, 60, 0.8f), (int) (0.2 * sr));
        synth.process (out.data(), (int) out.size(), &m, s);
        // Periode zählen: Nulldurchgänge nach unten (Sägezahn springt einmal je Periode)
        auto freqAt = [&] (double t0, double t1)
        {
            int jumps = 0;
            // Sägezahn steigt: genau ein Nulldurchgang nach oben je Periode
            for (int i = (int) (t0 * sr) + 1; i < (int) (t1 * sr); ++i)
                if (out[(size_t) i - 1] < 0.0f && out[(size_t) i] >= 0.0f) ++jumps;
            return (float) jumps / (float) (t1 - t0);
        };
        const float early = freqAt (0.21, 0.24), late = freqAt (0.45, 0.6);
        r.check (early > hz (48) * 1.05f && early < hz (60) * 0.95f, "Glide: kurz nach dem Notenwechsel zwischen C3 und C4 (" + pbtest::fmt (early, 0) + " Hz)");
        r.check (std::abs (late - hz (60)) < 8.0f, "Glide: nach 250 ms bei C4 (" + pbtest::fmt (late, 0) + " Hz)");
    }

    //--- 7. Sidechain als Träger ------------------------------------------------------------
    {
        TalkBoxDsp dsp;
        dsp.prepare (sr, block, 2);
        TalkBoxDsp::Settings s;
        s.carrier = TalkBoxDsp::Carrier::sidechain;
        s.tube = 0.0f; s.consonants = 0.0f; s.drive = 0.0f; s.resonance = 0.0f; s.vowel = 0.0f;
        auto sc = pbtest::sine (440.0, 1.0, sr, 0.5f);
        auto x = pbtest::noise (1.0, sr, 0.3f);
        run (dsp, x, &sc, notes ({ 72 }), s);
        const int start = (int) (0.4 * sr);
        r.check (pbtest::magnitudeAt (x, 440.0, sr, 0, start) > 10.0f * pbtest::magnitudeAt (x, hz (72), sr, 0, start),
                 "Sidechain-Sinus 440 Hz kommt durch, Synth-Note C5 nicht");

        TalkBoxDsp quiet;
        quiet.prepare (sr, block, 2);
        auto silentSc = pbtest::silence (1.0, sr);
        auto y = pbtest::noise (1.0, sr, 0.3f);
        run (quiet, y, &silentSc, {}, s);
        r.check (pbtest::peak (y, start) < 1.0e-3f, "Sidechain still: Ausgang still (" + pbtest::fmt (pbtest::peakDb (y, start), 1) + " dB)");
    }

    //--- 8. Dry/Wet ------------------------------------------------------------------------------
    {
        TalkBoxDsp dsp;
        dsp.prepare (sr, block, 2);
        TalkBoxDsp::Settings s;
        s.mix = 0.0f;
        auto x = pbtest::noise (0.5, sr, 0.5f);
        const auto ref = x;
        run (dsp, x, nullptr, notes ({ 48 }), s);
        float diff = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < x.getNumSamples(); ++i)
                diff = jmax (diff, std::abs (x.getSample (ch, i) - ref.getSample (ch, i)));
        r.check (diff == 0.0f, "Mix 0: Ausgang = Eingang (Nulltest, Abweichung " + pbtest::fmt (diff, 9) + ")");

        TalkBoxDsp wetDsp, halfDsp;
        wetDsp.prepare (sr, block, 2);
        halfDsp.prepare (sr, block, 2);
        auto wet = pbtest::noise (0.5, sr, 0.5f);
        auto half = wet;
        const auto dry = wet;
        s.mix = 1.0f;
        run (wetDsp, wet, nullptr, notes ({ 48 }), s);
        s.mix = 0.5f;
        run (halfDsp, half, nullptr, notes ({ 48 }), s);
        float err = 0.0f;
        for (int i = 4800; i < half.getNumSamples(); ++i)
            err = jmax (err, std::abs (half.getSample (0, i) - 0.5f * (dry.getSample (0, i) + wet.getSample (0, i))));
        r.check (err < 1.0e-5f, "Mix 50 %: Mitte zwischen trocken und nass (Abweichung " + pbtest::fmt (err, 7) + ")");
    }

    return r.finish();
}
