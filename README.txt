STEM SPLITTER

INSTALL ON WINDOWS
1. Unzip this file.
2. Copy the whole "Stem Splitter.vst3" folder into:
   C:\Program Files\Common Files\VST3
3. In FL Studio: Options > Manage plugins > Find installed plugins.
4. Add "Stem Splitter" to an effect slot on any mixer track.

INSTALL ON MAC (Apple chip, macOS 14 or newer)
1. Open the dmg and drag the plugin onto "Drag plugin here".
2. Rescan plugins in FL Studio.
3. If macOS blocks it, go to System Settings > Privacy & Security and allow it.

USE
1. Drop in a WAV, AIFF, FLAC, OGG or MP3 (up to 30 minutes).
2. Press Split. The first split downloads the model, once per computer:
   351 MB for "Graphics card", 700 MB for the other settings.
3. Drag a stem's tape label into your playlist, or press Show files.
   Stems are saved in Documents\Stem Splitter as 32-bit WAV at 44.1 kHz.

IF IT FAILS
- If the graphics card can't run it, it switches to your processor by itself.
  That is much slower. Set quality to "Faster" to cut the wait.
- Details of the last split are in Documents\Stem Splitter\log.txt.
- If it says StemWorker couldn't start, your antivirus may have blocked it.

UPDATING
Close FL Studio, then replace the old "Stem Splitter.vst3" folder.
The model you already downloaded is kept.

MODEL
BS-RoFormer SW. Its makers never gave it a clear license, so keep this private
and don't sell it. The plugin downloads the model and doesn't include it.
Built with JUCE 7 (GPLv3), so share the source code along with the plugin.
