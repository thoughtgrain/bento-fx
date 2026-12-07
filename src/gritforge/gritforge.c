//
//  gritforge.c
//  Grit Forge: distortion with a rectifier, a noise layer that follows the
//  signal, and filters before and after.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Path: (HPF below zero: high-pass here) -> overdrive -> blend toward the
//  full-wave rectified signal (an octave-up buzz) -> (HPF above zero:
//  high-pass here) -> output low-pass. Noise, through its own resonant
//  low-pass, is multiplied by the distorted signal, so the hiss and crackle
//  only sound while the input does.
//

#include "../tg_dsp.h"

enum { kDrive, kRect, kHPF, kLPF, kNoise, kNoiseFreq, kNoiseRes, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "drv",  "Drive",  0.0f,   1.0f,     0.4f,     mp_unit_percent, mp_curve_linear },
	{ "rect", "Rect",   0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	{ "hpf",  "HPF",    -1.0f,  1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },	// - before, + after
	{ "lpf",  "LPF",    200.0f, 20000.0f, 12000.0f, mp_unit_hz,      mp_curve_exp },
	{ "nois", "Noise",  0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	{ "nfrq", "N.Freq", 100.0f, 16000.0f, 4000.0f,  mp_unit_hz,      mp_curve_exp },
	{ "nres", "N.Res",  0.0f,   1.0f,     0.3f,     mp_unit_percent, mp_curve_linear },
	{ "mix",  "Mix",    0.0f,   1.0f,     1.0f,     mp_unit_percent, mp_curve_linear },
};

typedef struct
{
	float		sample_rate;
	unsigned	seed;
	float		hp_pre[2], hp_post[2];
	tg_svf		lp[2], nf[2];
	tg_ramp		drive, rect, noise, mix;
	unsigned	primed;
} gritforge_state;


static void gritforge_reset(void* state)
{
	gritforge_state* st = (gritforge_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->seed = 0xC0FFEEu;
}

static void gritforge_init(void* state, const mp_init_info* info)
{
	((gritforge_state*)state)->sample_rate = info->sample_rate;
	gritforge_reset(state);
}

static void gritforge_process(void* state, const mp_fx_block* blk)
{
	gritforge_state* st = (gritforge_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	float hpf = p[kHPF];
	float hp_hz = 20.0f * tg_exp2(7.0f * fabsf(hpf));		// 20 Hz .. 2.5 kHz
	float pre_coef = tg_onepole_coef((hpf < 0.0f) ? hp_hz : 5.0f, st->sample_rate);
	float post_coef = tg_onepole_coef((0.0f < hpf) ? hp_hz : 5.0f, st->sample_rate);
	tg_svf_coef c_lp = tg_svf_make(tg_svf_g(p[kLPF], st->sample_rate), 1.414f);
	tg_svf_coef c_n = tg_svf_make(tg_svf_g(p[kNoiseFreq], st->sample_rate), 2.0f - 1.9f * p[kNoiseRes]);

	// Ramps, in locals
	float drv = st->primed ? st->drive.value : p[kDrive];
	float rect = st->primed ? st->rect.value : p[kRect];
	float nlev = st->primed ? st->noise.value : p[kNoise];
	float mix = st->primed ? st->mix.value : p[kMix];
	float drv_step = (p[kDrive] - drv) / (float)frames;
	float rect_step = (p[kRect] - rect) / (float)frames;
	float nlev_step = (p[kNoise] - nlev) / (float)frames;
	float mix_step = (p[kMix] - mix) / (float)frames;
	st->drive.value = p[kDrive];
	st->rect.value = p[kRect];
	st->noise.value = p[kNoise];
	st->mix.value = p[kMix];
	st->primed = 1;

	// The output level compensation 1 / (1 + 1.5 Drive), ramped rather than divided per frame
	float level = 1.0f / (1.0f + 1.5f * drv);
	float level_step = (1.0f / (1.0f + 1.5f * p[kDrive]) - level) / (float)frames;

	float pre_l = st->hp_pre[0], pre_r = st->hp_pre[1], post_l = st->hp_post[0], post_r = st->hp_post[1];
	tg_svf lp_l = st->lp[0], lp_r = st->lp[1], nf = st->nf[0];
	unsigned seed = st->seed;

	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i], in_r = blk->in_r[i];
		float gain = 1.0f + 40.0f * drv * drv;

		// Noise through its resonant low-pass; the right channel's is the left's, inverted
		float nz = 2.0f * nlev * tg_svf_lp(&nf, tg_noise(&seed), &c_n);

		pre_l += (in_l - pre_l) * pre_coef;
		pre_r += (in_r - pre_r) * pre_coef;
		float xl = tg_sat((in_l - pre_l) * gain);
		float xr = tg_sat((in_r - pre_r) * gain);
		xl += (fabsf(xl) - xl) * rect;
		xr += (fabsf(xr) - xr) * rect;
		post_l += (xl - post_l) * post_coef;
		post_r += (xr - post_r) * post_coef;
		xl -= post_l;
		xr -= post_r;
		xl += nz * xl;
		xr -= nz * xr;
		xl = tg_svf_lp(&lp_l, xl, &c_lp) * level;
		xr = tg_svf_lp(&lp_r, xr, &c_lp) * level;

		blk->out_l[i] = tg_safe(in_l + (xl - in_l) * mix);
		blk->out_r[i] = tg_safe(in_r + (xr - in_r) * mix);
		drv += drv_step;
		rect += rect_step;
		nlev += nlev_step;
		mix += mix_step;
		level += level_step;
	}

	st->seed = seed;
	st->hp_pre[0] = tg_flush(pre_l);
	st->hp_pre[1] = tg_flush(pre_r);
	st->hp_post[0] = tg_flush(post_l);
	st->hp_post[1] = tg_flush(post_r);
	tg_svf_flush(&lp_l); tg_svf_flush(&lp_r); tg_svf_flush(&nf);
	st->lp[0] = lp_l; st->lp[1] = lp_r; st->nf[0] = nf;
}

const mp_fx_desc mp_gritforge_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.gritforge", "Grit Forge", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	kDrive, kRect,
	sizeof(gritforge_state), 0,
	gritforge_init, gritforge_reset, gritforge_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_AMP_CABINET,
};

MP_FX_ENTRY(mp_gritforge_desc);
