//
//  ironverb.c
//  Iron Verb: a bright, dense character reverb in the spirit of early
//  digital plates, with wide-ranging controls that go from tight metal
//  boxes to long, shimmering washes.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Structure: pre-delay -> four input diffusers (Diffuse sets how much they
//  smear the attack) -> a "figure eight" tank: two branches, each an allpass,
//  a delay, damping (Bright) and a low cut, another allpass and a delay,
//  each branch feeding the other. Feedback sets how much goes round again;
//  Size scales every tank length. Output taps come from several points in
//  both branches, which is what makes it dense and wide. It runs at 16 kHz,
//  a third of the sample rate, in 16-bit lines, to fit an insert's 64 KB
//  and keep the work down. As a Live FX it rings out after
//  release, with feedback capped so it always fades.
//
//  Speed: every ring sits in the buffer at a fixed offset; lengths and taps
//  are worked out once a block; the tank ticks once every three frames.
//

#include "../tg_dsp.h"

#define kPreSize	4096u

enum { kSize, kFeedback, kBright, kPre, kWidth, kDiffuse, kLowCut, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "size",  "Size",    0.3f,  1.0f,    0.8f,   mp_unit_percent, mp_curve_linear },
	{ "fdbk",  "Fdbk",    0.0f,  0.98f,   0.7f,   mp_unit_percent, mp_curve_linear },
	{ "brit",  "Bright",  0.0f,  1.0f,    0.6f,   mp_unit_percent, mp_curve_linear },
	{ "pre",   "Pre",     0.0f,  150.0f,  10.0f,  mp_unit_ms,      mp_curve_linear },
	{ "width", "Width",   0.0f,  1.0f,    1.0f,   mp_unit_percent, mp_curve_linear },
	{ "diff",  "Diffuse", 0.0f,  1.0f,    0.7f,   mp_unit_percent, mp_curve_linear },
	{ "lowc",  "Low Cut", 20.0f, 1000.0f, 100.0f, mp_unit_hz,      mp_curve_exp },
	{ "mix",   "Mix",     0.0f,  1.0f,    0.3f,   mp_unit_percent, mp_curve_linear },
};

// Tank pieces at 16 kHz and full Size, their rings, and where the rings sit
enum { ap_a1, dl_a1, ap_a2, dl_a2, ap_b1, dl_b1, ap_b2, dl_b2, kTank };
static const unsigned k_len[kTank] = { 359, 2393, 967, 1999, 487, 2267, 1361, 1699 };
#define M_AP1	511u
#define M_DL	4095u
#define M_AP2	2047u
#define O_AP_A1	0u
#define O_DL_A1	512u
#define O_AP_A2	4608u
#define O_DL_A2	6656u
#define O_AP_B1	10752u
#define O_DL_B1	11264u
#define O_AP_B2	15360u
#define O_DL_B2	17408u
#define O_DIFF0	21504u			// Input diffusers: 79, 59, 199 and 149 ticks
#define O_DIFF1	21632u
#define O_DIFF2	21696u
#define O_DIFF3	21952u
#define O_PRE	22208u
#define kBufShorts	(O_PRE + kPreSize)

typedef struct
{
	short*		buf;			// Every ring, at the offsets above
	float		sample_rate, core_rate;
	unsigned	pos, filled, odd;
	float		pending;
	float		damp[2], lowc[2];
	float		cross[2];		// Each branch's output, fed into the other
	float		cur_l, cur_r, prev_l, prev_r;
	float		in_lp;
	float		up[2];
	float		tail_peak;
	float		mix;
	unsigned	primed;
} ironverb_state;

// Per-block settings for the tank
typedef struct
{
	unsigned	len[kTank];
	unsigned	tap[6];			// Output taps
	unsigned	pre;
	float		fb, dg, dg2, damp, lowc;
} core_set;


static void ironverb_reset(void* state)
{
	ironverb_state* st = (ironverb_state*)state;
	short* buf = st->buf;
	float sr = st->sample_rate, cr = st->core_rate;
	memset(st, 0, sizeof(*st));
	st->buf = buf;
	st->sample_rate = sr;
	st->core_rate = cr;
}

static void ironverb_init(void* state, const mp_init_info* info)
{
	ironverb_state* st = (ironverb_state*)state;
	st->buf = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->core_rate = info->sample_rate / 3.0f;
	ironverb_reset(state);
}

// The network runs in short units (x 32767), so reads and writes need no scaling
#define RD(off, mask, d)	((checked && filled <= (d)) ? 0.0f : (float)buf[(off) + ((pos - (d)) & (mask))])
#define WR(off, mask, v)	(buf[(off) + (pos & (mask))] = tg_short_raw(v))
// Schroeder allpass on the ring at off, d ticks long, coefficient g
#define AP(off, mask, d, g, x) ({ \
		float d_ = RD(off, mask, d); \
		float v_ = (x) + (g) * d_; \
		WR(off, mask, v_); \
		d_ - (g) * v_; })

static inline __attribute__((always_inline)) void core_tick(ironverb_state* st, float x, const core_set* cs, unsigned checked)
{
	short* const buf = st->buf;
	unsigned pos = st->pos;
	unsigned filled = st->filled;
	x *= 32767.0f;
	const unsigned* len = cs->len;

	WR(O_PRE, kPreSize - 1u, x);
	if (cs->pre != 0u)
	{
		filled++;
		x = RD(O_PRE, kPreSize - 1u, cs->pre);
		filled--;
	}

	x = AP(O_DIFF0, 127u, 79u, cs->dg, x);
	x = AP(O_DIFF1, 63u, 59u, cs->dg, x);
	x = AP(O_DIFF2, 255u, 199u, cs->dg2, x);
	x = AP(O_DIFF3, 255u, 149u, cs->dg2, x);

	float fb = cs->fb;

	// Branch A: the input plus branch B's output
	float v = AP(O_AP_A1, M_AP1, len[ap_a1], -0.6f, x + fb * st->cross[1]);
	float d1 = RD(O_DL_A1, M_DL, len[dl_a1]);
	WR(O_DL_A1, M_DL, v);
	st->damp[0] += (d1 - st->damp[0]) * cs->damp;
	st->lowc[0] += (st->damp[0] - st->lowc[0]) * cs->lowc;
	d1 = AP(O_AP_A2, M_AP2, len[ap_a2], 0.5f, (st->damp[0] - st->lowc[0]) * fb);
	float out_a = RD(O_DL_A2, M_DL, len[dl_a2]);
	WR(O_DL_A2, M_DL, 32767.0f * tg_sat(d1 * (1.0f / 32767.0f)));

	// Branch B: the input plus branch A's output
	v = AP(O_AP_B1, M_AP1, len[ap_b1], -0.6f, x + fb * st->cross[0]);
	d1 = RD(O_DL_B1, M_DL, len[dl_b1]);
	WR(O_DL_B1, M_DL, v);
	st->damp[1] += (d1 - st->damp[1]) * cs->damp;
	st->lowc[1] += (st->damp[1] - st->lowc[1]) * cs->lowc;
	d1 = AP(O_AP_B2, M_AP2, len[ap_b2], 0.5f, (st->damp[1] - st->lowc[1]) * fb);
	float out_b = RD(O_DL_B2, M_DL, len[dl_b2]);
	WR(O_DL_B2, M_DL, 32767.0f * tg_sat(d1 * (1.0f / 32767.0f)));

	st->cross[0] = out_a;
	st->cross[1] = out_b;

	// Taps from around the tank
	const unsigned* t = cs->tap;
	float l = 0.3f * (RD(O_DL_B1, M_DL, t[0]) + RD(O_DL_B1, M_DL, t[1]) - RD(O_DL_A2, M_DL, t[2])) + 0.2f * out_a;
	float r = 0.3f * (RD(O_DL_A1, M_DL, t[3]) + RD(O_DL_A1, M_DL, t[4]) - RD(O_DL_B2, M_DL, t[5])) + 0.2f * out_b;

	st->prev_l = st->cur_l;
	st->prev_r = st->cur_r;
	st->cur_l = l * (1.0f / 32767.0f);
	st->cur_r = r * (1.0f / 32767.0f);
	st->pos = pos + 1u;
	if (filled < kPreSize)
		st->filled = filled + 1u;
}

#undef RD
#undef WR
#undef AP

static __attribute__((noinline)) void tick_checked(ironverb_state* st, float x, const core_set* cs)
{
	core_tick(st, x, cs, 1u);
}

static __attribute__((noinline)) void tick_fast(ironverb_state* st, float x, const core_set* cs)
{
	core_tick(st, x, cs, 0u);
}

static void ironverb_process(void* state, const mp_fx_block* blk)
{
	ironverb_state* st = (ironverb_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	core_set cs;
	cs.fb = p[kFeedback];
	if (!blk->engaged  &&  0.8f < cs.fb)
		cs.fb = 0.8f;
	float size = tg_clamp(p[kSize], 0.3f, 1.0f);
	for (unsigned k = 0; k < kTank; k++)
		cs.len[k] = (unsigned)((float)k_len[k] * size);
	cs.tap[0] = cs.len[dl_b1] / 3u;
	cs.tap[1] = (cs.len[dl_b1] * 3u) / 4u;
	cs.tap[2] = cs.len[dl_a2] / 2u;
	cs.tap[3] = cs.len[dl_a1] / 3u;
	cs.tap[4] = (cs.len[dl_a1] * 3u) / 4u;
	cs.tap[5] = cs.len[dl_b2] / 2u;
	cs.pre = (unsigned)(p[kPre] * 0.001f * st->core_rate + 0.5f);
	cs.dg = 0.75f * p[kDiffuse];
	cs.dg2 = 0.85f * cs.dg;
	cs.damp = tg_onepole_coef(fminf(1500.0f * tg_exp2(3.6f * p[kBright]), 0.45f * st->core_rate), st->core_rate);
	cs.lowc = tg_onepole_coef(p[kLowCut], st->core_rate);

	float in_coef = tg_onepole_coef(6000.0f, st->sample_rate);		// Anti-alias for the third-rate tank
	float up_coef = tg_onepole_coef(7000.0f, st->sample_rate);
	float feed = blk->engaged ? (0.5f / 3.0f) : 0.0f;		// Mono, averaged over three frames
	float width = p[kWidth];

	float mix0 = st->primed ? st->mix : p[kMix];
	float dry = tg_clamp(2.0f - 2.0f * mix0, 0.0f, 1.0f), wet = tg_clamp(2.0f * mix0, 0.0f, 1.0f);
	float dry_step = (tg_clamp(2.0f - 2.0f * p[kMix], 0.0f, 1.0f) - dry) / (float)frames;
	float wet_step = (tg_clamp(2.0f * p[kMix], 0.0f, 1.0f) - wet) / (float)frames;
	st->mix = p[kMix];
	st->primed = 1;

	float in_lp = st->in_lp, acc = st->pending;
	float up_l = st->up[0], up_r = st->up[1];
	unsigned phase = st->odd;				// 0..2: where we are in the three frames of a tick
	unsigned checked = (st->filled < kPreSize);
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;
	float peak = 0.0f;

	// The tank ticks once every three frames; the output steps in a straight
	// line between ticks, three frames behind
	for (unsigned i = 0; i < frames; i++)
	{
		float xl = in_l[i], xr = in_r[i];
		in_lp += ((xl + xr) - in_lp) * in_coef;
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

		// Smooth, set the width, mix
		up_l += (wl - up_l) * up_coef;
		up_r += (wr - up_r) * up_coef;
		float mid = 0.5f * (up_l + up_r), side = 0.5f * (up_l - up_r) * width;
		out_l[i] = tg_safe(xl * dry + (mid + side) * wet);
		out_r[i] = tg_safe(xr * dry + (mid - side) * wet);
		dry += dry_step;
		wet += wet_step;
	}
	st->odd = phase;
	st->pending = acc;

	st->tail_peak = peak;
	st->in_lp = tg_flush(in_lp);
	st->up[0] = tg_flush(up_l);
	st->up[1] = tg_flush(up_r);
	for (unsigned c = 0; c < 2; c++)
	{
		st->damp[c] = tg_flush(st->damp[c]);
		st->lowc[c] = tg_flush(st->lowc[c]);
		st->cross[c] = tg_flush(st->cross[c]);
	}
}

static unsigned ironverb_tail(void* state)
{
	return 0.0002f < ((ironverb_state*)state)->tail_peak;
}

const mp_fx_desc mp_ironverb_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.ironverb", "Iron Verb", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	kSize, kMix,
	sizeof(ironverb_state), kBufShorts * sizeof(short),
	ironverb_init, ironverb_reset, ironverb_process, ironverb_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_REVERB,
};

MP_FX_ENTRY(mp_ironverb_desc);
