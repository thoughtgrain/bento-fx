//
//  creasefilter.c
//  Crease Filter: a wavefolder between a high-pass and a resonant
//  multimode filter, with distortion after it.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Signal path: In level -> high-pass -> sine wavefolder (Fold) -> Out level
//  -> filter (Type, Freq, Reso) -> distortion (Dist). The folder bends peaks
//  back on themselves, adding bright overtones that the filter then shapes.
//
//  1.2: the work is in two passes, so the filter type is chosen once a
//  block rather than every frame; at Fold 0 the folder is skipped, and from
//  10% up (where it's fully folded) the clean blend is too. With no input
//  and nothing ringing, it sleeps. (A triangle folder with antiderivative
//  anti-aliasing was tried here: its corners alias far more than this
//  sine's smooth folds, so the sine stays.)
//
//  The folder: sin(pi/2 * u), which is u's own shape for small u and folds
//  back past +-1.
//

#include "../tg_dsp.h"

static inline float sine_fold(float u)
{
	float ph = 0.25f * u;					// sin(2 pi ph) = sin(pi/2 * u)
	return tg_sin1(ph - tg_floor(ph));
}

enum { kFold, kFreq, kReso, kType, kDist, kInLevel, kOutLevel, kHPF, kMDest, kMDepth, kMRate, kMSync, kMShape, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "fold",   "Fold",    0.0f,   1.0f,     0.3f,    mp_unit_percent, mp_curve_linear },
	{ "freq",   "Freq",    20.0f,  20000.0f, 3000.0f, mp_unit_hz,      mp_curve_exp },
	{ "reso",   "Reso",    0.0f,   1.0f,     0.2f,    mp_unit_percent, mp_curve_linear },
	{ "type",   "Type",    0.0f,   7.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "dist",   "Dist",    0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "inlev",  "In Lvl",  -12.0f, 18.0f,    0.0f,    mp_unit_db,      mp_curve_linear },
	{ "outlev", "Out Lvl", -24.0f, 6.0f,     -7.0f,   mp_unit_db,      mp_curve_linear },
	{ "hp",     "HP",      20.0f,  2000.0f,  20.0f,   mp_unit_hz,      mp_curve_exp },
	TG_MOD_PARAMS(7),
};

// The mod LFO's destinations (Dest 1, 2, ...): Freq, Reso, Fold, Dist, HP, In Lvl, Out Lvl
static const unsigned char k_mod_to[] = { kFreq, kReso, kFold, kDist, kHPF, kInLevel, kOutLevel };
static const char* const k_mod_names[] = { "Off", "Freq", "Reso", "Fold", "Dist", "HP", "In Lvl", "Out Lvl" };

static const char* const k_type_names[] = { "LP 4", "LP 2", "BP 2", "HP 2", "LP Notch", "Notch", "Two Notch", "Off" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, k_type_names, 0, 0, 0, 0, TG_MOD_CHOICES(k_mod_names) };

enum { type_lp4, type_lp2, type_bp2, type_hp2, type_lpnotch, type_notch, type_twonotch, type_off };

typedef struct
{
	float		sample_rate;
	float		hp[2];
	tg_svf		a[2], b[2];
	tg_ramp		in_gain, out_gain, fold, dist;
	unsigned	primed;
	float		peak;			// How much is still in the filters
	float		g, g2, k;		// The cutoff (and an octave up) and damping last block ended on (g 0: none yet)
	unsigned	quiet, hold;
	tg_mod		mod;			// The mod LFO
} creasefilter_state;


static void creasefilter_reset(void* state)
{
	creasefilter_state* st = (creasefilter_state*)state;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->hold = hold;
}

static void creasefilter_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Crease Filter 1.2.0");
	((creasefilter_state*)state)->sample_rate = info->sample_rate;
	((creasefilter_state*)state)->hold = tg_hold_blocks(0.25f, info->sample_rate);
	creasefilter_reset(state);
}

// One channel through the filter type t
static inline __attribute__((always_inline)) float filter(unsigned t, tg_svf* a, tg_svf* b, float x,
	const tg_svf_coef* ck, const tg_svf_coef* c14, const tg_svf_coef* cn, const tg_svf_coef* c2_1, const tg_svf_coef* c2n)
{
	switch (t)
	{
		case type_lp4:
			return tg_svf_lp(b, tg_svf_lp(a, x, c14), ck);
		case type_lp2:
			return tg_svf_lp(a, x, ck);
		case type_bp2:
			return ck->k * tg_svf_tick(a, x, ck).bp;
		case type_hp2:
			return tg_svf_tick(a, x, ck).hp;
		case type_lpnotch:		// Low-pass with a notch an octave above
			return tg_svf_notch(b, tg_svf_lp(a, x, ck), c2_1);
		case type_notch:
			return tg_svf_notch(a, x, cn);
		case type_twonotch:		// Notches at Freq and an octave up
			return tg_svf_notch(b, tg_svf_notch(a, x, cn), c2n);
		default:
			return x;
	}
}

static void creasefilter_process(void* state, const mp_fx_block* blk)
{
	creasefilter_state* st = (creasefilter_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;

	// Asleep: no input, nothing left in the filters
	if (tg_idle(&st->quiet, st->hold, st->peak, blk))
	{
		memcpy(out_l, in_l, frames * sizeof(float));
		memcpy(out_r, in_r, frames * sizeof(float));
		return;
	}

	// Ramps, worked out here; the loops keep them in registers. Fold sets
	// the folder's drive (1..8), its blend (clean at 0, all folded from
	// 10%) and the level it's turned down by.
	float ig0 = st->primed ? st->in_gain.value : tg_db(p[kInLevel]);
	float og0 = st->primed ? st->out_gain.value : tg_db(p[kOutLevel]);
	float fd0 = st->primed ? st->fold.value : p[kFold];
	float ds0 = st->primed ? st->dist.value : p[kDist];
	float ig1 = tg_db(p[kInLevel]), og1 = tg_db(p[kOutLevel]), fd1 = p[kFold], ds1 = p[kDist];
	st->in_gain.value = ig1;
	st->out_gain.value = og1;
	st->fold.value = fd1;
	st->dist.value = ds1;
	st->primed = 1;
	float inv = 1.0f / (float)frames;
	float ig = ig0, ig_step = (ig1 - ig0) * inv;
	float drive = 1.0f + 7.0f * fd0, drive_step = 7.0f * (fd1 - fd0) * inv;
	float blend = fminf(10.0f * fd0, 1.0f), blend_step = (fminf(10.0f * fd1, 1.0f) - blend) * inv;
	float norm = og0 / (1.0f + 2.0f * fd0), norm_step = (og1 / (1.0f + 2.0f * fd1) - norm) * inv;
	float ds = ds0, ds_step = (ds1 - ds0) * inv;
	float dgain = 1.0f + 9.0f * ds0, dgain_step = 9.0f * ds_step;
	unsigned folding = (0.0f < fd0  ||  0.0f < fd1);
	unsigned distorting = (0.0f < ds0  ||  0.0f < ds1);

	// Pass 1: In Lvl, high-pass, fold, Out Lvl, into the output buffers
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	float hp_l = st->hp[0], hp_r = st->hp[1];
	if (folding  &&  0.1f <= fd0  &&  0.1f <= fd1)
	{
		// All folded (Fold at 10% or more): no clean signal to blend in
		// The high-pass runs on the raw input, so In Lvl and the fold's
		// drive are one gain
		float gd = ig0 * (1.0f + 7.0f * fd0), gd_step = (ig1 * (1.0f + 7.0f * fd1) - gd) * inv;
		float xl = 0.0f, xr = 0.0f;
		for (unsigned i = 0; i < frames; i++)
		{
			float il = in_l[i], ir = in_r[i];
			hp_l += (il - hp_l) * hp_coef;
			hp_r += (ir - hp_r) * hp_coef;
			xl = il - hp_l;
			xr = ir - hp_r;
			out_l[i] = sine_fold(xl * gd) * norm;
			out_r[i] = sine_fold(xr * gd) * norm;
			gd += gd_step;
			norm += norm_step;
		}
		(void)xl;
		(void)xr;
	}
	else if (folding)
	{
		// Fold under 10%: the clean signal blends with the folded one
		for (unsigned i = 0; i < frames; i++)
		{
			float il = in_l[i], ir = in_r[i];
			hp_l += (il - hp_l) * hp_coef;
			hp_r += (ir - hp_r) * hp_coef;
			float xl = (il - hp_l) * ig, xr = (ir - hp_r) * ig;
			out_l[i] = (xl + (sine_fold(xl * drive) - xl) * blend) * norm;
			out_r[i] = (xr + (sine_fold(xr * drive) - xr) * blend) * norm;
			ig += ig_step;
			drive += drive_step;
			blend += blend_step;
			norm += norm_step;
		}
	}
	else
	{
		float gn = ig0 * norm, gn_step = (ig1 * (og1 / (1.0f + 2.0f * fd1)) - gn) * inv;
		for (unsigned i = 0; i < frames; i++)
		{
			float il = in_l[i], ir = in_r[i];
			hp_l += (il - hp_l) * hp_coef;
			hp_r += (ir - hp_r) * hp_coef;
			out_l[i] = (il - hp_l) * gn;
			out_r[i] = (ir - hp_r) * gn;
			gn += gn_step;
		}
	}
	st->hp[0] = tg_flush(hp_l);
	st->hp[1] = tg_flush(hp_r);

	// Pass 2: the filter (its type picked once, here, not every frame), then
	// the distortion, blended toward a hard-driven saturator
	// The cutoff and resonance glide from where the last block ended,
	// with the coefficients remade every 16 frames: set once a block, a
	// fast sweep (the mod LFO on Freq) stepped audibly.
	unsigned type = tg_choice(p[kType]);
	float g1 = tg_svf_g(p[kFreq], st->sample_rate);
	float h1 = tg_svf_g(p[kFreq] * 2.0f, st->sample_rate);
	float k1 = 2.0f - 1.9f * p[kReso];
	unsigned had = (0.0f < st->g);
	float g0 = had ? st->g : g1, h0 = had ? st->g2 : h1, k0 = had ? st->k : k1;
	st->g = g1;
	st->g2 = h1;
	st->k = k1;
	float inv_n = 1.0f / (float)frames;
	float g_step = (g1 - g0) * inv_n, h_step = (h1 - h0) * inv_n, k_step = (k1 - k0) * inv_n;
	tg_svf al = st->a[0], ar = st->a[1], bl = st->b[0], br = st->b[1];

#define PASS2(T) \
	for (unsigned i0 = 0; i0 < frames; i0 += 16u) \
	{ \
		unsigned n_ = (frames - i0 < 16u) ? frames - i0 : 16u; \
		float mid_ = (float)i0 + 0.5f * (float)n_; \
		float g = g0 + g_step * mid_, k = k0 + k_step * mid_; \
		float g2 = h0 + h_step * mid_; \
		tg_svf_coef ck = tg_svf_make(g, k), c14 = tg_svf_make(g, 1.414f), cn = tg_svf_make(g, k + 0.3f); \
		tg_svf_coef c2_1 = tg_svf_make(g2, 1.0f), c2n = tg_svf_make(g2, k + 0.3f); \
		for (unsigned i = i0; i < i0 + n_; i++) \
		{ \
			float xl = filter(T, &al, &bl, out_l[i], &ck, &c14, &cn, &c2_1, &c2n); \
			float xr = filter(T, &ar, &br, out_r[i], &ck, &c14, &cn, &c2_1, &c2n); \
			if (distorting) \
			{ \
				xl += (tg_sat(xl * dgain) - xl) * ds; \
				xr += (tg_sat(xr * dgain) - xr) * ds; \
				ds += ds_step; \
				dgain += dgain_step; \
			} \
			out_l[i] = tg_safe(xl); \
			out_r[i] = tg_safe(xr); \
		} \
	}
	switch (type)
	{
		case type_lp4:		PASS2(type_lp4) break;
		case type_lp2:		PASS2(type_lp2) break;
		case type_bp2:		PASS2(type_bp2) break;
		case type_hp2:		PASS2(type_hp2) break;
		case type_lpnotch:	PASS2(type_lpnotch) break;
		case type_notch:	PASS2(type_notch) break;
		case type_twonotch:	PASS2(type_twonotch) break;
		default:			PASS2(type_off) break;
	}
#undef PASS2

	tg_svf_flush(&al); tg_svf_flush(&ar); tg_svf_flush(&bl); tg_svf_flush(&br);
	st->a[0] = al; st->a[1] = ar; st->b[0] = bl; st->b[1] = br;
	st->peak = fabsf(al.ic1) + fabsf(al.ic2) + fabsf(ar.ic1) + fabsf(ar.ic2) + fabsf(bl.ic2) + fabsf(br.ic2) + fabsf(hp_l) + fabsf(hp_r);
}

const mp_fx_desc mp_creasefilter_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.creasefilter", "Crease Filter", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kFold, kFreq,
	sizeof(creasefilter_state), 0,
	creasefilter_init, creasefilter_reset, creasefilter_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_creasefilter_desc);
