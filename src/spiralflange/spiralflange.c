//
//  spiralflange.c
//  Spiral Flange: a barber-pole flanger. The sweep keeps rising (or
//  falling) without ever turning around.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Three delay taps sweep the same way, a third of a cycle apart. Each one
//  fades in at the start of its sweep and out at the end (a Hann window), so
//  the jump back is never heard; together they sound like one endless sweep.
//  Speed 0 holds the comb still; positive sweeps up, negative down. Tune
//  lowers the whole delay range, from flanging to combs to short echoes.
//

#include "../tg_dsp.h"

#define kLineFrames		4096u		// 85 ms
#define kTaps			3
#define kSub			16u			// Frames between tap updates

enum { kSpeed, kDepth, kTune, kFeedback, kLPF, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "speed", "Speed", -1.0f,  1.0f,     0.25f,   mp_unit_percent, mp_curve_linear },
	{ "depth", "Depth", 0.0f,   1.0f,     0.7f,    mp_unit_percent, mp_curve_linear },
	{ "tune",  "Tune",  0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "fdbk",  "Fdbk",  -0.9f,  0.9f,     0.5f,    mp_unit_percent, mp_curve_linear },
	{ "lpf",   "LPF",   500.0f, 20000.0f, 8000.0f, mp_unit_hz,      mp_curve_exp },
};

typedef struct
{
	short*		ring;			// Interleaved stereo, kLineFrames frames
	float		sample_rate;
	unsigned	pos, filled;
	float		phase;			// 0..1, the sweep
	float		fb[2];			// Last wet sample, fed back
	float		lp[2];
	tg_ramp		depth;
	unsigned	primed;
} spiralflange_state;


static void spiralflange_reset(void* state)
{
	spiralflange_state* st = (spiralflange_state*)state;
	st->pos = st->filled = 0;
	st->phase = 0.0f;
	st->fb[0] = st->fb[1] = st->lp[0] = st->lp[1] = 0.0f;
	st->depth.value = st->depth.step = 0.0f;
	st->primed = 0;
}

static void spiralflange_init(void* state, const mp_init_info* info)
{
	spiralflange_state* st = (spiralflange_state*)state;
	st->ring = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	spiralflange_reset(state);
}

// Both channels at one fractional delay d (2 .. kLineFrames - 2) behind pos
static inline void read2(const short* ring, unsigned pos, float d, float* l, float* r)
{
	unsigned i = (unsigned)d;
	float frac = d - (float)i;
	const short* a = ring + 2u * ((pos - i) & (kLineFrames - 1u));
	const short* b = ring + 2u * ((pos - i - 1u) & (kLineFrames - 1u));
	float a0 = (float)a[0], a1 = (float)a[1];
	*l = a0 + ((float)b[0] - a0) * frac;
	*r = a1 + ((float)b[1] - a1) * frac;
}

static void spiralflange_process(void* state, const mp_fx_block* blk)
{
	spiralflange_state* st = (spiralflange_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	// Sweep rate: a curve, so small Speed values are slow and fine
	float s = p[kSpeed];
	float rate = s * fabsf(s) * 0.5f;			// Sweeps per second, +-0.5
	float inc = -rate / st->sample_rate;		// Delay falls as pitch "rises"

	// Delay range: one octave of comb movement, lowered by Tune
	float base = 0.0004f * st->sample_rate * tg_exp2(6.0f * p[kTune]);	// 0.4 ms .. 26 ms
	float lp_coef = tg_onepole_coef(p[kLPF], st->sample_rate);
	float fbk = p[kFeedback];

	// Depth and the level normalization 1 / (1 + depth/2), ramped across the block
	float depth = st->primed ? st->depth.value : p[kDepth];
	float depth_step = (p[kDepth] - depth) / (float)frames;
	float norm = 1.0f / (1.0f + 0.5f * depth);
	float norm_step = (1.0f / (1.0f + 0.5f * p[kDepth]) - norm) / (float)frames;
	st->primed = 1;

	// Work in locals: the compiler can keep them in registers, since writes
	// to the output can't touch them
	short* const ring = st->ring;
	unsigned pos = st->pos;
	float lp_l = st->lp[0], lp_r = st->lp[1];
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;
	const float scale = 1.0f / 32767.0f;

	// The taps move so slowly (at most half an octave a second) that their
	// delays and fades are worked out once every 16 frames
	for (unsigned i0 = 0; i0 < frames; i0 += kSub)
	{
		unsigned n = (frames - i0 < kSub) ? frames - i0 : kSub;
		float d[kTaps], w[kTaps];
		for (unsigned t = 0; t < kTaps; t++)
		{
			float ph = tg_wrap(st->phase + (float)t / (float)kTaps);
			d[t] = base * tg_pow2(ph);						// base .. 2 x base
			float sw = tg_sin1(0.5f * ph);					// sin(pi ph): 0 at both ends
			w[t] = sw * sw * (2.0f / (float)kTaps) * scale;	// Hann (the three sum to 1), and short to float
			// Until the ring has filled once, a tap reaching past what's written is silent
			if (st->filled < (unsigned)d[t] + 2u)
				w[t] = 0.0f;
		}
		st->phase = tg_wrap(st->phase + inc * (float)n);
		st->filled = (st->filled + n < kLineFrames) ? st->filled + n : kLineFrames;

		for (unsigned i = i0; i < i0 + n; i++)
		{
			float wl, wr, a, b;
			read2(ring, pos, d[0], &a, &b);
			wl = w[0] * a;
			wr = w[0] * b;
			read2(ring, pos, d[1], &a, &b);
			wl += w[1] * a;
			wr += w[1] * b;
			read2(ring, pos, d[2], &a, &b);
			wl += w[2] * a;
			wr += w[2] * b;

			float xl = in_l[i], xr = in_r[i];
			lp_l += (wl - lp_l) * lp_coef;
			lp_r += (wr - lp_r) * lp_coef;
			short* wpt = ring + 2u * (pos & (kLineFrames - 1u));
			wpt[0] = tg_to_short(tg_sat(xl + fbk * lp_l));
			wpt[1] = tg_to_short(tg_sat(xr + fbk * lp_r));

			out_l[i] = tg_safe((xl + depth * wl) * norm);
			out_r[i] = tg_safe((xr + depth * wr) * norm);
			depth += depth_step;
			norm += norm_step;
			pos++;
		}
	}
	st->pos = pos;
	st->depth.value = p[kDepth];
	st->lp[0] = tg_flush(lp_l);
	st->lp[1] = tg_flush(lp_r);
}

const mp_fx_desc mp_spiralflange_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.spiralflange", "Spiral Flange", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	kSpeed, kFeedback,
	sizeof(spiralflange_state), 2u * kLineFrames * sizeof(short),
	spiralflange_init, spiralflange_reset, spiralflange_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_spiralflange_desc);
