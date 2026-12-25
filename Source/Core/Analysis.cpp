#include "Analysis.h"
#include "NameParser.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace cw
{
using juce::String;
constexpr int thumbSize = 96;
constexpr double pi = juce::MathConstants<double>::pi;

void registerFormats (juce::AudioFormatManager& m)
{
    // The first format that accepts a file wins. MP3 goes before Windows Media, which also claims
    // it, so MP3 files read the same way and at the same length on every computer.
    m.registerFormat (new juce::WavAudioFormat(), true);
    m.registerFormat (new juce::AiffAudioFormat(), false);
    m.registerFormat (new juce::FlacAudioFormat(), false);
    m.registerFormat (new juce::OggVorbisAudioFormat(), false);
    m.registerFormat (new juce::MP3AudioFormat(), false);
   #if JUCE_WINDOWS && JUCE_USE_WINDOWS_MEDIA_FORMAT
    m.registerFormat (new juce::WindowsMediaAudioFormat(), false);
   #endif
}

namespace
{
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double process (double x) { const auto y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }

        static Biquad lowPass (double fs, double f, double q)
        {
            const auto k = std::tan (pi * f / fs), n = 1 / (1 + k / q + k * k);
            Biquad r; r.b0 = k * k * n; r.b1 = 2 * r.b0; r.b2 = r.b0;
            r.a1 = 2 * (k * k - 1) * n; r.a2 = (1 - k / q + k * k) * n; return r;
        }
        // The two ITU-R BS.1770 K-weighting stages, recomputed for the file's own sample rate.
        static Biquad kShelf (double fs)
        {
            const double vh = std::pow (10.0, 3.999843853973347 / 20), vb = std::pow (vh, 0.4996667741545416), q = 0.7071752369554196;
            const auto k = std::tan (pi * 1681.974450955533 / fs), n = 1 / (1 + k / q + k * k);
            Biquad r; r.b0 = (vh + vb * k / q + k * k) * n; r.b1 = 2 * (k * k - vh) * n; r.b2 = (vh - vb * k / q + k * k) * n;
            r.a1 = 2 * (k * k - 1) * n; r.a2 = (1 - k / q + k * k) * n; return r;
        }
        static Biquad kHighPass (double fs)
        {
            const double q = 0.5003270373238773; const auto k = std::tan (pi * 38.13547087602444 / fs), n = 1 / (1 + k / q + k * k);
            Biquad r; r.b0 = 1; r.b1 = -2; r.b2 = 1; r.a1 = 2 * (k * k - 1) * n; r.a2 = (1 - k / q + k * k) * n; return r;
        }
    };

    /** Integrated loudness with the standard -70 LUFS and relative -10 LU gates. */
    class Loudness
    {
    public:
        Loudness (double fs, int channels) : hop (std::max (1, (int) (fs / 10))), stages ((size_t) channels)
        {
            for (auto& s : stages) s = { Biquad::kShelf (fs), Biquad::kHighPass (fs) };
        }
        void add (const float* const* data, int channels, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                for (int c = 0; c < channels; ++c)
                {
                    auto& s = stages[(size_t) c];
                    const auto y = s.second.process (s.first.process (data[c][i]));
                    sum += y * y;
                }
                total++;
                if (++count == hop) { hops.push_back (sum / hop); all += sum; sum = 0; count = 0; }
            }
        }
        float result()
        {
            all += sum;
            auto lufs = [] (double p) { return p > 1e-12 ? -0.691 + 10 * std::log10 (p) : -100.0; };
            if (hops.size() < 4) return (float) lufs (total > 0 ? all / (double) total : 0);     // shorter than one 400 ms block

            std::vector<double> blocks;
            for (size_t i = 3; i < hops.size(); ++i) blocks.push_back ((hops[i] + hops[i - 1] + hops[i - 2] + hops[i - 3]) / 4);
            auto gated = [&] (double gate)
            {
                double t = 0; int n = 0;
                for (auto b : blocks) if (lufs (b) > gate) { t += b; ++n; }
                return n ? t / n : 0.0;
            };
            const auto first = gated (-70);
            return first <= 0 ? -100.0f : (float) lufs (gated (lufs (first) - 10));
        }
    private:
        int hop, count = 0; juce::int64 total = 0; double sum = 0, all = 0;
        std::vector<std::pair<Biquad, Biquad>> stages; std::vector<double> hops;
    };

    /** Streams any sample rate down to analysisRate: 4th-order low-pass, then linear pick. */
    class Downsampler
    {
    public:
        explicit Downsampler (double fs) : step (fs / analysisRate)
        {
            const auto cut = std::min (4600.0, fs * 0.45);
            a = Biquad::lowPass (fs, cut, 0.5412); b = Biquad::lowPass (fs, cut, 1.3066);
        }
        void add (double x, std::vector<float>& out)
        {
            x = b.process (a.process (x));
            while (next <= pos) { out.push_back ((float) (last + (x - last) * (next - (pos - 1)))); next += step; }
            last = x; pos += 1;
        }
    private:
        Biquad a, b; double step, next = 0, pos = 0, last = 0;
    };

    std::vector<float> hann (int n)
    {
        std::vector<float> w ((size_t) n);
        for (int i = 0; i < n; ++i) w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * pi * i / n));
        return w;
    }

    /** MP3 encoders add silence at both ends and note how much in a LAME header. Without removing it
        a loop looks up to 50 ms too long, enough to spoil its tempo. Returns 0 when not recorded. */
    double trueMp3Length (const juce::File& f)
    {
        juce::FileInputStream in (f);
        juce::MemoryBlock data;
        char id3[10] {};
        if (! in.openedOk() || in.read (id3, 10) != 10) return 0;
        juce::int64 start = 0;
        if (memcmp (id3, "ID3", 3) == 0) start = 10 + ((id3[6] & 127) << 21 | (id3[7] & 127) << 14 | (id3[8] & 127) << 7 | (id3[9] & 127));
        in.setPosition (start);
        in.readIntoMemoryBlock (data, 4096);
        const auto* p = static_cast<const juce::uint8*> (data.getData());
        const auto size = (int) data.getSize();
        for (int i = 0; i + 156 < size; ++i)
        {
            if (memcmp (p + i, "Info", 4) != 0 && memcmp (p + i, "Xing", 4) != 0) continue;
            const auto flags = juce::ByteOrder::bigEndianInt (p + i + 4);
            if ((flags & 1) == 0) return 0;
            const auto frames = (double) juce::ByteOrder::bigEndianInt (p + i + 8);
            const auto* lame = p + i + 8 + 4 + ((flags & 2) ? 4 : 0) + ((flags & 4) ? 100 : 0) + ((flags & 8) ? 4 : 0);
            if (lame + 24 > p + size || lame[0] != 'L') return 0;
            const int delay = lame[21] << 4 | lame[22] >> 4, padding = (lame[22] & 15) << 8 | lame[23];
            int sync = i; while (sync > 0 && ! (p[sync] == 0xff && (p[sync + 1] & 0xe0) == 0xe0)) --sync;
            const int version = (p[sync + 1] >> 3) & 3, rateIndex = (p[sync + 2] >> 2) & 3;
            static const int rates[] { 44100, 48000, 32000, 0 };
            if (rates[rateIndex] == 0) return 0;
            const double rate = rates[rateIndex] / (version == 3 ? 1.0 : version == 2 ? 2.0 : 4.0), perFrame = version == 3 ? 1152 : 576;
            return (frames * perFrame - delay - padding) / rate;
        }
        return 0;
    }

    /** Tempo and key that audio editors and stores write into MP3 files (ID3v2.3/2.4 TBPM and TKEY). */
    void readId3 (const juce::File& f, double& bpm, int& keyOut)
    {
        juce::FileInputStream in (f);
        char head[10];
        if (! in.openedOk() || in.read (head, 10) != 10 || memcmp (head, "ID3", 3) != 0 || head[3] < 3) return;
        auto u8 = [] (char c) { return (juce::uint32) (juce::uint8) c; };
        auto size = [&] (const char* p, int shift) { return u8 (p[0]) << (3 * shift) | u8 (p[1]) << (2 * shift) | u8 (p[2]) << shift | u8 (p[3]); };
        const auto end = std::min<juce::int64> (10 + (juce::int64) size (head + 6, 7), in.getTotalLength());

        while (in.getPosition() + 10 < end)
        {
            char frame[10];
            if (in.read (frame, 10) != 10 || frame[0] == 0) return;
            const auto len = (juce::int64) size (frame + 4, head[3] == 4 ? 7 : 8);
            if (len <= 0 || in.getPosition() + len > end) return;
            const bool isBpm = memcmp (frame, "TBPM", 4) == 0, isKey = memcmp (frame, "TKEY", 4) == 0;
            if ((isBpm || isKey) && len < 64)
            {
                char raw[64] {}; in.read (raw, (int) len);
                String text;    // the wanted values are ASCII in every encoding, so drop everything else
                for (int i = 1; i < len; ++i) if (raw[i] > 31 && raw[i] < 127) text << raw[i];
                if (isBpm) bpm = text.getDoubleValue(); else keyOut = key::parse (text);
            }
            else in.setPosition (in.getPosition() + len);
        }
    }
}

//==============================================================================
double detectTempo (const std::vector<float>& x, double fullLength)
{
    constexpr int order = 9, size = 1 << order, hop = 64;
    const int frames = ((int) x.size() - size) / hop;
    const double rate = analysisRate / hop;
    if (frames < (int) (rate * 1.2)) return 0;

    // Onset strength: how much each band's log energy rises between frames.
    juce::dsp::FFT fft (order);
    const auto window = hann (size);
    std::vector<float> buf (size * 2), prev (size / 2, 0.0f), onset ((size_t) frames);
    for (int f = 0; f < frames; ++f)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < size; ++i) buf[(size_t) i] = x[(size_t) (f * hop + i)] * window[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        float rise = 0;
        for (size_t i = 1; i < size / 2; ++i)
        {
            const auto v = std::log1p (20.0f * buf[i]);
            if (f > 0) rise += std::max (0.0f, v - prev[i]);
            prev[i] = v;
        }
        onset[(size_t) f] = rise;
    }

    // Remove the local average so sustained sounds do not look rhythmic.
    std::vector<float> env ((size_t) frames);
    const int half = (int) (rate * 0.2);
    std::vector<double> sums ((size_t) frames + 1, 0.0);
    for (int i = 0; i < frames; ++i) sums[(size_t) i + 1] = sums[(size_t) i] + onset[(size_t) i];
    for (int i = 0; i < frames; ++i)
    {
        const int a = std::max (0, i - half), b = std::min (frames, i + half + 1);
        env[(size_t) i] = std::max (0.0f, onset[(size_t) i] - (float) ((sums[(size_t) b] - sums[(size_t) a]) / (b - a)));
    }

    // One hit, or a slow swell, has no tempo however round its length is. Ask for at least four
    // separate attacks, spread over the file, each a jump in level you could hear. (A ringing
    // cymbal flickers constantly, but never by this much.)
    std::vector<float> level ((size_t) frames), bright ((size_t) frames);
    for (int f = 0; f < frames; ++f)
    {
        double e = 1e-9, d = 1e-9;
        for (int i = 1; i < 256; ++i)
        {
            const auto v = x[(size_t) (f * hop + i + 128)], u = x[(size_t) (f * hop + i + 127)];
            e += v * v; d += (v - u) * (v - u);
        }
        level[(size_t) f] = (float) (10 * std::log10 (e)); bright[(size_t) f] = (float) (10 * std::log10 (d));
    }
    const auto loudest = *std::max_element (level.begin(), level.end()), brightest = *std::max_element (bright.begin(), bright.end());
    if (loudest < -31) return 0;      // about -55 dBFS: near silence
    auto jumps = [&] (const std::vector<float>& v, float top, int i)
    {
        float before = 100, after = -100;
        for (int k = std::max (0, i - 7); k <= std::max (0, i - 1); ++k) before = std::min (before, v[(size_t) k]);
        for (int k = i; k < std::min (frames, i + 6); ++k) after = std::max (after, v[(size_t) k]);
        return after > top - 26 && after - before > 3.5f;
    };
    const auto strongest = *std::max_element (env.begin(), env.end());
    int attacks = 0, firstAttack = -1, lastAttack = -1000;
    for (int i = 1; i + 1 < frames; ++i)
        if (env[(size_t) i] > strongest * 0.22f && env[(size_t) i] >= env[(size_t) i - 1] && env[(size_t) i] > env[(size_t) i + 1] && i - lastAttack > rate * 0.07
            && (jumps (level, loudest, i) || jumps (bright, brightest, i)))
        {
            ++attacks; lastAttack = i;
            if (firstAttack < 0) firstAttack = i;
        }
    if (attacks < 4 || lastAttack - firstAttack < frames * 0.4) return 0;

    // Slight blur, so hits a few ms off the grid still line up.
    for (int pass = 0; pass < 2; ++pass)
        for (int i = frames - 2; i > 0; --i)
            env[(size_t) i] = 0.25f * env[(size_t) i - 1] + 0.5f * env[(size_t) i] + 0.25f * env[(size_t) i + 1];

    const int maxLag = std::min (frames - 1, (int) (rate * 4.2));
    std::vector<double> acf ((size_t) maxLag + 2, 0.0);
    double energy = 1e-9;
    for (auto v : env) energy += (double) v * v;
    energy /= frames;
    for (int lag = 1; lag <= maxLag; ++lag)
    {
        double s = 0;
        for (int i = 0; i + lag < frames; ++i) s += (double) env[(size_t) i] * env[(size_t) (i + lag)];
        acf[(size_t) lag] = s / (frames - lag) / energy;
    }
    auto at = [&] (double lag)
    {
        const auto i = (int) lag;
        return i + 1 > maxLag ? -1.0 : acf[(size_t) i] + (acf[(size_t) i + 1] - acf[(size_t) i]) * (lag - i);
    };
    // A real beat also repeats at 2 and 4 beats. The mild curve prefers everyday tempos on ties.
    auto score = [&] (double bpm)
    {
        const auto lag = rate * 60 / bpm;
        double s = 0, w = 0;
        for (auto [mult, weight] : std::initializer_list<std::pair<double, double>> { { 1.0, 1.0 }, { 2.0, 0.9 }, { 4.0, 0.8 }, { 0.5, 0.35 } })
            if (const auto v = at (lag * mult); v >= 0) { s += v * weight; w += weight; }
        const auto octaves = std::log2 (bpm / 112.0);
        return w > 0 ? s / w * std::exp (-0.5 * octaves * octaves / 0.49) : 0.0;
    };

    double best = 0, bestScore = 0;
    for (double b = 62; b <= 190; b *= 1.0025)
        if (const auto s = score (b); s > bestScore) { bestScore = s; best = b; }
    if (bestScore < 0.2) return 0;

    // A cut loop is a whole number of beats long, which pins the tempo far more exactly than
    // the audio alone. Use it when a musical loop length agrees with what was heard.
    double loopBpm = 0, loopScore = 0;
    for (int beats : { 2, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128 })
    {
        const auto b = 60.0 * beats / fullLength;
        if (b < 62 || b > 190) continue;
        const auto s = score (b) * (beats == 6 || beats == 12 || beats == 24 || beats == 48 || beats == 96 ? 0.85 : 1.0);
        if (s > loopScore) { loopScore = s; loopBpm = b; }
    }
    if (loopScore > bestScore * 0.72) return loopBpm;

    return std::round (best * 10) / 10;
}

//==============================================================================
int keyFromPitchClasses (const double (&w)[12], double& margin)
{
    // Albrecht & Shanahan (2013) key profiles.
    static const double major[] { .238, .006, .111, .006, .137, .094, .016, .214, .009, .080, .008, .081 };
    static const double minor[] { .220, .006, .104, .123, .019, .103, .012, .214, .062, .022, .061, .052 };
    double mean = 0; for (auto v : w) mean += v / 12;
    double scores[24];
    for (int k = 0; k < 24; ++k)
    {
        const auto* p = k < 12 ? major : minor;
        double xy = 0, xx = 1e-12, yy = 1e-12;
        for (int i = 0; i < 12; ++i)
        {
            const auto a = w[(i + k) % 12] - mean, b = p[i] - 1.0 / 12;
            xy += a * b; xx += a * a; yy += b * b;
        }
        scores[k] = xy / std::sqrt (xx * yy);
    }
    const auto top = (int) (std::max_element (scores, scores + 24) - scores);
    double second = -1;
    for (int k = 0; k < 24; ++k) if (k != top) second = std::max (second, scores[k]);
    margin = scores[top] < 0.55 ? 0 : scores[top] - second;
    return top;
}

int detectKey (const std::vector<float>& x)
{
    constexpr int order = 13, size = 1 << order, hop = size / 4;
    if (x.size() < (size_t) (analysisRate * 0.8)) return key::none;

    juce::dsp::FFT fft (order);
    const auto window = hann (size);
    std::vector<float> buf (size * 2);
    double chroma[12] {}, tonal = 0, total = 0;

    for (size_t start = 0; start == 0 || start + size / 2 < x.size(); start += hop)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (size_t i = 0; i < size && start + i < x.size(); ++i) buf[i] = x[start + i] * window[i];
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);

        double frame[12] {}, frameSum = 1e-9;
        const int lo = (int) (60 * size / analysisRate), hi = (int) (2200 * size / analysisRate);
        for (int i = lo; i < hi; ++i)
        {
            const double a = buf[(size_t) i - 1], b = buf[(size_t) i], c = buf[(size_t) i + 1];
            total += b * b;
            // Only clear, narrow peaks count as notes; drums and noise have few of them.
            if (b <= a || b < c || b < 2.2 * std::min (buf[(size_t) i - 4], buf[(size_t) i + 4])) continue;
            const auto f = (i + 0.5 * (a - c) / (a - 2 * b + c + 1e-12)) * analysisRate / size;
            const auto pitch = 69 + 12 * std::log2 (f / 440.0);
            const auto off = pitch - std::round (pitch);
            const auto w = std::sqrt (b) * std::exp (-off * off / 0.08) * (f > 1000 ? 0.6 : 1.0);
            frame[((int) std::round (pitch) % 12 + 12) % 12] += w;
            frameSum += w;
            tonal += a * a + b * b + c * c;
        }
        for (int i = 0; i < 12; ++i) chroma[i] += frame[i] / std::sqrt (frameSum);
    }
    if (total <= 0 || tonal / total < 0.62) return key::none;

    double margin = 0;
    const auto k = keyFromPitchClasses (chroma, margin);
    return margin > 0.02 ? k : key::none;
}

int detectNote (const std::vector<float>& x)
{
    // Normalised autocorrelation pitch on a few frames after the attack. Drums that sweep or
    // rattle disagree between frames and are left blank.
    const int size = x.size() < analysisRate * 0.45 ? 512 : 1024;
    const size_t skip = (size_t) (analysisRate * (size == 512 ? 0.015 : 0.05));
    if (x.size() < skip + (size_t) size * 2) return key::none;
    // Frames are spread over the whole file, so a melody shows its different notes and is refused.
    const auto step = std::max ((size_t) size / 4, (x.size() - skip - (size_t) size * 2) / 16);
    float loudest = 0;
    std::vector<double> pitches;
    int looked = 0;
    for (size_t s = skip; s + (size_t) size * 2 <= x.size(); s += step)
    {
        float e0 = 0;
        for (int i = 0; i < size; ++i) e0 += x[s + (size_t) i] * x[s + (size_t) i];
        loudest = std::max (loudest, e0);
        if (e0 < loudest * 0.03f || e0 < 1e-3f) continue;      // too quiet to trust
        ++looked;

        std::vector<double> nsdf ((size_t) size, 0.0);
        double e1 = e0;
        for (int lag = 1; lag < size; ++lag)
        {
            e1 += (double) x[s + (size_t) (size + lag - 1)] * x[s + (size_t) (size + lag - 1)] - (double) x[s + (size_t) lag - 1] * x[s + (size_t) lag - 1];
            if (lag < 9) continue;
            double r = 0;
            for (int i = 0; i < size; ++i) r += (double) x[s + (size_t) i] * x[s + (size_t) (i + lag)];
            nsdf[(size_t) lag] = 2 * r / (e0 + e1 + 1e-12);
        }
        int lag = 9;
        while (lag < size - 1 && nsdf[(size_t) lag] > 0) ++lag;     // leave the zero-lag peak
        double top = 0;
        for (int i = lag; i < size - 1; ++i) top = std::max (top, nsdf[(size_t) i]);
        if (top < 0.9) continue;
        for (; lag < size - 1; ++lag)
        {
            const auto a = nsdf[(size_t) lag - 1], b = nsdf[(size_t) lag], c = nsdf[(size_t) lag + 1];
            if (b > 0.93 * top && b >= a && b >= c)
            {
                const auto exact = lag + 0.5 * (a - c) / (a - 2 * b + c - 1e-12);
                pitches.push_back (69 + 12 * std::log2 (analysisRate / exact / 440.0));
                break;
            }
        }
    }
    if (pitches.size() < (size == 512 ? 2u : 3u) || (int) pitches.size() * 10 < looked * 7) return key::none;
    std::sort (pitches.begin(), pitches.end());
    if (pitches[pitches.size() * 8 / 10] - pitches[pitches.size() * 2 / 10] > 0.7) return key::none;
    return 24 + ((int) std::round (pitches[pitches.size() / 2]) % 12 + 12) % 12;
}

//==============================================================================
namespace
{
    void analyseAudio (Sample& s, juce::AudioFormatManager& formats, double oneShotSeconds, bool freeBpm, bool freeKey, const std::function<bool()>& stop)
    {
        const juce::File file (s.path());
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0 || reader->numChannels == 0) { s.failed = true; return; }

        s.sampleRate = juce::roundToInt (reader->sampleRate);
        s.bits = s.ext == "mp3" || s.ext == "ogg" || s.ext == "wma" ? 0 : (int) reader->bitsPerSample;
        s.channels = (int) reader->numChannels;
        s.length = (double) reader->lengthInSamples / reader->sampleRate;

        if (s.ext == "mp3")
            if (const auto exact = trueMp3Length (file); exact > 0 && std::abs (exact - s.length) < 0.12) s.length = exact;

        const auto name = parseName (s.name);
        const auto total = reader->lengthInSamples;
        const int channels = std::min (2, s.channels), block = 32768;
        const auto analyseUntil = (juce::int64) (reader->sampleRate * 90);
        juce::AudioBuffer<float> buf (channels, block);
        Loudness loudness (reader->sampleRate, channels);
        Downsampler down (reader->sampleRate);
        std::vector<float> mono, peaks ((size_t) thumbSize, 0.0f);

        for (juce::int64 pos = 0; pos < total; pos += block)
        {
            if (stop && stop()) return;
            const auto n = (int) std::min<juce::int64> (block, total - pos);
            if (! reader->read (buf.getArrayOfWritePointers(), channels, pos, n)) break;
            loudness.add (buf.getArrayOfReadPointers(), channels, n);
            for (int i = 0; i < n; ++i)
            {
                float peak = 0, sum = 0;
                for (int c = 0; c < channels; ++c) { const auto v = buf.getReadPointer (c)[i]; peak = std::max (peak, std::abs (v)); sum += v; }
                auto& bucket = peaks[(size_t) ((pos + i) * thumbSize / total)];
                bucket = std::max (bucket, peak);
                if (pos + i < analyseUntil) down.add (sum / (float) channels, mono);
            }
        }

        const auto top = *std::max_element (peaks.begin(), peaks.end());
        s.peakDb = juce::Decibels::gainToDecibels (top);
        s.loudness = loudness.result();
        s.thumb.resize ((size_t) thumbSize);
        for (size_t i = 0; i < peaks.size(); ++i)
            s.thumb[i] = (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (255 * peaks[i] / std::max (top, 1e-4f)));

        // Tempo: written in the name, then stored in the file, then a bare number that fits, then heard.
        const auto& meta = reader->metadataValues;
        const bool metaOneShot = meta.getValue (juce::WavAudioFormat::acidOneShot, "0") == "1";
        double storedBpm = meta.getValue (juce::WavAudioFormat::acidTempo, "0").getDoubleValue();
        int storedKey = key::none;
        if (s.ext == "mp3") readId3 (file, storedBpm, storedKey);
        // Many tools stamp every file with 120, so a stored tempo must also match the length.
        if (metaOneShot || storedBpm < 40 || storedBpm > 250 || (s.ext != "mp3" && ! fitsWholeBeats (s.length, storedBpm))) storedBpm = 0;

        const bool hit = name.saysOneShot || metaOneShot || (s.length < oneShotSeconds && ! name.saysLoop && ! name.bpmCertain);
        if (freeBpm)
        {
            if (name.bpmCertain)                                     { s.bpm = name.bpm;  s.bpmOrigin = Origin::fileName; }
            else if (storedBpm > 0)                                  { s.bpm = storedBpm; s.bpmOrigin = Origin::metadata; }
            else if (name.bpm > 0 && fitsWholeBeats (s.length, name.bpm)) { s.bpm = name.bpm; s.bpmOrigin = Origin::fileName; }
            else if (! hit)
                if (const auto heard = detectTempo (mono, s.length); heard > 0) { s.bpm = heard; s.bpmOrigin = Origin::analysis; }
        }
        if (freeKey)
        {
            if (name.key != key::none)        { s.key = name.key;  s.keyOrigin = Origin::fileName; }
            else if (storedKey != key::none)  { s.key = storedKey; s.keyOrigin = Origin::metadata; }
            else
            {
                auto k = detectNote (mono);
                if (k == key::none && ! hit) k = detectKey (mono);
                if (k != key::none) { s.key = k; s.keyOrigin = Origin::analysis; }
            }
        }
    }

    void analyseMidi (Sample& s, bool freeBpm, bool freeKey)
    {
        juce::FileInputStream in { juce::File (s.path()) };
        juce::MidiFile midi;
        if (! in.openedOk() || ! midi.readFrom (in)) { s.failed = true; return; }

        const auto name = parseName (s.name);
        const int ppq = midi.getTimeFormat() > 0 ? midi.getTimeFormat() : 0;
        double tempo = 0, endTick = 0; int numerator = 4, denominator = 4, signature = key::none;
        juce::uint32 channelMask = 0;
        s.tracks = 0; s.notes = 0;

        for (int t = 0; t < midi.getNumTracks(); ++t)
        {
            auto track = *midi.getTrack (t);
            track.updateMatchedPairs();
            bool hasNotes = false;
            for (auto* e : track)
            {
                const auto& m = e->message;
                if (m.isTempoMetaEvent() && tempo == 0) tempo = 60.0 / m.getTempoSecondsPerQuarterNote();
                if (m.isTimeSignatureMetaEvent() && s.timeSignature.isEmpty())
                {
                    m.getTimeSignatureInfo (numerator, denominator);
                    s.timeSignature = String (numerator) + "/" + String (denominator);
                }
                if (m.isKeySignatureMetaEvent() && signature == key::none)
                {
                    const auto majorTonic = ((m.getKeySignatureNumberOfSharpsOrFlats() * 7) % 12 + 12) % 12;
                    // DAWs write "C major" by default, so that one value is not evidence of anything.
                    if (! m.isKeySignatureMajorKey()) signature = 12 + (majorTonic + 9) % 12;
                    else if (majorTonic != 0) signature = majorTonic;
                }
                if (m.isNoteOn())
                {
                    hasNotes = true; ++s.notes; channelMask |= 1u << m.getChannel();
                    endTick = std::max (endTick, e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() : m.getTimeStamp());
                }
            }
            s.tracks += hasNotes ? 1 : 0;
        }
        s.midiChannels = juce::countNumberOfBits (channelMask);

        // Thumbnail and pitch statistics, now that the total length is known.
        double pitchClasses[12] {}; int melodic = 0;
        s.thumb.clear();
        for (int t = 0; t < midi.getNumTracks() && endTick > 0; ++t)
        {
            auto track = *midi.getTrack (t);
            track.updateMatchedPairs();
            for (auto* e : track)
            {
                if (! e->message.isNoteOn()) continue;
                const auto on = e->message.getTimeStamp();
                const auto off = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() : on;
                if (s.thumb.size() < thumbSize * 3)
                    for (auto v : { on / endTick * 255, std::max (3.0, (off - on) / endTick * 255), (double) e->message.getNoteNumber() })
                        s.thumb.push_back ((juce::uint8) juce::jlimit (0, 255, juce::roundToInt (v)));
                if (e->message.getChannel() != 10) { pitchClasses[e->message.getNoteNumber() % 12] += std::max (1.0, off - on); ++melodic; }
            }
        }

        midi.convertTimestampTicksToSeconds();
        s.length = 0;
        for (int t = 0; t < midi.getNumTracks(); ++t)
            for (auto* e : *midi.getTrack (t)) if (e->message.isNoteOnOrOff()) s.length = std::max (s.length, e->message.getTimeStamp());
        s.bars = ppq > 0 && numerator > 0 ? endTick / ppq * denominator / 4.0 / numerator : 0;

        if (freeBpm)
        {
            // The name beats a stored 120, which is only the default most exporters write.
            if (name.bpmCertain)      { s.bpm = name.bpm; s.bpmOrigin = Origin::fileName; }
            else if (tempo > 0)       { s.bpm = std::round (tempo * 100) / 100; s.bpmOrigin = Origin::metadata; }
            else if (name.bpm > 0)    { s.bpm = name.bpm; s.bpmOrigin = Origin::fileName; }
        }
        if (freeKey)
        {
            double margin = 0;
            const auto heard = keyFromPitchClasses (pitchClasses, margin);
            if (name.key != key::none)                { s.key = name.key;  s.keyOrigin = Origin::fileName; }
            else if (signature != key::none)          { s.key = signature; s.keyOrigin = Origin::metadata; }
            else if (melodic >= 5 && margin > 0.02)   { s.key = heard;     s.keyOrigin = Origin::analysis; }
        }
        s.failed = s.notes == 0;
    }
}

void analyseFile (Sample& s, juce::AudioFormatManager& formats, double oneShotSeconds, const std::function<bool()>& stop)
{
    const bool freeBpm = s.bpmOrigin != Origin::user, freeKey = s.keyOrigin != Origin::user;
    if (freeBpm) { s.bpm = 0; s.bpmOrigin = Origin::none; }
    if (freeKey) { s.key = key::none; s.keyOrigin = Origin::none; }
    s.failed = false; s.timeSignature.clear();

    if (s.isMidi()) analyseMidi (s, freeBpm, freeKey);
    else            analyseAudio (s, formats, oneShotSeconds, freeBpm, freeKey, stop);
    if (stop && stop()) return;

    s.analysed = true;
    if (! s.classByUser) s.soundClass = classify (s, oneShotSeconds);
}
}
