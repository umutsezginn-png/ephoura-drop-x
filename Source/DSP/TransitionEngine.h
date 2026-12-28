#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>
#include <vector>

class TransitionEngine
{
public:
    enum class Mode : int
    {
        Club = 0,
        Stutter = 1,
        UkgChop = 2,
        Tape = 3,
        Vortex = 4,
        Wash = 5
    };

    enum class Curve : int
    {
        Linear = 0,
        Exponential = 1,
        SCurve = 2
    };

    struct Parameters
    {
        float build = 0.0f;       // 0.0 .. 1.0
        Mode mode = Mode::Club;
        Curve curve = Curve::Exponential;
        bool autoCut = true;
        bool dropImpact = true;
        bool bypass = false;
        float transient = 0.0f;   // -1.0 .. +1.0
        float drive = 0.25f;      // 0.0 .. 1.0
        float outputDb = 0.0f;    // -12.0 .. +6.0
        double bpm = 126.0;
    };

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate > 0.0 ? spec.sampleRate : 44100.0;

        hpFilter.prepare (spec);
        hpFilter.setType (juce::dsp::StateVariableTPTFilterType::highpass);

        lpFilter.prepare (spec);
        lpFilter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);

        bpFilter.prepare (spec);
        bpFilter.setType (juce::dsp::StateVariableTPTFilterType::bandpass);

        reverb.prepare (spec);

        buildSmoothed.reset (sampleRate, 0.015);
        wetCutSmoothed.reset (sampleRate, 0.008);
        wetCutSmoothed.setCurrentAndTargetValue (1.0f);
        gateSmoothed.reset (sampleRate, 0.003);
        gateSmoothed.setCurrentAndTargetValue (1.0f);
        outputGainSmoothed.reset (sampleRate, 0.015);
        outputGainSmoothed.setCurrentAndTargetValue (1.0f);

        // Allocate delay lines (max 2 seconds)
        const size_t maxDelaySamples = static_cast<size_t> (sampleRate * 2.0) + 16;
        delayBufL.assign (maxDelaySamples, 0.0f);
        delayBufR.assign (maxDelaySamples, 0.0f);
        delayWritePos = 0;

        // Allocate tape buffer (max 2 seconds)
        tapeBufL.assign (maxDelaySamples, 0.0f);
        tapeBufR.assign (maxDelaySamples, 0.0f);
        tapeWritePos = 0;
        tapeReadPos = 0.0;

        // Envelope coefficients for transient shaper
        fastAtt = std::exp (-1.0f / (0.002f * static_cast<float> (sampleRate)));
        fastRel = std::exp (-1.0f / (0.025f * static_cast<float> (sampleRate)));
        slowAtt = std::exp (-1.0f / (0.035f * static_cast<float> (sampleRate)));
        slowRel = std::exp (-1.0f / (0.180f * static_cast<float> (sampleRate)));

        reset();
    }

    void reset()
    {
        hpFilter.reset();
        lpFilter.reset();
        bpFilter.reset();
        reverb.reset();

        std::fill (delayBufL.begin(), delayBufL.end(), 0.0f);
        std::fill (delayBufR.begin(), delayBufR.end(), 0.0f);
        std::fill (tapeBufL.begin(), tapeBufL.end(), 0.0f);
        std::fill (tapeBufR.begin(), tapeBufR.end(), 0.0f);

        fastEnv = 0.0f;
        slowEnv = 0.0f;
        phaseAccum = 0.0;
        lfoPhase = 0.0;
        impactTimer = 0.0f;
        impactPhase = 0.0;
        noiseState = 22222u;
    }

    bool consumeDropTriggeredFlag()
    {
        const bool was = dropJustTriggered;
        dropJustTriggered = false;
        return was;
    }

    void process (juce::AudioBuffer<float>& buffer, const Parameters& params)
    {
        const int numSamples = buffer.getNumSamples();
        const int numChannels = buffer.getNumChannels();
        if (numSamples == 0 || numChannels == 0)
            return;

        if (params.bypass)
            return;

        // Ensure stereo processing even on mono bus
        float* left = buffer.getWritePointer (0);
        float* right = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

        // Curve shaping
        const float rawBuild = juce::jlimit (0.0f, 1.0f, params.build);
        const float shapedBuild = applyCurve (rawBuild, params.curve);

        // Auto-Cut detection
        if (params.autoCut && lastBuild > 0.03f && rawBuild <= 0.01f)
        {
            wetCutSmoothed.setTargetValue (0.0f);
            shouldFlushWet = true;
            dropJustTriggered = true;

            if (params.dropImpact)
            {
                impactTimer = 0.14f; // 140 ms punch + sub thump
                impactPhase = 0.0;
            }
        }
        else if (rawBuild > 0.02f)
        {
            wetCutSmoothed.setTargetValue (1.0f);
            shouldFlushWet = false;
        }
        lastBuild = rawBuild;

        buildSmoothed.setTargetValue (shapedBuild);
        outputGainSmoothed.setTargetValue (juce::Decibels::decibelsToGain (params.outputDb));

        // Update Reverb parameters once per block
        juce::dsp::Reverb::Parameters revParams;
        switch (params.mode)
        {
            case Mode::Wash:
                revParams.roomSize = 0.94f;
                revParams.damping = 0.22f;
                revParams.wetLevel = shapedBuild * 0.85f;
                revParams.dryLevel = 1.0f - shapedBuild * 0.45f;
                revParams.width = 1.0f;
                break;
            case Mode::Club:
                revParams.roomSize = 0.82f;
                revParams.damping = 0.40f;
                revParams.wetLevel = shapedBuild * 0.65f;
                revParams.dryLevel = 1.0f - shapedBuild * 0.25f;
                revParams.width = 1.0f - shapedBuild * 0.5f;
                break;
            case Mode::UkgChop:
                revParams.roomSize = 0.45f;
                revParams.damping = 0.60f;
                revParams.wetLevel = shapedBuild * 0.28f;
                revParams.dryLevel = 1.0f;
                revParams.width = 0.85f;
                break;
            default:
                revParams.roomSize = 0.65f;
                revParams.damping = 0.50f;
                revParams.wetLevel = shapedBuild * 0.35f;
                revParams.dryLevel = 1.0f;
                revParams.width = 0.9f;
                break;
        }
        reverb.setParameters (revParams);

        const double bpm = params.bpm > 20.0 ? params.bpm : 126.0;
        const double beatsPerSec = bpm / 60.0;
        const size_t delaySize = delayBufL.size();

        // Dotted 1/8th delay time in samples
        const size_t dottedEighthSamples = static_cast<size_t> (
            juce::jlimit (64.0, static_cast<double> (delaySize - 4), (60.0 / bpm) * 0.75 * sampleRate));

        const float driveGain = 1.0f + params.drive * 2.8f;

        // Temporary wet buffer for parallel reverb
        wetBuffer.setSize (2, numSamples, false, false, true);
        auto* wetL = wetBuffer.getWritePointer (0);
        auto* wetR = wetBuffer.getWritePointer (1);

        for (int i = 0; i < numSamples; ++i)
        {
            const float b = buildSmoothed.getNextValue();
            const float wetCut = wetCutSmoothed.getNextValue();
            const float outGain = outputGainSmoothed.getNextValue();

            float inL = left[i];
            float inR = right != nullptr ? right[i] : inL;

            // 1. Transient Shaper (active always)
            if (std::abs (params.transient) > 0.005f)
            {
                const float detector = 0.5f * (std::abs (inL) + std::abs (inR));
                fastEnv = detector > fastEnv ? (fastAtt * fastEnv + (1.0f - fastAtt) * detector)
                                             : (fastRel * fastEnv + (1.0f - fastRel) * detector);
                slowEnv = detector > slowEnv ? (slowAtt * slowEnv + (1.0f - slowAtt) * detector)
                                             : (slowRel * slowEnv + (1.0f - slowRel) * detector);
                const float diff = juce::jlimit (-0.5f, 0.5f, fastEnv - slowEnv);
                const float transGain = juce::jlimit (0.35f, 2.2f, 1.0f + diff * params.transient * 6.5f);
                inL *= transGain;
                inR *= transGain;
            }

            // 2. Subtle Analog Drive (scales gently with Drive knob & Build)
            if (params.drive > 0.01f)
            {
                const float effectiveDrive = 1.0f + (driveGain - 1.0f) * (0.35f + 0.65f * b);
                inL = std::tanh (inL * effectiveDrive) / std::tanh (effectiveDrive);
                inR = std::tanh (inR * effectiveDrive) / std::tanh (effectiveDrive);
            }

            // Advance tempo phase
            phaseAccum += beatsPerSec / sampleRate;
            if (phaseAccum >= 16.0)
                phaseAccum -= 16.0;

            float procL = inL;
            float procR = inR;

            // 3. Mode-specific processing
            if (b > 0.001f)
            {
                if (params.mode == Mode::Club)
                {
                    const float cutoff = 24.0f * std::pow (58.0f, b); // 24 Hz -> ~1390 Hz
                    hpFilter.setCutoffFrequency (cutoff);
                    hpFilter.setResonance (0.707f + b * (1.8f + params.drive * 1.4f));
                    procL = hpFilter.processSample (0, procL);
                    procR = hpFilter.processSample (1, procR);

                    // Filtered noise riser above 45% build
                    if (b > 0.45f)
                    {
                        const float riserAmt = (b - 0.45f) / 0.55f;
                        const float n = nextWhiteNoise() * riserAmt * riserAmt * 0.07f;
                        procL += n;
                        procR += n;
                    }
                }
                else if (params.mode == Mode::Stutter)
                {
                    // Accelerating rhythmic gate: 1/4 -> 1/8 -> 1/16 -> 1/32
                    double div = 1.0;
                    if (b > 0.78f)      div = 8.0; // 1/32
                    else if (b > 0.52f) div = 4.0; // 1/16
                    else if (b > 0.26f) div = 2.0; // 1/8

                    const double frac = std::fmod (phaseAccum * div, 1.0);
                    const float targetGate = (frac < (0.55 - b * 0.12)) ? 1.0f : (1.0f - b * 0.92f);
                    gateSmoothed.setTargetValue (targetGate);
                    const float g = gateSmoothed.getNextValue();

                    const float cutoff = 25.0f * std::pow (24.0f, b);
                    hpFilter.setCutoffFrequency (cutoff);
                    hpFilter.setResonance (0.75f + b * 1.2f);
                    procL = hpFilter.processSample (0, procL) * g;
                    procR = hpFilter.processSample (1, procR) * g;
                }
                else if (params.mode == Mode::UkgChop)
                {
                    // Classic 2-step syncopated 16-step pattern
                    static constexpr std::array<int, 16> ukgPattern {
                        1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1
                    };
                    const int step = static_cast<int> (std::fmod (phaseAccum * 4.0, 16.0)) & 15;
                    const float stepGate = ukgPattern[static_cast<size_t> (step)] ? 1.0f : (1.0f - b * 0.88f);
                    gateSmoothed.setTargetValue (stepGate);
                    const float g = gateSmoothed.getNextValue();

                    const float centerHz = 320.0f * std::pow (6.5f, b);
                    bpFilter.setCutoffFrequency (centerHz);
                    bpFilter.setResonance (0.9f + b * 1.8f);
                    const float bpL = bpFilter.processSample (0, procL);
                    const float bpR = bpFilter.processSample (1, procR);

                    procL = juce::jmap (b * 0.75f, procL, bpL) * g;
                    procR = juce::jmap (b * 0.75f, procR, bpR) * g;
                }
                else if (params.mode == Mode::Tape)
                {
                    // Variable-speed tape slowdown buffer
                    tapeBufL[tapeWritePos] = procL;
                    tapeBufR[tapeWritePos] = procR;

                    const double speed = juce::jmax (0.12, 1.0 - static_cast<double> (b) * 0.82);
                    tapeReadPos += speed;
                    while (tapeReadPos >= static_cast<double> (delaySize))
                        tapeReadPos -= static_cast<double> (delaySize);

                    const size_t idx0 = static_cast<size_t> (tapeReadPos);
                    const size_t idx1 = (idx0 + 1) % delaySize;
                    const float frac = static_cast<float> (tapeReadPos - static_cast<double> (idx0));

                    const float tL = tapeBufL[idx0] + frac * (tapeBufL[idx1] - tapeBufL[idx0]);
                    const float tR = tapeBufR[idx0] + frac * (tapeBufR[idx1] - tapeBufR[idx0]);

                    tapeWritePos = (tapeWritePos + 1) % delaySize;

                    const float lpCut = 18000.0f * std::pow (0.022f, b); // 18kHz -> ~400Hz
                    lpFilter.setCutoffFrequency (juce::jlimit (260.0f, 18000.0f, lpCut));
                    lpFilter.setResonance (0.75f + b * 0.8f);

                    const float mixTape = juce::jlimit (0.0f, 1.0f, b * 1.4f);
                    const float hiss = nextWhiteNoise() * b * 0.006f;
                    procL = lpFilter.processSample (0, juce::jmap (mixTape, procL, tL) + hiss);
                    procR = lpFilter.processSample (1, juce::jmap (mixTape, procR, tR) + hiss);
                }
                else if (params.mode == Mode::Vortex)
                {
                    lfoPhase += (0.4 + b * 4.5) / sampleRate;
                    if (lfoPhase >= 1.0) lfoPhase -= 1.0;

                    const float mod = 0.5f + 0.5f * std::sin (static_cast<float> (lfoPhase * juce::MathConstants<double>::twoPi));
                    const float swirlHz = 220.0f + mod * (1800.0f * b + 400.0f);
                    bpFilter.setCutoffFrequency (swirlHz);
                    bpFilter.setResonance (1.0f + b * 2.4f);

                    const float vL = bpFilter.processSample (0, procL);
                    const float vR = bpFilter.processSample (1, procR);
                    const float panMod = std::sin (static_cast<float> (lfoPhase * juce::MathConstants<double>::twoPi)) * b * 0.35f;

                    procL = juce::jmap (b * 0.8f, procL, vL) * (1.0f - panMod);
                    procR = juce::jmap (b * 0.8f, procR, vR) * (1.0f + panMod);
                }
                else if (params.mode == Mode::Wash)
                {
                    const float cutoff = 22.0f * std::pow (35.0f, b);
                    hpFilter.setCutoffFrequency (cutoff);
                    hpFilter.setResonance (0.707f + b * 0.6f);
                    procL = hpFilter.processSample (0, procL);
                    procR = hpFilter.processSample (1, procR);
                }
            }
            else
            {
                // Keep tape read/write aligned when idle
                tapeBufL[tapeWritePos] = inL;
                tapeBufR[tapeWritePos] = inR;
                tapeReadPos = static_cast<double> (tapeWritePos);
                tapeWritePos = (tapeWritePos + 1) % delaySize;
            }

            // 4. Tempo-synced Ping-Pong Delay (used by Club, Stutter, Vortex, Wash)
            const size_t readPos = (delayWritePos + delaySize - dottedEighthSamples) % delaySize;
            const float delL = delayBufL[readPos];
            const float delR = delayBufR[readPos];

            const float delFb = (params.mode == Mode::Stutter || params.mode == Mode::Vortex)
                                    ? (b * 0.58f)
                                    : (b * 0.38f);
            delayBufL[delayWritePos] = (procL + delR * delFb) * wetCut;
            delayBufR[delayWritePos] = (procR + delL * delFb) * wetCut;
            delayWritePos = (delayWritePos + 1) % delaySize;

            const float delMix = (params.mode == Mode::Tape) ? 0.0f : (b * 0.35f * wetCut);
            wetL[i] = procL + delL * delMix;
            wetR[i] = procR + delR * delMix;

            // Keep dry signal for blending
            left[i] = inL;
            if (right != nullptr)
                right[i] = inR;
        }

        // 5. Apply Reverb to wetBuffer when active
        if (shapedBuild > 0.001f || wetCutSmoothed.isSmoothing())
        {
            juce::dsp::AudioBlock<float> wetBlock (wetBuffer);
            juce::dsp::ProcessContextReplacing<float> wetCtx (wetBlock);
            reverb.process (wetCtx);
        }
        else if (shouldFlushWet)
        {
            reverb.reset();
            std::fill (delayBufL.begin(), delayBufL.end(), 0.0f);
            std::fill (delayBufR.begin(), delayBufR.end(), 0.0f);
            shouldFlushWet = false;
        }

        // 6. Final Blend, Mid/Side Width, Drop Impact & Safety Limiter
        const float width = (params.mode == Mode::Wash)
                                ? (1.0f + shapedBuild * 0.25f)
                                : (1.0f - shapedBuild * 0.55f);

        for (int i = 0; i < numSamples; ++i)
        {
            const float b = shapedBuild;
            const float wetCut = wetCutSmoothed.getCurrentValue();
            const float outGain = outputGainSmoothed.getCurrentValue();

            float dryL = left[i];
            float dryR = right != nullptr ? right[i] : dryL;

            float outL = (b > 0.001f || wetCutSmoothed.isSmoothing())
                             ? juce::jmap (juce::jlimit (0.0f, 1.0f, b * 1.25f) * wetCut, dryL, wetL[i])
                             : dryL;
            float outR = (b > 0.001f || wetCutSmoothed.isSmoothing())
                             ? juce::jmap (juce::jlimit (0.0f, 1.0f, b * 1.25f) * wetCut, dryR, wetR[i])
                             : dryR;

            // Mid/Side Stereo Contouring
            const float mid  = 0.5f * (outL + outR);
            const float side = 0.5f * (outL - outR) * width;
            outL = mid + side;
            outR = mid - side;

            // Drop Impact Sub-Thump + Attack Snap
            if (impactTimer > 0.0f)
            {
                const float norm = impactTimer / 0.14f; // 1.0 -> 0.0
                const double freq = 38.0 + 36.0 * static_cast<double> (norm * norm);
                impactPhase += (freq * juce::MathConstants<double>::twoPi) / sampleRate;
                const float sub = static_cast<float> (std::sin (impactPhase)) * norm * norm * 0.24f;
                const float punchBoost = 1.0f + (norm > 0.78f ? 0.18f : 0.0f);
                outL = outL * punchBoost + sub;
                outR = outR * punchBoost + sub;
                impactTimer -= 1.0f / static_cast<float> (sampleRate);
            }

            // Output gain + gentle safety soft-clipper
            outL = std::tanh (outL * outGain);
            outR = std::tanh (outR * outGain);

            left[i] = outL;
            if (right != nullptr)
                right[i] = outR;
        }
    }

private:
    static float applyCurve (float x, Curve curve)
    {
        switch (curve)
        {
            case Curve::Exponential: return x * x;
            case Curve::SCurve:      return x * x * (3.0f - 2.0f * x);
            case Curve::Linear:
            default:                 return x;
        }
    }

    float nextWhiteNoise()
    {
        noiseState = noiseState * 1664525u + 1013904223u;
        return (static_cast<float> (noiseState >> 9) / 4194304.0f) - 1.0f;
    }

    double sampleRate = 44100.0;
    float lastBuild = 0.0f;
    bool shouldFlushWet = false;
    bool dropJustTriggered = false;

    juce::dsp::StateVariableTPTFilter<float> hpFilter;
    juce::dsp::StateVariableTPTFilter<float> lpFilter;
    juce::dsp::StateVariableTPTFilter<float> bpFilter;
    juce::dsp::Reverb reverb;

    juce::SmoothedValue<float> buildSmoothed;
    juce::SmoothedValue<float> wetCutSmoothed;
    juce::SmoothedValue<float> gateSmoothed;
    juce::SmoothedValue<float> outputGainSmoothed;

    juce::AudioBuffer<float> wetBuffer;

    std::vector<float> delayBufL, delayBufR;
    size_t delayWritePos = 0;

    std::vector<float> tapeBufL, tapeBufR;
    size_t tapeWritePos = 0;
    double tapeReadPos = 0.0;

    float fastAtt = 0.0f, fastRel = 0.0f, slowAtt = 0.0f, slowRel = 0.0f;
    float fastEnv = 0.0f, slowEnv = 0.0f;

    double phaseAccum = 0.0;
    double lfoPhase = 0.0;
    float impactTimer = 0.0f;
    double impactPhase = 0.0;
    uint32_t noiseState = 22222u;
};
