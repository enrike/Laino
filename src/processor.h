/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SPECTRAL_PROCESSOR_H
#define SPECTRAL_PROCESSOR_H
#include "abi.h"
#include "ports.h"
#include <math.h>
#include <stdatomic.h>
#include <complex.h>
#define FFT_N 4096
#define HOP (FFT_N/4)
#define BINS (FFT_N/2+1)
#define PI_F 3.14159265358979323846f
typedef float complex Complex;
static inline float limit(float x,float lo,float hi) {return !(x>=lo)?lo:x>hi?hi:x;}
static inline float safe_control(uint32_t p,float x) {
 return isfinite(x)?limit(x,specs[p].lo,specs[p].hi):specs[p].def;
}
static inline float amplitude(float dB) {return expf(dB*0.11512925465f);}
static inline float power_db(float p) {return 10.0f*log10f(fmaxf(p,1e-16f));}
static inline float magnitude2(Complex z) {float r=crealf(z),i=cimagf(z);return r*r+i*i;}
typedef struct {
 /* Published profile and display data; shared only through lock-free atomics. */
 _Atomic uint32_t seq;
 _Atomic int valid, capturing, result, frames, clear_ack;
 _Atomic float profile[BINS], meter_in[BANDS], meter_out[BANDS], meter_noise[BANDS], meter_gain[BANDS];
} Telemetry;
typedef struct {
 float rate;
 float *ports[PORT_COUNT];
 uint32_t profile_key,string_type;
 Telemetry view;
 /* Audio-thread-owned processing and capture buffers. */
 unsigned pos, warmup, nlearn;
 int learning, clear_held, use_profile, deactivated;
 float input[2][FFT_N], ola[2][FFT_N], window[FFT_N];
 Complex x[2][FFT_N], twiddle[FFT_N/2];
 uint16_t bitrev[FFT_N];
 unsigned char band[BINS], band0[BINS];
 float frac[BINS], norm2[BINS];
 float noise[BINS], learned[BINS], power_env[BINS];
 float noise_gain[BINS], dyn_gain[BINS], wanted[BINS];
 float control[PORT_COUNT], eq_smooth[BANDS], mix, trim, delta;
} Processor;
#endif
