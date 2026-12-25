#pragma once
#include "Sample.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>

namespace cw
{
/** Fills in everything that has to be read from the file itself. Existing user edits are kept.
    Safe to call from several threads at once as long as each has its own format manager.
    When "stop" becomes true it gives up quickly and leaves the sample marked as not analysed. */
void analyseFile (Sample&, juce::AudioFormatManager&, double oneShotSeconds, const std::function<bool()>& stop = {});

/** Registers every decoder Cratewell uses. */
void registerFormats (juce::AudioFormatManager&);

// Exposed for the tests. Mono audio at analysisRate.
constexpr double analysisRate = 11025.0;
double detectTempo (const std::vector<float>& mono, double fullLength);     // 0 when unsure
int detectKey (const std::vector<float>& mono);                             // none when not tonal
int detectNote (const std::vector<float>& mono);                            // single pitched hit, 24-35 or none
int keyFromPitchClasses (const double (&weights)[12], double& margin);
}
