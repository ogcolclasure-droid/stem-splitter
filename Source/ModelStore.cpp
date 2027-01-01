#include "ModelStore.h"

juce::File ModelStore::folder()
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("Stem Splitter").getChildFile ("Models");
}

juce::File ModelStore::fileFor (const ModelFile& m) { return folder().getChildFile (m.name); }
bool ModelStore::isInstalled (const ModelFile& m)   { return fileFor (m).getSize() == m.bytes; }
juce::Result ModelStore::install (const ModelFile& m, const ProgressFn& p) { return download (m, fileFor (m), p); }

juce::Result ModelStore::download (const ModelFile& m, const juce::File& dest, const ProgressFn& progress)
{
    if (! dest.getParentDirectory().createDirectory())
        return juce::Result::fail ("Couldn't create " + dest.getParentDirectory().getFullPathName());
    if (dest.getParentDirectory().getBytesFreeOnVolume() < m.bytes + 200000000)
        return juce::Result::fail ("There isn't enough disk space for the model.");

    int status = 0;
    auto in = juce::URL (m.url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                       .withConnectionTimeoutMs (20000).withNumRedirectsToFollow (8)
                                                       .withStatusCode (&status));
    if (in == nullptr || status >= 400)
        return juce::Result::fail ("Couldn't download the model" + (status >= 400 ? " (error " + juce::String (status) + ")" : juce::String())
                                   + ". Check your internet and try again.");

    // A uniquely named part file, so two copies of the plugin can't write over each other.
    juce::TemporaryFile part (dest);
    juce::int64 got = 0;
    {
        juce::FileOutputStream out (part.getFile());
        if (! out.openedOk()) return juce::Result::fail ("Couldn't write to " + dest.getParentDirectory().getFullPathName());
        juce::HeapBlock<char> buf (1 << 16);
        for (;;)
        {
            const int n = in->read (buf, 1 << 16);
            if (n <= 0) break;
            if (! out.write (buf, (size_t) n)) return juce::Result::fail ("Couldn't save the model. The disk may be full.");
            got += n;
            if (! progress (juce::jmin (1.0, (double) got / (double) m.bytes),
                            "Downloading model, " + juce::String (got / 1000000) + " of " + juce::String (m.bytes / 1000000) + " MB"))
                return juce::Result::fail ("Cancelled");
        }
    }
    if (got != m.bytes) return juce::Result::fail ("The download stopped early. Try again.");
    if (! progress (1.0, "Checking model")) return juce::Result::fail ("Cancelled");
    if (juce::SHA256 (part.getFile()).toHexString() != m.sha256)
        return juce::Result::fail ("The downloaded model was damaged. Try again.");
    if (! part.overwriteTargetFileWithTemporary()) return juce::Result::fail ("Couldn't save the model.");
    return juce::Result::ok();
}
