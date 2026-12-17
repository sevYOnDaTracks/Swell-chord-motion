#include "BasicPitch.h"
#include "OnnxLite.h"

#include <algorithm>
#include <cmath>
#include <queue>
#include <stdexcept>
#include <string>
#include <thread>

namespace swell::capture
{
namespace
{
constexpr int keptFrames = BasicPitch::framesPerWindow - BasicPitch::overlapFrames;   // 142 per window

size_t outputIndex (const OnnxLite& model, const char* suffix)
{
    const auto& names = model.outputNames();
    for (size_t k = 0; k < names.size(); ++k)
        if (names[k].size() >= 2 && names[k].compare (names[k].size() - 2, 2, suffix) == 0)
            return k;
    throw std::runtime_error (std::string ("basic pitch: no output ") + suffix);
}

double besselI0 (double x)
{
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 64; ++k)
    {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        if (term < sum * 1.0e-16) break;
    }
    return sum;
}
} // namespace

//==============================================================================
double Activations::frameSeconds (int frame) const
{
    // Each window gives its frames 15 to 156; window w starts w * windowHop samples into the audio
    const int window = frame / keptFrames, inWindow = frame % keptFrames;
    return ((double) window * BasicPitch::windowHop + (double) inWindow * BasicPitch::hop) / BasicPitch::sampleRate;
}

NoteSettings NoteSettings::forSensitivity (int level)
{
    NoteSettings s;
    if (level <= 0) { s.onsetThreshold = 0.6f; s.frameThreshold = 0.4f; }
    else if (level >= 2) { s.onsetThreshold = 0.4f; s.frameThreshold = 0.22f; s.minNoteFrames = 8; }
    return s;
}

BasicPitch::BasicPitch (const void* modelData, size_t modelSize)
    : model (std::make_unique<OnnxLite> (modelData, modelSize))
{
}

BasicPitch::~BasicPitch() = default;

Activations BasicPitch::predict (const std::vector<float>& audio, int threads, const std::function<bool (float)>& progress) const
{
    Activations result;
    if (audio.empty()) return result;

    // Half the overlap of silence first, like get_audio_input()
    std::vector<float> padded ((size_t) (overlapFrames * hop / 2), 0.0f);
    padded.insert (padded.end(), audio.begin(), audio.end());
    const int windows = (int) ((padded.size() + windowHop - 1) / windowHop);

    const size_t noteOut = outputIndex (*model, ":1"), onsetOut = outputIndex (*model, ":2");
    std::vector<std::vector<float>> notes ((size_t) windows), onsets ((size_t) windows);
    std::atomic<int> next { 0 }, done { 0 };
    std::atomic<bool> cancelled { false };
    std::string failure;
    std::atomic<bool> failed { false };

    auto work = [&] (bool reports)
    {
        for (int w; ! cancelled && (w = next++) < windows;)
        {
            try
            {
                auto input = Tensor::floats ({ 1, windowSamples, 1 });
                const size_t from = (size_t) w * windowHop;
                const size_t count = std::min<size_t> ((size_t) windowSamples, padded.size() - from);
                std::copy_n (padded.begin() + (std::ptrdiff_t) from, count, input.f.begin());
                auto outputs = model->run (input);
                notes[(size_t) w] = std::move (outputs[noteOut].f);
                onsets[(size_t) w] = std::move (outputs[onsetOut].f);
            }
            catch (const std::exception& e)
            {
                if (! failed.exchange (true)) failure = e.what();
                cancelled = true;
            }
            ++done;
            if (reports && progress && ! progress ((float) done / (float) windows)) cancelled = true;
        }
    };

    std::vector<std::thread> helpers;
    for (int t = 1; t < std::clamp (threads, 1, windows); ++t)
        helpers.emplace_back (work, false);
    work (true);
    for (auto& h : helpers) h.join();
    if (failed) throw std::runtime_error (failure);
    if (cancelled) return result;
    if (progress) progress (1.0f);

    // unwrap_output(): drop half the overlap on each side, keep what the audio covers
    const int total = (int) ((double) audio.size() / windowHop * keptFrames);
    result.frames = std::min (total, windows * keptFrames);
    result.note.resize ((size_t) result.frames * keys);
    result.onset.resize ((size_t) result.frames * keys);
    for (int f = 0; f < result.frames; ++f)
    {
        const auto w = (size_t) (f / keptFrames);
        const size_t row = (size_t) (f % keptFrames + overlapFrames / 2) * keys;
        std::copy_n (notes[w].begin() + (std::ptrdiff_t) row, keys, result.note.begin() + (std::ptrdiff_t) f * keys);
        std::copy_n (onsets[w].begin() + (std::ptrdiff_t) row, keys, result.onset.begin() + (std::ptrdiff_t) f * keys);
    }
    return result;
}

//==============================================================================
std::vector<DetectedNote> BasicPitch::notes (const Activations& act, const NoteSettings& s)
{
    std::vector<DetectedNote> result;
    const int T = act.frames;
    if (T < 3) return result;
    constexpr int K = keys;
    auto at = [] (int t, int k) { return (size_t) t * (size_t) keys + (size_t) k; };

    std::vector<float> frames = act.note, onsets = act.onset;
    // constrain_frequency()
    const int minK = std::clamp (s.minPitch - lowestPitch, 0, K), maxK = std::clamp (s.maxPitch - lowestPitch + 1, 0, K);
    for (int t = 0; t < T; ++t)
        for (int k = 0; k < K; ++k)
            if (k < minK || k >= maxK) frames[at (t, k)] = onsets[at (t, k)] = 0.0f;

    if (s.inferOnsets)
    {
        // get_infered_onsets(): onsets also where the frame activation jumps up over 1 and 2 frames
        std::vector<float> diff ((size_t) T * K, 0.0f);
        float maxDiff = 0.0f, maxOnset = 0.0f;
        for (int t = 0; t < T; ++t)
            for (int k = 0; k < K; ++k)
            {
                maxOnset = std::max (maxOnset, onsets[at (t, k)]);
                if (t < 2) continue;
                const float d = std::max (0.0f, std::min (frames[at (t, k)] - frames[at (t - 1, k)],
                                                          frames[at (t, k)] - frames[at (t - 2, k)]));
                diff[at (t, k)] = d;
                maxDiff = std::max (maxDiff, d);
            }
        if (maxDiff > 0.0f)
            for (size_t n = 0; n < diff.size(); ++n)
                onsets[n] = std::max (onsets[n], maxOnset * diff[n] / maxDiff);
    }

    // Onset peaks over time (scipy argrelmax on axis 0), latest first, higher keys first
    std::vector<std::pair<int, int>> peaks;
    for (int t = T - 2; t >= 1; --t)
        for (int k = K - 1; k >= 0; --k)
        {
            const float v = onsets[at (t, k)];
            if (v > onsets[at (t - 1, k)] && v > onsets[at (t + 1, k)] && v >= s.onsetThreshold)
                peaks.emplace_back (t, k);
        }

    std::vector<float> remaining = frames;
    constexpr int energyTolerance = 11;
    auto clearAround = [&] (int t, int k)
    {
        remaining[at (t, k)] = 0.0f;
        if (k < K - 1) remaining[at (t, k + 1)] = 0.0f;
        if (k > 0) remaining[at (t, k - 1)] = 0.0f;
    };
    auto meanOf = [&] (int from, int to, int k)
    {
        double sum = 0.0;
        for (int t = from; t < to; ++t) sum += frames[at (t, k)];
        return (float) (sum / std::max (1, to - from));
    };
    auto add = [&] (int from, int to, int k)
    {
        result.push_back ({ act.frameSeconds (from), act.frameSeconds (to), k + lowestPitch, meanOf (from, to, k) });
    };

    for (const auto& [start, k] : peaks)
    {
        if (start >= T - 1) continue;
        int i = start + 1, below = 0;
        while (i < T - 1 && below < energyTolerance)
        {
            below = remaining[at (i, k)] < s.frameThreshold ? below + 1 : 0;
            ++i;
        }
        i -= below;
        if (i - start <= s.minNoteFrames) continue;
        for (int t = start; t < i; ++t) clearAround (t, k);
        add (start, i, k);
    }

    if (s.melodiaTrick)
    {
        // Notes with no onset: grow from the strongest remaining frame, both ways. The heap gives
        // numpy's argmax order (largest value, then first index); cleared cells are skipped.
        using Cell = std::pair<float, int>;
        auto later = [] (const Cell& a, const Cell& b) { return a.first != b.first ? a.first < b.first : a.second > b.second; };
        std::priority_queue<Cell, std::vector<Cell>, decltype (later)> heap (later);
        for (int n = 0; n < T * K; ++n)
            if (remaining[(size_t) n] > s.frameThreshold) heap.emplace (remaining[(size_t) n], n);

        while (! heap.empty())
        {
            const auto [value, n] = heap.top();
            heap.pop();
            if (remaining[(size_t) n] != value) continue;   // cleared since
            const int mid = n / K, k = n % K;
            remaining[(size_t) n] = 0.0f;

            int i = mid + 1, below = 0;
            while (i < T - 1 && below < energyTolerance)
            {
                below = remaining[at (i, k)] < s.frameThreshold ? below + 1 : 0;
                clearAround (i, k);
                ++i;
            }
            const int end = i - 1 - below;

            i = mid - 1;
            below = 0;
            while (i > 0 && below < energyTolerance)
            {
                below = remaining[at (i, k)] < s.frameThreshold ? below + 1 : 0;
                clearAround (i, k);
                --i;
            }
            const int begin = i + 1 + below;

            if (end - begin <= s.minNoteFrames) continue;
            add (begin, end, k);
        }
    }
    return result;
}

//==============================================================================
std::vector<float> resample (const float* input, size_t length, double fromRate, double toRate)
{
    if (length == 0 || fromRate <= 0.0 || toRate <= 0.0) return {};
    if (std::abs (fromRate - toRate) < 1.0e-9) return { input, input + length };

    constexpr double zeroCrossings = 32.0, beta = 8.6, rolloff = 0.95;
    constexpr int resolution = 512;
    const double ratio = toRate / fromRate;
    const double cutoff = std::min (1.0, ratio) * rolloff;
    const int half = (int) std::ceil (zeroCrossings / std::min (1.0, ratio));

    // Kernel against the distance in input samples, sampled finely and read with linear interpolation
    std::vector<double> table ((size_t) half * resolution + 2, 0.0);
    const double norm = besselI0 (beta);
    for (size_t n = 0; n < table.size(); ++n)
    {
        const double d = (double) n / resolution;
        const double x = cutoff * d * 3.14159265358979323846;
        const double sinc = d == 0.0 ? 1.0 : std::sin (x) / x;
        const double r = d / half;
        table[n] = r >= 1.0 ? 0.0 : cutoff * sinc * besselI0 (beta * std::sqrt (1.0 - r * r)) / norm;
    }

    const auto outLength = (size_t) std::ceil ((double) length * ratio);
    std::vector<float> out (outLength);
    for (size_t j = 0; j < outLength; ++j)
    {
        const double t = (double) j / ratio;
        const auto centre = (long long) std::floor (t);
        double sum = 0.0;
        for (long long k = std::max (0LL, centre - half + 1); k <= std::min ((long long) length - 1, centre + half); ++k)
        {
            const double pos = std::abs (t - (double) k) * resolution;
            const auto idx = (size_t) pos;
            if (idx + 1 >= table.size()) continue;
            const double frac = pos - (double) idx;
            sum += input[k] * (table[idx] + frac * (table[idx + 1] - table[idx]));
        }
        out[j] = (float) sum;
    }
    return out;
}
} // namespace swell::capture
