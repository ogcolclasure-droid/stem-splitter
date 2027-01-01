#include "../Source/Separator.h"
#include "../Source/ModelStore.h"
#include <iostream>
// Test tool:  cli split <runtime> <model> <song> <outdir> [overlap] [gpu]
//             cli fetch <url> <dest> <bytes> <sha256>
int main (int argc, char** argv)
{
    juce::StringArray a (argv, argc);
    auto path = [&] (int i) { return juce::File::getCurrentWorkingDirectory().getChildFile (a[i]); };
    auto show = [last = juce::String()] (double f, const juce::String& s) mutable
    { if (s != last && ! s.startsWith ("Downloading")) { std::cout << juce::roundToInt (f * 100) << "% " << s << std::endl; last = s; } return true; };
    juce::Result r = juce::Result::fail ("usage");
    if (a[1] == "split" && argc >= 6)
    {
        Separator s;
        r = s.load (path (2), path (3), a[7] == "gpu");
        if (r) r = s.separate (path (4), path (5), argc > 6 ? a[6].getDoubleValue() : 0.25, show);
    }
    if (a[1] == "fetch" && argc >= 6)
    {
        const std::string url = a[2].toStdString(), sha = a[5].toStdString();
        r = ModelStore::download ({ "m", url.c_str(), a[4].getLargeIntValue(), sha.c_str() }, path (3), show);
    }
    std::cout << (r ? "OK" : r.getErrorMessage()) << std::endl;
    return r ? 0 : 1;
}
