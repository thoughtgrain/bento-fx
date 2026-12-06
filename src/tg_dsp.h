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

#ifndef TG_DSP_H
#define TG_DSP_H

#include "1010music_plugin.h"
#include <string.h>

#define TG_PI		3.14159265f
#define TG_TWO_PI	6.28318531f
#define TG_LN2		0.69314718f


//-----------------------------------------------------------------------------
// Small math
//-----------------------------------------------------------------------------

static inline float tg_clamp(float x, float lo, float hi)
{
	return (x < lo) ? lo : (hi < x) ? hi : x;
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

// A soft saturator: about x for small x, approaching +-1 smoothly
static inline float tg_sat(float x)
{
	if (3.0f < x)
		return 1.0f;
	if (x < -3.0f)
		return -1.0f;
	return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

// A safety limiter for the output: transparent below 0.9, never above 1.5
static inline float tg_safe(float x)
{
	float a = fabsf(x);
	if (a <= 0.9f)
		return x;
	float over = (a - 0.9f) / 0.6f;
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

static inline short tg_to_short(float x)
{
	x *= 32767.0f;
	if (32767.0f < x)
		x = 32767.0f;
	if (x < -32767.0f)
		x = -32767.0f;
	return (short)x;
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

#endif // TG_DSP_H
