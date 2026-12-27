/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SPECTRAL_PROCESSOR_H
#define SPECTRAL_PROCESSOR_H
#include "abi.h"
#include "ports.h"
#include <math.h>
#include "atomic32.h"
#define FFT_MIN 256
#define FFT_DEFAULT 4096
#define FFT_MAX 8192
#define MAX_BINS (FFT_MAX/2+1)
#define FFT_CHOICES 6
#define PI_F 3.14159265358979323846f
typedef struct {float re,im;} Complex;
static inline Complex cx(float re,float im){Complex z={re,im};return z;}
static inline Complex cx_add(Complex a,Complex b){return cx(a.re+b.re,a.im+b.im);}
static inline Complex cx_sub(Complex a,Complex b){return cx(a.re-b.re,a.im-b.im);}
static inline Complex cx_mul(Complex a,Complex b){return cx(a.re*b.re-a.im*b.im,a.re*b.im+a.im*b.re);}
static inline Complex cx_scale(Complex a,float s){return cx(a.re*s,a.im*s);}
static inline Complex cx_conj(Complex a){return cx(a.re,-a.im);}
static inline float limit(float x,float lo,float hi) {return !(x>=lo)?lo:x>hi?hi:x;}
static inline float safe_control(uint32_t p,float x) {
 return isfinite(x)?limit(x,specs[p].lo,specs[p].hi):specs[p].def;
}
static inline float amplitude(float dB) {return expf(dB*0.11512925465f);}
static inline float power_db(float p) {return 10.0f*log10f(fmaxf(p,1e-16f));}
static inline float magnitude2(Complex z) {return z.re*z.re+z.im*z.im;}
static inline unsigned fft_size(unsigned index){return FFT_MIN<<index;}
static inline unsigned fft_index(float v) {
 /* Nearest available power of two, including malformed/non-enumerated host values. */
 if(!isfinite(v))return 4;
 unsigned index=0;
 while(index+1<FFT_CHOICES && v>=1.5f*fft_size(index))index++;
 return index;
}
static inline int valid_fft(unsigned n){return n>=FFT_MIN&&n<=FFT_MAX&&!(n&(n-1));}
typedef struct {
 unsigned n,hop,bins;
 /* Each plan is prepared once at instantiate, never on the audio thread. */
 float window[FFT_MAX];
 Complex twiddle[FFT_MAX/2];
 uint16_t bitrev[FFT_MAX];
 unsigned char band[MAX_BINS],band0[MAX_BINS];
 float frac[MAX_BINS],norm2[MAX_BINS];
} FFTPlan;
typedef struct {
 /* Published profile and display data; shared only through lock-free atomics. */
 AtomicU32 seq, meter_viewers, meter_epoch;
 AtomicI32 valid, capturing, result, frames, clear_ack;
 AtomicU32 fft_n,print_n;
 AtomicF32 sample_rate, print_rate, profile[MAX_BINS], meter_in[BANDS], meter_out[BANDS], meter_noise[BANDS], meter_gain[BANDS];
} Telemetry;
typedef struct {
 float rate;
 float *ports[PORT_COUNT];
 uint32_t profile_key,string_type;
 Telemetry view;
 FFTPlan plans[FFT_CHOICES];
 const FFTPlan *plan;
 /* Audio-thread-owned processing and capture buffers. */
 unsigned pos, warmup, nlearn, learn_samples, print_n;
 unsigned meter_epoch, meter_left;
 int meter_was_active;
 float print_rate;
 int learning, clear_held, use_profile;
 float input[2][FFT_MAX], ola[2][FFT_MAX];
 Complex x[2][FFT_MAX];
 /* Never alter the original print just because the active resolution changes. */
 float print[MAX_BINS], noise[MAX_BINS], learned[MAX_BINS], power_env[MAX_BINS];
 float noise_gain[MAX_BINS], dyn_gain[MAX_BINS], wanted[MAX_BINS];
 float control[PORT_COUNT], eq_smooth[BANDS], mix, trim, delta;
 /* A size change is discontinuous in delay; declick the transition. */
 float last_y[2], old_tail[2];
 unsigned transition_pos, transition_len, fade_len;
} Processor;
#endif
