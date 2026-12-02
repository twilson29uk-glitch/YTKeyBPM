#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

struct AnalysisResult
{
    bool ok = false;
    double bpm = 0.0;
    juce::String key;      // e.g. "A minor"
    juce::String camelot;  // e.g. "8A"
    juce::String error;
};

// Decodes an audio file (mp3/wav/etc.) and estimates tempo + musical key.
AnalysisResult analyseFile (const juce::File& file);
