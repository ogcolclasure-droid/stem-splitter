// The program that does the splitting. The plugin starts it and reads its progress.
#include "Separator.h"
#include <cstdio>
#if JUCE_WINDOWS
 #include <windows.h>
 #include <shellapi.h>
#endif

static void say (const juce::String& s)
{
    std::fputs ((s.replace ("\r", "").replace ("\n", "\\n") + "\n").toRawUTF8(), stdout);
    std::fflush (stdout);
}

int main (int argc, char** argv)
{
    juce::StringArray a;
   #if JUCE_WINDOWS
    juce::ignoreUnused (argv);
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetPriorityClass (GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);   // keep the music program smooth
    if (auto** w = CommandLineToArgvW (GetCommandLineW(), &argc)) { for (int i = 0; i < argc; ++i) a.add (juce::String (w[i])); LocalFree (w); }
   #else
    for (int i = 0; i < argc; ++i) a.add (juce::String::fromUTF8 (argv[i]));
   #endif
    if (a.size() < 7) { say ("R This program is started by the Stem Splitter plugin."); return 2; }
    const auto r = Separator::run (juce::File (a[1]), juce::File (a[2]), juce::File (a[3]), juce::File (a[4]), a[5].getDoubleValue(), a[6] == "gpu",
                                   [] (double f, const juce::String& s) { say ("P " + juce::String (f, 4) + "|" + s); return true; },
                                   [] (const juce::String& s) { say ("L " + s); });
    say ("R " + (r ? juce::String ("ok") : r.getErrorMessage()));
    std::_Exit (r ? 0 : 1);      // skip tearing down graphics drivers, which can hang
}
