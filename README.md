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

See [GitHub Releases](https://github.com/enrike/Laino/releases) for published builds. The current target is **Linux x86-64 (LV2)** with a native X11/Cairo editor. Windows and macOS VST3 are not available in this version.

Laino has its own plugin URI and parameter layout; it does not migrate sessions or presets from other plugins.

### Linux

Extract the ZIP and copy the entire `Laino.lv2` directory to `~/.lv2/`:

```sh
mkdir -p ~/.lv2
cp -r Laino.lv2 ~/.lv2/
```

Restart or rescan your DAW. The plugin is stereo only. The native editor requires X11 or XWayland, Cairo, and a host that supports LV2 X11 UI embedding, instance access and the idle interface. The standard parameter editor can still control the DSP and capture a noise print.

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

Click or drag a slider, or drag over the bands to paint the shape. Mouse wheel or arrow keys adjust selected values; right-click resets a control.

For noise reduction, play a noise-only fragment, click **Capture noise**, wait about 1–3 seconds, and click **Finish capture**. Wait for *Noise print ready* before returning to the wanted material or saving your session. Start with moderate Reduction and Sensitivity; listen to Difference to check that you are not removing wanted content. Capture passes through the aligned original spectrum, while Mix, Difference and Output remain available. A capture that is too short or quiet does not erase the previous noise print.

Noise profiles are stored as LV2 state. The profile is mapped to absolute frequency if the sample rate changes, but recapturing is recommended for critical work. Finishing or clearing a profile requires the host to process audio.

The display shows per-bin peaks grouped into the nineteen frequency bands, before Mix, Difference and Output. The short top marks show noise/dynamics attenuation; the display is not a broadband peak meter.

## Build from source

Linux (Debian / Ubuntu):

```sh
sudo apt install build-essential pkg-config libx11-dev libcairo2-dev liblilv-0-0 python3-numpy
sh build.sh --preview
python3 tests/test_dsp.py
python3 tests/test_lilv.py
```

GitHub Actions builds the LV2 plugin, runs the DSP and state tests, verifies host discovery through Lilv and checks the native editor with Xvfb before creating the release ZIP. The preview is generated from the same renderer as the live editor.

Laino uses a fixed 4096-sample FFT with 75% overlap. It reports 4096 samples of latency (92.9 ms at 44.1 kHz, 85.3 ms at 48 kHz), making it more suitable for restoration, mixing and offline editing than low-latency live monitoring. The noise estimator targets stationary noise rather than separating voices or instruments. Tests cover synthetic signals and the actual LV2 ABI; evaluation on real-world recordings and testing inside Ardour are still pending.

See [DSP notes](DSP.md) for formulas and references, and the [Spanish quick guide](GUIA.md).

## License

Laino source code is licensed under the [GNU General Public License v3.0 or later](LICENSE). See [third-party notices](THIRD_PARTY.md) for project artwork and build dependencies.

[ixi audio](https://www.ixi-audio.net/)
