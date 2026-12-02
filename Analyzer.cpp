#include "Analyzer.h"
#include <cmath>
#include <algorithm>
#include <vector>

namespace
{
    // ---------- helpers ----------
    using Frames = std::vector<std::vector<float>>;

    // Magnitude spectra of a mono signal. Returns one vector of (N/2+1) bins per frame.
    Frames computeSpectra (const std::vector<float>& mono, int order, int hop)
    {
        const int N = 1 << order;
        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window ((size_t) N, juce::dsp::WindowingFunction<float>::hann);

        Frames out;
        std::vector<float> buf ((size_t) N * 2);

        for (size_t pos = 0; pos + (size_t) N <= mono.size(); pos += (size_t) hop)
        {
            std::fill (buf.begin(), buf.end(), 0.0f);
            std::copy (mono.begin() + (long) pos, mono.begin() + (long) pos + N, buf.begin());
            window.multiplyWithWindowingTable (buf.data(), (size_t) N);
            fft.performFrequencyOnlyForwardTransform (buf.data());
            out.emplace_back (buf.begin(), buf.begin() + N / 2 + 1);
        }
        return out;
    }

    // ---------- BPM ----------
    double estimateBpm (const std::vector<float>& mono, double sr)
    {
        const int order = 10, hop = 512;               // 1024-pt FFT, 512 hop
        auto spectra = computeSpectra (mono, order, hop);
        if (spectra.size() < 200) return 0.0;

        // Spectral-flux onset envelope
        std::vector<float> flux (spectra.size(), 0.0f);
        std::vector<float> prev (spectra[0].size(), 0.0f);
        for (size_t i = 0; i < spectra.size(); ++i)
        {
            float f = 0.0f;
            for (size_t k = 0; k < spectra[i].size(); ++k)
            {
                float m = std::log1p (10.0f * spectra[i][k]);
                f += std::max (0.0f, m - prev[k]);
                prev[k] = m;
            }
            flux[i] = f;
        }

        // Remove local mean so only peaks (beats) remain
        const int w = 16;
        std::vector<float> env (flux.size());
        for (size_t i = 0; i < flux.size(); ++i)
        {
            size_t a = i > (size_t) w ? i - (size_t) w : 0;
            size_t b = std::min (flux.size() - 1, i + (size_t) w);
            float mean = 0; for (size_t j = a; j <= b; ++j) mean += flux[j];
            mean /= (float) (b - a + 1);
            env[i] = std::max (0.0f, flux[i] - mean);
        }

        const double fps = sr / hop;
        const int maxLag = (int) std::ceil (fps * 60.0 / 60.0) * 4 + 4; // enough for 4x of a 60 bpm lag
        std::vector<double> ac ((size_t) maxLag + 1, 0.0);
        for (int lag = 0; lag <= maxLag; ++lag)
        {
            double s = 0;
            for (size_t i = 0; i + (size_t) lag < env.size(); ++i) s += (double) env[i] * env[i + (size_t) lag];
            ac[(size_t) lag] = s / (double) (env.size() - (size_t) lag);
        }
        if (ac[0] <= 0) return 0.0;

        auto acAt = [&] (double lag)
        {
            if (lag >= maxLag) return 0.0;
            int i = (int) lag; double fr = lag - i;
            return ac[(size_t) i] * (1 - fr) + ac[(size_t) i + 1] * fr;
        };

        double bestBpm = 0, bestScore = -1;
        for (double bpm = 70.0; bpm <= 180.0; bpm += 0.25)
        {
            double lag = fps * 60.0 / bpm;
            // reward harmonics (2x, 4x lag) -> more stable tempo pick
            double score = acAt (lag) + 0.5 * acAt (lag * 2.0) + 0.25 * acAt (lag * 4.0);
            // gentle prior toward 120 bpm (log-gaussian)
            double o = std::log2 (bpm / 120.0);
            score *= std::exp (-0.5 * (o * o) / (0.8 * 0.8));
            if (score > bestScore) { bestScore = score; bestBpm = bpm; }
        }
        return bestBpm;
    }

    // ---------- Key ----------
    const char* noteNames[12] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
    const int majorCamelot[12] = { 8,3,10,5,12,7,2,9,4,11,6,1 };
    const int minorCamelot[12] = { 5,12,7,2,9,4,11,6,1,8,3,10 };

    // Krumhansl-Kessler profiles
    const double majorProfile[12] = { 6.35,2.23,3.48,2.33,4.38,4.09,2.52,5.19,2.39,3.66,2.29,2.88 };
    const double minorProfile[12] = { 6.33,2.68,3.52,5.38,2.60,3.53,2.54,4.75,3.98,2.69,3.34,3.17 };

    double pearson (const double* a, const double* b)
    {
        double ma = 0, mb = 0;
        for (int i = 0; i < 12; ++i) { ma += a[i]; mb += b[i]; }
        ma /= 12; mb /= 12;
        double num = 0, da = 0, db = 0;
        for (int i = 0; i < 12; ++i)
        {
            num += (a[i] - ma) * (b[i] - mb);
            da  += (a[i] - ma) * (a[i] - ma);
            db  += (b[i] - mb) * (b[i] - mb);
        }
        return (da > 0 && db > 0) ? num / std::sqrt (da * db) : 0.0;
    }

    void estimateKey (const std::vector<float>& mono, double sr, juce::String& keyOut, juce::String& camelotOut)
    {
        const int order = 13, hop = 4096;               // 8192-pt FFT
        const int N = 1 << order;
        auto spectra = computeSpectra (mono, order, hop);

        double chroma[12] = {};
        for (auto& sp : spectra)
        {
            double frame[12] = {}, total = 0;
            for (int k = 1; k < (int) sp.size(); ++k)
            {
                double f = k * sr / N;
                if (f < 65.0 || f > 2100.0) continue;
                int midi = (int) std::lround (69.0 + 12.0 * std::log2 (f / 440.0));
                int pc = ((midi % 12) + 12) % 12;
                frame[pc] += sp[(size_t) k];
                total += sp[(size_t) k];
            }
            if (total <= 0) continue;
            for (int i = 0; i < 12; ++i) chroma[i] += frame[i] / total; // per-frame normalise
        }

        double best = -2; int bestTonic = 0; bool bestMajor = true;
        for (int tonic = 0; tonic < 12; ++tonic)
        {
            double rotMaj[12], rotMin[12];
            for (int i = 0; i < 12; ++i)
            {
                rotMaj[i] = majorProfile[((i - tonic) + 12) % 12];
                rotMin[i] = minorProfile[((i - tonic) + 12) % 12];
            }
            double cMaj = pearson (chroma, rotMaj), cMin = pearson (chroma, rotMin);
            if (cMaj > best) { best = cMaj; bestTonic = tonic; bestMajor = true; }
            if (cMin > best) { best = cMin; bestTonic = tonic; bestMajor = false; }
        }

        keyOut = juce::String (noteNames[bestTonic]) + (bestMajor ? " major" : " minor");
        camelotOut = juce::String (bestMajor ? majorCamelot[bestTonic] : minorCamelot[bestTonic]) + (bestMajor ? "B" : "A");
    }
}

AnalysisResult analyseFile (const juce::File& file)
{
    AnalysisResult r;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr) { r.error = "Couldn't decode audio file"; return r; }

    const double sr = reader->sampleRate;
    const juce::int64 total = reader->lengthInSamples;
    const juce::int64 want = std::min<juce::int64> (total, (juce::int64) (120.0 * sr)); // analyse up to 2 min from the middle
    const juce::int64 start = (total - want) / 2;
    if (want < (juce::int64) (5.0 * sr)) { r.error = "Audio too short to analyse"; return r; }

    const int chans = (int) std::min<unsigned> (2, reader->numChannels);
    juce::AudioBuffer<float> buf (chans, (int) want);
    reader->read (&buf, 0, (int) want, start, true, chans > 1);

    std::vector<float> mono ((size_t) want, 0.0f);
    for (int c = 0; c < chans; ++c)
    {
        auto* d = buf.getReadPointer (c);
        for (int i = 0; i < (int) want; ++i) mono[(size_t) i] += d[i] / (float) chans;
    }

    r.bpm = estimateBpm (mono, sr);
    estimateKey (mono, sr, r.key, r.camelot);
    r.ok = true;
    return r;
}
