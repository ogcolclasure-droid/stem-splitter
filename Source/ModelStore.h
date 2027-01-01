#pragma once
#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>
#include "Separator.h"

// The model is downloaded once per computer and shared by every copy of the plugin.
struct ModelFile { const char* name; const char* url; juce::int64 bytes; const char* sha256; };

namespace ModelStore
{
    inline const ModelFile half {
        "bs_roformer_sw_fp16.onnx",
        "https://huggingface.co/Ryan5453/unblend/resolve/30b749fd691312b1e4b3f8fe79df0b51cde836cd/bs_roformer_sw_fp16.onnx",
        351215164, "560ef7646b40c0ed4ae958caacba4fcdc17f08649f8fd56034e5895a7e26ecae" };
    inline const ModelFile full {
        "bs_roformer_sw_fp32.onnx",
        "https://huggingface.co/Ryan5453/unblend/resolve/30b749fd691312b1e4b3f8fe79df0b51cde836cd/bs_roformer_sw_fp32.onnx",
        700419210, "09585bc2a70dec895ff8a2dd316314850cce4e620304eb46d6926a4e62d12461" };

    juce::File folder();
    juce::File fileFor (const ModelFile&);
    bool isInstalled (const ModelFile&);
    juce::Result download (const ModelFile&, const juce::File& destination, const ProgressFn&);
    juce::Result install (const ModelFile&, const ProgressFn&);
}
