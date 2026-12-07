//
//  abyssverb.c
//  Abyss Verb: one reverb from small rooms to vast halls. Decay sets both
//  how long it rings and how big the space is.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  An 8-line feedback delay network at 16 kHz, a third of the sample rate
//  (16-bit lines, to fit an insert's 64 KB and keep the work down; a tail
//  above about 7 kHz is mostly absorbed in a real room anyway). Short decays shrink the line lengths too, so small
//  settings sound like a room rather than a short hall. In the loop, a high
//  shelf (Freq, Gain) sets how fast the treble dies: Gain at 100% keeps it,
//  lower values darken the tail. HPF and LPF shape what goes in. As a Live
//  FX it rings out after release, shortened to at most 3 s.
//
//  Speed: every ring sits in the buffer at a fixed offset, so reads and
//  writes work with constants; the network ticks once every three frames;
//  and the input is filtered once, in mono.
//

#include "../tg_dsp.h"

#define kLines		8
#define kPreSize	4096u

enum { kPre, kDecay, kFreq, kGain, kHPF, kLPF, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "pre",  "Pre",   0.0f,   150.0f,   15.0f,    mp_unit_ms,      mp_curve_linear },
	{ "dec",  "Decay", 0.2f,   30.0f,    2.5f,     mp_unit_none,    mp_curve_exp },	// Seconds
	{ "freq", "Freq",  500.0f, 16000.0f, 4000.0f,  mp_unit_hz,      mp_curve_exp },
	{ "gain", "Gain",  0.0f,   1.0f,     0.5f,     mp_unit_percent, mp_curve_linear },
	{ "hpf",  "HPF",   20.0f,  2000.0f,  60.0f,    mp_unit_hz,      mp_curve_exp },
	{ "lpf",  "LPF",   500.0f, 20000.0f, 12000.0f, mp_unit_hz,      mp_curve_exp },
	{ "mix",  "Mix",   0.0f,   1.0f,     0.3f,     mp_unit_percent, mp_curve_linear },
};

// Full line lengths at 16 kHz, and the rings that hold them
static const unsigned k_len[kLines] = { 797, 967, 1129, 1289, 1471, 1657, 1811, 1999 };
static const unsigned k_ring[kLines] = { 2048, 2048, 2048, 2048, 2048, 2048, 2048, 2048 };
static const unsigned k_off[kLines] = { 0, 2048, 4096, 6144, 8192, 10240, 12288, 14336 };
#define kPreOff		16384u
#define kDiff0Off	(kPreOff + kPreSize)
#define kDiff1Off	(kDiff0Off + 128u)
#define kBufShorts	(kDiff1Off + 256u)

typedef struct
{
	short*		buf;			// Every ring, at the offsets above
	float		sample_rate, core_rate;
	unsigned	pos, filled, odd;
	float		pending;		// The first frame of a pair the last block left half done
	float		shelf[kLines];
	unsigned	len[kLines];
	float		gain[kLines];
	float		decay;
	float		cur_l, cur_r, prev_l, prev_r;
	float		in_hp, in_lp;	// Mono input filters
	float		up[2];			// Output smoothing
	float		tail_peak;
	float		mix;
	unsigned	primed;
} abyssverb_state;

// Per-block settings for the network
typedef struct
{
	unsigned	pre;			// Pre-delay, ticks
	float		shelf_coef, shelf_gain;
} core_set;


static inline __attribute__((always_inline)) void hadamard8(float* x)
{
	float a0 = x[0] + x[1], a1 = x[0] - x[1], a2 = x[2] + x[3], a3 = x[2] - x[3];
	float a4 = x[4] + x[5], a5 = x[4] - x[5], a6 = x[6] + x[7], a7 = x[6] - x[7];
	float b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
	float b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;
	const float k = 0.35355339f;
	x[0] = (b0 + b4) * k; x[1] = (b1 + b5) * k; x[2] = (b2 + b6) * k; x[3] = (b3 + b7) * k;
	x[4] = (b0 - b4) * k; x[5] = (b1 - b5) * k; x[6] = (b2 - b6) * k; x[7] = (b3 - b7) * k;
}

static void abyssverb_reset(void* state)
{
	abyssverb_state* st = (abyssverb_state*)state;
	short* buf = st->buf;
	float sr = st->sample_rate, cr = st->core_rate;
	memset(st, 0, sizeof(*st));
	st->buf = buf;
	st->sample_rate = sr;
	st->core_rate = cr;
	for (unsigned i = 0; i < kLines; i++)
		st->len[i] = k_len[i];
}

static void abyssverb_init(void* state, const mp_init_info* info)
{
	abyssverb_state* st = (abyssverb_state*)state;
	st->buf = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->core_rate = info->sample_rate / 3.0f;
	abyssverb_reset(state);
}

// Line lengths and gains for a decay time
static void set_decay(abyssverb_state* st, float decay)
{
	// 0.2 s: 45% of full length (a small room); 3 s and up: full length
	float scale = tg_clamp(0.45f + 0.55f * logf(decay / 0.2f) / logf(15.0f), 0.45f, 1.0f);
	for (unsigned i = 0; i < kLines; i++)
	{
		st->len[i] = (unsigned)((float)k_len[i] * scale);
		st->gain[i] = expf(-6.9077553f * (float)st->len[i] / (decay * st->core_rate));
	}
	st->decay = decay;
}

// Read a ring d ticks back (silence where nothing's written yet, while checked), or write now
// The network runs in short units (x 32767), so reads and writes need no scaling
#define RD(off, mask, d)	((checked && filled <= (d)) ? 0.0f : (float)buf[(off) + ((pos - (d)) & (mask))])
#define WR(off, mask, v)	(buf[(off) + (pos & (mask))] = tg_short_raw(v))

// One tick of the network at 16 kHz
static inline __attribute__((always_inline)) void core_tick(abyssverb_state* st, float x, const core_set* cs, unsigned checked)
{
	short* const buf = st->buf;
	unsigned pos = st->pos;
	unsigned filled = st->filled;
	x *= 32767.0f;

	WR(kPreOff, kPreSize - 1u, x);
	if (cs->pre != 0u)
	{
		filled++;
		x = RD(kPreOff, kPreSize - 1u, cs->pre);
		filled--;
	}

	float d0 = RD(kDiff0Off, 127u, 97u);
	float v0 = x + 0.65f * d0;
	WR(kDiff0Off, 127u, v0);
	x = d0 - 0.65f * v0;
	float d1 = RD(kDiff1Off, 255u, 251u);
	float v1 = x + 0.6f * d1;
	WR(kDiff1Off, 255u, v1);
	x = d1 - 0.6f * v1;

	float o[kLines], m[kLines];
	float sc = cs->shelf_coef, sg = cs->shelf_gain;
#pragma GCC unroll 8
	for (unsigned i = 0; i < kLines; i++)
	{
		float t = RD(k_off[i], k_ring[i] - 1u, st->len[i]);
		o[i] = t;
		// High shelf: keep the lows, scale what's above Freq by Gain
		float low = st->shelf[i] + (t - st->shelf[i]) * sc;
		st->shelf[i] = low;
		m[i] = (low + (t - low) * sg) * st->gain[i];
	}
	hadamard8(m);
	float xin = 0.35f * x;
#pragma GCC unroll 8
	for (unsigned i = 0; i < kLines; i++)
		WR(k_off[i], k_ring[i] - 1u, m[i] + ((i & 2u) ? -xin : xin));

	st->prev_l = st->cur_l;
	st->prev_r = st->cur_r;
	const float out_scale = 0.5f / 32767.0f;
	st->cur_l = (o[0] + o[2] - o[4] + o[6] + 0.5f * o[1]) * out_scale;
	st->cur_r = (o[1] + o[3] - o[5] + o[7] + 0.5f * o[2]) * out_scale;
	st->pos = pos + 1u;
	if (filled < kPreSize)
		st->filled = filled + 1u;
}

#undef RD
#undef WR

static __attribute__((noinline)) void tick_checked(abyssverb_state* st, float x, const core_set* cs)
{
	core_tick(st, x, cs, 1u);
}

static __attribute__((noinline)) void tick_fast(abyssverb_state* st, float x, const core_set* cs)
{
	core_tick(st, x, cs, 0u);
}

static void abyssverb_process(void* state, const mp_fx_block* blk)
{
	abyssverb_state* st = (abyssverb_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	float decay = p[kDecay];
	if (!blk->engaged  &&  3.0f < decay)
		decay = 3.0f;
	if (decay != st->decay)
		set_decay(st, decay);

	core_set cs;
	cs.pre = (unsigned)(p[kPre] * 0.001f * st->core_rate + 0.5f);
	cs.shelf_coef = tg_onepole_coef(fminf(p[kFreq], 0.4f * st->core_rate), st->core_rate);
	cs.shelf_gain = 0.3f + 0.7f * p[kGain];			// Never fully dark: the tail stays a reverb

	// Input: mono, high-passed, then low-passed (at LPF, or 6 kHz at most so
	// the third-rate network doesn't alias)
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	float lp_coef = tg_onepole_coef(fminf(p[kLPF], 6000.0f), st->sample_rate);
	float up_coef = tg_onepole_coef(7000.0f, st->sample_rate);
	float feed = blk->engaged ? (0.5f / 3.0f) : 0.0f;		// Mono, averaged over three frames

	// Mix: dry full up to 50%, wet full from 50%; ramped
	float mix0 = st->primed ? st->mix : p[kMix];
	float dry = tg_clamp(2.0f - 2.0f * mix0, 0.0f, 1.0f), wet = tg_clamp(2.0f * mix0, 0.0f, 1.0f);
	float dry_step = (tg_clamp(2.0f - 2.0f * p[kMix], 0.0f, 1.0f) - dry) / (float)frames;
	float wet_step = (tg_clamp(2.0f * p[kMix], 0.0f, 1.0f) - wet) / (float)frames;
	st->mix = p[kMix];
	st->primed = 1;

	float in_hp = st->in_hp, in_lp = st->in_lp, acc = st->pending;
	float up_l = st->up[0], up_r = st->up[1];
	unsigned phase = st->odd;				// 0..2: where we are in the three frames of a tick
	unsigned checked = (st->filled < kPreSize);
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;
	float peak = 0.0f;

	// The network ticks once every three frames; the output steps in a
	// straight line between ticks, three frames behind
	for (unsigned i = 0; i < frames; i++)
	{
		float xl = in_l[i], xr = in_r[i];
		float x = xl + xr;
		in_hp += (x - in_hp) * hp_coef;
		in_lp += ((x - in_hp) - in_lp) * lp_coef;
		acc += in_lp;

		float t = (float)(phase + 1u) * (1.0f / 3.0f);
		float wl = st->prev_l + (st->cur_l - st->prev_l) * t;
		float wr = st->prev_r + (st->cur_r - st->prev_r) * t;
		if (++phase == 3u)
		{
			if (checked)
			{
				tick_checked(st, acc * feed, &cs);
				checked = (st->filled < kPreSize);
			}
			else
				tick_fast(st, acc * feed, &cs);
			peak = fmaxf(peak, fmaxf(fabsf(st->cur_l), fabsf(st->cur_r)));
			acc = 0.0f;
			phase = 0;
		}

		up_l += (wl - up_l) * up_coef;
		up_r += (wr - up_r) * up_coef;
		out_l[i] = tg_safe(xl * dry + up_l * wet);
		out_r[i] = tg_safe(xr * dry + up_r * wet);
		dry += dry_step;
		wet += wet_step;
	}
	st->odd = phase;
	st->pending = acc;

	st->tail_peak = peak;
	st->in_hp = tg_flush(in_hp);
	st->in_lp = tg_flush(in_lp);
	st->up[0] = tg_flush(up_l);
	st->up[1] = tg_flush(up_r);
	for (unsigned k = 0; k < kLines; k++)
		st->shelf[k] = tg_flush(st->shelf[k]);
}

static unsigned abyssverb_tail(void* state)
{
	return 0.0002f < ((abyssverb_state*)state)->tail_peak;
}

const mp_fx_desc mp_abyssverb_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.abyssverb", "Abyss Verb", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	kDecay, kMix,
	sizeof(abyssverb_state), kBufShorts * sizeof(short),
	abyssverb_init, abyssverb_reset, abyssverb_process, abyssverb_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_REVERB,
};

MP_FX_ENTRY(mp_abyssverb_desc);
