#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace sjam;

SubStationAudioProcessor::SubStationAudioProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SubStation", Params::createLayout())
{
    auto get = [this] (const juce::String& id)
    {
        auto* p = apvts.getRawParameterValue (id);
        jassert (p != nullptr);
        return p;
    };

    inGainP  = get (Params::inGain);
    xoverP   = get (Params::xover);
    onAirP   = get (Params::onAir);
    outGainP = get (Params::outGain);

    masterOnP        = get (Params::masterOn);
    masterLowShelfP  = get (Params::masterLowShelf);
    masterHighShelfP = get (Params::masterHighShelf);

    for (int i = 0; i < Params::numMasterBands; ++i)
    {
        masterFreqP[i] = get (Params::masterFreq (i));
        masterGainP[i] = get (Params::masterGain (i));
        masterQP[i]    = get (Params::masterQ (i));
    }

    bindBand (bands[Params::sub], Params::sub);
    bindBand (bands[Params::mid], Params::mid);

    startTimerHz (20);
}

SubStationAudioProcessor::~SubStationAudioProcessor()
{
    stopTimer();
}

void SubStationAudioProcessor::bindBand (Band& b, Params::Band which)
{
    const Params::BandIds ids (which);
    auto get = [this] (const juce::String& id) { return apvts.getRawParameterValue (id); };
    auto& p = b.p;

    p.hpfOn = get (ids.hpfOn()); p.hpfFreq = get (ids.hpfFreq()); p.hpfSlope = get (ids.hpfSlope());
    p.lpfOn = get (ids.lpfOn()); p.lpfFreq = get (ids.lpfFreq()); p.lpfSlope = get (ids.lpfSlope());

    for (int i = 0; i < Params::numBandEqs; ++i)
    {
        p.eqFreq[i] = get (ids.eqFreq (i));
        p.eqGain[i] = get (ids.eqGain (i));
        p.eqQ[i]    = get (ids.eqQ (i));

        if (which == Params::sub)
        {
            p.eqDyn[i] = get (ids.eqDyn (i));
            p.eqThr[i] = get (ids.eqThr (i));
        }
    }

    if (which == Params::sub)
    {
        p.snap = get (ids.snap());
        p.harm = get (ids.harm());
    }

    p.compOn = get (ids.compOn()); p.compType = get (ids.compType()); p.compAmount = get (ids.compAmount());
    p.compGain = get (ids.compGain()); p.compAttack = get (ids.compAttack()); p.compRelease = get (ids.compRelease());
    p.compRatio = get (ids.compRatio()); p.compLimit = get (ids.compLimit()); p.compMix = get (ids.compMix());

    p.satOn = get (ids.satOn()); p.satType = get (ids.satType()); p.satDrive = get (ids.satDrive()); p.satMix = get (ids.satMix());

    p.level = get (ids.level()); p.polarity = get (ids.polarity()); p.solo = get (ids.solo()); p.mute = get (ids.mute());
}

bool SubStationAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();

    if (in != out)
        return false;

    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

//==============================================================================
void SubStationAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    fs       = sampleRate;
    maxBlock = juce::jmax (1, samplesPerBlock);
    numCh    = juce::jlimit (1, sjam::maxChannels, getTotalNumInputChannels());

    using OS = juce::dsp::Oversampling<float>;

    for (auto& b : bands)
    {
        b.buffer.setSize (numCh, maxBlock);
        for (auto& e : b.eq) e.prepare (fs);
        b.opto.prepare (fs);
        b.fet.prepare (fs);
        b.dc.prepare (fs);

        // LIVE: 2x, minimum-phase polyphase IIR (a couple of samples of latency)
        b.osLive = std::make_unique<OS> ((size_t) numCh, 1, OS::filterHalfBandPolyphaseIIR, false, true);
        b.osLive->initProcessing ((size_t) maxBlock);

        // STUDIO: 8x, linear-phase equiripple FIR
        b.osStudio = std::make_unique<OS> ((size_t) numCh, 3, OS::filterHalfBandFIREquiripple, true, true);
        b.osStudio->initProcessing ((size_t) maxBlock);
    }

    for (auto& nt : notes) nt.prepare (fs);

    firLatency = LinearPhaseCrossover::latencyFor (fs);
    delayLine.setSize (numCh, firLatency + maxBlock + 1);
    delayLine.clear();
    delayWrite = 0;

    // Load the kernel before prepare() so it's active from the first block.
    loadCrossoverKernel (xoverP->load());
    xoverFir.prepare ({ fs, (juce::uint32) maxBlock, (juce::uint32) numCh });

    liveMode = onAirP->load() > 0.5f;
    resetDsp();
    updateLatency();
    fade = 1.0f;
    fadeStep = (float) (1.0 / (0.03 * fs));
    prepared = true;
}

void SubStationAudioProcessor::loadCrossoverKernel (float fc)
{
    auto kernel = LinearPhaseCrossover::makeLowKernel (fs, fc);
    xoverFir.loadImpulseResponse (std::move (kernel), fs,
                                  juce::dsp::Convolution::Stereo::no,
                                  juce::dsp::Convolution::Trim::no,
                                  juce::dsp::Convolution::Normalise::no);
    loadedXover = fc;
}

void SubStationAudioProcessor::timerCallback()
{
    // The studio crossover's FIR is rebuilt off the audio thread whenever the crossover moves.
    // Convolution crossfades to the new kernel; because the high band is (delayed input - low),
    // the bands always sum back perfectly, even mid-fade.
    if (! prepared)
        return;

    const float fc = xoverP->load();
    if (std::abs (fc - loadedXover.load()) > 0.05f)
        loadCrossoverKernel (fc);
}

void SubStationAudioProcessor::resetDsp()
{
    xLow1.reset(); xLow2.reset(); xHigh1.reset(); xHigh2.reset();
    xoverS.snap();
    xoverFir.reset();
    delayLine.clear();

    for (auto& b : bands)
    {
        b.hpf.reset(); b.lpf.reset();
        for (auto& e : b.eq) e.reset();
        for (auto& s : b.eqFreqS) s.snap();
        for (auto& s : b.eqGainS) s.snap();
        for (auto& s : b.eqQS) s.snap();
        b.hpfS.snap(); b.lpfS.snap();
        b.opto.reset(); b.fet.reset(); b.dc.reset();
        if (b.osLive)   b.osLive->reset();
        if (b.osStudio) b.osStudio->reset();
    }

    outerHpf.reset(); outerLpf.reset(); outerHpfS.snap(); outerLpfS.snap();
    for (int e = 0; e < Params::numBandEqs; ++e)
    {
        notes[e].reset();
        for (auto& h : harmonics[e]) h.reset();
        noteFreqS[e].snap(); noteGainS[e].snap(); noteQS[e].snap();
    }

    for (int i = 0; i < Params::numMasterBands; ++i)
    {
        master[i].reset();
        masterFreqS[i].snap(); masterGainS[i].snap(); masterQS[i].snap();
    }
}

void SubStationAudioProcessor::updateLatency()
{
    auto& os = liveMode ? *bands[0].osLive : *bands[0].osStudio;
    const int latency = juce::roundToInt (os.getLatencyInSamples()) + (liveMode ? 0 : firLatency);
    setLatencySamples (latency);
    latencyMs = (float) (latency * 1000.0 / fs);
}

//==============================================================================
void SubStationAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int total = buffer.getNumSamples();
    const int chans = juce::jmin (numCh, buffer.getNumChannels(), getTotalNumInputChannels());

    for (int ch = chans; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, total);

    if (! prepared || chans <= 0 || total == 0)
        return;

    const bool air = onAirP->load() > 0.5f;
    if (air != liveMode)
    {
        // Switching engines: clear everything and fade back in so there's no thump.
        liveMode = air;
        resetDsp();
        updateLatency();
        fade = 0.0f;
    }

    float* ptrs[sjam::maxChannels] {};

    for (int pos = 0; pos < total; pos += maxBlock)
    {
        const int n = juce::jmin (maxBlock, total - pos);
        for (int ch = 0; ch < chans; ++ch)
            ptrs[ch] = buffer.getWritePointer (ch, pos);

        processChunk (ptrs, chans, n);
    }
}

void SubStationAudioProcessor::processChunk (float* const* io, int chans, int n)
{
    // ---------------------------------------------------------------- input gain
    {
        const float target = dbToGain (inGainP->load());
        const float step = (target - inGainS) / (float) n;
        for (int ch = 0; ch < chans; ++ch)
        {
            float g = inGainS;
            for (int i = 0; i < n; ++i) { g += step; io[ch][i] *= g; }
        }
        inGainS = target;
    }

    const int scopeStart = scopeWrite.load (std::memory_order_relaxed);
    captureScope (scopePre, io, chans, n);

    // ---------------------------------------------------------------- full-band: outer filters + notes
    processOuter (io, chans, n);

    // ---------------------------------------------------------------- crossover
    auto& subBuf = bands[Params::sub].buffer;
    auto& midBuf = bands[Params::mid].buffer;

    if (liveMode)
    {
        for (int s = 0; s < n; s += subBlock)
        {
            const int len = juce::jmin (subBlock, n - s);
            const double fc = xoverS.next (xoverP->load());

            const auto lo = makeBiquad (Shape::lowPass,  fs, fc, 0.70710678);
            const auto hi = makeBiquad (Shape::highPass, fs, fc, 0.70710678);
            xLow1.setCoeffs (lo);  xLow2.setCoeffs (lo);
            xHigh1.setCoeffs (hi); xHigh2.setCoeffs (hi);

            for (int ch = 0; ch < chans; ++ch)
            {
                auto* sb = subBuf.getWritePointer (ch, s);
                auto* mb = midBuf.getWritePointer (ch, s);
                const auto* x = io[ch] + s;

                for (int i = 0; i < len; ++i)
                {
                    sb[i] = xLow2.process  (ch, xLow1.process  (ch, x[i]));
                    mb[i] = xHigh2.process (ch, xHigh1.process (ch, x[i]));
                }
            }
        }
    }
    else
    {
        for (int ch = 0; ch < chans; ++ch)
            subBuf.copyFrom (ch, 0, io[ch], n);

        juce::dsp::AudioBlock<float> block (subBuf.getArrayOfWritePointers(), (size_t) chans, (size_t) n);
        xoverFir.process (juce::dsp::ProcessContextReplacing<float> (block));

        const int size = delayLine.getNumSamples();

        for (int ch = 0; ch < chans; ++ch)
        {
            auto* dl = delayLine.getWritePointer (ch);
            const auto* sb = subBuf.getReadPointer (ch);
            auto* mb = midBuf.getWritePointer (ch);

            for (int i = 0; i < n; ++i)
            {
                const int w = (delayWrite + i) % size;
                dl[w] = io[ch][i];
                const float delayed = dl[(w - firLatency + size) % size];
                mb[i] = delayed - sb[i];
            }
        }

        delayWrite = (delayWrite + n) % size;
    }

    // ---------------------------------------------------------------- bands
    processBand (bands[Params::sub], Params::sub, chans, n);
    processBand (bands[Params::mid], Params::mid, chans, n);

    // ---------------------------------------------------------------- sum
    const bool soloAny = bands[0].p.solo->load() > 0.5f || bands[1].p.solo->load() > 0.5f;
    float startGain[Params::numBands], gainStep[Params::numBands];

    for (int b = 0; b < Params::numBands; ++b)
    {
        auto& band = bands[b];
        float target = dbToGain (band.p.level->load());
        if (band.p.polarity->load() > 0.5f)                target = -target;
        if (band.p.mute->load() > 0.5f)                    target = 0.0f;
        if (soloAny && band.p.solo->load() < 0.5f)         target = 0.0f;

        startGain[b] = band.outGain;
        gainStep[b] = (target - band.outGain) / (float) n;
        band.outGain = target;

        bandPeak[b] = juce::jmax (bandPeak[b].load() * 0.9f,
                                  band.buffer.getMagnitude (0, n));
    }

    for (int ch = 0; ch < chans; ++ch)
    {
        const auto* sb = subBuf.getReadPointer (ch);
        const auto* mb = midBuf.getReadPointer (ch);
        float gs = startGain[0], gm = startGain[1];

        for (int i = 0; i < n; ++i)
        {
            gs += gainStep[0]; gm += gainStep[1];
            io[ch][i] = sb[i] * gs + mb[i] * gm;
        }
    }

    // ---------------------------------------------------------------- master EQ
    if (masterOnP->load() > 0.5f)
    {
        const bool lowShelf  = masterLowShelfP->load() > 0.5f;
        const bool highShelf = masterHighShelfP->load() > 0.5f;

        for (int s = 0; s < n; s += subBlock)
        {
            const int len = juce::jmin (subBlock, n - s);

            for (int e = 0; e < Params::numMasterBands; ++e)
            {
                const double f = masterFreqS[e].next (masterFreqP[e]->load());
                const float  g = masterGainS[e].next (masterGainP[e]->load());
                const double q = masterQS[e].next (masterQP[e]->load());

                Shape shape = Shape::bell;
                if (e == 0 && lowShelf)                          shape = Shape::lowShelf;
                if (e == Params::numMasterBands - 1 && highShelf) shape = Shape::highShelf;

                master[e].setCoeffs (makeBiquad (shape, fs, f, shape == Shape::bell ? q : juce::jmin (q, 2.0), g));
            }

            for (int ch = 0; ch < chans; ++ch)
            {
                auto* x = io[ch] + s;
                for (int i = 0; i < len; ++i)
                {
                    float v = x[i];
                    for (auto& m : master) v = m.process (ch, v);
                    x[i] = v;
                }
            }
        }
    }

    // ---------------------------------------------------------------- output + engine-switch fade
    {
        const float target = dbToGain (outGainP->load());
        const float step = (target - outGainS) / (float) n;
        float peak = 0.0f;
        float fadeEnd = fade;

        for (int ch = 0; ch < chans; ++ch)
        {
            float g = outGainS, f = fade;
            for (int i = 0; i < n; ++i)
            {
                g += step;
                f = juce::jmin (1.0f, f + fadeStep);
                io[ch][i] *= g * f;
                peak = juce::jmax (peak, std::abs (io[ch][i]));
            }
            fadeEnd = f;
        }

        outGainS = target;
        fade = fadeEnd;
        outputPeak = juce::jmax (outputPeak.load() * 0.9f, peak);
    }

    // post tap goes in the same slots as the pre tap, then the write head moves on
    for (int i = 0; i < n; ++i)
    {
        float m = 0.0f;
        for (int ch = 0; ch < chans; ++ch) m += io[ch][i];
        scopePost[(scopeStart + i) % scopeSize] = m / (float) chans;
    }
    scopeWrite.store ((scopeStart + n) % scopeSize, std::memory_order_release);
}

void SubStationAudioProcessor::captureScope (float* dest, float* const* io, int chans, int n) noexcept
{
    const int start = scopeWrite.load (std::memory_order_relaxed);
    for (int i = 0; i < n; ++i)
    {
        float m = 0.0f;
        for (int ch = 0; ch < chans; ++ch) m += io[ch][i];
        dest[(start + i) % scopeSize] = m / (float) chans;
    }
}

void SubStationAudioProcessor::copyScope (bool post, float* dest, int num) const noexcept
{
    const float* src = post ? scopePost : scopePre;
    const int end = scopeWrite.load (std::memory_order_acquire);
    num = juce::jmin (num, scopeSize);
    for (int i = 0; i < num; ++i)
        dest[i] = src[(end - num + i + scopeSize) % scopeSize];
}

void SubStationAudioProcessor::processOuter (float* const* io, int chans, int n)
{
    // The sub HPF, the mid LPF and the two notes all run on the full signal before the split.
    // - notes near the crossover cut the whole note, not just the half that lands in the sub band
    // - the HPF/LPF phase shift hits both bands equally, so they still sum flat
    const auto& sp = bands[Params::sub].p;
    const auto& mp = bands[Params::mid].p;

    const bool hpfOn = sp.hpfOn->load() > 0.5f;
    const bool lpfOn = mp.lpfOn->load() > 0.5f;
    const int hpfOrder = Params::slopeOrder (sp.hpfSlope->load());
    const int lpfOrder = Params::slopeOrder (mp.lpfSlope->load());
    const bool snap = sp.snap->load() > 0.5f;
    const bool harm = sp.harm->load() > 0.5f;

    for (int s = 0; s < n; s += subBlock)
    {
        const int len = juce::jmin (subBlock, n - s);

        if (hpfOn) outerHpf.set (fs, outerHpfS.next (sp.hpfFreq->load()), true,  hpfOrder);
        if (lpfOn) outerLpf.set (fs, outerLpfS.next (mp.lpfFreq->load()), false, lpfOrder);

        for (int e = 0; e < Params::numBandEqs; ++e)
        {
            double f = sp.eqFreq[e]->load();
            if (snap) f = snapToNote (f);

            const double fs_ = noteFreqS[e].next ((float) f);
            const double q   = noteQS[e].next (sp.eqQ[e]->load());
            notes[e].update (fs_, q, noteGainS[e].next (sp.eqGain[e]->load()),
                             sp.eqDyn[e]->load() > 0.5f, sp.eqThr[e]->load());

            if (harm)
            {
                // the same move on the 2nd and 3rd harmonics, at 70% and 50% depth: this is the part
                // of a bass note you actually hear on small speakers and headphones
                const float g = notes[e].getAppliedGainDb();
                harmonics[e][0].setCoeffs (makeBiquad (Shape::bell, fs, fs_ * 2.0, q, g * 0.7f));
                harmonics[e][1].setCoeffs (makeBiquad (Shape::bell, fs, fs_ * 3.0, q, g * 0.5f));
            }
        }

        for (int ch = 0; ch < chans; ++ch)
        {
            auto* x = io[ch] + s;
            for (int i = 0; i < len; ++i)
            {
                float v = x[i];
                if (hpfOn) v = outerHpf.process (ch, v);
                if (lpfOn) v = outerLpf.process (ch, v);
                for (int e = 0; e < Params::numBandEqs; ++e)
                {
                    v = notes[e].process (ch, v);
                    if (harm) v = harmonics[e][1].process (ch, harmonics[e][0].process (ch, v));
                }
                x[i] = v;
            }
        }
    }

    if (! hpfOn) { outerHpf.reset(); outerHpfS.snap(); }
    if (! lpfOn) { outerLpf.reset(); outerLpfS.snap(); }
    if (! harm)  for (auto& h : harmonics) { h[0].reset(); h[1].reset(); }

    for (int e = 0; e < Params::numBandEqs; ++e)
        noteGainDb[e] = notes[e].getAppliedGainDb();
}

void SubStationAudioProcessor::processBand (Band& b, Params::Band which, int chans, int n)
{
    auto& p = b.p;
    float* const* d = b.buffer.getArrayOfWritePointers();
    const bool isSub = which == Params::sub;

    // Band-local filters only: the sub HPF and mid LPF live in the full-band stage (processOuter).
    const bool hpfOn  = ! isSub && p.hpfOn->load() > 0.5f;
    const bool lpfOn  = isSub && p.lpfOn->load() > 0.5f;
    const int hpfOrder = Params::slopeOrder (p.hpfSlope->load());
    const int lpfOrder = Params::slopeOrder (p.lpfSlope->load());
    const bool useEq  = ! isSub;   // sub notes also live in processOuter

    const bool compOn = p.compOn->load() > 0.5f;
    const bool isFet  = juce::roundToInt (p.compType->load()) == Params::fet;
    const float compMixT    = p.compMix->load() * 0.01f;
    const float compMakeupT = dbToGain (p.compGain->load());

    if (compOn)
    {
        if (isFet)
            b.fet.set (p.compAmount->load() * 0.36f,          // Input: 0..36 dB of drive into the threshold
                       p.compAttack->load(), p.compRelease->load(),
                       juce::roundToInt (p.compRatio->load()));
        else
            b.opto.set (p.compAmount->load(), p.compLimit->load() > 0.5f);
    }

    float maxGr = 0.0f;

    for (int s = 0; s < n; s += subBlock)
    {
        const int len = juce::jmin (subBlock, n - s);

        if (hpfOn) b.hpf.set (fs, b.hpfS.next (p.hpfFreq->load()), true,  hpfOrder);
        if (lpfOn) b.lpf.set (fs, b.lpfS.next (p.lpfFreq->load()), false, lpfOrder);

        if (useEq)
            for (int e = 0; e < Params::numBandEqs; ++e)
                b.eq[e].update (b.eqFreqS[e].next (p.eqFreq[e]->load()), b.eqQS[e].next (p.eqQ[e]->load()),
                                b.eqGainS[e].next (p.eqGain[e]->load()), false, 0.0f);

        b.compMixS    += 0.35f * (compMixT - b.compMixS);
        b.compMakeupS += 0.35f * (compMakeupT - b.compMakeupS);

        for (int i = s; i < s + len; ++i)
        {
            float detector = 0.0f;

            for (int ch = 0; ch < chans; ++ch)
            {
                float x = d[ch][i];
                if (hpfOn) x = b.hpf.process (ch, x);
                if (lpfOn) x = b.lpf.process (ch, x);
                if (useEq) for (auto& e : b.eq) x = e.process (ch, x);
                d[ch][i] = x;
                detector = juce::jmax (detector, std::abs (x));
            }

            if (compOn)
            {
                const float g = isFet ? b.fet.process (detector) : b.opto.process (detector);

                for (int ch = 0; ch < chans; ++ch)
                {
                    const float dry = d[ch][i];
                    float wet = dry * g;
                    if (isFet) wet = b.fet.colour (wet);
                    wet *= b.compMakeupS;
                    d[ch][i] = dry + b.compMixS * (wet - dry);
                }

                maxGr = juce::jmax (maxGr, isFet ? b.fet.getReductionDb() : b.opto.getReductionDb());
            }
        }
    }

    // Filters that were switched off keep stale state; clear it so they come back in cleanly.
    if (! hpfOn) { b.hpf.reset(); b.hpfS.snap(); }
    if (! lpfOn) { b.lpf.reset(); b.lpfS.snap(); }
    if (! compOn) { b.opto.reset(); b.fet.reset(); }

    gainReductionDb[which] = maxGr;

    // ---------------------------------------------------------------- drive (oversampled)
    // Always run through the oversampler so latency never changes when Drive is toggled.
    const bool satOn = p.satOn->load() > 0.5f;
    const bool clip  = juce::roundToInt (p.satType->load()) == Params::softClip;
    const float driveT = dbToGain (p.satDrive->load());
    const float mixT   = p.satMix->load() * 0.01f;

    juce::dsp::AudioBlock<float> block (d, (size_t) chans, (size_t) n);
    auto& os = liveMode ? *b.osLive : *b.osStudio;
    auto up = os.processSamplesUp (block);

    if (satOn)
    {
        const int un = (int) up.getNumSamples();
        const float startMakeup = shaper::makeup (clip, b.satDriveS);
        const float endMakeup   = shaper::makeup (clip, driveT);
        const float driveStep  = (driveT - b.satDriveS) / (float) un;
        const float makeupStep = (endMakeup - startMakeup) / (float) un;
        const float mixStep    = (mixT - b.satMixS) / (float) un;

        for (int ch = 0; ch < chans; ++ch)
        {
            auto* x = up.getChannelPointer ((size_t) ch);
            float drv = b.satDriveS, mk = startMakeup, mix = b.satMixS;

            for (int i = 0; i < un; ++i)
            {
                drv += driveStep; mk += makeupStep; mix += mixStep;
                const float y = shaper::process (clip, x[i], drv, mk);
                x[i] += mix * (y - x[i]);
            }
        }

        b.satDriveS = driveT;
        b.satMixS = mixT;
    }

    os.processSamplesDown (block);

    if (satOn)
    {
        for (int ch = 0; ch < chans; ++ch)
            for (int i = 0; i < n; ++i)
                d[ch][i] = b.dc.process (ch, d[ch][i]);
    }
    else
    {
        b.dc.reset();
        b.satDriveS = driveT;
        b.satMixS = mixT;
    }
}

//==============================================================================
void SubStationAudioProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("slopeSteps", 6, nullptr);   // marks the 6-step slope layout (see setStateInformation)
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void SubStationAudioProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            // Sessions from v1.4 and earlier had two slopes: 0 = 12 dB/oct, 1 = 24 dB/oct.
            // Move them to their place in the 6-step list so they sound the same.
            if (! xml->hasAttribute ("slopeSteps"))
                for (auto* e : xml->getChildIterator())
                    if (e->getStringAttribute ("id").endsWith ("_slope"))
                        e->setAttribute ("value", e->getDoubleAttribute ("value") > 0.5 ? 3.0 : 1.0);
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
        }
}

juce::AudioProcessorEditor* SubStationAudioProcessor::createEditor()
{
    return new SubStationAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SubStationAudioProcessor();
}
