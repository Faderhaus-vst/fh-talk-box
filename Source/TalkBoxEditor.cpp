#include "TalkBoxEditor.h"

using namespace juce;
using namespace fx;

namespace
{
    void setPalette()
    {
        palette().a = { Colour (0xffFF8A2A), Colour (0xffC95A00), Colour (0xffAC4E00) };
        palette().b = { Colour (0xffF2C14E), Colour (0xffA57708), Colour (0xff8B640A) };
    }

    constexpr float SX = 16, SY = 60, SW = 928, SH = 262, FLOOR = 304;

    struct Vowel { const char* letter; float f1, f2; };
    constexpr Vowel vowels[] { { "A", 750.0f, 1200.0f }, { "E", 500.0f, 1900.0f }, { "I", 290.0f, 2300.0f },
                               { "O", 500.0f, 850.0f },  { "U", 320.0f, 800.0f } };

    /** Demo-Mundform „A“ für Vorschaubilder: Allpol-Filter direkt aus Polpaaren bei 760 / 1220 / 2650 Hz. */
    TalkBoxDsp::Shape demoShape()
    {
        const double sr = 48000.0;
        std::vector<double> poly { 1.0 };
        for (auto [f, bw] : { std::pair<double, double> { 760.0, 90.0 }, { 1220.0, 110.0 }, { 2650.0, 160.0 } })
        {
            const double r = std::exp (-MathConstants<double>::pi * bw / sr), th = MathConstants<double>::twoPi * f / sr;
            const double c[] { 1.0, -2.0 * r * std::cos (th), r * r };
            std::vector<double> out (poly.size() + 2, 0.0);
            for (size_t i = 0; i < poly.size(); ++i)
                for (size_t k = 0; k < 3; ++k)
                    out[i + k] += poly[i] * c[k];
            poly = out;
        }
        TalkBoxDsp::Shape s;
        s.order = (int) poly.size() - 1;
        for (int i = 0; i <= s.order; ++i) s.a[(size_t) i] = (float) poly[(size_t) i];
        s.gain = 0.01f;
        return s;
    }
}

//==============================================================================
class TalkBoxPage : public Page
{
public:
    explicit TalkBoxPage (TalkBoxProcessor& p) : proc (p), presets (p), bypass (p.params)
    {
        auto& st = p.params;
        demo = SystemStats::getEnvironmentVariable ("FH_SNAPSHOT", {}).isNotEmpty();
        if (demo) { p.presets().loadFactory (0); shape = demoShape(); }   // Vorschaubild: Funk Talk Box, Vokal A
        setPalette();

        source = add (std::make_unique<Pills> (st, "carrier", StringArray { "choice.carrier.synth", "choice.carrier.sidechain" }));
        voices = add (std::make_unique<Pills> (st, "voices", StringArray { "choice.voices.mono", "choice.voices.poly" }));
        wave = add (std::make_unique<Pills> (st, "wave", TalkBoxProcessor::waveKeys()));
        wave->size = 11.5f;
        octave = add (std::make_unique<Stepper> (st, "octave", "param.octave"));
        octave->format = [] (float v) { const auto s = sgn (v, 0); return s.isEmpty() ? String ("0") : s; };
        glide = add (std::make_unique<ArcSlider> (st, "glide", "param.glide", 84.0f));
        glide->format = [] (float v) { return ms (v); };
        auto* glideParam = st.getParameter ("glide");
        glide->toPos = [glideParam] (float n) { return std::sqrt (jlimit (0.0f, 1.0f, glideParam->convertFrom0to1 (n) / 500.0f)); };
        glide->fromPos = [glideParam] (float pos) { return glideParam->convertTo0to1 (500.0f * pos * pos); };
        glide->isActive = [this] { return roundToInt (proc.param ("voices")) == 0; };

        resonance = add (std::make_unique<Ring> (st, "resonance", "param.resonance"));
        resonance->format = [] (float v) { return pct (v * 100); };
        resonance->activity = [this] { return voiceLevel; };
        vowelK = add (std::make_unique<Knob> (st, "vowel", "param.vowel", 56.0f));
        tube = add (std::make_unique<Knob> (st, "tube", "param.tube", 56.0f));
        consonants = add (std::make_unique<Knob> (st, "consonants", "param.consonants", 56.0f));
        drive = add (std::make_unique<Knob> (st, "drive", "param.drive", 56.0f));
        mix = add (std::make_unique<Knob> (st, "mix", "param.mix", 56.0f));
        for (auto* k : { vowelK, tube, consonants, drive, mix })
            k->format = [] (float v) { return pct (v * 100); };
        output = add (std::make_unique<Knob> (st, "output", "param.output", 56.0f, true));
        output->format = [] (float v) { return db (v); };

        addAndMakeVisible (presets);
        addAndMakeVisible (bypass);

        const float GY = 346, KY = 462;
        source->place (16, GY + 32);
        voices->place (174, GY + 32);
        wave->place (16, GY + 82);
        octave->place (16, GY + 134);
        glide->place (190, GY + 128);
        resonance->place (356, KY);
        vowelK->place (458, KY);
        tube->place (548, KY);
        consonants->place (640, KY);
        drive->place (740, KY);
        mix->place (822, KY);
        output->place (904, KY);
    }

    void refresh() override
    {
        setPalette();
        const auto& d = proc.getDsp();
        inMeter.push (demo ? 0.4f : proc.getAndResetInputPeak());
        outMeter.push (demo ? 0.5f : proc.getAndResetOutputPeak());
        const float car = demo ? 0.5f : d.getCarrierLevel();
        carrierLevel = car > carrierLevel ? car : carrierLevel * 0.85f;
        const float voice = demo ? 0.6f : jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (d.getVoiceLevel(), -60.0f) + 60.0f) / 60.0f);
        voiceLevel = voice > voiceLevel ? voice : voiceLevel * 0.9f;
        if (! demo) shape = d.getShape();
        findFormants();
        // Schall im Schlauch: wandert mit dem Trägerpegel
        dashPhase += jlimit (0.0f, 1.0f, carrierLevel * 3.0f) * 1.5f;

        bool anyNote = demo;
        for (int note = 0; note < 128 && ! anyNote; ++note) anyNote = d.isNoteHeld (note);
        voiceHold.push (demo || inMeter.value > 0.0f);
        midiHold.push (anyNote);
        scHold.push (proc.hasSidechainSignal());
        const bool sc = roundToInt (proc.param ("carrier")) == 1;
        emptyMidi.push (! demo && ! sc && ! anyNote);
        emptySc.push (! demo && sc && ! proc.hasSidechainSignal());
        repaint();
    }

    void paint (Graphics& g) override
    {
        paintHeader (g, "Talk Box", bypass.bypassed() ? 0.0f : outMeter.value, {});
        paintStage (g);
        const float GY = 346;
        groupHead (g, 16, GY, 264, T ("ui.carrier"));
        fx::label (g, 16, GY + 24, T ("ui.source"));
        fx::label (g, 174, GY + 24, T ("param.voices"));
        fx::label (g, 16, GY + 74, T ("param.wave"));
        groupHead (g, 300, GY, 380, T ("ui.mouth"));
        groupHead (g, 700, GY, 244, T ("ui.output"));
        paintFooter (g, { { "voice", voiceHold.on() }, { "midi", midiHold.on() }, { "sc", scHold.on() } }, T ("ui.hint"),
                     inMeter.value, outMeter.value);
    }

    void paintOverChildren (Graphics& g) override
    {
        if (bypass.bypassed())
        {
            g.setColour (tok().bgBottom.withAlpha (0.6f));
            g.fillRect (0, 50, 960, 520);
        }
    }

private:
    template <typename C> C* add (std::unique_ptr<C> c) { addAndMakeVisible (*c); auto* raw = c.get(); owned.emplace_back (std::move (c)); return raw; }

    void findFormants()
    {
        f1 = f2 = 0.0f;
        vowelIndex = -1;
        if (shape.order <= 0 || (! demo && voiceLevel < 0.05f))
            return;
        const double sr = demo ? 48000.0 : jmax (8000.0, proc.getProcessingSampleRate());
        float prev2 = -200.0f, prev1 = -200.0f, prevHz = 0.0f;
        maxDb = -200.0f;
        for (int i = 0; i <= curveN; ++i)
        {
            const float hzv = 150.0f * std::pow (4500.0f / 150.0f, (float) i / curveN);
            const float dbv = TalkBoxDsp::envelopeDb (shape, hzv, sr);
            curve[(size_t) i] = dbv;
            maxDb = jmax (maxDb, dbv);
            if (i >= 2 && prev1 > prev2 && prev1 >= dbv)
            {
                if (f1 <= 0.0f && prevHz > 200.0f && prevHz < 1100.0f) f1 = prevHz;
                else if (f1 > 0.0f && f2 <= 0.0f && prevHz > f1 * 1.25f) f2 = prevHz;
            }
            prev2 = prev1; prev1 = dbv; prevHz = hzv;
        }
        if (f1 > 0.0f && f2 > 0.0f)
        {
            float best = 1.0e9f;
            for (int v = 0; v < 5; ++v)
            {
                const float dd = std::pow (std::log (f1 / vowels[v].f1), 2.0f) + 0.6f * std::pow (std::log (f2 / vowels[v].f2), 2.0f);
                if (dd < best) { best = dd; vowelIndex = v; }
            }
        }
    }

    void paintStage (Graphics& g)
    {
        const auto& t = tok();
        stage (g, { SX, SY, SW, SH }, T ("ui.rig"));

        // Kopf rechts: Status + gehaltene Note
        const bool sc = roundToInt (proc.param ("carrier")) == 1;
        const bool mono = roundToInt (proc.param ("voices")) == 0;
        String note;
        if (demo) note = "G2";
        else for (int n = 127; n >= 0 && note.isEmpty(); --n) if (proc.getDsp().isNoteHeld (n)) note = noteName (n);
        const float nW = note.isNotEmpty() ? chip (g, SX + SW - 14, SY + 6, note, Anchor::end, 20, 11.5f) : -12.0f;
        const String status = sc ? T ("choice.carrier.sidechain") + " " + dot() + " " + T (mono ? "choice.voices.mono" : "choice.voices.poly")
                                 : T ("choice.carrier.synth") + " " + dot() + " " + T (TalkBoxProcessor::waveKeys()[roundToInt (proc.param ("wave"))])
                                       + " " + dot() + " " + T (mono ? "choice.voices.mono" : "choice.voices.poly");
        text (g, status, SX + SW - 14 - nW - 12, SY + 20, 12, 600, t.muted, Anchor::end);

        paintRig (g);
        paintVowel (g);
        paintMouthShape (g);

        emptyState (g, { 30, 80, 900, 232 }, 480, 206, "midi", T ("ui.eMidiTitle"), T ("ui.eMidiSub"), emptyMidi.alpha);
        emptyState (g, { 30, 80, 900, 232 }, 480, 206, "sc", T ("ui.eScTitle"), T ("ui.eScSub"), emptySc.alpha);
    }

    void paintRig (Graphics& g)
    {
        const auto& t = tok();
        g.setColour (t.line2);
        g.fillRect (30.0f, FLOOR, 510.0f, 1.0f);
        const float RS = 1.5f, RX0 = 60;
        const float px0 = 64, px1 = 200, dx0 = 150, dTop = FLOOR - 96;
        {
            // Bodengerät + Treiber im 1,0-Raster, um 1,5 vergrößert (Anker x 64 / Boden)
            Graphics::ScopedSaveState ss (g);
            g.addTransform (AffineTransform::translation (-64.0f, -FLOOR).scaled (RS).translated (RX0, FLOOR));
            auto metal = [&] (float y0, float y1) { g.setGradientFill (ColourGradient (t.capHi, 0, y0, t.capLo, 0, y1, false)); };
            // Eingangskabel
            Path cable;
            cable.startNewSubPath (44, FLOOR - 4);
            cable.cubicTo (52, FLOOR - 4, 46, FLOOR - 18, 58, FLOOR - 18);
            g.setColour (t.faint);
            g.strokePath (cable, PathStrokeType (3, PathStrokeType::curved, PathStrokeType::rounded));
            g.fillRoundedRectangle (56, FLOOR - 22, 8, 8, 1.5f);
            // Keil
            Path body;
            body.startNewSubPath (px0, FLOOR);
            body.lineTo (px0, FLOOR - 30);
            body.quadraticTo (px0, FLOOR - 36, px0 + 6, FLOOR - 37);
            body.lineTo (px1 - 6, FLOOR - 46);
            body.quadraticTo (px1, FLOOR - 47, px1, FLOOR - 41);
            body.lineTo (px1, FLOOR);
            body.closeSubPath();
            metal (FLOOR - 47, FLOOR);
            g.fillPath (body);
            g.setColour (t.capEdge);
            g.strokePath (body, PathStrokeType (1.0f));
            g.setColour (t.dark ? Colour (0x2effffff) : Colour (0xe6ffffff));
            g.drawLine (px0 + 4, FLOOR - 33, px1 - 6, FLOOR - 42, 1.2f);
            // Fußschalter
            g.setColour (t.capLo);
            g.fillRect (px0 + 18, FLOOR - 46, 6.0f, 8.0f);
            g.setColour (t.capEdge);
            g.drawRect (px0 + 18, FLOOR - 46, 6.0f, 8.0f, 0.8f);
            metal (FLOOR - 51, FLOOR - 43);
            g.fillEllipse (px0 + 12, FLOOR - 50.5f, 18, 7);
            g.setColour (t.capEdge);
            g.drawEllipse (px0 + 12, FLOOR - 50.5f, 18, 7, 1.0f);
            // Status-LED: leuchtet mit dem Trägerpegel
            const float led = jlimit (0.15f, 1.0f, carrierLevel * 4.0f);
            softCircle (g, px0 + 50, FLOOR - 22, 5.0f, A (.45f * led));
            g.setColour (ACC().withMultipliedAlpha (0.35f + 0.65f * led));
            g.fillEllipse (px0 + 50 - 3.2f, FLOOR - 22 - 3.2f, 6.4f, 6.4f);
            // Lautstärke-Knopf
            cap (g, px0 + 74, FLOOR - 22, 7);
            g.setColour (t.groove);
            g.drawLine (px0 + 74, FLOOR - 22, px0 + 77, FLOOR - 27, 1.5f);
            text (g, "FH", px0 + 96, FLOOR - 9, 8, 700, t.faint, Anchor::start, .18f);
            // Druckkammer-Treiber
            metal (dTop + 18, dTop + 64);
            g.fillRoundedRectangle (dx0, dTop + 18, 40, 46, 7);
            g.setColour (t.capEdge);
            g.drawRoundedRectangle (dx0, dTop + 18, 40, 46, 7, 1.0f);
            g.setColour (t.dark ? Colour (0x73000000) : Colour (0x2e14181e));
            for (int i = 0; i < 4; ++i)
                g.drawLine (dx0 + 4, dTop + 30 + i * 8, dx0 + 36, dTop + 30 + i * 8, 1.5f);
            Path neck;
            neck.startNewSubPath (dx0 + 8, dTop + 18);
            neck.lineTo (dx0 + 15, dTop + 4);
            neck.lineTo (dx0 + 25, dTop + 4);
            neck.lineTo (dx0 + 32, dTop + 18);
            neck.closeSubPath();
            metal (dTop + 4, dTop + 18);
            g.fillPath (neck);
            g.setColour (t.capEdge);
            g.strokePath (neck, PathStrokeType (1.0f));
            g.setColour (t.capLo);
            g.fillRoundedRectangle (dx0 + 15, dTop - 2, 10, 7, 1.5f);
            g.setColour (t.capEdge);
            g.drawRoundedRectangle (dx0 + 15, dTop - 2, 10, 7, 1.5f, 1.0f);
        }
        // Schlauch: klarer Kunststoff, S-Kurve, oben aus der Bühne hinaus
        const float nx = RX0 + RS * (dx0 + 20 - 64), ny = FLOOR + RS * (dTop - 2 - FLOOR);
        Path tubeP;
        tubeP.startNewSubPath (nx, ny);
        tubeP.cubicTo (nx, ny - 70, nx + 120, ny - 60, nx + 150, ny + 10);
        // S-Befehle: erster Kontrollpunkt = Spiegelung des letzten
        tubeP.cubicTo (nx + 180, ny + 80, nx + 240, ny + 110, nx + 290, ny + 20);
        tubeP.cubicTo (nx + 340, ny - 70, nx + 300, ny - 120, nx + 330, ny - 190);
        Graphics::ScopedSaveState ss (g);
        Path clip;
        clip.addRoundedRectangle (SX + 1, SY + 1, SW - 2, SH - 2, 11);
        g.reduceClipRegion (clip);
        g.setColour (t.dark ? Colour ((uint8) 220, 235, 245, .30f) : Colour ((uint8) 40, 60, 80, .30f));
        g.strokePath (tubeP, PathStrokeType (14, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (t.dark ? Colour ((uint8) 14, 16, 18, .80f) : Colour ((uint8) 250, 250, 251, .85f));
        g.strokePath (tubeP, PathStrokeType (10, PathStrokeType::curved, PathStrokeType::rounded));
        // Schall: Strichelung 4 / 11, wandert nach oben
        {
            const float pattern[] { 4.0f, 11.0f };
            Path dashes;
            const float off = std::fmod (dashPhase, 15.0f);
            PathStrokeType (3, PathStrokeType::curved, PathStrokeType::rounded).createDashedStroke (dashes, shiftedStart (tubeP, off), pattern, 2);
            g.setColour (A (.85f).withMultipliedAlpha (carrierLevel > 0.01f || demo ? 1.0f : 0.3f));
            g.fillPath (dashes);
        }
        Path gloss;
        const float glossPattern[] { 30.0f, 8.0f };
        PathStrokeType (1.2f).createDashedStroke (gloss, tubeP, glossPattern, 2, AffineTransform::translation (-2.5f, -2.5f));
        g.setColour (t.dark ? Colour (0x59ffffff) : Colour (0xf2ffffff));
        g.fillPath (gloss);
    }

    /** Pfad, der um 'offset' px vor dem Anfang beginnt (verschiebt das Strichmuster entlang des Pfads). */
    static Path shiftedStart (const Path& p, float offset)
    {
        Path out;
        const auto start = p.getPointAlongPath (0.0f), next = p.getPointAlongPath (1.0f);
        const auto dir = (start - next);
        const float len = jmax (0.001f, dir.getDistanceFromOrigin());
        // Muster läuft nach oben (vom Treiber weg): Vorlauf vor dem Startpunkt
        out.startNewSubPath (start + dir / len * (15.0f - offset));
        out.lineTo (start);
        out.addPath (p);
        return out;
    }

    void paintVowel (Graphics& g)
    {
        const auto& t = tok();
        const float vx = 600;
        const String letter = vowelIndex >= 0 ? String (vowels[vowelIndex].letter) : String::fromUTF8 ("\xe2\x80\x93");
        text (g, letter, vx, 206, 80, 800, ACCT(), Anchor::middle);
        for (int i = 0; i < 5; ++i)
        {
            const float x = vx - 40 + i * 20;
            const bool on = i == vowelIndex;
            if (on)
            {
                g.setColour (A (t.dark ? .18f : .12f));
                g.fillRoundedRectangle (x - 9, 230, 18, 20, 6);
                g.setColour (ACC());
                g.drawRoundedRectangle (x - 8.5f, 230.5f, 17, 19, 6, 1.0f);
            }
            text (g, vowels[i].letter, x, 245, 12.5f, 700, on ? ACCT() : t.faint, Anchor::middle);
        }
        text (g, T ("ui.vowel"), vx, 272, 10, 700, t.faint, Anchor::middle, .14f, true);
    }

    void paintMouthShape (Graphics& g)
    {
        const auto& t = tok();
        const float MX = 684, MY = SY + 36, MW = SW + SX - 14 - MX, MH = 212, mb = MY + MH - 24;
        g.setColour (t.dark ? Colour (0x40000000) : Colour (0xb3ffffff));
        g.fillRoundedRectangle (MX, MY, MW, MH, 10);
        g.setColour (t.line);
        g.drawRoundedRectangle (MX + .5f, MY + .5f, MW - 1, MH - 1, 10, 1.0f);
        text (g, T ("ui.mouthShape"), MX + 12, MY + 18, 10, 700, t.muted, Anchor::start, .14f, true);
        const float f0 = 150, fEnd = 4500, PX = MX + 12, PW = MW - 24, PT = MY + 44, PH = mb - PT;
        auto fxm = [&] (float f) { return PX + PW * std::log (f / f0) / std::log (fEnd / f0); };
        for (float f : { 300.f, 500.f, 1000.f, 2000.f, 4000.f })
        {
            g.setColour (t.grid);
            g.fillRect (fxm (f), PT, 1.0f, mb - PT);
            text (g, f < 1000 ? String ((int) f) : String ((int) (f / 1000)) + "k", fxm (f), mb + 16, 10.5f, 600, t.faint, Anchor::middle);
        }
        g.setColour (t.line2);
        g.fillRect (PX, mb, PW, 1.0f);
        if (f1 <= 0.0f && ! demo)
        {
            text (g, T ("ui.sing"), MX + MW / 2, PT + PH / 2, 12, 600, t.faint, Anchor::middle);
            return;
        }
        auto yOf = [&] (float dbv) { return mb - PH * jlimit (0.0f, 1.0f, (dbv - maxDb + 36.0f) / 36.0f) * .92f; };
        Path d;
        for (int i = 0; i <= curveN; ++i)
        {
            const float f = f0 * std::pow (fEnd / f0, (float) i / curveN);
            const float y = yOf (curve[(size_t) i]);
            if (i == 0) d.startNewSubPath (fxm (f), y); else d.lineTo (fxm (f), y);
        }
        Path fill (d);
        fill.lineTo (PX + PW, mb);
        fill.lineTo (PX, mb);
        fill.closeSubPath();
        g.setGradientFill (ColourGradient (A (t.dark ? .38f : .28f), 0, PT, A (0), 0, mb, false));
        g.fillPath (fill);
        g.setColour (A (.18f));
        g.strokePath (d, PathStrokeType (7, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (ACC());
        g.strokePath (d, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
        auto valueAt = [&] (float f)
        {
            const float pos = std::log (f / f0) / std::log (fEnd / f0) * curveN;
            const int i = jlimit (0, curveN - 1, (int) pos);
            return curve[(size_t) i] + (curve[(size_t) i + 1] - curve[(size_t) i]) * (pos - (float) i);
        };
        for (int k = 0; k < 2; ++k)
        {
            const float F = k == 0 ? f1 : f2;
            if (F <= 0.0f) continue;
            const Colour c = k == 0 ? ACC() : ACC2();
            const float x = fxm (F), y = yOf (valueAt (F));
            Path dl, dd;
            dl.startNewSubPath (x, y); dl.lineTo (x, mb);
            const float d33[] { 3.0f, 3.0f };
            PathStrokeType (1.0f).createDashedStroke (dd, dl, d33, 2);
            g.setColour (c.withAlpha (.7f));
            g.fillPath (dd);
            Path ul, ud;
            ul.startNewSubPath (x, PT - 4); ul.lineTo (x, y - 6);
            const float d23[] { 2.0f, 3.0f };
            PathStrokeType (1.0f).createDashedStroke (ud, ul, d23, 2);
            g.setColour (c.withAlpha (.5f));
            g.fillPath (ud);
            g.setColour (t.thumb);
            g.fillEllipse (x - 4.5f, y - 4.5f, 9, 9);
            g.setColour (c);
            g.drawEllipse (x - 4.5f, y - 4.5f, 9, 9, 2.0f);
            const String label = (k == 0 ? "F1 " : "F2 ") + hz (F);
            const float cw = tw (label, 11.5f, 700) + 20;
            const float cxl = k == 0 ? jlimit (MX + 4 + cw, MX + MW - 4, x + 6) : jlimit (MX + 4, MX + MW - 4 - cw, x - 6);
            chip (g, cxl, PT - 14, label, k == 0 ? Anchor::end : Anchor::start, 20, 11.5f, c);
        }
    }

    TalkBoxProcessor& proc;
    bool demo = false;
    PresetBar presets;
    Bypass bypass;
    std::vector<std::unique_ptr<Component>> owned;
    Pills *source = nullptr, *voices = nullptr, *wave = nullptr;
    Stepper* octave = nullptr;
    ArcSlider* glide = nullptr;
    Ring* resonance = nullptr;
    Knob *vowelK = nullptr, *tube = nullptr, *consonants = nullptr, *drive = nullptr, *mix = nullptr, *output = nullptr;

    static constexpr int curveN = 160;
    TalkBoxDsp::Shape shape;
    std::array<float, curveN + 1> curve {};
    float maxDb = 0.0f, f1 = 0.0f, f2 = 0.0f, carrierLevel = 0.0f, voiceLevel = 0.0f, dashPhase = 0.0f;
    int vowelIndex = -1;
    Meter inMeter, outMeter;
    Hold voiceHold, midiHold, scHold;
    EmptyFade emptyMidi, emptySc;
};

AudioProcessorEditor* TalkBoxProcessor::createEditor() { return new Editor (*this, std::make_unique<TalkBoxPage> (*this)); }
