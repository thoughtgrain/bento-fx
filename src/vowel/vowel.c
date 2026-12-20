//
//  vowel.c
//  Vowel: a formant filter. It gives any sound a mouth: three resonant
//  peaks placed where a voice puts them for A, E, I, O and U, and you move
//  between them. Sweep it and drums, synths and noise start to talk.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Vowel slides through A, E, I, O, U (a fifth of the way apart), with
//  every position in between. Size is how big the mouth is: left is a
//  bigger, deeper voice (the peaks move down, by up to an octave), right a
//  smaller one. Sharp is how narrow the peaks are: low is a soft, breathy
//  colour, high a hard, ringing one.
//
//  Env makes it talk by itself: the louder the sound, the further along
//  the vowels it moves (or, turned left, the further back). Every drum hit
//  says something. The LFO can move Vowel or Size in time with the song.
//
//  Three band-pass filters a side, side by side. The peaks' places are
//  worked out a few times a block and glide between, so a sweep is smooth.
//

#include "../tg_dsp.h"

enum { kVowel, kSize, kSharp, kEnv, kMix, kOut, kMDest, kMDepth, kMRate, kMSync, kMShape, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "vowel", "Vowel",  0.0f,   1.0f,  0.3f, mp_unit_percent, mp_curve_linear },
	{ "size",  "Size",   -12.0f, 12.0f, 0.0f, mp_unit_int,     mp_curve_linear },	// Semitones
	{ "sharp", "Sharp",  0.0f,   1.0f,  0.5f, mp_unit_percent, mp_curve_linear },
	{ "env",   "Env",    -1.0f,  1.0f,  0.0f, mp_unit_percent, mp_curve_linear },
	{ "mix",   "Mix",    0.0f,   1.0f,  1.0f, mp_unit_percent, mp_curve_linear },
	{ "out",   "Output", -12.0f, 12.0f, 0.0f, mp_unit_db,      mp_curve_linear },
	TG_MOD_PARAMS(2),
};

static const unsigned char k_mod_to[] = { kVowel, kSize };
static const char* const k_mod_names[] = { "Off", "Vowel", "Size" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, TG_MOD_CHOICES(k_mod_names) };

// Where a voice puts its first three peaks for each vowel, as pitches (so
// in-between vowels can be found by a straight line), and how loud the
// second and third are next to the first
#define kVowels		5u
#define kPeaks		3u
static const float k_peak_hz[kVowels][kPeaks] =
{
	{ 730.0f, 1090.0f, 2440.0f },		// A, as in "father"
	{ 530.0f, 1840.0f, 2480.0f },		// E, as in "bed"
	{ 270.0f, 2290.0f, 3010.0f },		// I, as in "see"
	{ 570.0f, 840.0f,  2410.0f },		// O, as in "saw"
	{ 300.0f, 870.0f,  2240.0f },		// U, as in "too"
};
static const float k_peak_gain[kPeaks] = { 1.0f, 0.6f, 0.35f };

#define kChunk		32u			// Frames between the peaks' updates

typedef struct
{
	float		sample_rate;
	tg_svf		svf[2][kPeaks];
	float		g[kPeaks];			// The peaks' frequencies, as they glide
	float		env;				// The input's level, smoothed
	tg_ramp		mix, out;
	unsigned	primed;
	tg_mod		mod;
} vowel_state;

static void vowel_reset(void* state)
{
	vowel_state* st = (vowel_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
}

static void vowel_init(void* state, const mp_init_info* info)
{
	((vowel_state*)state)->sample_rate = info->sample_rate;
	vowel_reset(state);
}

static void vowel_process(void* state, const mp_fx_block* blk)
{
	vowel_state* st = (vowel_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;
	float sr = st->sample_rate;

	// How loud the input is, for Env: its peak this block, let go slowly
	float peak = 0.0f;
	for (unsigned i = 0; i < frames; i += 2u)			// (Every other frame is plenty for this)
		peak = fmaxf(peak, fmaxf(fabsf(blk->in_l[i]), fabsf(blk->in_r[i])));
	float fall = tg_ms_coef(120.0f, sr / (float)frames);
	st->env = (st->env < peak) ? peak : st->env + (peak - st->env) * fall;
	float loud = tg_clamp(1.0f + tg_gain_db(fmaxf(st->env, 1e-4f)) / 40.0f, 0.0f, 1.0f);		// -40 dB: 0. Full level: 1

	// Which vowel, and where its peaks are
	float where = tg_clamp(p[kVowel] + p[kEnv] * loud, 0.0f, 1.0f) * (float)(kVowels - 1u);
	unsigned a = (unsigned)where;
	if (kVowels - 2u < a)
		a = kVowels - 2u;
	float t = where - (float)a;
	float size = tg_exp2(tg_clamp(p[kSize], -12.0f, 12.0f) / 12.0f);
	float sharp = tg_clamp(p[kSharp], 0.0f, 1.0f);
	float k = 1.0f / (2.5f * tg_exp2(2.6f * sharp));			// Q from 2.5 to 15
	float g_to[kPeaks], g_step[kPeaks];
	for (unsigned f = 0; f < kPeaks; f++)
	{
		// (A straight line between the two vowels' peaks, in pitch)
		float hz = k_peak_hz[a][f] * tg_exp2(t * tg_log2(k_peak_hz[a + 1u][f] / k_peak_hz[a][f])) * size;
		g_to[f] = tg_svf_g(hz, sr);
		if (!st->primed)
			st->g[f] = g_to[f];
		g_step[f] = (g_to[f] - st->g[f]) / (float)frames;
	}

	// The peaks get louder as they get narrower; this keeps the level about even
	float level = tg_db(5.5f - 8.5f * sharp);
	tg_ramp_begin(&st->mix, tg_clamp(p[kMix], 0.0f, 1.0f), frames, st->primed);
	tg_ramp_begin(&st->out, tg_db(p[kOut]), frames, st->primed);
	st->primed = 1;

	for (unsigned i0 = 0; i0 < frames; i0 += kChunk)
	{
		unsigned n = (frames - i0 < kChunk) ? frames - i0 : kChunk;
		float wet_l[kChunk], wet_r[kChunk];
		for (unsigned i = 0; i < n; i++)
			wet_l[i] = wet_r[i] = 0.0f;
		for (unsigned f = 0; f < kPeaks; f++)
		{
			st->g[f] += g_step[f] * (float)n;
			const tg_svf_coef c = tg_svf_make(st->g[f], k);
			const float gain = k_peak_gain[f] * level;
			for (unsigned ch = 0; ch < 2u; ch++)
			{
				const float* in = (ch ? blk->in_r : blk->in_l) + i0;
				float* wet = ch ? wet_r : wet_l;
				tg_svf s = st->svf[ch][f];
				for (unsigned i = 0; i < n; i++)
					wet[i] += tg_svf_tick(&s, in[i], &c).bp * gain;
				st->svf[ch][f] = s;
			}
		}
		for (unsigned i = 0; i < n; i++)
		{
			float mix = tg_ramp_next(&st->mix), out = tg_ramp_next(&st->out);
			float in_l = blk->in_l[i0 + i], in_r = blk->in_r[i0 + i];
			blk->out_l[i0 + i] = tg_safe((in_l + (wet_l[i] - in_l) * mix) * out);
			blk->out_r[i0 + i] = tg_safe((in_r + (wet_r[i] - in_r) * mix) * out);
		}
	}

	for (unsigned f = 0; f < kPeaks; f++)
	{
		st->g[f] = g_to[f];
		tg_svf_flush(&st->svf[0][f]);
		tg_svf_flush(&st->svf[1][f]);
	}
	st->env = tg_flush(st->env);
	tg_ramp_end(&st->mix, tg_clamp(p[kMix], 0.0f, 1.0f));
	tg_ramp_end(&st->out, tg_db(p[kOut]));
}

const mp_fx_desc mp_vowel_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.vowel", "Vowel", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kVowel, kSize,
	sizeof(vowel_state), 0,
	vowel_init, vowel_reset, vowel_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_vowel_desc);
