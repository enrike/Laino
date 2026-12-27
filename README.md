# Laino

**Modular spectral processing for sound restoration and creative transformation.**

Laino analyses incoming stereo audio in the frequency domain, allowing noise reduction, spectral dynamics, shaping and experimental cross-channel processing to be combined in a single signal path. It can remove stationary noise from a recording, reshape its frequency balance, or turn the interaction between two spectra into a creative effect.

![Laino — interface preview](assets/Laino-preview.png)

*Interface preview with illustrative spectrum and noise print.*

## Features

- Noise-print capture and power-domain spectral subtraction, with adjustable attenuation, sensitivity and response.
- Linked spectral gate and compressor with threshold, ratio and attenuation range.
- Nineteen independently automatable, half-octave spectral shape bands from 31 Hz to 16 kHz.
- Cross Texture: a creative transformation between the two stereo spectra.
- Latency-compensated Mix, Difference monitoring and output trim.
- Real-time grouped spectrum showing input, processed signal and learned noise print.
- Noise-print persistence through LV2 State in compatible hosts.

## Downloads

See [GitHub Releases](https://github.com/enrike/Laino/releases) for published builds. The targets are **Linux x86-64 (LV2 and VST3), Windows x86-64 (VST3), and macOS 12+ Universal Intel/Apple Silicon (VST3)**. All share the same stereo DSP, controls, visual layout and ixi audio artwork. The native renderer uses X11/Cairo on Linux, GDI+ on Windows, and Cocoa on macOS.

Laino 0.3 introduced a selectable FFT without changing the existing LV2 plugin URI or parameter indices. The default remains 4096 to preserve 0.2 sessions, and 0.2 noise-print state is read automatically. LV2 and VST3 are separate plugin formats; a DAW cannot automatically swap one for the other. Laino 0.4 keeps the existing VST3 class ID, LV2 URI, and saved-state formats.

### Linux — LV2

Extract the ZIP and copy the entire `Laino.lv2` directory to `~/.lv2/`:

```sh
mkdir -p ~/.lv2
cp -r Laino.lv2 ~/.lv2/
```

Restart or rescan your DAW. The plugin is stereo only. The native editor requires X11 or XWayland, Cairo, and a host that supports LV2 X11 UI embedding, instance access and the idle interface. The standard parameter editor can still control the DSP and capture a noise print.

### Linux — VST3

Extract the ZIP and copy the complete `Laino.vst3` bundle to `~/.vst3/`:

```sh
mkdir -p ~/.vst3
cp -r Laino.vst3 ~/.vst3/
```

Restart or rescan your VST3-compatible DAW. Do not copy just the module file. The editor uses VST3's X11 embedding and host run loop; a generic parameter editor can be used if the host cannot embed it.

### Windows — VST3 (64-bit)

Extract the Windows ZIP and copy the entire `Laino.vst3` bundle to:

`C:\Program Files\Common Files\VST3\`

Rescan VST3 plugins in your DAW. If you have no administrator access, check whether your DAW supports scanning a custom/user VST3 directory. The native editor uses Windows system graphics and needs no Cairo DLLs.

### macOS — VST3 (Universal)

Extract the macOS ZIP and copy the complete `Laino.vst3` bundle to `~/Library/Audio/Plug-Ins/VST3/` (your user account) or `/Library/Audio/Plug-Ins/VST3/` (all users). Rescan in the DAW. Requires macOS 12 or later and supports Intel and Apple Silicon. The bundle is ad-hoc signed, not Apple-notarized; macOS security policy or your host may restrict it. No Homebrew libraries are required.

## Controls

| Control | Function |
| --- | --- |
| Capture noise / Finish capture | Learn the average noise spectrum from an isolated noise-only section. |
| Clear | Remove the learned noise print. |
| Reduction | Maximum attenuation applied by the noise mask (dB). |
| Sensitivity | Bias the learned noise estimate upward or downward (dB). |
| Response | Closing / release time of the noise and dynamics masks (ms). |
| Gate / Compress | Attenuate individual frequency bins below or above the threshold, respectively. |
| Threshold / bin | Threshold in dBFS per FFT bin, not overall track level. |
| Ratio / Range | Dynamics slope and maximum attenuation. |
| Spectral shape | Adjust nineteen interpolated frequency gains; Flat resets all bands. |
| Cross Texture | Blend both stereo spectra toward a shared spectrum with summed phase and bounded magnitude. |
| Mix | Blend between the aligned dry and processed signals. |
| Difference | Monitor dry minus the selected dry/wet blend. |
| Output | Final gain; Laino is not a limiter. |
| FFT size | Select 256, 512, 1024, 2048, 4096 or 8192 samples. The label reports the active processing delay. |

Click or drag a slider, or drag over the bands to paint the shape. Mouse wheel or arrow keys adjust selected values; right-click resets a control.

For noise reduction, play a noise-only fragment, click **Capture noise**, wait about 1–3 seconds, and click **Finish capture**. Wait for *Noise print ready* before returning to the wanted material or saving your session. Start with moderate Reduction and Sensitivity; listen to Difference to check that you are not removing wanted content. Capture passes through the aligned original spectrum, while Mix, Difference and Output remain available. A capture that is too short or quiet does not erase the previous noise print.

Noise profiles are stored in the plugin state in both formats. The original captured power spectrum is retained at its native resolution and sample rate. When either changes, the active profile is rebinned in Hz with bandwidth scaling, so switching back does not accumulate interpolation error. Recapture at the intended resolution for narrow tonal noise or critical work. Finishing or clearing a profile requires the host to process audio.

The display shows per-bin peaks grouped into the nineteen frequency bands, before Mix, Difference and Output. From 0.4.1, display-only metering runs on demand while the editor is visible; closing it leaves audio processing, FFT latency and noise-print learning/state unchanged. The short top marks show noise/dynamics attenuation; the display is not a broadband peak meter.

## Build from source

Linux (Debian / Ubuntu):

```sh
sudo apt install build-essential pkg-config libx11-dev libcairo2-dev liblilv-0-0 python3-numpy
sh build.sh --preview
python3 tests/test_dsp.py
python3 tests/test_lilv.py
python3 tests/test_fft_sizes.py
```

Build the VST3 with CMake and the [VST3 SDK](https://github.com/steinbergmedia/vst3sdk) v3.8.0_build_66:

```sh
sudo apt install cmake ninja-build
git clone --branch v3.8.0_build_66 --recurse-submodules https://github.com/steinbergmedia/vst3sdk.git sdk
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DVST3_SDK_ROOT="$PWD/sdk"
cmake --build build --target Laino validator laino_vst3_smoke --parallel
```

On Windows use Visual Studio 2022 with the Desktop development with C++ workload and CMake (no vcpkg needed):

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DVST3_SDK_ROOT="$PWD/sdk"
cmake --build build --config Release --target Laino validator laino_vst3_smoke --parallel
```

On macOS use Xcode and CMake:

```sh
cmake -S . -B build -G Xcode -DCMAKE_OSX_ARCHITECTURES="x86_64;arm64" -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DSMTG_BUILD_UNIVERSAL_BINARY=ON -DVST3_SDK_ROOT="$PWD/sdk"
cmake --build build --config Release --target Laino validator laino_vst3_smoke --parallel
```

The [shared ixi-audio plugin build conventions](https://github.com/enrike/Argitu/blob/main/docs/IXI-PLUGIN-BUILDS.md) apply to Laino and Argitu.

GitHub Actions runs the DSP/state and resolution tests, verifies LV2 discovery and X11 embedding, and loads each native VST3 with the Steinberg validator and an independent host smoke test (six impulse/latency checks, noise-print state round trip, real editor input and host latency notification). The Linux preview is generated by the live editor layout; system font rendering differs slightly across platforms.

## Resolution and latency

All sizes use a 75% overlap. Latency equals the selected FFT size and is reported to the DAW. The following figures are processing delay only, not hardware/driver round-trip latency.

| FFT | 44.1 kHz | 48 kHz | Bin width at 48 kHz |
| ---: | ---: | ---: | ---: |
| 256 | 5.8 ms | 5.3 ms | 187.5 Hz |
| 512 | 11.6 ms | 10.7 ms | 93.8 Hz |
| 1024 | 23.2 ms | 21.3 ms | 46.9 Hz |
| 2048 | 46.4 ms | 42.7 ms | 23.4 Hz |
| 4096 (default) | 92.9 ms | 85.3 ms | 11.7 Hz |
| 8192 | 185.8 ms | 170.7 ms | 5.9 Hz |

Use 256 or 512 for low-latency monitoring, and 2048–8192 for detailed restoration, especially low-frequency or tonal noise. Changing the FFT while audio is running briefly clears the overlap-add history; the transition is faded to reduce clicks, but it is not gapless. Change it with the transport stopped, and let the DAW update its delay compensation. FFT size is not an automation target.

Tests cover exact neutral reconstruction at every size and sample rates through 192 kHz, aligned Difference and Mix, switching, remapped noise prints, and compatibility with older LV2 state. A private speech-recording experiment with controlled added noise showed an improvement at all six resolutions; this is not a perceptual guarantee or a clean-reference benchmark for real-world noise separation. Live DAW testing remains pending.

See [DSP notes](DSP.md) for formulas and references, and the [Spanish quick guide](GUIA.md).

## License

Laino source code is licensed under the [GNU General Public License v3.0 or later](LICENSE). See [third-party notices](THIRD_PARTY.md) for project artwork and build dependencies.

[ixi audio](https://www.ixi-audio.net/)
