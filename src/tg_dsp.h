//
//  tg_dsp.h
//  Shared building blocks for the Thoughtgrain bento plugins: smoothing,
//  filters, LFOs, 16-bit delay lines, tempo helpers. Every function is
//  static inline, so each plugin only carries what it uses.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Rules (the device's): float only, no globals, only the allowed library
//  calls (sinf cosf tanf tanhf expf logf log10f sqrtf floorf ceilf powf fmodf
//  atan2f), and no reads of buffer memory we haven't written.
//
//  Speed: the budget is 500 cycles a sample, shared with cache misses when
//  the rest of the bento is busy. So nothing here calls the math library
//  per sample: per-sample work uses the fast approximations below, and the
//  library is for per-block coefficient work only.
//

#ifndef TG_DSP_H
#define TG_DSP_H

#include "1010music_plugin.h"
#include "tg_log.h"
#include <string.h>

#define TG_PI		3.14159265f
#define TG_TWO_PI	6.28318531f
#define TG_LN2		0.69314718f


//-----------------------------------------------------------------------------
// Small math
//-----------------------------------------------------------------------------

static inline float tg_clamp(float x, float lo, float hi)
{
	return fminf(fmaxf(x, lo), hi);			// VMAXNM/VMINNM on the M7: no branches
}

static inline float tg_flush(float x)
{
	return (fabsf(x) < 1e-20f) ? 0.0f : x;
}

// dB to gain
static inline float tg_db(float db)
{
	return expf(db * 0.115129255f);
}

// 2^x, for octaves
static inline float tg_exp2(float x)
{
	return expf(x * TG_LN2);
}

// A soft saturator: x - x^3/6.75 up to +-1.5, where it meets +-1 with a
// flat slope. Unity gain for small x, no division, no branches.
static inline float tg_sat(float x)
{
	x = tg_clamp(x, -1.5f, 1.5f);
	return x - x * x * x * (1.0f / 6.75f);
}

// Fast 2^x (relative error under 0.001%), any x in about -126..126: the integer
// part goes straight into the float's exponent, a polynomial does the rest.
static inline float tg_pow2(float x)
{
	x = tg_clamp(x, -126.0f, 126.0f);
	float fl = (float)(int)x;
	if (x < fl)
		fl -= 1.0f;
	float f = x - fl;						// 0..1
	float p = 1.0f + f * (0.69312240f + f * (0.24071399f + f * (0.05336797f + f * 0.01276926f)));
	union { float f; int i; } u;
	u.i = ((int)fl + 127) << 23;
	return p * u.f;
}

// Fast log2(x) for x > 0 (error under 0.00002 octaves)
static inline float tg_log2(float x)
{
	union { float f; int i; } u = { x };
	float e = (float)(((u.i >> 23) & 255) - 127);
	u.i = (u.i & 0x007FFFFF) | 0x3F800000;	// Mantissa as 1..2
	float m = u.f - 1.0f;
	return e + m * (1.442668906f + m * (-0.720176102f + m * (0.468028485f + m * (-0.301048798f + m * (0.144685434f - m * 0.034176753f)))));
}

// floor(x) without a library call: truncate, then step down for negatives
// that weren't whole (exact for |x| < 2^31)
static inline float tg_floor(float x)
{
	float t = (float)(int)x;
	return (x < t) ? t - 1.0f : t;
}

// Fast dB to gain, and gain to dB
static inline float tg_db_fast(float db)
{
	return tg_pow2(db * 0.16609640f);		// dB / 6.0206
}

static inline float tg_gain_db(float gain)
{
	return 6.0205999f * tg_log2(gain);
}

// A safety limiter for the output: transparent below 0.9, never above 1.5
static inline float tg_safe(float x)
{
	float a = fabsf(x);
	if (a <= 0.9f)
		return x;
	float over = (a - 0.9f) * 1.6666667f;		// / 0.6, as a multiply
	float y = 0.9f + 0.6f * tg_sat(over);
	return (x < 0.0f) ? -y : y;
}

// sin(2 pi p) for p in 0..1, a fast approximation (error about 0.1%)
static inline float tg_sin1(float p)
{
	float x = 2.0f * p - 1.0f;						// -1..1, and sin(2 pi p) = -sin(pi x)
	float y = 4.0f * x * (1.0f - fabsf(x));
	y = 0.225f * (y * fabsf(y) - y) + y;
	return -y;
}

// Wrap a phase into 0..1
static inline float tg_wrap(float p)
{
	if (1.0f <= p)
		p -= (float)(int)p;
	else if (p < 0.0f)
		p -= (float)(int)p - 1.0f;
	if (1.0f <= p)
		p = 0.0f;
	return p;
}

// A triangle, 0..1..0 over p = 0..1
static inline float tg_tri(float p)
{
	return (p < 0.5f) ? 2.0f * p : 2.0f - 2.0f * p;
}

// Noise -1..1
static inline float tg_noise(unsigned* seed)
{
	*seed = *seed * 1664525u + 1013904223u;
	return (float)((int)(*seed >> 8) - 8388608) * (1.0f / 8388608.0f);
}

static inline unsigned tg_choice(float value)
{
	return (value <= 0.0f) ? 0u : (unsigned)(value + 0.5f);
}


//-----------------------------------------------------------------------------
// Ramps: move a value to its target linearly across one block
//-----------------------------------------------------------------------------

typedef struct
{
	float	value;
	float	step;
} tg_ramp;

static inline void tg_ramp_begin(tg_ramp* r, float target, unsigned frames, unsigned primed)
{
	if (!primed)
		r->value = target;
	r->step = (target - r->value) / (float)frames;
}

static inline float tg_ramp_next(tg_ramp* r)
{
	float v = r->value;
	r->value += r->step;
	return v;
}

static inline void tg_ramp_end(tg_ramp* r, float target)
{
	r->value = target;
}


//-----------------------------------------------------------------------------
// One-pole filters
//-----------------------------------------------------------------------------

// Coefficient for a one-pole low-pass at hz
static inline float tg_onepole_coef(float hz, float sample_rate)
{
	float c = 1.0f - expf(-TG_TWO_PI * hz / sample_rate);
	return tg_clamp(c, 0.0f, 1.0f);
}

static inline float tg_lp1(float* z, float x, float coef)
{
	*z += (x - *z) * coef;
	return *z;
}

static inline float tg_hp1(float* z, float x, float coef)
{
	*z += (x - *z) * coef;
	return x - *z;
}

// Time constant (ms) to a per-sample smoothing coefficient
static inline float tg_ms_coef(float ms, float sample_rate)
{
	float frames = ms * 0.001f * sample_rate;
	if (frames < 1.0f)
		return 1.0f;
	return 1.0f - expf(-1.0f / frames);
}


//-----------------------------------------------------------------------------
// Biquads (RBJ cookbook), transposed direct form II
//-----------------------------------------------------------------------------

typedef struct { float b0, b1, b2, a1, a2; } tg_bq;
typedef struct { float z1, z2; } tg_bq_state;

enum { tg_bq_lowpass, tg_bq_highpass, tg_bq_bandpass, tg_bq_peak, tg_bq_lowshelf, tg_bq_highshelf, tg_bq_notch };

static inline void tg_bq_set(tg_bq* f, unsigned type, float hz, float q, float gain_db, float sample_rate)
{
	hz = tg_clamp(hz, 10.0f, 0.45f * sample_rate);
	if (q < 0.1f)
		q = 0.1f;
	float w = TG_TWO_PI * hz / sample_rate;
	float cw = cosf(w), sw = sinf(w);
	float alpha = sw / (2.0f * q);
	float A = expf(gain_db * 0.0575646273f);		// 10^(dB/40)
	float b0, b1, b2, a0, a1, a2;

	switch (type)
	{
		case tg_bq_highpass:
			b0 = (1.0f + cw) * 0.5f; b1 = -(1.0f + cw); b2 = b0;
			a0 = 1.0f + alpha; a1 = -2.0f * cw; a2 = 1.0f - alpha;
			break;
		case tg_bq_bandpass:		// 0 dB peak gain
			b0 = alpha; b1 = 0.0f; b2 = -alpha;
			a0 = 1.0f + alpha; a1 = -2.0f * cw; a2 = 1.0f - alpha;
			break;
		case tg_bq_peak:
			b0 = 1.0f + alpha * A; b1 = -2.0f * cw; b2 = 1.0f - alpha * A;
			a0 = 1.0f + alpha / A; a1 = -2.0f * cw; a2 = 1.0f - alpha / A;
			break;
		case tg_bq_lowshelf:
		{
			float s = 2.0f * sqrtf(A) * alpha;
			b0 = A * ((A + 1.0f) - (A - 1.0f) * cw + s);
			b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cw);
			b2 = A * ((A + 1.0f) - (A - 1.0f) * cw - s);
			a0 = (A + 1.0f) + (A - 1.0f) * cw + s;
			a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cw);
			a2 = (A + 1.0f) + (A - 1.0f) * cw - s;
			break;
		}
		case tg_bq_highshelf:
		{
			float s = 2.0f * sqrtf(A) * alpha;
			b0 = A * ((A + 1.0f) + (A - 1.0f) * cw + s);
			b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cw);
			b2 = A * ((A + 1.0f) + (A - 1.0f) * cw - s);
			a0 = (A + 1.0f) - (A - 1.0f) * cw + s;
			a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cw);
			a2 = (A + 1.0f) - (A - 1.0f) * cw - s;
			break;
		}
		case tg_bq_notch:
			b0 = 1.0f; b1 = -2.0f * cw; b2 = 1.0f;
			a0 = 1.0f + alpha; a1 = -2.0f * cw; a2 = 1.0f - alpha;
			break;
		case tg_bq_lowpass:
		default:
			b0 = (1.0f - cw) * 0.5f; b1 = 1.0f - cw; b2 = b0;
			a0 = 1.0f + alpha; a1 = -2.0f * cw; a2 = 1.0f - alpha;
			break;
	}

	float inv = 1.0f / a0;
	f->b0 = b0 * inv; f->b1 = b1 * inv; f->b2 = b2 * inv;
	f->a1 = a1 * inv; f->a2 = a2 * inv;
}

static inline float tg_bq_run(const tg_bq* f, tg_bq_state* s, float x)
{
	float y = f->b0 * x + s->z1;
	s->z1 = f->b1 * x - f->a1 * y + s->z2;
	s->z2 = f->b2 * x - f->a2 * y;
	return y;
}

// Run one biquad over a whole buffer, in place: its coefficients and state
// stay in registers, which is much cheaper than running every band per sample
static inline void tg_bq_block(const tg_bq* f, tg_bq_state* s, float* x, unsigned n)
{
	float b0 = f->b0, b1 = f->b1, b2 = f->b2, a1 = f->a1, a2 = f->a2;
	float z1 = s->z1, z2 = s->z2;
	for (unsigned i = 0; i < n; i++)
	{
		float in = x[i];
		float y = b0 * in + z1;
		z1 = b1 * in - a1 * y + z2;
		z2 = b2 * in - a2 * y;
		x[i] = y;
	}
	s->z1 = tg_flush(z1);
	s->z2 = tg_flush(z2);
}

// Two biquads in series on both channels of a buffer, in place: one load and
// one store per sample for four filters. Pass f2 = 0 for just one band.
static inline void tg_bq_pair_stereo(const tg_bq* f1, tg_bq_state* s1l, tg_bq_state* s1r,
									 const tg_bq* f2, tg_bq_state* s2l, tg_bq_state* s2r,
									 float* xl, float* xr, unsigned n)
{
	float a0 = f1->b0, a1 = f1->b1, a2 = f1->b2, a3 = f1->a1, a4 = f1->a2;
	float p1 = s1l->z1, p2 = s1l->z2, q1 = s1r->z1, q2 = s1r->z2;
	if (!f2)
	{
		for (unsigned i = 0; i < n; i++)
		{
			float l = xl[i], r = xr[i];
			float yl = a0 * l + p1;
			p1 = a1 * l - a3 * yl + p2;
			p2 = a2 * l - a4 * yl;
			float yr = a0 * r + q1;
			q1 = a1 * r - a3 * yr + q2;
			q2 = a2 * r - a4 * yr;
			xl[i] = yl;
			xr[i] = yr;
		}
	}
	else
	{
		float c0 = f2->b0, c1 = f2->b1, c2 = f2->b2, c3 = f2->a1, c4 = f2->a2;
		float u1 = s2l->z1, u2 = s2l->z2, v1 = s2r->z1, v2 = s2r->z2;
		for (unsigned i = 0; i < n; i++)
		{
			float l = xl[i], r = xr[i];
			float yl = a0 * l + p1;
			p1 = a1 * l - a3 * yl + p2;
			p2 = a2 * l - a4 * yl;
			float yr = a0 * r + q1;
			q1 = a1 * r - a3 * yr + q2;
			q2 = a2 * r - a4 * yr;
			float zl = c0 * yl + u1;
			u1 = c1 * yl - c3 * zl + u2;
			u2 = c2 * yl - c4 * zl;
			float zr = c0 * yr + v1;
			v1 = c1 * yr - c3 * zr + v2;
			v2 = c2 * yr - c4 * zr;
			xl[i] = zl;
			xr[i] = zr;
		}
		s2l->z1 = tg_flush(u1); s2l->z2 = tg_flush(u2); s2r->z1 = tg_flush(v1); s2r->z2 = tg_flush(v2);
	}
	s1l->z1 = tg_flush(p1); s1l->z2 = tg_flush(p2); s1r->z1 = tg_flush(q1); s1r->z2 = tg_flush(q2);
}

// Run every active band of a filter set over both channels, two at a time
static inline void tg_bq_bands(const tg_bq* f, tg_bq_state (*s)[2], const unsigned* on, unsigned bands,
							   float* xl, float* xr, unsigned n)
{
	int pending = -1;
	for (unsigned b = 0; b < bands; b++)
	{
		if (!on[b])
			continue;
		if (pending < 0)
		{
			pending = (int)b;
			continue;
		}
		tg_bq_pair_stereo(&f[pending], &s[pending][0], &s[pending][1], &f[b], &s[b][0], &s[b][1], xl, xr, n);
		pending = -1;
	}
	if (0 <= pending)
		tg_bq_pair_stereo(&f[pending], &s[pending][0], &s[pending][1], 0, 0, 0, xl, xr, n);
}

static inline void tg_bq_flush(tg_bq_state* s)
{
	s->z1 = tg_flush(s->z1);
	s->z2 = tg_flush(s->z2);
}


//-----------------------------------------------------------------------------
// State-variable filter (zero-delay feedback, Simper/Zavalishin): low, band
// and high outputs at once, stable under fast modulation.
//-----------------------------------------------------------------------------

typedef struct { float ic1, ic2; } tg_svf;
typedef struct { float lp, bp, hp; } tg_svf_out;

// g from a cutoff: tan(pi f / fs), clamped below Nyquist
static inline float tg_svf_g(float hz, float sample_rate)
{
	hz = tg_clamp(hz, 10.0f, 0.45f * sample_rate);
	return tanf(TG_PI * hz / sample_rate);
}

// k = 1/Q: 2 is no resonance, toward 0 is a lot
static inline tg_svf_out tg_svf_run(tg_svf* s, float x, float g, float k)
{
	tg_svf_out o;
	float a1 = 1.0f / (1.0f + g * (g + k));
	float v3 = x - s->ic2;
	float v1 = a1 * s->ic1 + g * a1 * v3;
	float v2 = s->ic2 + g * v1;
	s->ic1 = 2.0f * v1 - s->ic1;
	s->ic2 = 2.0f * v2 - s->ic2;
	o.lp = v2;
	o.bp = v1;
	o.hp = x - k * v1 - v2;
	return o;
}

// The same filter with its coefficients worked out once (no division per
// sample): set it per block, or ramp g and recompute every few samples.
typedef struct { float a1, a2, a3, k; } tg_svf_coef;

static inline tg_svf_coef tg_svf_make(float g, float k)
{
	tg_svf_coef c;
	c.a1 = 1.0f / (1.0f + g * (g + k));
	c.a2 = g * c.a1;
	c.a3 = g * c.a2;
	c.k = k;
	return c;
}

static inline tg_svf_out tg_svf_tick(tg_svf* s, float x, const tg_svf_coef* c)
{
	tg_svf_out o;
	float v3 = x - s->ic2;
	float v1 = c->a1 * s->ic1 + c->a2 * v3;
	float v2 = s->ic2 + c->a2 * s->ic1 + c->a3 * v3;
	s->ic1 = 2.0f * v1 - s->ic1;
	s->ic2 = 2.0f * v2 - s->ic2;
	o.lp = v2;
	o.bp = v1;
	o.hp = x - c->k * v1 - v2;
	return o;
}

// Low-pass only, for when that's all a filter needs
static inline float tg_svf_lp(tg_svf* s, float x, const tg_svf_coef* c)
{
	float v3 = x - s->ic2;
	float v1 = c->a1 * s->ic1 + c->a2 * v3;
	float v2 = s->ic2 + c->a2 * s->ic1 + c->a3 * v3;
	s->ic1 = 2.0f * v1 - s->ic1;
	s->ic2 = 2.0f * v2 - s->ic2;
	return v2;
}

// Notch only: x - k * band (low + high, without building them)
static inline float tg_svf_notch(tg_svf* s, float x, const tg_svf_coef* c)
{
	float v3 = x - s->ic2;
	float v1 = c->a1 * s->ic1 + c->a2 * v3;
	float v2 = s->ic2 + c->a2 * s->ic1 + c->a3 * v3;
	s->ic1 = 2.0f * v1 - s->ic1;
	s->ic2 = 2.0f * v2 - s->ic2;
	return x - c->k * v1;
}

static inline void tg_svf_flush(tg_svf* s)
{
	s->ic1 = tg_flush(s->ic1);
	s->ic2 = tg_flush(s->ic2);
}


//-----------------------------------------------------------------------------
// 16-bit delay lines in the plugin's buffer. A line is a power-of-two ring
// of shorts. The caller counts frames written since reset ("filled") and
// passes it to reads, so we never read memory we haven't written.
//-----------------------------------------------------------------------------

typedef struct
{
	short*		data;
	unsigned	mask;		// size - 1
} tg_line;

#if defined(__ARM_FEATURE_SAT)
#include <arm_acle.h>
#endif

// Float to int, rounded to nearest. Truncating (a plain cast) rounds toward
// zero, which in a feedback loop shaves a little off every pass: tails died
// early at low levels until 1.2. vcvtr rounds in the same one instruction.
static inline int tg_round_int(float x)
{
#if defined(__ARM_FP)  &&  defined(__thumb2__)
	__asm__ ("vcvtr.s32.f32 %0, %0" : "+t" (x));
	union { float f; int i; } u = { x };
	return u.i;
#else
	return (int)lrintf(x);
#endif
}

static inline short tg_to_short(float x)
{
#if defined(__ARM_FEATURE_SAT)
	return (short)__ssat(tg_round_int(x * 32767.0f), 16);	// The M7 saturates in one instruction
#else
	return (short)tg_round_int(tg_clamp(x, -1.0f, 1.0f) * 32767.0f);
#endif
}

// A value already in short units (-32767..32767) to a stored short, saturating.
// Reverbs keep their networks in these units, so reads and writes skip the
// scaling multiply.
static inline short tg_short_raw(float x)
{
#if defined(__ARM_FEATURE_SAT)
	return (short)__ssat(tg_round_int(x), 16);
#else
	return (short)tg_round_int(tg_clamp(x, -32767.0f, 32767.0f));
#endif
}

// Hand out lines from the buffer; returns the next free short
static inline short* tg_line_init(tg_line* line, short* at, unsigned size)
{
	line->data = at;
	line->mask = size - 1u;
	return at + size;
}

static inline void tg_line_write(tg_line* line, unsigned pos, float x)
{
	line->data[pos & line->mask] = tg_to_short(x);
}

// The sample d frames before pos (d >= 0), or 0 if not written yet
static inline float tg_line_tap(const tg_line* line, unsigned pos, unsigned d, unsigned filled)
{
	if (filled <= d)
		return 0.0f;
	return (float)line->data[(pos - d) & line->mask] * (1.0f / 32767.0f);
}

// The same, once at least d + 1 frames have been written: no check
static inline float tg_line_tapu(const tg_line* line, unsigned pos, unsigned d)
{
	return (float)line->data[(pos - d) & line->mask] * (1.0f / 32767.0f);
}

// Fractional delay, unchecked: d must be 0 .. size - 2, with that much written
static inline float tg_line_readu(const tg_line* line, unsigned pos, float d)
{
	unsigned i = (unsigned)d;
	float frac = d - (float)i;
	const short* data = line->data;
	unsigned m = line->mask;
	float a = (float)data[(pos - i) & m];
	float b = (float)data[(pos - i - 1u) & m];
	return (a + (b - a) * frac) * (1.0f / 32767.0f);
}

// Fractional delay d frames before pos, linear interpolation
static inline float tg_line_read(const tg_line* line, unsigned pos, float d, unsigned filled)
{
	if (d < 0.0f)
		d = 0.0f;
	float max = (float)line->mask - 1.0f;
	if (max < d)
		d = max;
	unsigned i = (unsigned)d;
	float frac = d - (float)i;
	float a = tg_line_tap(line, pos, i, filled);
	float b = tg_line_tap(line, pos, i + 1u, filled);
	return a + (b - a) * frac;
}


//-----------------------------------------------------------------------------
// Half-rate lines: store every pair of frames as one short, which doubles the
// delay that fits in a buffer (for echoes and reverbs, where the top octave
// matters less). The plugin keeps one tg_half_clock for all its half lines.
//-----------------------------------------------------------------------------

typedef struct
{
	unsigned	pos;		// Index of the next half-rate write
	unsigned	filled;		// Half-rate samples written since reset
	unsigned	odd;		// 1 on the second frame of a pair
} tg_half_clock;

typedef struct
{
	tg_line		line;
	float		acc;
} tg_half;

// Feed one frame; on the second of a pair, store their average
static inline void tg_half_write(tg_half* h, const tg_half_clock* clk, float x)
{
	h->acc += x;
	if (clk->odd)
	{
		tg_line_write(&h->line, clk->pos, 0.5f * h->acc);
		h->acc = 0.0f;
	}
}

// After every line has had this frame
static inline void tg_half_tick(tg_half_clock* clk, unsigned size)
{
	if (clk->odd)
	{
		clk->pos++;
		if (clk->filled < size)
			clk->filled++;
	}
	clk->odd ^= 1u;
}

// The signal d frames ago (full-rate frames, fractional). Read before this
// frame's writes: the newest stored pair is centered 1.5 frames back, or
// 2.5 on the second frame of a pair.
static inline float tg_half_read(const tg_half* h, const tg_half_clock* clk, float d)
{
	float dh = 0.5f * (d - 1.5f - (clk->odd ? 1.0f : 0.0f));
	return tg_line_read(&h->line, clk->pos - 1u, dh, clk->filled);
}

// The same idea for stereo, interleaved: left and right of a pair sit side
// by side, so both channels share the index math and the cache line. Copy
// it to a local in process() and back at the end, so it stays in registers.
typedef struct
{
	short*		data;		// Interleaved L/R, (mask + 1) half-rate frames
	unsigned	mask;
	unsigned	pos;		// Next half-rate frame to write
	unsigned	filled;		// Half-rate frames written since reset
	unsigned	odd;		// 1 on the second frame of a pair
	float		acc_l, acc_r;
} tg_hstereo;

static inline void tg_hs_init(tg_hstereo* h, short* data, unsigned frames)
{
	h->data = data;
	h->mask = frames - 1u;
	h->pos = h->filled = h->odd = 0;
	h->acc_l = h->acc_r = 0.0f;
}

// Channel ch (0 left, 1 right), d full-rate frames ago (d >= 4). Read before
// this frame's write.
static inline float tg_hs_read(const tg_hstereo* h, float d, unsigned ch)
{
	float dh = 0.5f * (d - 1.5f) - (h->odd ? 0.5f : 0.0f);
	unsigned i = (unsigned)dh;
	float frac = dh - (float)i;
	if (h->filled <= i + 1u)
		return 0.0f;
	unsigned newest = h->pos - 1u;
	const short* a = h->data + 2u * ((newest - i) & h->mask) + ch;
	const short* b = h->data + 2u * ((newest - i - 1u) & h->mask) + ch;
	float fa = (float)*a;
	return (fa + ((float)*b - fa) * frac) * (1.0f / 32767.0f);
}

// Feed this frame's pair of values; every second frame stores their averages
static inline void tg_hs_write(tg_hstereo* h, float l, float r)
{
	if (h->odd)
	{
		short* w = h->data + 2u * (h->pos & h->mask);
		w[0] = tg_to_short(0.5f * (h->acc_l + l));
		w[1] = tg_to_short(0.5f * (h->acc_r + r));
		h->pos++;
		if (h->filled <= h->mask)
			h->filled++;
		h->odd = 0;
	}
	else
	{
		h->acc_l = l;
		h->acc_r = r;
		h->odd = 1;
	}
}

// Steps for a tempo-synced time, halved until it fits in max_frames
static inline float tg_fit_time(float steps, float step_frames, float max_frames)
{
	float frames = steps * step_frames;
	while (max_frames < frames  &&  1.0f < frames)
		frames *= 0.5f;
	return frames;
}


//-----------------------------------------------------------------------------
// Allpass diffuser on a 16-bit line (Schroeder): for reverbs
//-----------------------------------------------------------------------------

static inline float tg_allpass(tg_line* line, unsigned pos, unsigned len, float g, float x, unsigned filled)
{
	float d = tg_line_tap(line, pos, len, filled);
	float v = x + g * d;
	tg_line_write(line, pos, v);
	return d - g * v;
}


//-----------------------------------------------------------------------------
// Tempo
//-----------------------------------------------------------------------------

static inline float tg_tempo(const mp_transport* tr)
{
	return (20.0f < tr->tempo_bpm) ? tr->tempo_bpm : 120.0f;
}

// Frames in one sequencer step (a 16th note)
static inline float tg_step_frames(const mp_transport* tr, float sample_rate)
{
	return 15.0f * sample_rate / tg_tempo(tr);
}

// Note values, in 16th-note steps, for tempo-synced times
__attribute__((unused)) static const char* const k_tg_div_names[] = { "1/64", "1/32", "1/16t", "1/16", "1/8t", "1/16d", "1/8", "1/4t", "1/8d", "1/4", "1/2t", "1/4d", "1/2" };
__attribute__((unused)) static const float k_tg_div_steps[] = { 0.25f, 0.5f, 0.6666667f, 1.0f, 1.3333333f, 1.5f, 2.0f, 2.6666667f, 3.0f, 4.0f, 5.3333333f, 6.0f, 8.0f };
#define TG_DIV_COUNT	13

// LFO start phase choices: Off runs free; the rest restart the LFO on each note (inserts)
__attribute__((unused)) static const char* const k_tg_phase_names[] = { "Off", "0", "90", "180", "270" };

// Start phase (0..1) for a choice, or -1 for Off
static inline float tg_start_phase(float value)
{
	unsigned c = tg_choice(value);
	return (c == 0u) ? -1.0f : 0.25f * (float)(c - 1u);
}

// Whether a note-on arrived this block
static inline unsigned tg_note_on(const mp_fx_block* blk)
{
	for (unsigned n = 0; n < blk->note_count; n++)
		if (blk->notes[n].type == MP_NOTE_ON)
			return 1u;
	return 0u;
}

//-----------------------------------------------------------------------------
// Added in 1.2: key tracking, followers, alias-free shapers, LFO shapes, sync
//-----------------------------------------------------------------------------

// Pitch ratio for a MIDI note, relative to middle C (note 60 = 1.0)
static inline float tg_note_ratio(unsigned note)
{
	return tg_pow2(((float)note - 60.0f) * (1.0f / 12.0f));
}

// The last note-on in a block, or -1 if there was none
static inline int tg_last_note(const mp_fx_block* blk)
{
	int last = -1;
	for (unsigned n = 0; n < blk->note_count; n++)
		if (blk->notes[n].type == MP_NOTE_ON)
			last = blk->notes[n].note;
	return last;
}

// The frame of the first note-on in a block, or -1
static inline int tg_first_note_frame(const mp_fx_block* blk)
{
	for (unsigned n = 0; n < blk->note_count; n++)
		if (blk->notes[n].type == MP_NOTE_ON)
			return (int)blk->notes[n].offset;
	return -1;
}

// Envelope follower: fast attack, slow release, on |x|. Coefs from tg_onepole_coef.
static inline float tg_follow(float* env, float x, float attack, float release)
{
	float a = fabsf(x);
	float e = *env;
	e += ((e < a) ? attack : release) * (a - e);
	*env = e;
	return e;
}

// The louder channel's peak over a block of input (an effect that already
// loops over its input can track the peak there instead, and use the last
// block's: a block late is fine for ducking or gating)
static inline float tg_block_peak(const mp_fx_block* blk)
{
	float pk = 0.0f;
	for (unsigned i = 0; i < blk->frames; i++)
		pk = fmaxf(pk, fmaxf(fabsf(blk->in_l[i]), fabsf(blk->in_r[i])));
	return pk;
}

// Duck: dips a wet signal while the input plays and lets it back up in the
// gaps. The input's block peak drives a follower that jumps up and falls
// over about 250 ms; at Duck 100% a full-scale input takes the wet down
// about 19 dB (gain 1 / (1 + 8 Duck^2 level)), the same curve as Petal
// Echo's. Worked out once a block; returns the gain at the block's start
// and its per-frame step, so the caller ramps it.
typedef struct
{
	float	env, gain;		// gain 0: not started
} tg_duck;

static inline float tg_duck_run(tg_duck* d, float peak, float amount, unsigned frames, float sample_rate, float* step)
{
	float e = d->env;
	float a = (float)frames / (0.25f * sample_rate);
	e = (e < peak) ? peak : e + (peak - e) * (a / (1.0f + a));	// (a / (1 + a): 1 - e^-a, near enough for a < 0.1)
	d->env = e;
	float target = 1.0f / (1.0f + 8.0f * amount * amount * e);
	float g0 = (0.0f < d->gain) ? d->gain : target;
	d->gain = target;
	*step = (target - g0) / (float)frames;
	return g0;
}

// Env: the input's level as 0..1, for moving a control with the playing (an
// auto-wah). A follower on the block peak, up in about 5 ms and down in
// about 150 ms, read on a dB scale: -48 dB is 0, -6 dB is 1, so it follows
// dynamics, not just the loudest hits.
static inline float tg_env_run(float* env, float peak, unsigned frames, float sample_rate)
{
	float e = *env;
	float a = (float)frames / (((e < peak) ? 0.005f : 0.15f) * sample_rate);
	float c = a / (1.0f + a);			// About 1 - e^-a
	e = tg_flush(e + (peak - e) * c);
	*env = e;
	return tg_clamp((tg_gain_db(fmaxf(e, 1e-6f)) + 48.0f) * (1.0f / 42.0f), 0.0f, 1.0f);
}

// A softer saturator, closer to 1.0's rational curve: x - a x^3 + b x^5, which
// meets +-1 with a flat slope at +-1.87. No division, no branches.
static inline float tg_sat_soft(float x)
{
	x = tg_clamp(x, -1.87f, 1.87f);
	float x2 = x * x;
	return x * (1.0f + x2 * (-0.189626f + x2 * 0.016181f));
}

// Antiderivative of tg_sat, for ADAA. Without branches: the polynomial up
// to 1.5, where it reaches 0.9375, then a straight line of slope 1 (the
// saturator's flat top): F(|x|) = P(min(|x|, 1.5)) + (|x| - min(|x|, 1.5)).
static inline float tg_sat_int(float x)
{
	float a = fabsf(x);
	float m = fminf(a, 1.5f);
	float m2 = m * m;
	return m2 * (0.5f - m2 * (1.0f / 27.0f)) + (a - m);
}

// tg_sat with first-order antiderivative anti-aliasing: the average of the
// curve between the last input and this one, so hard drive aliases far less.
// *prev holds the last input and its antiderivative ({x, F(x)}).
static inline float tg_sat_adaa(float prev[2], float x)
{
	float f = tg_sat_int(x);
	float dx = x - prev[0];
	float y;
	if (__builtin_expect(1e-3f <= fabsf(dx), 1))		// A real branch: the fallback is rare
		y = (f - prev[1]) / dx;
	else
		y = tg_sat(0.5f * (x + prev[0]));
	prev[0] = x;
	prev[1] = f;
	return y;
}

// A triangle wavefolder, -1..1, period 4: x for |x| <= 1, folding back past it
static inline float tg_fold(float x)
{
	float p = x + 1.0f;
	p -= 4.0f * tg_floor(p * 0.25f);				// 0..4
	return (p <= 2.0f) ? p - 1.0f : 3.0f - p;
}

static inline float tg_fold_int(float x)
{
	float p = x + 1.0f;
	p -= 4.0f * tg_floor(p * 0.25f);
	return (p <= 2.0f) ? p * (0.5f * p - 1.0f) : p * (3.0f - 0.5f * p) - 4.0f;
}

// tg_fold with antiderivative anti-aliasing; prev as for tg_sat_adaa
static inline float tg_fold_adaa(float prev[2], float x)
{
	float f = tg_fold_int(x);
	float dx = x - prev[0];
	float y = (fabsf(dx) < 1e-3f) ? tg_fold(0.5f * (x + prev[0])) : (f - prev[1]) / dx;
	prev[0] = x;
	prev[1] = f;
	return y;
}

// LFO shapes, -1..1 over phase 0..1. Sine and triangle start at 0 going up.
__attribute__((unused)) static const char* const k_tg_lfo_names[] = { "Sine", "Tri", "Saw", "Ramp", "Square", "S&H" };
#define TG_LFO_SINE		0u
#define TG_LFO_TRI		1u
#define TG_LFO_SAW		2u		// Falling
#define TG_LFO_RAMP		3u		// Rising
#define TG_LFO_SQUARE	4u
#define TG_LFO_SH		5u		// Sample and hold: the caller supplies the held value

static inline float tg_lfo(float p, unsigned shape, float held)
{
	switch (shape)
	{
	case TG_LFO_TRI:	return (p < 0.25f) ? 4.0f * p : (p < 0.75f) ? 2.0f - 4.0f * p : 4.0f * p - 4.0f;
	case TG_LFO_SAW:	return 1.0f - 2.0f * p;
	case TG_LFO_RAMP:	return 2.0f * p - 1.0f;
	case TG_LFO_SQUARE:	return (p < 0.5f) ? 1.0f : -1.0f;
	case TG_LFO_SH:		return held;
	default:			return tg_sin1(p);
	}
}

// Tempo sync: where the song is (0..1) in a cycle of `steps` 16th notes,
// from the transport, so a synced LFO lines up with the bars.
static inline float tg_sync_phase(const mp_transport* tr, float steps)
{
	unsigned cycle = (unsigned)(steps * (MP_TICKS_PER_BEAT / 4) + 0.5f);
	if (cycle < 1u)
		cycle = 1u;
	return (float)mp_ticks_mod(tr->song_ticks, cycle) / (float)cycle;
}

// Sync choices for LFO rates: Off, then bars and note values
__attribute__((unused)) static const char* const k_tg_sync_names[] = { "Off", "4 bar", "2 bar", "1 bar", "1/2", "1/4", "1/8", "1/16" };
__attribute__((unused)) static const float k_tg_sync_steps[] = { 0.0f, 64.0f, 32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f };
#define TG_SYNC_COUNT	8

// Sleeping through silence. An effect calls this once per block with its
// last output peak; it returns 1 when the effect may skip its work and pass
// the dry signal: the input has been below -80 dB, and the output too, for
// `hold` blocks in a row (long enough for anything still inside the effect,
// in a pre-delay or a delay line, to have come out). The input is scanned
// only once the output is quiet, so a busy effect pays nothing for this.
#define TG_QUIET	1e-4f			// -80 dB

static inline unsigned tg_idle(unsigned* quiet, unsigned hold, float out_peak, const mp_fx_block* blk)
{
	unsigned q = (out_peak < TG_QUIET);
	for (unsigned i = 0; q  &&  i < blk->frames; i++)
		q = (fmaxf(fabsf(blk->in_l[i]), fabsf(blk->in_r[i])) < TG_QUIET);
	if (!q)
	{
		*quiet = 0;
		return 0u;
	}
	if (*quiet < hold)
	{
		++*quiet;
		return 0u;
	}
	return 1u;
}

// Blocks (of up to 128 frames) in a stretch of seconds, for tg_idle's hold
static inline unsigned tg_hold_blocks(float seconds, float sample_rate)
{
	return (unsigned)(seconds * sample_rate * (1.0f / 128.0f)) + 2u;
}

// Interleaved 16-bit stereo, both channels of a frame read with one 32-bit
// load: TG_MAC_L/R multiply the left (bottom) or right (top) half by a
// 16-bit weight and add, in one instruction on the M7 (DSP extension).
// Weights in Q15 that sum to at most 1 can't overflow the 32-bit sum.
#if defined(__ARM_FEATURE_DSP)
#include <arm_acle.h>
#define TG_MAC_L(acc, word, w)	__smlabb((int)(word), (w), (acc))
#define TG_MAC_R(acc, word, w)	__smlatb((int)(word), (w), (acc))
#else
#define TG_MAC_L(acc, word, w)	((acc) + (int)(short)((word) & 0xFFFFu) * (int)(short)(w))
#define TG_MAC_R(acc, word, w)	((acc) + (int)(short)((word) >> 16) * (int)(short)(w))
#endif

//-----------------------------------------------------------------------------
// The mod LFO (1.2): one LFO per effect that moves a control of your choice.
//
// Five controls go near the end of each effect's list (TG_MOD_PARAMS): Dest
// (Off, or one of the effect's own controls), Amt (-100..100%), Rate, Sync
// (Off, or 4 bars to a 16th on the song) and Wave. Dest comes first because
// nothing happens until it's set. Each block, tg_mod_run
// copies the controls, moves the Dest one by the LFO, and hands the copy to
// the effect, which runs as if you'd turned that knob. At 100% the LFO sweeps
// half the control's range either way (on an octave scale for Hz and the
// other exponential controls), clamped to the range.
//
// It runs once a block: about 100 instructions, 0.2% of the budget. The
// control moves in steps of a block (2.7 ms); effects that smooth or
// recalculate within a block (most of them) glide between them.
//-----------------------------------------------------------------------------

typedef struct
{
	float		phase;			// 0..1
	float		held;			// S&H's value
	unsigned	seed;
} tg_mod;

#define TG_MOD_COUNT	5		// Controls it adds
#define TG_MOD_PARAMS(dests) \
	{ "mdest",  "LFO Dest",  0.0f,  (float)(dests), 0.0f, mp_unit_choice, mp_curve_linear }, \
	{ "mdepth", "LFO Amt", -1.0f, 1.0f,  0.0f, mp_unit_percent, mp_curve_linear }, \
	{ "mrate",  "LFO Rate",  0.02f, 10.0f, 1.0f, mp_unit_hz,      mp_curve_exp }, \
	{ "msync",  "LFO Sync",  0.0f,  (float)(TG_SYNC_COUNT - 1), 0.0f, mp_unit_choice, mp_curve_linear }, \
	{ "mshape", "LFO Wave", 0.0f,  5.0f,  0.0f, mp_unit_choice,  mp_curve_linear }
#define TG_MOD_CHOICES(dest_names)	dest_names, 0, 0, k_tg_sync_names, k_tg_lfo_names

// The sine-only LFO: the same, without Wave (four controls: Dest, Amt,
// Rate, Sync), for an effect that needs the room under the SDK's 16-control
// limit. Pass TG_MOD_SINE_ONLY | the Dest control's index as `first`.
#define TG_MOD_SINE_ONLY	0x100u
#define TG_MOD_PARAMS_SINE(dests) \
	{ "mdest",  "LFO Dest",  0.0f,  (float)(dests), 0.0f, mp_unit_choice, mp_curve_linear }, \
	{ "mdepth", "LFO Amt", -1.0f, 1.0f,  0.0f, mp_unit_percent, mp_curve_linear }, \
	{ "mrate",  "LFO Rate",  0.02f, 10.0f, 1.0f, mp_unit_hz,      mp_curve_exp }, \
	{ "msync",  "LFO Sync",  0.0f,  (float)(TG_SYNC_COUNT - 1), 0.0f, mp_unit_choice, mp_curve_linear }
#define TG_MOD_CHOICES_SINE(dest_names)	dest_names, 0, 0, k_tg_sync_names

// Advances the LFO over the block and returns the controls to use: p itself
// when the LFO is off (Depth 0 or Dest Off), else `copy` with one moved.
// `first` is the index of the Dest control, the first of the five (with
// TG_MOD_SINE_ONLY for the layout without Wave); `to` maps Dest 1, 2, ... to
// control indices.
// Compiled for size, and kept as one function: it runs once a block, so its
// speed doesn't matter, but its code is loaded with every effect.
static __attribute__((noinline, unused, optimize("Os"))) const float* tg_mod_run(tg_mod* m, const mp_fx_block* blk, float sample_rate,
	const mp_param_desc* descs, unsigned count, unsigned first, const unsigned char* to, unsigned dests, float* copy)
{
	const float* p = blk->params;
	unsigned sine_only = (first & TG_MOD_SINE_ONLY) ? 1u : 0u;
	first &= TG_MOD_SINE_ONLY - 1u;

	// The LFO keeps running whether or not it's routed, so it stays in phase
	float inc = p[first + 2u] / sample_rate;			// Dest, Amt, Rate, Sync, Wave
	unsigned sync = tg_choice(p[first + 3u]);
	if (TG_SYNC_COUNT <= sync)
		sync = TG_SYNC_COUNT - 1u;
	if (sync)
	{
		float steps = k_tg_sync_steps[sync];
		inc = 1.0f / (steps * tg_step_frames(blk->transport, sample_rate));
		if (blk->transport->playing)
			m->phase = tg_sync_phase(blk->transport, steps);
	}
	float now = m->phase;
	float next = now + inc * (float)blk->frames;
	if (1.0f <= next)
	{
		next -= tg_floor(next);
		m->held = tg_noise(&m->seed);			// S&H: a new value each cycle
	}
	m->phase = next;

	unsigned dest = tg_choice(p[first]);
	float depth = p[first + 1u];
	if (dest == 0u  ||  dests < dest  ||  depth == 0.0f)
		return p;
	unsigned shape = sine_only ? TG_LFO_SINE : tg_choice(p[first + 4u]);
	if (TG_LFO_SH < shape)
		shape = TG_LFO_SH;
	float v = depth * tg_lfo(now, shape, m->held);

	for (unsigned i = 0; i < count; i++)
		copy[i] = p[i];
	unsigned t = to[dest - 1u];
	const mp_param_desc* d = &descs[t];
	float x;
	if (d->curve == mp_curve_exp  &&  0.0f < d->min)
		x = p[t] * tg_pow2(0.5f * v * tg_log2(d->max / d->min));
	else
		x = p[t] + 0.5f * v * (d->max - d->min);
	copy[t] = tg_clamp(x, d->min, d->max);
	return copy;
}


//-----------------------------------------------------------------------------
// Added with SDK 1.3: buttons and the project's key
//-----------------------------------------------------------------------------

// A button under the knobs on the Track FX screen. BUTTON is momentary (1
// while it's held, never saved), TOGGLE latches (each press flips it, saved
// like a knob). The pad can't reach either, so a Live FX keeps the default.
#define TG_BUTTON(key, label)		{ key, label, 0.0f, 1.0f, 0.0f, mp_unit_button, mp_curve_linear }
#define TG_TOGGLE(key, label, def)	{ key, label, 0.0f, 1.0f, def, mp_unit_toggle, mp_curve_linear }

static inline unsigned tg_on(float value)
{
	return 0.5f < value;
}

// 1 on the block a button goes down. *was remembers the last block.
static inline unsigned tg_pressed(unsigned* was, float value)
{
	unsigned on = tg_on(value);
	unsigned pressed = on  &&  !*was;
	*was = on;
	return pressed;
}

// A copy of the params with one changed: a button standing in for a knob
// while it's held. Returns the copy.
static inline const float* tg_override(const float* p, float* copy, unsigned count, unsigned index, float value)
{
	memcpy(copy, p, count * sizeof(float));
	copy[index] = value;
	return copy;
}

// The project's scale as 12 bits from the root (bit n: n semitones up is in
// it). A transport that doesn't say counts as chromatic.
static inline unsigned tg_key_mask(const mp_transport* tr)
{
	unsigned mask = tr->scale_mask & 0xFFFu;
	return mask ? mask : 0xFFFu;
}

static inline unsigned tg_in_key(const mp_transport* tr, int note)
{
	int degree = (note - (int)(tr->key_root % 12u)) % 12;
	if (degree < 0)
		degree += 12;
	return (tg_key_mask(tr) >> degree) & 1u;
}

// The note in key nearest a pitch (MIDI note numbers, fractional allowed);
// a tie goes to the lower one
static inline float tg_key_snap(const mp_transport* tr, float pitch)
{
	int n = (int)tg_floor(pitch + 0.5f);
	for (int d = 0; d <= 6; d++)
	{
		unsigned lo = tg_in_key(tr, n - d), hi = tg_in_key(tr, n + d);
		if (lo  &&  hi)
			return (pitch - (float)(n - d) <= (float)(n + d) - pitch) ? (float)(n - d) : (float)(n + d);
		if (lo)
			return (float)(n - d);
		if (hi)
			return (float)(n + d);
	}
	return (float)n;
}

static inline float tg_hz_to_pitch(float hz)
{
	return 69.0f + 17.3123405f * logf(hz * (1.0f / 440.0f));
}

static inline float tg_pitch_to_hz(float pitch)
{
	return 440.0f * expf((pitch - 69.0f) * 0.0577622650f);
}

// A frequency moved to the nearest note in the project's key
static inline float tg_key_snap_hz(const mp_transport* tr, float hz)
{
	return tg_pitch_to_hz(tg_key_snap(tr, tg_hz_to_pitch(hz)));
}

#endif // TG_DSP_H
