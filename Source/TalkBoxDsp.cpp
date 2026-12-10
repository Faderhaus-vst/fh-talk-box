#include "TalkBoxDsp.h"

using namespace juce;

namespace
{
    constexpr float preEmphasis = 0.9f;
    float coefFor (double ms, double sr) { return (float) std::exp (-1.0 / jmax (1.0, ms * 0.001 * sr)); }
}

//==============================================================================
bool TalkBoxDsp::analyse (const float* x, int n, int p, double lagBwHz, double sampleRate,
                          double* aOut, double* kOut, double& errOut)
{
    std::array<double, maxOrder + 1> r {};
    for (int lag = 0; lag <= p; ++lag)
    {
        double acc = 0.0;
        for (int i = lag; i < n; ++i)
            acc += (double) x[i] * (double) x[i - lag];
        // Lag-Fenster (Gauß): verbreitert die Formanten, macht die Analyse robust gegen Grundton-Spitzen
        const double w = 2.0 * MathConstants<double>::pi * lagBwHz * lag / sampleRate;
        r[(size_t) lag] = acc * std::exp (-0.5 * w * w);
    }
    if (r[0] < 1.0e-10)
        return false;
    r[0] *= 1.0001;   // weißes Rauschen -40 dB: numerisch stabil

    std::array<double, maxOrder + 1> a {}, tmp {};
    a[0] = 1.0;
    double err = r[0];
    for (int m = 1; m <= p; ++m)
    {
        double acc = r[(size_t) m];
        for (int i = 1; i < m; ++i)
            acc += a[(size_t) i] * r[(size_t) (m - i)];
        double k = -acc / err;
        k = jlimit (-0.9995, 0.9995, k);
        tmp = a;
        for (int i = 1; i < m; ++i)
            a[(size_t) i] = tmp[(size_t) i] + k * tmp[(size_t) (m - i)];
        a[(size_t) m] = k;
        kOut[m] = k;
        err *= (1.0 - k * k);
    }
    for (int i = 0; i <= p; ++i)
        aOut[i] = a[(size_t) i];
    errOut = jmax (err, 0.0);
    return true;
}

float TalkBoxDsp::envelopeDb (const Shape& s, double hz, double sampleRate)
{
    const double w = 2.0 * MathConstants<double>::pi * hz / sampleRate;
    double re = 1.0, im = 0.0;
    for (int i = 1; i <= s.order; ++i)
    {
        re += s.a[(size_t) i] * std::cos (w * i);
        im -= s.a[(size_t) i] * std::sin (w * i);
    }
    const double mag = (double) s.gain / jmax (1.0e-9, std::sqrt (re * re + im * im));
    return (float) (20.0 * std::log10 (jmax (1.0e-9, mag)));
}

void TalkBoxDsp::stepUp (const double* k, double* a) const
{
    std::array<double, maxOrder + 1> tmp {};
    a[0] = 1.0;
    for (int i = 1; i <= order; ++i) a[i] = 0.0;
    for (int m = 1; m <= order; ++m)
    {
        for (int i = 0; i < m; ++i) tmp[(size_t) i] = a[i];
        for (int i = 1; i < m; ++i)
            a[i] = tmp[(size_t) i] + k[m] * tmp[(size_t) (m - i)];
        a[m] = k[m];
    }
}

//==============================================================================
void TalkBoxDsp::prepare (double sampleRate, int maxBlockSize, int)
{
    sr = sampleRate;
    order = jlimit (16, maxOrder, roundToInt (sr / 1500.0));
    hop = jmax (32, roundToInt (sr * 0.004));
    window = jmax (256, roundToInt (sr * 0.025));
    ring.assign ((size_t) window, 0.0f);
    frame.assign ((size_t) window, 0.0f);
    win.resize ((size_t) window);
    for (int i = 0; i < window; ++i)
        win[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / (float) (window - 1));

    tubeLen = jmax (4, roundToInt (sr * 0.0042));      // ~1,4 m Schlauch: Resonanzen im Abstand von ~240 Hz
    tubeLine.assign ((size_t) tubeLen + 2, 0.0f);

    carrierBuf.setSize (1, jmax (1, maxBlockSize), false, true, false);
    wetBuf.setSize (1, jmax (1, maxBlockSize), false, true, false);
    synth.prepare (sampleRate);
    mixSmooth.reset (sampleRate, 0.03);
    outSmooth.reset (sampleRate, 0.03);
    consHp1.set (Svf::Mode::highpass, 3500.0, 0.707, 0.0, sr);
    consHp2.set (Svf::Mode::highpass, 3500.0, 0.707, 0.0, sr);
    lastTube = -1.0f;
    reset();
}

void TalkBoxDsp::reset()
{
    std::fill (ring.begin(), ring.end(), 0.0f);
    ringPos = hopCount = 0;
    preMod = preCar = deEmph = carRms = 0.0f;
    kTarget.fill (0.0); kNow.fill (0.0); aNow.fill (0.0); aPostNum.fill (0.0); aPostDen.fill (0.0);
    aNow[0] = aPostNum[0] = aPostDen[0] = 1.0;
    gainTarget = gainNow = 0.0;
    subCount = 0;
    latB.fill (0.0); postX.fill (0.0); postY.fill (0.0);
    std::fill (tubeLine.begin(), tubeLine.end(), 0.0f);
    tubePos = 0;
    tubeLp = tubeHi = 0.0f;
    tubeTone.reset(); consHp1.reset(); consHp2.reset();
    synth.reset();
    firstBlock = true;
    const SpinLock::ScopedLockType sl (shapeLock);
    shape = {};
}

TalkBoxDsp::Shape TalkBoxDsp::getShape() const
{
    const SpinLock::ScopedLockType sl (shapeLock);
    return shape;
}

void TalkBoxDsp::runAnalysis (const Settings& s)
{
    // letzte "window" Samples aus dem Ring, gefenstert
    double winEnergy = 0.0;
    for (int i = 0; i < window; ++i)
    {
        const float w = win[(size_t) i];
        frame[(size_t) i] = ring[(size_t) ((ringPos + i) % window)] * w;
        winEnergy += (double) w * w;
    }

    const double res = jlimit (0.0, 1.0, (double) s.resonance);
    const double bw = 15.0 + 260.0 * std::pow (1.0 - res, 1.5);
    std::array<double, maxOrder + 1> a {}, k {};
    double err = 0.0;
    if (analyse (frame.data(), window, order, bw, sr, a.data(), k.data(), err))
    {
        kTarget = k;
        gainTarget = std::sqrt (err / jmax (1.0, winEnergy));
    }
    else
        gainTarget = 0.0;

    // Anzeige: ohne Sperre warten (Audio-Thread)
    const SpinLock::ScopedTryLockType sl (shapeLock);
    if (sl.isLocked())
    {
        shape.order = order;
        shape.gain = (float) gainTarget;
        for (int i = 0; i <= order; ++i)
            shape.a[(size_t) i] = (float) a[(size_t) i];
    }
}

void TalkBoxDsp::process (AudioBuffer<float>& io, const AudioBuffer<float>* sidechain, const MidiBuffer* midi, const Settings& s)
{
    const int n = io.getNumSamples();
    const int chans = jmin (2, io.getNumChannels());
    if (n == 0 || chans == 0)
        return;
    if (carrierBuf.getNumSamples() < n)
    {
        carrierBuf.setSize (1, n, false, true, true);
        wetBuf.setSize (1, n, false, true, true);
    }

    //--- Träger -------------------------------------------------------------------------------
    auto* car = carrierBuf.getWritePointer (0);
    synth.process (car, n, midi, s.synth);
    if (s.carrier == Carrier::sidechain)
    {
        FloatVectorOperations::clear (car, n);
        if (sidechain != nullptr && sidechain->getNumChannels() > 0 && sidechain->getNumSamples() >= n)
        {
            const int sc = jmin (2, sidechain->getNumChannels());
            for (int c = 0; c < sc; ++c)
                FloatVectorOperations::addWithMultiply (car, sidechain->getReadPointer (c), 1.0f / (float) sc, n);
        }
    }
    {
        std::array<uint32, 4> mask {};
        for (int note : synth.heldNotes())
            mask[(size_t) (note >> 5)] |= 1u << (note & 31);
        for (size_t w = 0; w < 4; ++w)
            heldMask[w].store (mask[w]);
    }

    //--- Einstellungen ------------------------------------------------------------------------
    const float tube = jlimit (0.0f, 1.0f, s.tube);
    if (tube != lastTube)
    {
        tubeTone.set (Svf::Mode::lowpass, 14000.0 * std::pow (0.25, (double) tube), 0.6 + 0.9 * tube, 0.0, sr);
        lastTube = tube;
    }
    const float tubeFb = -0.72f * tube;                       // geschlossenes Ende: ungerade Resonanzen
    const float driveGain = 1.0f + 14.0f * s.drive * s.drive;
    const float driveNorm = 1.0f / std::tanh (driveGain);
    const float rmsCoef = coefFor (15.0, sr);
    const double smooth = 1.0 - std::exp (-16.0 / (0.006 * sr));   // Mundbewegung: ~6 ms
    const double vowel = jlimit (0.0, 1.0, (double) s.vowel);
    const double gNum = 0.55, gDen = 0.55 + 0.37 * vowel;
    const float cons = jlimit (0.0f, 1.0f, s.consonants);

    if (firstBlock)
    {
        // erster Block nach prepare/reset: ohne Rampe auf die Einstellung (Mix 0 bleibt von Anfang an bitgenau trocken)
        mixSmooth.setCurrentAndTargetValue (jlimit (0.0f, 1.0f, s.mix));
        outSmooth.setCurrentAndTargetValue (Decibels::decibelsToGain (s.outputDb));
        firstBlock = false;
    }
    mixSmooth.setTargetValue (jlimit (0.0f, 1.0f, s.mix));
    outSmooth.setTargetValue (Decibels::decibelsToGain (s.outputDb));

    auto* wet = wetBuf.getWritePointer (0);
    const auto* inL = io.getReadPointer (0);
    const auto* inR = io.getReadPointer (chans > 1 ? 1 : 0);

    float vPeak = 0.0f, cPeak = 0.0f, oPeak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float mod = 0.5f * (inL[i] + inR[i]);
        vPeak = jmax (vPeak, std::abs (mod));

        // Analyse: vorverzerrte Stimme in den Ring, alle "hop" Samples eine neue Mundform
        ring[(size_t) ringPos] = mod - preEmphasis * preMod;
        preMod = mod;
        ringPos = (ringPos + 1) % window;
        if (++hopCount >= hop)
        {
            hopCount = 0;
            runAnalysis (s);
        }

        // Mundform gleitet zur Analyse (alle 16 Samples), Nachfilter aus der aktuellen Form
        if (subCount-- <= 0)
        {
            subCount = 15;
            for (int m = 1; m <= order; ++m)
                kNow[(size_t) m] += (kTarget[(size_t) m] - kNow[(size_t) m]) * smooth;
            gainNow += (gainTarget - gainNow) * smooth;
            if (vowel > 0.0)
            {
                stepUp (kNow.data(), aNow.data());
                double pn = 1.0, pd = 1.0;
                for (int m = 1; m <= order; ++m)
                {
                    pn *= gNum; pd *= gDen;
                    aPostNum[(size_t) m] = aNow[(size_t) m] * pn;
                    aPostDen[(size_t) m] = aNow[(size_t) m] * pd;
                }
            }
        }

        //--- Träger: Treiber (Verzerrung) -> Schlauch -> Mund -------------------------------
        float c = car[i];
        cPeak = jmax (cPeak, std::abs (c));
        if (s.drive > 0.0f)
            c = std::tanh (c * driveGain) * driveNorm * 0.5f + c * 0.5f * (1.0f - s.drive);

        if (tube > 0.0f)
        {
            int rd = tubePos - tubeLen;
            if (rd < 0) rd += (int) tubeLine.size();
            tubeLp += (tubeLine[(size_t) rd] - tubeLp) * 0.45f;          // Dämpfung im Schlauch
            const float t = c + tubeFb * tubeLp;
            tubeLine[(size_t) tubePos] = t;
            tubePos = (tubePos + 1) % (int) tubeLine.size();
            c = tubeTone.process (c + (t - c) * tube);
        }

        // vorverzerren und auf Leistung 1 bringen (der Mund bestimmt das Spektrum, nicht der Träger)
        const float p = c - preEmphasis * preCar;
        preCar = c;
        carRms = rmsCoef * carRms + (1.0f - rmsCoef) * p * p;
        const double e = (double) p / jmax (1.0e-3, std::sqrt ((double) carRms)) * gainNow;

        // Lattice-Allpol (stabil bei |k| < 1, auch während die Form gleitet)
        double f = e;
        for (int m = order; m >= 1; --m)
        {
            f -= kNow[(size_t) m] * latB[(size_t) m - 1];
            latB[(size_t) m] = latB[(size_t) m - 1] + kNow[(size_t) m] * f;
        }
        latB[0] = f;
        double y = f;

        // Vokal-Betonung: Nachfilter A(z/0,55) / A(z/g), hebt Formant-Spitzen gegen die Täler
        if (vowel > 0.0)
        {
            double num = y, den = 0.0;
            for (int m = order; m >= 1; --m)
            {
                num += aPostNum[(size_t) m] * postX[(size_t) m - 1];
                den += aPostDen[(size_t) m] * postY[(size_t) m - 1];
                if (m > 1) { postX[(size_t) m - 1] = postX[(size_t) m - 2]; postY[(size_t) m - 1] = postY[(size_t) m - 2]; }
            }
            const double out = num - den;
            postX[0] = y;
            postY[0] = out;
            y = y + (out * (1.0 - 0.35 * vowel) - y) * vowel;
        }

        // Rück-Entzerrung (Gegenstück zur Vorverzerrung)
        deEmph = (float) y + preEmphasis * deEmph;
        if (! std::isfinite (deEmph)) { deEmph = 0.0f; latB.fill (0.0); postX.fill (0.0); postY.fill (0.0); }

        float w = deEmph;
        // Mikrofon hört die Konsonanten der Stimme mit
        if (cons > 0.0f)
            w += consHp2.process (consHp1.process (mod)) * cons;
        else
            consHp2.process (consHp1.process (mod));

        w *= outSmooth.getNextValue();
        wet[i] = w;
        oPeak = jmax (oPeak, std::abs (w));
    }

    voiceLevel.store (vPeak);
    carrierLevelShown.store (cPeak);
    outLevelShown.store (oPeak);

    for (int i = 0; i < n; ++i)
    {
        const float m = mixSmooth.getNextValue();
        for (int ch = 0; ch < chans; ++ch)
        {
            auto* d = io.getWritePointer (ch);
            d[i] = m <= 0.0f ? d[i] : (m >= 1.0f ? wet[i] : d[i] + (wet[i] - d[i]) * m);
        }
    }
}
