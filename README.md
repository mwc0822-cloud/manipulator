# FormShift · v0.3.0

An original experimental pitch and formant audio effect for Windows x64 / Ableton Live (VST3). Built with JUCE and C++17. No original third-party plugin assets, source or proprietary DSP are included.

**Status:** experimental prototype. The portable DSP passes the included Linux/GCC tests. GitHub Actions builds and tests the x64 Windows Release plugin; see the current run for its result and artifact. Ableton host validation and listening tests are still pending.

## What's new in v0.3

- **5.33 ms** reported DSP latency at 48 kHz (256 samples), half v0.2 and a quarter of v0.1. A 128-sample (2.67 ms) experiment had larger level spikes and worse harmonic accuracy, so it was rejected.
- Positive transpose now translates peak-owned spectral regions without widening every harmonic. A causal YIN-style fundamental detector, refined with reliable spectral peaks, locks voiced partials to a shared phase reference. Uncertain/unvoiced input falls back to independent peak phase tracking.
- Positive formant/pitch changes use a softer 12 dB bound on log-envelope correction, approximately 12 ms temporal smoothing, and noise-gated upper-frequency retention for consonants.
- Negative transpose retains the v0.2 phase-vocoder mapping and negative-formant correction when both controls are nonpositive, with a new lower-latency synthesis window. It is not identical to v0.2 acoustically, so keep the older bundle for comparison.
- Whole-semitone transpose, continuous formant, same plugin IDs and parameter IDs.

## Quick start (Windows)

1. Install Visual Studio 2022 Community or Build Tools, with the **Desktop development with C++** workload, MSVC x64 tools, a Windows 10/11 SDK, and CMake. Install Git if it is not already present. CMake 3.22+ is required.
2. Extract this ZIP into a writable folder (e.g. Documents). Open a Developer PowerShell for VS 2022 and change into the extracted FormShift folder.
3. Run:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

This process-scoped execution-policy override does not modify your system policy. Review a script before running it. The first configure downloads the tagged JUCE 8.0.8 source from GitHub; this requires network access. Alternatively point at a local JUCE checkout:

```powershell
.\build.ps1 -JuceSource "C:\dev\JUCE"
```

For a manual build:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Artifact expected at:

```
build\FormShift_artefacts\Release\VST3\FormShift.vst3
```

The path is a **bundle directory**. The build script checks that it exists. Keep the entire bundle intact.

## Install in Ableton Live

1. Close Ableton Live.
2. Copy the entire FormShift.vst3 bundle into the standard VST3 directory, normally C:\Program Files\Common Files\VST3 (administrator permission may be required). Alternatively, run the optional install script from an elevated PowerShell once you have built and inspected the plugin.
3. Open Ableton, go to Settings/Preferences > Plug-ins, enable the VST3 system folders setting and rescan. If using a custom VST3 path, enable and select that folder instead.
4. Find FormShift in the VST3 effects browser and drag it onto an audio track. Try with recorded voice first; keep the monitor level conservative.

The installer script refuses to overwrite an existing bundle. Close the DAW and move the previous bundle elsewhere before installing a new build.

## Controls

| Control | Range | Default |
|---|---|---|
| Transpose | -24 to +24 st, 1 st steps | 0 |
| Formant | -12 to +12 st, 0.01 st steps | 0 |
| Mix | 0 to 100%, latency-aligned linear blend | 100% |
| Output | -24 to +12 dB | 0 |

Drag the knobs, double-click to reset, or type values in the numeric boxes. Parameters have stable IDs and use JUCE's AudioProcessorValueTreeState for DAW automation and state serialization. The GUI also has input/output peak meters and a nominal DSP latency display.

## DSP architecture

The portable engine is dependency-free C++ in Source/DSP/PitchFormant.h. It runs a real STFT with the v0.2 asymmetric raised-cosine analysis window (peak at 3N/4), an overlapping trailing-quarter synthesis window, 87.5% analysis overlap and exact normalized overlap-add. Only the newest N/4 samples are synthesized. Product-window weighting favors earlier, stronger analysis samples, reducing late-window gain. The FFT length is unchanged, preserving frequency resolution; the hop is shorter, so CPU usage increases.

For negative pitch the original phase-vocoder pull mapping and peak phase anchoring are retained. For positive pitch, peak-region translation, causal voiced F0 estimation using downsampled historical input, and phase-locking help limit artificial harmonic spreading. F0 history does not add lookahead to the 256-sample signal-path delay, but voicing estimation takes time to settle; rapidly changing or polyphonic input may not track accurately. A tapered real-cepstral lifter estimates the spectral envelope in log magnitude. Downward correction retains the original +/-18 dB bound; positive control settings use a gentle, temporally smoothed soft bound of +/-12 dB. High-frequency unvoiced spectral energy is partly preserved during positive changes. Zero-shift copies the original complex bins for neutral reconstruction.

The audio wrapper processes mono or stereo with separate engines, preallocated buffers, finite-value protection, and parameter smoothing (35 ms pitch/formant, 15 ms mix/output). Dry signal and bypass are aligned to N/4 samples. Frame updates happen at the hop rate.

| Sample rate | FFT / latency samples | Nominal algorithmic latency |
|---|---:|---:|
| 44.1 kHz | 1024 / 256 | 5.80 ms |
| 48 kHz | 1024 / 256 | 5.33 ms |
| 88.2 kHz | 2048 / 512 | 5.80 ms |
| 96 kHz | 2048 / 512 | 5.33 ms |
| 192 kHz | 4096 / 1024 | 5.33 ms |

The plugin reports N/4 samples of latency to the host. Actual monitoring latency adds interface buffers, host scheduling and other effects. Zero DSP latency for arbitrary positive pitch/formant shifting is not realistic with this architecture.

## Test

No JUCE or network connection is needed for the portable DSP tests. With CMake:

```powershell
.\build.ps1 -BuildDir build-tests -DSPOnly
```

Or on Linux with a C++17 compiler:

```sh
g++ -std=c++17 -O3 -Wall -Wextra -pedantic Tests/dsp_tests.cpp -o dsp_tests
./dsp_tests
```

Tests/results-linux.txt records the actual standalone test run. Tests check exact delayed neutral reconstruction, frequency estimation across pitch shifts, harmonic-envelope changes on a synthetic vowel and preserved fundamental, finite output under rapid automation and NaN input, silence, combined pitch/formant movement, low-frequency downward transposition, whole-number transpose target rounding, exact neutral impulse delay at five sample rates, unwanted non-harmonic energy on steady vowel proxies, and stable voiced/unvoiced transitions. Tests/results-ubsan.txt records a separate GCC undefined-behavior-sanitized run.

### Manual host validation checklist (not yet performed)

- Release VST3 compiles and scans in Ableton; loads as an audio effect.
- Test mono and stereo tracks and multiple buffer sizes (64, 128, 256, 512, 1024).
- Compare neutral wet to time-aligned dry; verify Mix=0 and output gain.
- Play recorded vocals, adjust pitch and formant independently, listen for glitches and level changes. Test automation ramps across zero.
- Confirm plugin latency is 256 samples at 48 kHz in Ableton; assess actual monitoring latency.
- Save project, reopen and confirm parameter state. Check enable/disable and transport start/stop.
- Check CPU at typical track counts; duplicate plugin instances.
- Test stereo center and side signals; assess phase consistency. Optional: run an external VST3 validator (e.g. pluginval) before relying on the plugin.

## Limitations / next work

- The revised voiced tracking and envelope guard are intended to reduce robotic artifacts, not guarantee transparent vocals. Stationary synthetic harmonic results improved on the tested upward cases, but high/low notes, unvoiced sounds, real singing, speech, and chordal input can behave differently. The downward path uses new synthesis weighting and may differ in level or timbre. Listening tests are essential.
- Cepstral envelope separation is approximate; moving formants without pitch on unvoiced sounds is not a physically exact vocal-tract model. Severe spectral shifts cannot reconstruct information above Nyquist.
- Independent stereo engines can change stereo phase/spatial image; coherent stereo phase locking is future work. Start with mono vocals.
- Rapid parameter changes, peak ownership changes and the transition into exact neutral may cause audible artifacts. Smoothed controls mitigate but do not guarantee click-free automation.
- FFT processing runs twice as often as in v0.2, and voiced tracking adds arithmetic. CPU cost is expected to increase; worst-case real-time deadlines have not been tested inside Ableton. No limiter is included; output may exceed 0 dBFS. Use reasonable gain and monitor volume.
- No MIDI repitching, harmonizer, modulation, preset browser or quality modes in v0.3. The priority is a verifiable core.
- The Windows VST3 is built through GitHub Actions rather than this Linux workspace. The DAW integration, automation and listening quality have not been tested on a real Ableton session.
- Highest-priority improvement: build and validate in Ableton on Windows, then compare real vocal samples and refine phase locking, transient handling and formant corrections.

## Licensing

The original source in this project is offered under MIT (see LICENSE). JUCE is an external dependency with its own licensing terms; choose and comply with the appropriate JUCE license before distributing a plugin binary. The VST3 SDK is supplied by JUCE under its applicable license terms.
