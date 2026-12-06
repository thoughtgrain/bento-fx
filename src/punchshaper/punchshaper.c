//
//  punchshaper.c
//  Punch Shaper: a transient shaper. Turn the attack of each hit up or down,
//  and the body after it, without touching the overall level.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Two envelope followers watch the signal: a fast one and a slow one. When
//  the fast one is above the slow one, a hit is starting (attack); when it
//  falls below, the sound is ringing out (sustain). Attack and Sustain set
//  how much each part is boosted or cut. Sense sets how quick the followers
//  are. Band picks which part of the spectrum they listen to, so you can
//  shape the kick without the hats, or the reverse. Below Gate, nothing is
//  changed, which keeps noise floors from being lifted.
//
//  The audio runs 64 frames (1.3 ms) behind the detector, so a gain change
//  lands on the very start of a hit rather than just after it.
//

#include "../tg_dsp.h"

#define kLook	64u			// Look-ahead frames (a power of two)

enum { kAttack, kSustain, kSense, kGate, kBand, kOutput, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "atk",   "Attack",  -24.0f, 24.0f, 6.0f,   mp_unit_db,      mp_curve_linear },
	{ "sus",   "Sustain", -24.0f, 24.0f, 0.0f,   mp_unit_db,      mp_curve_linear },
	{ "sens",  "Sense",   0.0f,   1.0f,  0.5f,   mp_unit_percent, mp_curve_linear },
	{ "gate",  "Gate",    -80.0f, 0.0f,  -60.0f, mp_unit_db,      mp_curve_linear },
	{ "band",  "Band",    0.0f,   3.0f,  0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "out",   "Output",  -24.0f, 12.0f, 0.0f,   mp_unit_db,      mp_curve_linear },
	{ "mix",   "Mix",     0.0f,   1.0f,  1.0f,   mp_unit_percent, mp_curve_linear },
};

static const char* const k_band_names[] = { "Full", "Low", "Mid", "High" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, k_band_names, 0, 0 };

typedef struct
{
	float		sample_rate;
	tg_bq		band;
	tg_bq_state	bs;
	unsigned	band_type;
	float		fast, slow;
	float		gain_db;		// Smoothed
	float		look[kLook][2];	// The delayed audio
	unsigned	look_pos;
	tg_ramp		out, mix;
	unsigned	primed;
} punchshaper_state;


static void set_band(punchshaper_state* st, unsigned b)
{
	if (b == 1u)
		tg_bq_set(&st->band, tg_bq_lowpass, 200.0f, 0.707f, 0.0f, st->sample_rate);
	else if (b == 2u)
		tg_bq_set(&st->band, tg_bq_bandpass, 1200.0f, 0.7f, 0.0f, st->sample_rate);
	else if (b == 3u)
		tg_bq_set(&st->band, tg_bq_highpass, 4000.0f, 0.707f, 0.0f, st->sample_rate);
	st->band_type = b;
	st->bs.z1 = st->bs.z2 = 0.0f;
}

static void punchshaper_reset(void* state)
{
	punchshaper_state* st = (punchshaper_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
}

static void punchshaper_init(void* state, const mp_init_info* info)
{
	((punchshaper_state*)state)->sample_rate = info->sample_rate;
	punchshaper_reset(state);
}

static void punchshaper_process(void* state, const mp_fx_block* blk)
{
	punchshaper_state* st = (punchshaper_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	unsigned band = tg_choice(p[kBand]);
	if (3u < band)
		band = 3u;
	if (!st->primed  ||  band != st->band_type)
		set_band(st, band);

	// Followers: Sense 0 is slow and broad, 1 quick and twitchy
	float s = p[kSense];
	float fast_atk = tg_ms_coef(2.0f - 1.5f * s, st->sample_rate);
	float fast_rel = tg_ms_coef(60.0f - 45.0f * s, st->sample_rate);
	float slow_atk = tg_ms_coef(40.0f - 25.0f * s, st->sample_rate);
	float slow_rel = tg_ms_coef(250.0f - 150.0f * s, st->sample_rate);
	float smooth = tg_ms_coef(0.3f, st->sample_rate);
	float gate = tg_db(p[kGate]);
	float atk_db = p[kAttack];
	float sus_db = p[kSustain];

	tg_ramp_begin(&st->out, tg_db(p[kOutput]), frames, st->primed);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i];
		float in_r = blk->in_r[i];
		float det = 0.5f * (in_l + in_r);
		if (band != 0u)
			det = tg_bq_run(&st->band, &st->bs, det);
		det = fabsf(det);

		st->fast += (det - st->fast) * ((st->fast < det) ? fast_atk : fast_rel);
		st->slow += (det - st->slow) * ((st->slow < det) ? slow_atk : slow_rel);

		// How far apart the followers are: + attack, - sustain, -1..1
		float diff = 0.0f;
		if (gate < st->slow  ||  gate < st->fast)
			diff = tg_clamp(2.0f * (st->fast - st->slow) / (st->slow + st->fast + 1e-6f), -1.0f, 1.0f);
		float want = (0.0f < diff) ? atk_db * diff : -sus_db * diff;
		st->gain_db += (want - st->gain_db) * smooth;

		float g = tg_db(st->gain_db) * tg_ramp_next(&st->out);
		float mix = tg_ramp_next(&st->mix);
		// Swap this frame into the look-ahead and take the one from 1.3 ms ago
		float* slot = st->look[st->look_pos];
		float d_l = slot[0], d_r = slot[1];
		slot[0] = in_l;
		slot[1] = in_r;
		st->look_pos = (st->look_pos + 1u) & (kLook - 1u);

		blk->out_l[i] = tg_safe(d_l + (d_l * g - d_l) * mix);
		blk->out_r[i] = tg_safe(d_r + (d_r * g - d_r) * mix);
	}

	tg_ramp_end(&st->out, tg_db(p[kOutput]));
	tg_ramp_end(&st->mix, p[kMix]);
	tg_bq_flush(&st->bs);
	st->fast = tg_flush(st->fast);
	st->slow = tg_flush(st->slow);
	st->gain_db = tg_flush(st->gain_db);
}

const mp_fx_desc mp_punchshaper_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.punchshaper", "Punch Shaper", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kAttack, kSustain,
	sizeof(punchshaper_state), 0,
	punchshaper_init, punchshaper_reset, punchshaper_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_COMPRESSOR,
};

MP_FX_ENTRY(mp_punchshaper_desc);
