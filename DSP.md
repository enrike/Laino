# DSP and implementation notes

## Signal analysis and synthesis

The processor uses a radix-2 decimation-in-time complex FFT of 4096 samples, with a hop of 1024 samples (75% overlap). The analysis and resynthesis windows are the same sine window:

```
w[n] = sin(pi (n + 0.5) / N),    n = 0,...,N-1
```

With a quarter-window hop, four shifted squared windows sum to 2. Inverse FFT frames are divided by 2N before overlap-add. The aligned dry path is read from the same circular history, with exactly N samples of delay. The plugin reports this as its LV2 latency. Memory is preallocated; the run callback does not allocate, lock or call the UI.

Energy estimates use the maximum of the two channels' squared normalized bin magnitudes. Interior bin normalization is 2/sum(w), with 1/sum(w) for DC and Nyquist. The same real-valued gain is applied to both channels to avoid independent stereo-mask flicker.

## Noise mask

Capture computes an incremental arithmetic mean of normalized power for each bin. Four frames after capture starts are skipped to avoid the pre-capture contents of the analysis buffer. At least eight further frames and a non-silent signal are required. The previous profile remains intact when capture fails.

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

The FFT size is fixed to keep delay and spectral profile resolution predictable. A different sample rate changes physical bin spacing; state restoration interpolates in Hz, but the profile should be recaptured for critical work.

## References

The implementation draws on standard published DSP concepts, not on reverse engineering an existing plugin:

- S. F. Boll, “Suppression of acoustic noise in speech using spectral subtraction,” IEEE Transactions on Acoustics, Speech, and Signal Processing, 27(2), 113–120, 1979. DOI: https://doi.org/10.1109/TASSP.1979.1163209
- Julius O. Smith III, *Spectral Audio Signal Processing*, overlap-add interpretation of the STFT: https://www.dsprelated.com/freebooks/sasp/Overlap_Add_OLA_Interpretation_STFT.html
- LV2 State and UI public specifications: https://lv2plug.in/ns/ext/state and https://lv2plug.in/ns/extensions/ui

The source contains project-specific DSP, metadata generation and original editor drawing/hit-testing. The native editor includes the original ixi audio project logo supplied by its website repository. No third-party proprietary software, source code, assets or presets are distributed.
