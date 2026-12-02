# YT Key BPM (VST3, Windows)

Paste a YouTube link -> downloads audio as MP3 -> detects BPM + key (with Camelot code).
Drag the finished MP3 straight from the plugin window into FL Studio's playlist/channel rack.

Only use this on content you have the rights to (your own uploads, CC / royalty-free, etc.).

## 1. Build
Install: Visual Studio 2022 (Desktop C++ workload), CMake, Git.

    cd YTKeyBPM
    cmake -B build -G "Visual Studio 17 2022" -A x64
    cmake --build build --config Release

Output: build\YTKeyBPM_artefacts\Release\VST3\YT Key BPM.vst3

Copy that .vst3 into  C:\Program Files\Common Files\VST3\  (may need admin).

## 2. Tools (needed at runtime)
Download and put these two files in  %APPDATA%\YTKeyBPM\tools\
 - yt-dlp.exe   https://github.com/yt-dlp/yt-dlp/releases
 - ffmpeg.exe   https://www.gyan.dev/ffmpeg/builds/  (the "essentials" build; take ffmpeg.exe from bin/)

MP3s are saved to  Music\YTKeyBPM\

## 3. FL Studio
Options > Manage plugins > Find installed plugins (verify scan). Load "YT Key BPM" on a mixer insert
(it's an effect that passes audio through untouched).

## Notes
- BPM/key use built-in DSP (spectral-flux autocorrelation + Krumhansl key profiles). Accurate on most
  steady-tempo music, but double/half-time errors and relative major/minor mix-ups can happen on some tracks.
- Update yt-dlp.exe now and then (run `yt-dlp -U`), since YouTube changes often.
