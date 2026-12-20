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
//  1.2: the overdrive's saturator is anti-aliased: each output is the
//  curve's average between the last input and this one (from its
//  antiderivative), so heavy drive on high notes stays clean instead of
//  folding into inharmonic grit. Bias pushes the wave off center into the
//  saturator (and takes the offset back out): even harmonics, and at the
//  top a sputtering, gated edge like a dying fuzz. The high-pass after the
//  saturator (5 Hz when HPF isn't using it) blocks the DC this leaves.
//

#include "../tg_dsp.h"

enum { kDrive, kRect, kBias, kHPF, kLPF, kNoise, kNoiseFreq, kNoiseRes, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "drv",  "Drive",  0.0f,   1.0f,     0.4f,     mp_unit_percent, mp_curve_linear },
	{ "rect", "Rect",   0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	{ "bias", "Bias",   0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	{ "hpf",  "HPF",    -1.0f,  1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },	// - before, + after
	{ "lpf",  "LPF",    200.0f, 20000.0f, 12000.0f, mp_unit_hz,      mp_curve_exp },
	{ "nois", "Noise",  0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	{ "nfrq", "N.Freq", 100.0f, 16000.0f, 4000.0f,  mp_unit_hz,      mp_curve_exp },
	{ "nres", "N.Res",  0.0f,   1.0f,     0.3f,     mp_unit_percent, mp_curve_linear },
	{ "mix",  "Mix",    0.0f,   1.0f,     1.0f,     mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(9),
};

// The mod LFO's destinations (Dest 1, 2, ...): Drive, Rect, Bias, LPF, HPF, Noise, N.Freq, N.Res, Mix
static const unsigned char k_mod_to[] = { kDrive, kRect, kBias, kLPF, kHPF, kNoise, kNoiseFreq, kNoiseRes, kMix };
static const char* const k_mod_names[] = { "Off", "Drive", "Rect", "Bias", "LPF", "HPF", "Noise", "N.Freq", "N.Res", "Mix" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, TG_MOD_CHOICES(k_mod_names) };

typedef struct
{
	float		sample_rate;
	unsigned	seed;
	float		hp_pre[2], hp_post[2];
	tg_svf		lp[2], nf[2];
	float		aa_l[2], aa_r[2];	// The saturator's last input and antiderivative
	float		nz;				// The noise now (made every other frame)
	tg_ramp		drive, rect, noise, mix;
	unsigned	primed;
	tg_mod		mod;			// The mod LFO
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
	TG_HELLO(info, "Grit Forge 1.2.0");
	((gritforge_state*)state)->sample_rate = info->sample_rate;
	gritforge_reset(state);
}

// Level trim by Drive (dB at 0, 10%, ... 100%), so turning Drive up changes
// the tone more than the loudness. Measured on pink noise at -18 and -12
// dBFS and on a drum mix, averaged: the saturator's own compensation,
// 1 / (1 + 1.5 Drive), was only right for full-scale input, so at ordinary
// levels Drive made it up to 9 dB louder. Very hot input still comes out a
// bit quieter, as distortion does.
static const float k_trim_db[11] = { 0.0f, -1.6f, -5.2f, -7.7f, -9.0f, -9.3f, -9.2f, -8.9f, -8.6f, -8.1f, -7.7f };

// And by Rect (rows: Drive 0, 20%, ... 100%; columns: Rect 0, 25%, ...
// 100%), measured on a drum mix. Rectifying folds the negative half up,
// which moves energy to DC (the output's high-pass takes it out) and an
// octave up, so without this, Rect made it up to 12 dB quieter, the more so
// the harder it was driven.
static const float k_rect_db[6][5] =
{
	{ 0.0f, 2.3f, 4.6f, 5.8f, 4.7f },
	{ 0.0f, 2.3f, 4.8f, 6.2f, 5.1f },
	{ 0.0f, 2.4f, 5.2f, 7.3f, 6.6f },
	{ 0.0f, 2.4f, 5.5f, 8.7f, 8.9f },
	{ 0.0f, 2.5f, 5.7f, 9.6f, 10.9f },
	{ 0.0f, 2.5f, 5.8f, 10.3f, 12.5f },
};

static float drive_trim(float drv, float rect)
{
	float x = tg_clamp(drv, 0.0f, 1.0f) * 10.0f;
	unsigned i = (unsigned)x;
	if (9u < i)
		i = 9u;
	float f = x - (float)i;
	float db = k_trim_db[i] + (k_trim_db[i + 1u] - k_trim_db[i]) * f;

	float dx = tg_clamp(drv, 0.0f, 1.0f) * 5.0f, rx = tg_clamp(rect, 0.0f, 1.0f) * 4.0f;
	unsigned di = (unsigned)dx, ri = (unsigned)rx;
	if (4u < di)
		di = 4u;
	if (3u < ri)
		ri = 3u;
	dx -= (float)di;
	rx -= (float)ri;
	float a = k_rect_db[di][ri] + (k_rect_db[di][ri + 1u] - k_rect_db[di][ri]) * rx;
	float b = k_rect_db[di + 1u][ri] + (k_rect_db[di + 1u][ri + 1u] - k_rect_db[di + 1u][ri]) * rx;
	return tg_db(db + a + (b - a) * dx);
}

static void gritforge_process(void* state, const mp_fx_block* blk)
{
	gritforge_state* st = (gritforge_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;

	float hpf = p[kHPF];
	float hp_hz = 20.0f * tg_exp2(7.0f * fabsf(hpf));		// 20 Hz .. 2.5 kHz
	float pre_coef = tg_onepole_coef((hpf < 0.0f) ? hp_hz : 5.0f, st->sample_rate);
	float post_coef = tg_onepole_coef((0.0f < hpf) ? hp_hz : 5.0f, st->sample_rate);
	tg_svf_coef c_lp = tg_svf_make(tg_svf_g(p[kLPF], st->sample_rate), 1.414f);
	tg_svf_coef c_n = tg_svf_make(tg_svf_g(fminf(p[kNoiseFreq], 0.45f * 0.5f * st->sample_rate), 0.5f * st->sample_rate), 2.0f - 1.9f * p[kNoiseRes]);

	// Ramps, in locals
	float drv = st->primed ? st->drive.value : p[kDrive];
	float rect = st->primed ? st->rect.value : p[kRect];
	float nlev = st->primed ? st->noise.value : p[kNoise];
	float mix = st->primed ? st->mix.value : p[kMix];
	float rect_step = (p[kRect] - rect) / (float)frames;
	float nlev_step = (p[kNoise] - nlev) / (float)frames;
	float mix_step = (p[kMix] - mix) / (float)frames;
	st->drive.value = p[kDrive];
	st->rect.value = p[kRect];
	st->noise.value = p[kNoise];
	st->mix.value = p[kMix];
	st->primed = 1;

	// The output: dry (1 - Mix) plus wet (Mix times the drive's level
	// compensation, 1 / (1 + 1.5 Drive), and the measured trims), both ramped
	float dry = 1.0f - mix, dry_step = -mix_step;
	float wet = mix * drive_trim(drv, rect) / (1.0f + 1.5f * drv);
	float wet_step = (p[kMix] * drive_trim(p[kDrive], p[kRect]) / (1.0f + 1.5f * p[kDrive]) - wet) / (float)frames;

	// Bias: up to 0.8 into the saturator; its own output there is taken back off
	float bias = 0.8f * p[kBias];
	float unbias = tg_sat(bias);
	float aa_l[2] = { st->aa_l[0], st->aa_l[1] }, aa_r[2] = { st->aa_r[0], st->aa_r[1] };

	// Stages that are off are skipped: the input high-pass when HPF is on the
	// output side (the output's high-pass blocks DC either way), the rectifier
	// and the noise at zero. Drive's gain (1 + 40 Drive^2) ramps directly.
	unsigned use_pre = (hpf < 0.0f);
	unsigned use_rect = (0.0f < rect  ||  0.0f < p[kRect]);
	unsigned use_noise = (0.0f < nlev  ||  0.0f < p[kNoise]);
	float gain = 1.0f + 40.0f * drv * drv;
	float gain_step = (1.0f + 40.0f * p[kDrive] * p[kDrive] - gain) / (float)frames;

	float pre_l = st->hp_pre[0], pre_r = st->hp_pre[1], post_l = st->hp_post[0], post_r = st->hp_post[1];
	tg_svf lp_l = st->lp[0], lp_r = st->lp[1], nf = st->nf[0];
	unsigned seed = st->seed;
	float nz = st->nz;

	// In chunks of up to 32 frames, two passes each: first everything up to
	// the low-pass, into a small scratch buffer, then the low-pass and the
	// mix. Each loop then fits in the M7's registers; as one loop it didn't,
	// and spilled to memory every frame.
	float tl[32], tr[32];
	for (unsigned c0 = 0; c0 < frames; c0 += 32u)
	{
		unsigned n = (frames - c0 < 32u) ? frames - c0 : 32u;
		const float* il = blk->in_l + c0;
		const float* ir = blk->in_r + c0;
		for (unsigned j = 0; j < n; j++)
		{
			float ul = il[j], ur = ir[j];
			if (use_pre)
			{
				pre_l += (ul - pre_l) * pre_coef;
				pre_r += (ur - pre_r) * pre_coef;
				ul -= pre_l;
				ur -= pre_r;
			}
			float xl = tg_sat_adaa(aa_l, ul * gain + bias) - unbias;
			float xr = tg_sat_adaa(aa_r, ur * gain + bias) - unbias;
			if (use_rect)
			{
				xl += (fabsf(xl) - xl) * rect;
				xr += (fabsf(xr) - xr) * rect;
			}
			post_l += (xl - post_l) * post_coef;
			post_r += (xr - post_r) * post_coef;
			tl[j] = xl - post_l;
			tr[j] = xr - post_r;
			gain += gain_step;
			rect += rect_step;
		}
		if (use_noise)
		{
			// Noise through its resonant low-pass (at half rate, held: it's
			// noise, and N.Freq tops out at 16 kHz); the right channel's is
			// the left's, inverted
			for (unsigned j = 0; j < n; j++)
			{
				if ((c0 + j) & 1u)
					nz = 2.0f * nlev * tg_svf_lp(&nf, tg_noise(&seed), &c_n);
				tl[j] += nz * tl[j];
				tr[j] -= nz * tr[j];
				nlev += nlev_step;
			}
		}
		else
			nlev += nlev_step * (float)n;
		float* ol = blk->out_l + c0;
		float* orr = blk->out_r + c0;
		for (unsigned j = 0; j < n; j++)
		{
			float xl = tg_svf_lp(&lp_l, tl[j], &c_lp);
			float xr = tg_svf_lp(&lp_r, tr[j], &c_lp);
			ol[j] = tg_safe(il[j] * dry + xl * wet);
			orr[j] = tg_safe(ir[j] * dry + xr * wet);
			dry += dry_step;
			wet += wet_step;
		}
	}

	st->seed = seed;
	st->nz = nz;
	st->aa_l[0] = aa_l[0]; st->aa_l[1] = aa_l[1];
	st->aa_r[0] = aa_r[0]; st->aa_r[1] = aa_r[1];
	st->hp_pre[0] = tg_flush(pre_l);
	st->hp_pre[1] = tg_flush(pre_r);
	st->hp_post[0] = tg_flush(post_l);
	st->hp_post[1] = tg_flush(post_r);
	tg_svf_flush(&lp_l); tg_svf_flush(&lp_r); tg_svf_flush(&nf);
	st->lp[0] = lp_l; st->lp[1] = lp_r; st->nf[0] = nf;
}

const mp_fx_desc mp_gritforge_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.gritforge", "Grit Forge", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kDrive, kRect,
	sizeof(gritforge_state), 0,
	gritforge_init, gritforge_reset, gritforge_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_AMP_CABINET,
};

MP_FX_ENTRY(mp_gritforge_desc);
