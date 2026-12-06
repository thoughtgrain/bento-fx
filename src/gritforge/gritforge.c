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
	float g_lp = tg_svf_g(p[kLPF], st->sample_rate);
	float g_n = tg_svf_g(p[kNoiseFreq], st->sample_rate);
	float k_n = 2.0f - 1.9f * p[kNoiseRes];

	tg_ramp_begin(&st->drive, p[kDrive], frames, st->primed);
	tg_ramp_begin(&st->rect, p[kRect], frames, st->primed);
	tg_ramp_begin(&st->noise, p[kNoise], frames, st->primed);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	for (unsigned i = 0; i < frames; i++)
	{
		float in[2] = { blk->in_l[i], blk->in_r[i] };
		float out[2];
		float drv = tg_ramp_next(&st->drive);
		float rect = tg_ramp_next(&st->rect);
		float nlev = tg_ramp_next(&st->noise);
		float mix = tg_ramp_next(&st->mix);
		float gain = 1.0f + 40.0f * drv * drv;
		float level = 1.0f / (1.0f + 1.5f * drv);
		float n = tg_noise(&st->seed);

		for (unsigned c = 0; c < 2; c++)
		{
			float x = tg_hp1(&st->hp_pre[c], in[c], pre_coef);
			x = tg_sat(x * gain);
			x = x + (fabsf(x) - x) * rect;
			x = tg_hp1(&st->hp_post[c], x, post_coef);

			float nz = tg_svf_run(&st->nf[c], c ? -n : n, g_n, k_n).lp;
			x += 2.0f * nlev * nz * x;

			x = tg_svf_run(&st->lp[c], x, g_lp, 1.414f).lp * level;
			out[c] = tg_safe(in[c] + (x - in[c]) * mix);
		}
		blk->out_l[i] = out[0];
		blk->out_r[i] = out[1];
	}

	tg_ramp_end(&st->drive, p[kDrive]);
	tg_ramp_end(&st->rect, p[kRect]);
	tg_ramp_end(&st->noise, p[kNoise]);
	tg_ramp_end(&st->mix, p[kMix]);
	for (unsigned c = 0; c < 2; c++)
	{
		st->hp_pre[c] = tg_flush(st->hp_pre[c]);
		st->hp_post[c] = tg_flush(st->hp_post[c]);
		tg_svf_flush(&st->lp[c]);
		tg_svf_flush(&st->nf[c]);
	}
}

const mp_fx_desc mp_gritforge_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.gritforge", "Grit Forge", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kDrive, kRect,
	sizeof(gritforge_state), 0,
	gritforge_init, gritforge_reset, gritforge_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_AMP_CABINET,
};

MP_FX_ENTRY(mp_gritforge_desc);
