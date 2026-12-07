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

#include "../tg_dsp.h"

enum { kInLevel, kHPF, kFold, kOutLevel, kFreq, kReso, kType, kDist, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "inlev",  "In Lvl",  -12.0f, 18.0f,    0.0f,    mp_unit_db,      mp_curve_linear },
	{ "hp",     "HP",      20.0f,  2000.0f,  20.0f,   mp_unit_hz,      mp_curve_exp },
	{ "fold",   "Fold",    0.0f,   1.0f,     0.3f,    mp_unit_percent, mp_curve_linear },
	{ "outlev", "Out Lvl", -24.0f, 6.0f,     -3.0f,   mp_unit_db,      mp_curve_linear },
	{ "freq",   "Freq",    20.0f,  20000.0f, 3000.0f, mp_unit_hz,      mp_curve_exp },
	{ "reso",   "Reso",    0.0f,   1.0f,     0.2f,    mp_unit_percent, mp_curve_linear },
	{ "type",   "Type",    0.0f,   7.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "dist",   "Dist",    0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
};

static const char* const k_type_names[] = { "LP 4", "LP 2", "BP 2", "HP 2", "LP Notch", "Notch", "Two Notch", "Off" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, k_type_names, 0 };

enum { type_lp4, type_lp2, type_bp2, type_hp2, type_lpnotch, type_notch, type_twonotch, type_off };

typedef struct
{
	float		sample_rate;
	float		hp[2];
	tg_svf		a[2], b[2];
	tg_ramp		in_gain, out_gain, fold, dist;
	unsigned	primed;
} creasefilter_state;


static void creasefilter_reset(void* state)
{
	creasefilter_state* st = (creasefilter_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
}

static void creasefilter_init(void* state, const mp_init_info* info)
{
	((creasefilter_state*)state)->sample_rate = info->sample_rate;
	creasefilter_reset(state);
}

// Sine folder: sin(pi/2 * x * drive), which folds back past +-1, blended in
// so Fold 0 is clean, and turned down as it folds harder (folding pushes
// toward full scale)
static inline float fold(float x, float drive, float blend, float norm)
{
	float ph = 0.25f * x * drive;			// sin(2 pi ph) = sin(pi/2 * x * drive)
	float fl = (float)(int)ph;
	if (ph < fl)
		fl -= 1.0f;
	float folded = tg_sin1(ph - fl);
	return (x + (folded - x) * blend) * norm;
}

// One channel through the filter type t
static inline __attribute__((always_inline)) float filter(unsigned t, tg_svf* a, tg_svf* b, float x,
	const tg_svf_coef* ck, const tg_svf_coef* c14, const tg_svf_coef* cn, const tg_svf_coef* c2_1, const tg_svf_coef* c2n)
{
	tg_svf_out o, o2;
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
			o = tg_svf_tick(a, x, ck);
			o2 = tg_svf_tick(b, o.lp, c2_1);
			return o2.lp + o2.hp;
		case type_notch:
			o = tg_svf_tick(a, x, cn);
			return o.lp + o.hp;
		case type_twonotch:		// Notches at Freq and an octave up
			o = tg_svf_tick(a, x, cn);
			o2 = tg_svf_tick(b, o.lp + o.hp, c2n);
			return o2.lp + o2.hp;
		default:
			return x;
	}
}

static void creasefilter_process(void* state, const mp_fx_block* blk)
{
	creasefilter_state* st = (creasefilter_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	// Ramps (worked out here; the loop keeps them in registers)
	float ig = st->primed ? st->in_gain.value : tg_db(p[kInLevel]);
	float og = st->primed ? st->out_gain.value : tg_db(p[kOutLevel]);
	float fd = st->primed ? st->fold.value : p[kFold];
	float ds = st->primed ? st->dist.value : p[kDist];
	float ig_step = (tg_db(p[kInLevel]) - ig) / (float)frames;
	float fd_step = (p[kFold] - fd) / (float)frames;
	float ds_step = (p[kDist] - ds) / (float)frames;
	st->in_gain.value = tg_db(p[kInLevel]);
	st->out_gain.value = tg_db(p[kOutLevel]);
	st->fold.value = p[kFold];
	st->dist.value = p[kDist];
	st->primed = 1;

	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	unsigned type = tg_choice(p[kType]);
	float g = tg_svf_g(p[kFreq], st->sample_rate);
	float g2 = tg_svf_g(p[kFreq] * 2.0f, st->sample_rate);
	float k = 2.0f - 1.9f * p[kReso];
	tg_svf_coef ck = tg_svf_make(g, k), c14 = tg_svf_make(g, 1.414f), cn = tg_svf_make(g, k + 0.3f);
	tg_svf_coef c2_1 = tg_svf_make(g2, 1.0f), c2n = tg_svf_make(g2, k + 0.3f);

	float hp_l = st->hp[0], hp_r = st->hp[1];
	tg_svf al = st->a[0], ar = st->a[1], bl = st->b[0], br = st->b[1];

	// Fold's level compensation, Out Lvl / (1 + 2 Fold), ramped rather than divided per frame
	float norm = og / (1.0f + 2.0f * fd);
	float norm_step = (st->out_gain.value / (1.0f + 2.0f * p[kFold]) - norm) / (float)frames;

	for (unsigned i = 0; i < frames; i++)
	{
		float drive = 1.0f + 7.0f * fd;
		float blend = fminf(fd * 10.0f, 1.0f);
		float dgain = 1.0f + 9.0f * ds;

		float xl = blk->in_l[i] * ig, xr = blk->in_r[i] * ig;
		hp_l += (xl - hp_l) * hp_coef;
		hp_r += (xr - hp_r) * hp_coef;
		xl = fold(xl - hp_l, drive, blend, norm);
		xr = fold(xr - hp_r, drive, blend, norm);

		xl = filter(type, &al, &bl, xl, &ck, &c14, &cn, &c2_1, &c2n);
		xr = filter(type, &ar, &br, xr, &ck, &c14, &cn, &c2_1, &c2n);

		// Distortion: blend toward a hard-driven saturator
		blk->out_l[i] = tg_safe(xl + (tg_sat(xl * dgain) - xl) * ds);
		blk->out_r[i] = tg_safe(xr + (tg_sat(xr * dgain) - xr) * ds);

		ig += ig_step;
		norm += norm_step;
		fd += fd_step;
		ds += ds_step;
	}

	st->hp[0] = tg_flush(hp_l);
	st->hp[1] = tg_flush(hp_r);
	tg_svf_flush(&al); tg_svf_flush(&ar); tg_svf_flush(&bl); tg_svf_flush(&br);
	st->a[0] = al; st->a[1] = ar; st->b[0] = bl; st->b[1] = br;
}

const mp_fx_desc mp_creasefilter_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.creasefilter", "Crease Filter", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	kFold, kFreq,
	sizeof(creasefilter_state), 0,
	creasefilter_init, creasefilter_reset, creasefilter_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_creasefilter_desc);
