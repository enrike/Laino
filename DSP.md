# DSP and implementation notes

## Signal analysis and synthesis

The processor uses a radix-2 decimation-in-time complex FFT of 256–8192 samples (powers of two), with a hop of N/4 (75% overlap). The default N=4096 preserves previous sessions. All six FFT plans are prepared outside the audio callback. The analysis and resynthesis windows are the same sine window:

```
w[n] = sin(pi (n + 0.5) / N),    n = 0,...,N-1
```

With a quarter-window hop, four shifted squared windows sum to 2. Inverse FFT frames are divided by 2N before overlap-add. The aligned dry path is read from the same circular history, with exactly N samples of delay. The plugin reports this as its LV2 latency. Memory is preallocated; the run callback does not allocate, lock or call the UI.

Energy estimates use the maximum of the two channels' squared normalized bin magnitudes. Interior bin normalization is 2/sum(w), with 1/sum(w) for DC and Nyquist. The same real-valued gain is applied to both channels to avoid independent stereo-mask flicker.

## Noise mask

Capture computes an incremental arithmetic mean of normalized power for each bin. Four frames after capture starts are skipped to avoid the pre-capture contents of the analysis buffer. At least eight further frames, 150 ms of analysed material and a non-silent signal are required. The previous profile remains intact when capture fails.

During operation, the instantaneous bin power is regularized with a short asymmetric one-pole envelope. With estimated power P, learned noise power Q, sensitivity factor S = 10^(sensitivity/10), and attenuation floor a = 10^(-reduction/20), the gain is:

```
g = sqrt(clamp(1 - S Q / max(P, epsilon), a², 1))
```

The gain is then smoothed over the adjacent three bins and through a temporal envelope with fast opening (12 ms) and adjustable closing (Response). This is a practical variant of classical spectral subtraction, not an implementation of any existing proprietary plugin. It is not a neural separator.

## Dynamics and EQ

After the noise mask, the compressor gain in dB is -min(range, max(0, (level - threshold)(1 - 1/ratio))). The gate/expander gain is -min(range, max(0, (threshold - level)ratio)). Both operate per bin using the linked power envelope and are smoothed over time. EQ gain is interpolated linearly in amplitude between the 19 log-frequency centres, each half an octave apart. Band gain targets are smoothed before interpolation.

## Cross texture

Given modified complex coefficients L and R, the crossing coefficient is:

```
T = 2 L R / (|L| + |R|), if denominator > epsilon
T = 0 otherwise
```

Its phase is the sum of input phases and its magnitude is the harmonic mean of input magnitudes. Both coefficients are interpolated toward T using the Cross control; conjugate symmetry is enforced before real resynthesis. This is a creative cross-spectral transformation, not conventional linear convolution of full audio signals.

The final difference signal is the latency-aligned dry signal minus the selected dry/wet blend, before output trim. Mix, trim and the difference toggle are smoothed sample by sample.

## Host / state

All continuous parameters are exposed as normal LV2 float ports, so automation and generic editing remain available. The capture profile is stored independently of the ports with LV2 State: a tagged text representation with IEEE-754 float bits encoded as hex strings (no raw structs or native pointers). The audio thread publishes the profile and meters through lock-free atomics. State saving reads a consistent published snapshot; restoration is performed under the normal LV2 threading rules, not threadSafeRestore. The native UI uses instance access only for telemetry and writes controls through the host's UI port callback.

The original captured print (sample rate, size, and powers) is kept independently of the active FFT. When the FFT size or sample rate differs, the active noise spectrum is computed by integrating the overlapping frequency-bin cells, with power scaled to the target bin bandwidth; DC and Nyquist have separate normalization. This approximates broadband noise correctly but cannot recover exact fine tonal peaks from a previously coarse print. Changing back restores the original values exactly. SP2 state stores the native FFT size and rate; the earlier SP1 state is accepted as 4096 points. The existing LV2 port indices remain unchanged and the new optional FFT control is appended.

The size change resets audio history, with a short fade from the last sample and back into the new delayed signal; it is not a continuous latency crossfade. The processing delay equals N and is reported to the host. Change the size with the transport stopped. Temporal coefficients depend on the hop duration, and neighboring-bin mask regularization is reduced for small FFTs to avoid excessive bandwidth.

The VST3 adapter uses the same C DSP and shared editor layout on Linux (X11/Cairo), Windows (GDI+) and macOS (Cocoa). It is a non-distributable single component (processor and controller share their own instance), uses the VST3 host run loop on Linux and native UI timers on Windows/macOS for UI updates, exposes normalized parameters, and stores the native noise print in component state. It publishes latency changes from controller/UI callbacks, not from the audio thread.

## References

The implementation draws on standard published DSP concepts, not on reverse engineering an existing plugin:

- S. F. Boll, “Suppression of acoustic noise in speech using spectral subtraction,” IEEE Transactions on Acoustics, Speech, and Signal Processing, 27(2), 113–120, 1979. DOI: https://doi.org/10.1109/TASSP.1979.1163209
- Julius O. Smith III, *Spectral Audio Signal Processing*, overlap-add interpretation of the STFT: https://www.dsprelated.com/freebooks/sasp/Overlap_Add_OLA_Interpretation_STFT.html
- LV2 State and UI public specifications: https://lv2plug.in/ns/ext/state and https://lv2plug.in/ns/extensions/ui

The source contains project-specific DSP, metadata generation and original editor drawing/hit-testing. The native editor includes the original ixi audio project logo supplied by its website repository. No third-party proprietary software, source code, assets or presets are distributed.
