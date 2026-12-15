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
//  1.2: A.Time and S.Time stretch or shorten the attack and the sustain
//  stage, from a quarter to four times what Sense sets (1 = as before):
//  a long A.Time makes the whole front of a snare jump out, a short one
//  just the click. Clip drives the output (up to 12 dB) into a soft
//  clipper with its ceiling just under full scale: a little keeps boosted
//  attacks from spiking, a lot is the round, dense, loud front of a clipped
//  drum bus.
//

#include "../tg_dsp.h"

#define kLook	64u			// Look-ahead frames (a power of two)

enum { kAttack, kSustain, kATime, kSTime, kSense, kGate, kBand, kClip, kOutput, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "atk",   "Attack",  -24.0f, 24.0f, 6.0f,   mp_unit_db,      mp_curve_linear },
	{ "sus",   "Sustain", -24.0f, 24.0f, 0.0f,   mp_unit_db,      mp_curve_linear },
	{ "atime", "A.Time",  0.25f,  4.0f,  1.0f,   mp_unit_none,    mp_curve_exp },	// Times what Sense sets
	{ "stime", "S.Time",  0.25f,  4.0f,  1.0f,   mp_unit_none,    mp_curve_exp },
	{ "sens",  "Sense",   0.0f,   1.0f,  0.5f,   mp_unit_percent, mp_curve_linear },
	{ "gate",  "Gate",    -80.0f, 0.0f,  -60.0f, mp_unit_db,      mp_curve_linear },
	{ "band",  "Band",    0.0f,   3.0f,  0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "clip",  "Clip",    0.0f,   1.0f,  0.0f,   mp_unit_percent, mp_curve_linear },
	{ "out",   "Output",  -24.0f, 12.0f, 0.0f,   mp_unit_db,      mp_curve_linear },
	{ "mix",   "Mix",     0.0f,   1.0f,  1.0f,   mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(9),
};

// The mod LFO's destinations (Dest 1, 2, ...): Attack, Sustain, Sense, Gate, A.Time, S.Time, Clip, Output, Mix
static const unsigned char k_mod_to[] = { kAttack, kSustain, kSense, kGate, kATime, kSTime, kClip, kOutput, kMix };
static const char* const k_mod_names[] = { "Off", "Attack", "Sustain", "Sense", "Gate", "A.Time", "S.Time", "Clip", "Output", "Mix" };

static const char* const k_band_names[] = { "Full", "Low", "Mid", "High" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, k_band_names, 0, 0, 0, TG_MOD_CHOICES(k_mod_names) };

typedef struct
{
	float		sample_rate;
	tg_bq		band;
	tg_bq_state	bs;
	unsigned	band_type;
	float		fast, slow;
	float		gain_db;		// Smoothed
	float		gain;			// Linear, where the last block left it
	float		look[kLook][2];	// The delayed audio
	unsigned	look_pos;
	tg_ramp		out, mix;
	unsigned	primed;
	tg_mod		mod;			// The mod LFO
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
	st->gain = 1.0f;
}

static void punchshaper_init(void* state, const mp_init_info* info)
{
	((punchshaper_state*)state)->sample_rate = info->sample_rate;
	punchshaper_reset(state);
}

static void punchshaper_process(void* state, const mp_fx_block* blk)
{
	punchshaper_state* st = (punchshaper_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;

	unsigned band = tg_choice(p[kBand]);
	if (3u < band)
		band = 3u;
	if (!st->primed  ||  band != st->band_type)
		set_band(st, band);

	// Followers: Sense 0 is slow and broad, 1 quick and twitchy
	float s = p[kSense];
	float fast_atk = tg_ms_coef(2.0f - 1.5f * s, st->sample_rate);
	float fast_rel = tg_ms_coef((60.0f - 45.0f * s) * p[kATime], st->sample_rate);
	float slow_atk = tg_ms_coef(40.0f - 25.0f * s, st->sample_rate);
	float slow_rel = tg_ms_coef((250.0f - 150.0f * s) * p[kSTime], st->sample_rate);
	float smooth = tg_ms_coef(0.3f, st->sample_rate);
	float gate = tg_db(p[kGate]);
	float atk_db = p[kAttack];
	float sus_db = p[kSustain];

	tg_ramp_begin(&st->out, tg_db(p[kOutput]), frames, st->primed);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	// The followers and gain run once every 4 frames, on their peak, and the
	// gain glides across them (the look-ahead keeps it in step with the audio)
	float fa4 = 1.0f - (1.0f - fast_atk) * (1.0f - fast_atk) * (1.0f - fast_atk) * (1.0f - fast_atk);
	float fr4 = 1.0f - (1.0f - fast_rel) * (1.0f - fast_rel) * (1.0f - fast_rel) * (1.0f - fast_rel);
	float sa4 = 1.0f - (1.0f - slow_atk) * (1.0f - slow_atk) * (1.0f - slow_atk) * (1.0f - slow_atk);
	float sr4 = 1.0f - (1.0f - slow_rel) * (1.0f - slow_rel) * (1.0f - slow_rel) * (1.0f - slow_rel);
	float sm4 = 1.0f - (1.0f - smooth) * (1.0f - smooth) * (1.0f - smooth) * (1.0f - smooth);

	// Locals, so they stay in registers
	float fast = st->fast, slow = st->slow, gain_db = st->gain_db, gain = st->gain;
	float out = st->out.value, out_step = st->out.step;
	float mix = st->mix.value, mix_step = st->mix.step;
	unsigned look_pos = st->look_pos;

	// Clip: drive (up to 4x, 12 dB) into a soft clipper whose ceiling sits
	// just under full scale, the way a drum-bus clipper is used
	float clip = p[kClip];
	unsigned clipping = (0.0f < clip);
	float cdrive = 1.0f + 3.0f * clip;

	for (unsigned i0 = 0; i0 < frames; i0 += 4u)
	{
		unsigned n = (frames - i0 < 4u) ? frames - i0 : 4u;
		float det = 0.0f;
		for (unsigned i = i0; i < i0 + n; i++)
		{
			float x = 0.5f * (blk->in_l[i] + blk->in_r[i]);
			if (band != 0u)
				x = tg_bq_run(&st->band, &st->bs, x);
			det = fmaxf(det, fabsf(x));
		}

		fast += (det - fast) * ((fast < det) ? fa4 : fr4);
		slow += (det - slow) * ((slow < det) ? sa4 : sr4);

		// How far apart the followers are: + attack, - sustain, -1..1
		float diff = 0.0f;
		if (gate < slow  ||  gate < fast)
			diff = tg_clamp(2.0f * (fast - slow) / (slow + fast + 1e-6f), -1.0f, 1.0f);
		float want = (0.0f < diff) ? atk_db * diff : -sus_db * diff;
		gain_db += (want - gain_db) * sm4;

		float g_step = (tg_db_fast(gain_db) - gain) / (float)n;
		for (unsigned i = i0; i < i0 + n; i++)
		{
			gain += g_step;
			float in_l = blk->in_l[i], in_r = blk->in_r[i];

			// Swap this frame into the look-ahead and take the one from 1.3 ms ago
			float* slot = st->look[look_pos];
			float d_l = slot[0], d_r = slot[1];
			slot[0] = in_l;
			slot[1] = in_r;
			look_pos = (look_pos + 1u) & (kLook - 1u);

			float g = gain * out;
			float yl = d_l + (d_l * g - d_l) * mix, yr = d_r + (d_r * g - d_r) * mix;
			if (clipping)
			{
				yl = 0.98f * tg_sat_soft(yl * cdrive);
				yr = 0.98f * tg_sat_soft(yr * cdrive);
			}
			blk->out_l[i] = tg_safe(yl);
			blk->out_r[i] = tg_safe(yr);
			out += out_step;
			mix += mix_step;
		}
	}
	st->gain = gain;

	tg_ramp_end(&st->out, tg_db(p[kOutput]));
	tg_ramp_end(&st->mix, p[kMix]);
	st->look_pos = look_pos;
	tg_bq_flush(&st->bs);
	st->fast = tg_flush(fast);
	st->slow = tg_flush(slow);
	st->gain_db = tg_flush(gain_db);
}

const mp_fx_desc mp_punchshaper_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.punchshaper", "Punch Shaper", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kAttack, kSustain,
	sizeof(punchshaper_state), 0,
	punchshaper_init, punchshaper_reset, punchshaper_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_COMPRESSOR,
};

MP_FX_ENTRY(mp_punchshaper_desc);
