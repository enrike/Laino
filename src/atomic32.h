/* SPDX-License-Identifier: GPL-3.0-or-later
 * Lock-free, sequentially consistent telemetry words. Native MSVC C does not
 * provide all the C11 atomic operations (in particular atomic float).
 */
#ifndef LAINO_ATOMIC32_H
#define LAINO_ATOMIC32_H
#include <stdint.h>
#include <string.h>
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
typedef volatile long AtomicU32;
typedef volatile long AtomicI32;
typedef volatile long AtomicF32;
static inline uint32_t atom_load_u(AtomicU32 *p) {return (uint32_t)_InterlockedCompareExchange(p,0,0);}
static inline int atom_load_i(AtomicI32 *p) {return (int)_InterlockedCompareExchange(p,0,0);}
static inline float atom_load_f(AtomicF32 *p) {uint32_t n=atom_load_u(p);float f;memcpy(&f,&n,4);return f;}
static inline void atom_store_u(AtomicU32 *p,uint32_t n){(void)_InterlockedExchange(p,(long)n);}
static inline void atom_store_i(AtomicI32 *p,int n){(void)_InterlockedExchange(p,(long)n);}
static inline void atom_store_f(AtomicF32 *p,float f){uint32_t n;memcpy(&n,&f,4);atom_store_u(p,n);}
static inline void atom_inc_u(AtomicU32 *p){(void)_InterlockedIncrement(p);}
static inline void atom_dec_u(AtomicU32 *p){(void)_InterlockedDecrement(p);}
static inline void atom_inc_i(AtomicI32 *p){(void)_InterlockedIncrement(p);}
#define atom_init_u atom_store_u
#define atom_init_i atom_store_i
#define atom_init_f atom_store_f
/* The target Windows architectures guarantee aligned 32-bit Interlocked. */
#define atom_lockfree(p) (sizeof *(p)==4)
#else
#include <stdatomic.h>
typedef _Atomic uint32_t AtomicU32;
typedef _Atomic int AtomicI32;
typedef _Atomic float AtomicF32;
#define atom_load_u atomic_load
#define atom_load_i atomic_load
#define atom_load_f atomic_load
#define atom_store_u atomic_store
#define atom_store_i atomic_store
#define atom_store_f atomic_store
#define atom_inc_u(p) ((void)atomic_fetch_add((p),1))
#define atom_dec_u(p) ((void)atomic_fetch_sub((p),1))
#define atom_inc_i(p) ((void)atomic_fetch_add((p),1))
#define atom_init_u atomic_init
#define atom_init_i atomic_init
#define atom_init_f atomic_init
#define atom_lockfree atomic_is_lock_free
#endif
#endif
