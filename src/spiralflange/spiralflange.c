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
//  1.2: Sync sets the sweep from the song (a sweep per 4 bars down to per
//  1/16; Speed's sign still picks up or down, and Speed 0 still holds).
//  Thru-0 is through-zero flanging: the dry signal is delayed to the middle
//  of the sweep, the taps sweep from below it to above it, and they're
//  inverted, so each one passes through the dry's own delay and the comb
//  collapses into the deep null of two tape machines flanged by hand. With
//  no input and the feedback died away, it sleeps.
//
//  Spread puts the right side's comb further along the sweep than the
//  left's (it reads the same taps, weighted toward the next one), so the
//  sweep moves across the stereo field instead of down the middle.
//

#include "../tg_dsp.h"

#define kLineFrames		4096u		// 85 ms
#define kTaps			3
#define kSub			16u			// Frames between tap updates

enum { kSpeed, kFeedback, kDepth, kTune, kLPF, kSpread, kSync, kThru, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "speed", "Speed", -1.0f,  1.0f,     0.25f,   mp_unit_percent, mp_curve_linear },
	{ "fdbk",  "Fdbk",  -0.9f,  0.9f,     0.5f,    mp_unit_percent, mp_curve_linear },
	{ "depth", "Depth", 0.0f,   1.0f,     0.7f,    mp_unit_percent, mp_curve_linear },
	{ "tune",  "Tune",  0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "lpf",   "LPF",   500.0f, 20000.0f, 8000.0f, mp_unit_hz,      mp_curve_exp },
	{ "spread", "Spread", 0.0f, 1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "sync",  "Sync",  0.0f,   7.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "thru",  "Thru-0", 0.0f,  1.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
};


static const char* const k_off_on[] = { "Off", "On" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, k_tg_sync_names, k_off_on };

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
	unsigned	quiet, hold;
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
	st->hold = tg_hold_blocks(0.1f, info->sample_rate);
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

	// Asleep: no input, and the feedback has died away
	if (tg_idle(&st->quiet, st->hold, fabsf(st->lp[0]) + fabsf(st->lp[1]), blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->depth.value = p[kDepth];
		st->filled = 0;
		return;
	}

	// Sweep rate: a curve, so small Speed values are slow and fine; or
	// synced, a sweep per note value, on the song's position while it plays
	float s = p[kSpeed];
	float rate = s * fabsf(s) * 0.5f;			// Sweeps per second, +-0.5
	float inc = -rate / st->sample_rate;		// Delay falls as pitch "rises"
	unsigned sync = tg_choice(p[kSync]);
	if (TG_SYNC_COUNT <= sync)
		sync = TG_SYNC_COUNT - 1u;
	if (sync  &&  s != 0.0f)
	{
		float steps = k_tg_sync_steps[sync];
		inc = ((0.0f < s) ? -1.0f : 1.0f) / (steps * tg_step_frames(blk->transport, st->sample_rate));
		if (blk->transport->playing)
		{
			float ph = tg_sync_phase(blk->transport, steps);
			st->phase = (0.0f < s) ? tg_wrap(1.0f - ph) : ph;
		}
	}

	// Delay range: one octave of comb movement, lowered by Tune. Thru-0
	// centers it on the dry's delay instead (half an octave either side).
	unsigned thru = tg_choice(p[kThru]);
	float base = 0.0004f * st->sample_rate * tg_exp2(6.0f * p[kTune]);	// 0.4 ms .. 26 ms
	float dry_d = base;
	if (thru)
	{
		base *= 0.70710678f;
		dry_d = fmaxf(dry_d, 3.0f);
	}
	float wet_sign = thru ? -1.0f : 1.0f;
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

	// The taps move so slowly (at most half an octave a second) that their
	// delays and fades are worked out once every 16 frames. Thru-0 uses two
	// taps half a cycle apart (two Hann windows that far apart also sum to
	// exactly 1), which pays for reading the delayed dry.
	unsigned taps = thru ? 2u : kTaps;
	// Spread: the right side reads the same taps with their windows moved
	// toward the next tap, up to a whole tap (a third of the sweep, half of
	// it with Thru-0), so its comb sits further along than the left's and
	// the sweep moves across the stereo field. No extra reads.
	float spread = tg_clamp(p[kSpread], 0.0f, 1.0f);
	float sdepth = wet_sign * depth, sdepth_step = wet_sign * depth_step;	// Depth, with Thru-0's inversion in
	float spacing = 1.0f / (float)taps;
	float wnorm = (2.0f / (float)taps) * 32767.0f;		// Window weights in Q15
	const float q30 = 1.0f / (32767.0f * 32767.0f);		// Q15 samples times Q15 weights, back to float
	for (unsigned i0 = 0; i0 < frames; i0 += kSub)
	{
		unsigned n = (frames - i0 < kSub) ? frames - i0 : kSub;
		// Each tap, fixed for the span: whole delay di and two Q15 weights
		// (window times 1 - frac, and times frac) for the frames either side
		unsigned di[kTaps] = { 2u, 2u, 2u };
		int wa[kTaps] = { 0, 0, 0 }, wb[kTaps] = { 0, 0, 0 };
		for (unsigned t = 0; t < taps; t++)
		{
			float ph = tg_wrap(st->phase + (float)t * spacing);
			float d = base * tg_pow2(ph);						// base .. 2 x base
			float sw = tg_sin1(0.5f * ph);						// sin(pi ph): 0 at both ends
			float w = sw * sw * wnorm;							// Hann (they sum to 1), in Q15
			di[t] = (unsigned)d;
			// Until the ring has filled once, a tap reaching past what's written is silent
			if (st->filled < di[t] + 2u)
				w = 0.0f;
			float fr = d - (float)di[t];
			wb[t] = (int)(w * fr + 0.5f);
			wa[t] = (int)(w + 0.5f) - wb[t];
		}
		int ra[kTaps], rb[kTaps];		// The right side's weights
		for (unsigned t = 0; t < kTaps; t++)
		{
			unsigned u = (t + 1u < taps) ? t + 1u : 0u;
			ra[t] = wa[t] + (int)(spread * (float)(wa[u] - wa[t]));
			rb[t] = wb[t] + (int)(spread * (float)(wb[u] - wb[t]));
		}
		unsigned ddi = (unsigned)dry_d;
		float dfr = dry_d - (float)ddi;
		int dwb = 0, dwa = 0;
		if (ddi + 2u <= st->filled)
		{
			dwb = (int)(32767.0f * dfr + 0.5f);
			dwa = 32767 - dwb;
		}
		st->phase = tg_wrap(st->phase + inc * (float)n);
		st->filled = (st->filled + n < kLineFrames) ? st->filled + n : kLineFrames;
		const unsigned* fr32 = (const unsigned*)ring;
		const unsigned M = kLineFrames - 1u;

#define TAP(acc_l, acc_r, d, a, b) TAP2(acc_l, acc_r, d, a, b, a, b)
#define TAP2(acc_l, acc_r, d, a, b, a_r, b_r) \
		{ \
			unsigned u0 = fr32[(pos - (d)) & M], u1 = fr32[(pos - (d) - 1u) & M]; \
			acc_l = TG_MAC_L(TG_MAC_L(acc_l, u0, a), u1, b); \
			acc_r = TG_MAC_R(TG_MAC_R(acc_r, u0, a_r), u1, b_r); \
		}
#define SPAN(THRU) \
		for (unsigned i = i0; i < i0 + n; i++) \
		{ \
			float xl = in_l[i], xr = in_r[i]; \
			float dl = xl, dr = xr; \
			if (THRU) \
			{ \
				int ql = 0, qr = 0; \
				TAP(ql, qr, ddi, dwa, dwb) /* The dry, delayed to the middle of the sweep */ \
				dl = (float)ql * q30; \
				dr = (float)qr * q30; \
			} \
			int al = 0, ar = 0; \
			TAP2(al, ar, di[0], wa[0], wb[0], ra[0], rb[0]) \
			TAP2(al, ar, di[1], wa[1], wb[1], ra[1], rb[1]) \
			if (!(THRU)) \
				TAP2(al, ar, di[2], wa[2], wb[2], ra[2], rb[2]) \
			float wl = (float)al * q30, wr = (float)ar * q30; \
			lp_l += (wl - lp_l) * lp_coef; \
			lp_r += (wr - lp_r) * lp_coef; \
			short* wpt = ring + 2u * (pos & M); \
			wpt[0] = tg_to_short(tg_sat(xl + fbk * lp_l)); \
			wpt[1] = tg_to_short(tg_sat(xr + fbk * lp_r)); \
			out_l[i] = tg_safe((dl + sdepth * wl) * norm); \
			out_r[i] = tg_safe((dr + sdepth * wr) * norm); \
			sdepth += sdepth_step; \
			norm += norm_step; \
			pos++; \
		}
		if (thru)
		{
			SPAN(1)
		}
		else
		{
			SPAN(0)
		}
#undef TAP
#undef TAP2
#undef SPAN
	}
	st->pos = pos;
	st->depth.value = p[kDepth];
	st->lp[0] = tg_flush(lp_l);
	st->lp[1] = tg_flush(lp_r);
}

const mp_fx_desc mp_spiralflange_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.spiralflange", "Spiral Flange", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kSpeed, kFeedback,
	sizeof(spiralflange_state), 2u * kLineFrames * sizeof(short),
	spiralflange_init, spiralflange_reset, spiralflange_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_spiralflange_desc);
