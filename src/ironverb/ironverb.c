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
//  both branches, which is what makes it dense and wide. It runs at 24 kHz
//  in 16-bit lines to fit an insert's 64 KB. As a Live FX it rings out after
//  release, with feedback capped so it always fades.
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

// Tank pieces at 24 kHz, full Size, and their rings
enum { ap_a1, dl_a1, ap_a2, dl_a2, ap_b1, dl_b1, ap_b2, dl_b2, kTank };
static const unsigned k_len[kTank] = { 542, 3590, 1451, 2999, 732, 3400, 2041, 2550 };
static const unsigned k_ring[kTank] = { 1024, 4096, 2048, 4096, 1024, 4096, 2048, 4096 };
static const unsigned k_diff_len[4] = { 115, 86, 305, 223 };
static const unsigned k_diff_ring[4] = { 128, 128, 512, 256 };

typedef struct
{
	tg_line		tank[kTank];
	tg_line		diff[4];
	tg_line		pre;
	float		sample_rate, core_rate;
	unsigned	pos, filled, odd;
	float		acc;
	float		damp[2], lowc[2];
	float		cross[2];		// Each branch's output, fed into the other
	float		cur_l, cur_r, prev_l, prev_r;
	float		up[2];
	tg_bq		aa;
	tg_bq_state	aa_s;
	float		tail_peak;
	tg_ramp		mix;
	unsigned	primed;
} ironverb_state;


static void ironverb_reset(void* state)
{
	ironverb_state* st = (ironverb_state*)state;
	st->pos = st->filled = st->odd = 0;
	st->acc = 0.0f;
	st->damp[0] = st->damp[1] = st->lowc[0] = st->lowc[1] = 0.0f;
	st->cross[0] = st->cross[1] = 0.0f;
	st->cur_l = st->cur_r = st->prev_l = st->prev_r = 0.0f;
	st->up[0] = st->up[1] = 0.0f;
	st->aa_s.z1 = st->aa_s.z2 = 0.0f;
	st->tail_peak = 0.0f;
	st->mix.value = st->mix.step = 0.0f;
	st->primed = 0;
}

static void ironverb_init(void* state, const mp_init_info* info)
{
	ironverb_state* st = (ironverb_state*)state;
	short* at = (short*)info->buffer;
	for (unsigned i = 0; i < kTank; i++)
		at = tg_line_init(&st->tank[i], at, k_ring[i]);
	for (unsigned i = 0; i < 4u; i++)
		at = tg_line_init(&st->diff[i], at, k_diff_ring[i]);
	tg_line_init(&st->pre, at, kPreSize);
	st->sample_rate = info->sample_rate;
	st->core_rate = 0.5f * info->sample_rate;
	tg_bq_set(&st->aa, tg_bq_lowpass, 0.22f * info->sample_rate, 0.707f, 0.0f, info->sample_rate);
	ironverb_reset(state);
}

static void core_tick(ironverb_state* st, float x, const float* p, float fb, float size,
					  float damp_coef, float low_coef)
{
	unsigned pos = st->pos, f = st->filled;
	unsigned len[kTank];
	for (unsigned i = 0; i < kTank; i++)
		len[i] = (unsigned)((float)k_len[i] * size);

	tg_line_write(&st->pre, pos, x);
	x = tg_line_read(&st->pre, pos, p[kPre] * 0.001f * st->core_rate, f + 1u);

	float dg = 0.75f * p[kDiffuse];
	for (unsigned i = 0; i < 4u; i++)
		x = tg_allpass(&st->diff[i], pos, k_diff_len[i], (i < 2u) ? dg : 0.85f * dg, x, f);

	// Branch A takes the input plus branch B's output, and the reverse
	float out[2];
	for (unsigned b = 0; b < 2u; b++)
	{
		unsigned o = b * 4u;
		float v = x + fb * st->cross[1u - b];
		v = tg_allpass(&st->tank[o + 0u], pos, len[o + 0u], -0.6f, v, f);
		float d1 = tg_line_tap(&st->tank[o + 1u], pos, len[o + 1u], f);
		tg_line_write(&st->tank[o + 1u], pos, v);
		d1 = tg_lp1(&st->damp[b], d1, damp_coef);
		d1 = tg_hp1(&st->lowc[b], d1, low_coef);
		d1 = tg_allpass(&st->tank[o + 2u], pos, len[o + 2u], 0.5f, d1 * fb, f);
		float d2 = tg_line_tap(&st->tank[o + 3u], pos, len[o + 3u], f);
		tg_line_write(&st->tank[o + 3u], pos, tg_sat(d1));
		st->cross[b] = d2;
		out[b] = d2;
	}

	// Taps from around the tank
	float l = 0.6f * tg_line_tap(&st->tank[dl_b1], pos, len[dl_b1] / 3u, f)
			+ 0.6f * tg_line_tap(&st->tank[dl_b1], pos, (len[dl_b1] * 3u) / 4u, f)
			- 0.6f * tg_line_tap(&st->tank[dl_a2], pos, len[dl_a2] / 2u, f)
			+ 0.4f * out[0];
	float r = 0.6f * tg_line_tap(&st->tank[dl_a1], pos, len[dl_a1] / 3u, f)
			+ 0.6f * tg_line_tap(&st->tank[dl_a1], pos, (len[dl_a1] * 3u) / 4u, f)
			- 0.6f * tg_line_tap(&st->tank[dl_b2], pos, len[dl_b2] / 2u, f)
			+ 0.4f * out[1];

	st->prev_l = st->cur_l;
	st->prev_r = st->cur_r;
	st->cur_l = 0.5f * l;
	st->cur_r = 0.5f * r;
	st->pos++;
	if (st->filled < 4096u)
		st->filled++;
}

static void ironverb_process(void* state, const mp_fx_block* blk)
{
	ironverb_state* st = (ironverb_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	float fb = p[kFeedback];
	if (!blk->engaged  &&  0.8f < fb)
		fb = 0.8f;
	float feed = blk->engaged ? 1.0f : 0.0f;
	float size = tg_clamp(p[kSize], 0.3f, 1.0f);
	float damp_coef = tg_onepole_coef(1500.0f * tg_exp2(3.6f * p[kBright]), st->core_rate);
	float low_coef = tg_onepole_coef(p[kLowCut], st->core_rate);
	float up_coef = tg_onepole_coef(11000.0f, st->sample_rate);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	float peak = 0.0f;
	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i];
		float in_r = blk->in_r[i];
		st->acc += tg_bq_run(&st->aa, &st->aa_s, 0.5f * (in_l + in_r) * feed);

		float w_l, w_r;
		if (st->odd)
		{
			core_tick(st, 0.5f * st->acc, p, fb, size, damp_coef, low_coef);
			st->acc = 0.0f;
			w_l = 0.5f * (st->prev_l + st->cur_l);
			w_r = 0.5f * (st->prev_r + st->cur_r);
		}
		else
		{
			w_l = st->cur_l;
			w_r = st->cur_r;
		}
		st->odd ^= 1u;
		w_l = tg_lp1(&st->up[0], w_l, up_coef);
		w_r = tg_lp1(&st->up[1], w_r, up_coef);

		// Width: 0 is mono, 100% the full spread
		float mid = 0.5f * (w_l + w_r);
		float side = 0.5f * (w_l - w_r) * p[kWidth];
		w_l = mid + side;
		w_r = mid - side;

		float mix = tg_ramp_next(&st->mix);
		float dry = tg_clamp(2.0f - 2.0f * mix, 0.0f, 1.0f);
		float wet = tg_clamp(2.0f * mix, 0.0f, 1.0f);
		blk->out_l[i] = tg_safe(in_l * dry + w_l * wet);
		blk->out_r[i] = tg_safe(in_r * dry + w_r * wet);
		peak = fmaxf(peak, fmaxf(fabsf(w_l), fabsf(w_r)));
	}
	st->tail_peak = peak;

	tg_ramp_end(&st->mix, p[kMix]);
	for (unsigned c = 0; c < 2; c++)
	{
		st->damp[c] = tg_flush(st->damp[c]);
		st->lowc[c] = tg_flush(st->lowc[c]);
		st->up[c] = tg_flush(st->up[c]);
	}
	tg_bq_flush(&st->aa_s);
}

static unsigned ironverb_tail(void* state)
{
	return 0.0002f < ((ironverb_state*)state)->tail_peak;
}

const mp_fx_desc mp_ironverb_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.ironverb", "Iron Verb", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kSize, kMix,
	sizeof(ironverb_state),
	(2u * 1024u + 2u * 2048u + 4u * 4096u + 128u + 128u + 512u + 256u + kPreSize) * sizeof(short),
	ironverb_init, ironverb_reset, ironverb_process, ironverb_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_REVERB,
};

MP_FX_ENTRY(mp_ironverb_desc);
