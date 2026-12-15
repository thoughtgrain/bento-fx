//
//  phaseblend.c
//  Phase Blend: a phaser that blends between four and six stages, with an
//  LFO that morphs from a falling ramp through a triangle to a rising ramp.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Six first-order allpass stages per channel. The output after stage four
//  and after stage six are mixed by Stages, then mixed with the dry signal:
//  four stages give two notches, six give three. Lag offsets the right
//  channel's LFO for stereo motion. The allpass coefficients are updated
//  every 16 frames, which is smooth at any LFO speed here. The twelve
//  allpass states stay in registers for the whole block.
//
//  1.2: Sync locks the LFO to the song (4 bars down to 1/16): while the
//  transport plays, the sweep sits at the same place in the bar every
//  time; stopped, it runs on at the synced rate. FB From takes the
//  feedback from the output (as before) or from after the fourth stage,
//  which keeps the resonance on the two lower notches when Stages blends
//  in six. With no input and nothing left ringing, it sleeps.
//

#include "../tg_dsp.h"

#define kStages		6
#define kSubBlock	16u

enum { kSpeed, kFeedback, kDepth, kFreq, kStageMix, kShape, kSync, kLag, kFbTap, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "speed",  "Speed",  0.02f,  10.0f,   0.4f,   mp_unit_hz,      mp_curve_exp },
	{ "fdbk",   "Fdbk",   -0.9f,  0.9f,    0.4f,   mp_unit_percent, mp_curve_linear },
	{ "depth",  "Depth",  0.0f,   1.0f,    0.6f,   mp_unit_percent, mp_curve_linear },
	{ "freq",   "Freq",   80.0f,  8000.0f, 700.0f, mp_unit_hz,      mp_curve_exp },
	{ "stages", "Stages", 0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },	// 0 = four, 100% = six
	{ "shape",  "Shape",  -1.0f,  1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },	// -100% falling, 0 triangle, +100% rising
	{ "sync",   "Sync",   0.0f,   7.0f,    0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "lag",    "Lag",    0.0f,   1.0f,    0.25f,  mp_unit_percent, mp_curve_linear },
	{ "fbtap",  "FB From", 0.0f,  1.0f,    0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "mix",    "Mix",    0.0f,   1.0f,    0.5f,   mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(7),
};

// The mod LFO's destinations (Dest 1, 2, ...): Freq, Fdbk, Depth, Speed, Stages, Lag, Mix
static const unsigned char k_mod_to[] = { kFreq, kFeedback, kDepth, kSpeed, kStageMix, kLag, kMix };
static const char* const k_mod_names[] = { "Off", "Freq", "Fdbk", "Depth", "Speed", "Stages", "Lag", "Mix" };

static const char* const k_fbtap_names[] = { "Out", "4th" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, k_tg_sync_names, 0, k_fbtap_names, 0, TG_MOD_CHOICES(k_mod_names) };

typedef struct
{
	float		sample_rate;
	float		phase;
	float		z[2][kStages];		// Allpass states
	float		fb[2];
	float		a[2];				// Allpass coefficient per channel
	tg_ramp		mix;
	unsigned	primed;
	unsigned	quiet, hold;
	tg_mod		mod;			// The mod LFO
} phaseblend_state;


static void phaseblend_reset(void* state)
{
	phaseblend_state* st = (phaseblend_state*)state;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->hold = hold;
}

static void phaseblend_init(void* state, const mp_init_info* info)
{
	((phaseblend_state*)state)->sample_rate = info->sample_rate;
	((phaseblend_state*)state)->hold = tg_hold_blocks(0.1f, info->sample_rate);
	phaseblend_reset(state);
}

// The LFO: 0..1, a ramp down (skew -1), triangle (0) or ramp up (+1)
static float shaped_lfo(float ph, float shape)
{
	float peak = 0.5f + 0.5f * shape;		// Where the wave tops out
	if (peak < 0.001f)
		return 1.0f - ph;
	if (0.999f < peak)
		return ph;
	return (ph < peak) ? ph / peak : (1.0f - ph) / (1.0f - peak);
}

// Allpass coefficient (tan(w/2) - 1) / (tan(w/2) + 1) for a frequency. The
// sweep tops out at 12 kHz, where a short series for tan is within 1.5%:
// no library call.
static float coef(float hz, float sample_rate)
{
	float x = TG_PI * tg_clamp(hz, 20.0f, 12000.0f) / sample_rate;
	float x2 = x * x;
	float t = x * (1.0f + x2 * (0.33333333f + x2 * 0.13333333f));
	return (t - 1.0f) / (t + 1.0f);
}

static void phaseblend_process(void* state, const mp_fx_block* blk)
{
	phaseblend_state* st = (phaseblend_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;
	// Asleep: no input, and the feedback has died away
	if (tg_idle(&st->quiet, st->hold, fabsf(st->fb[0]) + fabsf(st->fb[1]) + fabsf(st->z[0][0]) + fabsf(st->z[1][0]), blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->mix.value = p[kMix];
		return;
	}

	// The LFO: free at Speed, or synced (on the song's position while it plays)
	float inc = p[kSpeed] / st->sample_rate;
	unsigned sync = tg_choice(p[kSync]);
	if (TG_SYNC_COUNT <= sync)
		sync = TG_SYNC_COUNT - 1u;
	if (sync)
	{
		float steps = k_tg_sync_steps[sync];
		inc = 1.0f / (steps * tg_step_frames(blk->transport, st->sample_rate));
		if (blk->transport->playing)
			st->phase = tg_sync_phase(blk->transport, steps);
	}
	unsigned from4 = tg_choice(p[kFbTap]);
	float fbk = p[kFeedback];
	float six = p[kStageMix];
	float mix = st->primed ? st->mix.value : p[kMix];
	float mix_step = (p[kMix] - mix) / (float)frames;
	st->mix.value = p[kMix];
	st->primed = 1;

	// Locals, so the twelve allpass states stay in registers
	float zl0 = st->z[0][0], zl1 = st->z[0][1], zl2 = st->z[0][2], zl3 = st->z[0][3], zl4 = st->z[0][4], zl5 = st->z[0][5];
	float zr0 = st->z[1][0], zr1 = st->z[1][1], zr2 = st->z[1][2], zr3 = st->z[1][3], zr4 = st->z[1][4], zr5 = st->z[1][5];
	float fb_l = st->fb[0], fb_r = st->fb[1];
	float phase = st->phase;

	for (unsigned i0 = 0; i0 < frames; i0 += kSubBlock)
	{
		unsigned n = (frames - i0 < kSubBlock) ? frames - i0 : kSubBlock;

		// The sweep, once every 16 frames
		float ph_l = phase, ph_r = tg_wrap(phase + 0.5f * p[kLag]);
		float al = coef(p[kFreq] * tg_pow2(4.0f * p[kDepth] * (shaped_lfo(ph_l, p[kShape]) - 0.5f)), st->sample_rate);
		float ar = coef(p[kFreq] * tg_pow2(4.0f * p[kDepth] * (shaped_lfo(ph_r, p[kShape]) - 0.5f)), st->sample_rate);
		phase = tg_wrap(phase + inc * (float)n);

		for (unsigned i = i0; i < i0 + n; i++)
		{
			float xl = blk->in_l[i], xr = blk->in_r[i];
			float y, four_l, four_r;

			// First-order allpasses: y = a x + z; z = x - a y
			float x = xl + fbk * fb_l;
			y = al * x + zl0; zl0 = x - al * y; x = y;
			y = al * x + zl1; zl1 = x - al * y; x = y;
			y = al * x + zl2; zl2 = x - al * y; x = y;
			y = al * x + zl3; zl3 = x - al * y; x = y;
			four_l = x;
			y = al * x + zl4; zl4 = x - al * y; x = y;
			y = al * x + zl5; zl5 = x - al * y; x = y;
			float wl = four_l + (x - four_l) * six;

			x = xr + fbk * fb_r;
			y = ar * x + zr0; zr0 = x - ar * y; x = y;
			y = ar * x + zr1; zr1 = x - ar * y; x = y;
			y = ar * x + zr2; zr2 = x - ar * y; x = y;
			y = ar * x + zr3; zr3 = x - ar * y; x = y;
			four_r = x;
			y = ar * x + zr4; zr4 = x - ar * y; x = y;
			y = ar * x + zr5; zr5 = x - ar * y; x = y;
			float wr = four_r + (x - four_r) * six;

			fb_l = tg_sat(from4 ? four_l : wl);
			fb_r = tg_sat(from4 ? four_r : wr);
			// Mix 50% is the classic phaser: equal dry and phased
			blk->out_l[i] = tg_safe(xl + (wl - xl) * mix);
			blk->out_r[i] = tg_safe(xr + (wr - xr) * mix);
			mix += mix_step;
		}
	}

	st->phase = phase;
	st->fb[0] = tg_flush(fb_l);
	st->fb[1] = tg_flush(fb_r);
	st->z[0][0] = tg_flush(zl0); st->z[0][1] = tg_flush(zl1); st->z[0][2] = tg_flush(zl2);
	st->z[0][3] = tg_flush(zl3); st->z[0][4] = tg_flush(zl4); st->z[0][5] = tg_flush(zl5);
	st->z[1][0] = tg_flush(zr0); st->z[1][1] = tg_flush(zr1); st->z[1][2] = tg_flush(zr2);
	st->z[1][3] = tg_flush(zr3); st->z[1][4] = tg_flush(zr4); st->z[1][5] = tg_flush(zr5);
}

const mp_fx_desc mp_phaseblend_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.phaseblend", "Phase Blend", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kSpeed, kFeedback,
	sizeof(phaseblend_state), 0,
	phaseblend_init, phaseblend_reset, phaseblend_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_phaseblend_desc);
