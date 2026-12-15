//
//  tapewow.c
//  Tape Wow: an old tape machine. Pitch wobble, a narrowed frequency band
//  and hiss.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Wobble: a short delay whose length drifts, which bends the pitch. Speed 0
//  makes the drift wander at random; otherwise it's a steady wobble in Hz,
//  with a little slower drift mixed in. Stereo lets the two channels wobble
//  differently. The tone is a band from Base up by Width octaves. Noise is
//  added after Mix, so hiss stays even with Mix down.
//
//  1.2: Age wears the tape. It saturates softly (more with Age), squeezes
//  the level (a slow compressor, worked out once a block: up to 4 dB of
//  gain riding), and drops out: now and then (about every 2 s at full Age)
//  the level dips for 30 to 150 ms, the way worn oxide does.
//  With Noise at zero and no input, it sleeps; with Noise up it never does,
//  since the hiss of a running machine is part of the sound.
//

#include "../tg_dsp.h"

#define kLineFrames	2048u		// 42 ms

enum { kDepth, kSpeed, kBase, kWidth, kAge, kStereo, kNoise, kNoiseHPF, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "depth",  "Depth",  0.0f,  1.0f,    0.35f,  mp_unit_percent, mp_curve_linear },
	{ "speed",  "Speed",  0.0f,  10.0f,   1.2f,   mp_unit_hz,      mp_curve_linear },	// 0 = random
	{ "base",   "Base",   20.0f, 1000.0f, 60.0f,  mp_unit_hz,      mp_curve_exp },
	{ "width",  "Width",  0.5f,  9.0f,    7.5f,   mp_unit_none,    mp_curve_linear },	// Octaves above Base
	{ "age",    "Age",    0.0f,  1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "stereo", "Stereo", 0.0f,  1.0f,    0.3f,   mp_unit_percent, mp_curve_linear },
	{ "noise",  "Noise",  0.0f,  1.0f,    0.15f,  mp_unit_percent, mp_curve_linear },
	{ "nhpf",   "N.HPF",  50.0f, 8000.0f, 2000.0f, mp_unit_hz,     mp_curve_exp },
	{ "mix",    "Mix",    0.0f,  1.0f,    1.0f,   mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(7),
};

// The mod LFO's destinations (Dest 1, 2, ...): Depth, Speed, Base, Width, Noise, Age, Mix
static const unsigned char k_mod_to[] = { kDepth, kSpeed, kBase, kWidth, kNoise, kAge, kMix };
static const char* const k_mod_names[] = { "Off", "Depth", "Speed", "Base", "Width", "Noise", "Age", "Mix" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, TG_MOD_CHOICES(k_mod_names) };

typedef struct
{
	tg_line		line[2];
	float		sample_rate;
	unsigned	pos, filled;
	unsigned	seed;
	float		phase[2];
	float		drift[2];		// Slow random drift, -1..1
	float		target[2];
	float		drift_left;		// Frames until a new drift target
	float		hp[2], lp[2], nhp[2];
	tg_ramp		mix, noise;
	unsigned	primed;
	float		level;			// Age's compressor: the wet level, followed
	float		gain;			// Its gain now (ramped per block)
	float		drop;			// Dropout gain now
	float		drop_target;
	float		drop_left;		// Frames left in a dropout
	float		g_now;			// Age's whole gain now
	unsigned	quiet, hold;
	tg_mod		mod;			// The mod LFO
} tapewow_state;


static void tapewow_reset(void* state)
{
	tapewow_state* st = (tapewow_state*)state;
	tg_line l0 = st->line[0], l1 = st->line[1];
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->line[0] = l0;
	st->line[1] = l1;
	st->sample_rate = sr;
	st->hold = hold;
	st->seed = 0x13579BDFu;
	st->phase[1] = 0.25f;
	st->gain = st->drop = st->drop_target = 1.0f;
	st->g_now = 1.0f;
}

static void tapewow_init(void* state, const mp_init_info* info)
{
	tapewow_state* st = (tapewow_state*)state;
	short* at = tg_line_init(&st->line[0], (short*)info->buffer, kLineFrames);
	tg_line_init(&st->line[1], at, kLineFrames);
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(0.05f, info->sample_rate);
	tapewow_reset(state);
}

static void tapewow_process(void* state, const mp_fx_block* blk)
{
	tapewow_state* st = (tapewow_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;
	float ms = 0.001f * st->sample_rate;

	// Asleep: no hiss to make, no input, the line played out
	if (p[kNoise] <= 0.0f  &&  st->noise.value <= 0.0f
		&&  tg_idle(&st->quiet, st->hold, fabsf(st->lp[0]) + fabsf(st->lp[1]), blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->mix.value = p[kMix];
		st->filled = 0;
		return;
	}

	// Age: drive into the saturator; the compressor's gain toward the
	// level last block (a slow ride, 0 dB at -18 dBFS and quieter, up to
	// -6 dB at full scale, scaled by Age); dropouts started by dice
	float age = p[kAge];
	unsigned aged = (0.0f < age);
	float drive = 1.0f + 1.5f * age, drive_norm = 1.0f / drive;
	float gain0 = st->gain, gain1 = 1.0f;
	if (aged)
	{
		float over = tg_gain_db(st->level + 1e-6f) + 18.0f;		// dB above -18
		gain1 = tg_db_fast(-age * tg_clamp(over * 0.25f, 0.0f, 4.0f));
		if (st->drop_left <= 0.0f)
		{
			st->drop_target = 1.0f;
			if (0.5f * (tg_noise(&st->seed) + 1.0f) < 0.0016f * age * (float)frames / 128.0f)	// About one in 1.7 s at full Age
			{
				st->drop_left = (0.03f + 0.12f * 0.5f * (tg_noise(&st->seed) + 1.0f)) * st->sample_rate;
				st->drop_target = 1.0f - age * (0.4f + 0.5f * 0.5f * (tg_noise(&st->seed) + 1.0f));
			}
		}
		st->drop_left -= (float)frames;
	}
	else
		st->drop_target = 1.0f;
	float gain_step = (gain1 - gain0) / (float)frames;
	float drop = st->drop;
	float drop_keep = 0.89f;			// Per 16 frames: about 3 ms in and out
	float drop_target = st->drop_target;
	float lvl = 0.0f;

	// Random drift: new targets every so often; faster when Speed is 0
	unsigned random = (p[kSpeed] < 0.05f);
	st->drift_left -= (float)frames;
	if (st->drift_left <= 0.0f)
	{
		for (unsigned c = 0; c < 2; c++)
			st->target[c] = tg_noise(&st->seed);
		st->drift_left = (random ? 0.15f : 0.6f) * st->sample_rate * (0.5f + 0.5f * (tg_noise(&st->seed) + 1.0f));
	}
	float drift_coef = (float)frames / ((random ? 0.12f : 0.5f) * st->sample_rate);

	float hp_coef = tg_onepole_coef(p[kBase], st->sample_rate);
	float lp_coef = tg_onepole_coef(p[kBase] * tg_exp2(p[kWidth]), st->sample_rate);
	float nhp_coef = tg_onepole_coef(p[kNoiseHPF], st->sample_rate);
	float inc = p[kSpeed] / st->sample_rate;

	// Delay swing: Depth up to 4 ms, about +-1.5% pitch at 1 Hz
	float swing = p[kDepth] * 4.0f * ms;
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	tg_ramp_begin(&st->noise, p[kNoise], frames, st->primed);
	st->primed = 1;

	float drift_step[2];
	for (unsigned c = 0; c < 2; c++)
	{
		// The right channel follows the left unless Stereo pulls it away
		float tgt = (c == 0) ? st->target[0] : st->target[0] + (st->target[1] - st->target[0]) * p[kStereo];
		drift_step[c] = (tgt - st->drift[c]) * tg_clamp(drift_coef, 0.0f, 1.0f) / (float)frames;
	}

	// Locals, so they stay in registers
	float mix = st->mix.value, mix_step = st->mix.step;
	float nlev = st->noise.value, nlev_step = st->noise.step;
	float hp_l = st->hp[0], hp_r = st->hp[1], lp_l = st->lp[0], lp_r = st->lp[1], nhp = st->nhp[0];
	unsigned pos = st->pos, filled = st->filled, seed = st->seed;
	const tg_line* line_l = &st->line[0];
	const tg_line* line_r = &st->line[1];

	// The wobble is slow (10 Hz at most): each channel's delay is worked out
	// every 16 frames and stepped evenly in between
	float d[2];
	for (unsigned c = 0; c < 2; c++)
	{
		float wob = random ? st->drift[c] : 0.8f * tg_sin1(st->phase[c]) + 0.2f * st->drift[c];
		d[c] = 1.0f + swing * (1.0f + wob);
	}
	for (unsigned i0 = 0; i0 < frames; i0 += 16u)
	{
		unsigned n = (frames - i0 < 16u) ? frames - i0 : 16u;
		st->phase[0] = tg_wrap(st->phase[0] + inc * (float)n);
		st->phase[1] = tg_wrap(st->phase[0] + 0.25f * p[kStereo]);		// Stereo also offsets the right's phase
		float step[2];
		for (unsigned c = 0; c < 2; c++)
		{
			st->drift[c] += drift_step[c] * (float)n;
			float wob = random ? st->drift[c] : 0.8f * tg_sin1(st->phase[c]) + 0.2f * st->drift[c];
			step[c] = (1.0f + swing * (1.0f + wob) - d[c]) / (float)n;
		}
		unsigned checked = (filled < kLineFrames);

#define SPAN(AGED) \
		for (unsigned i = i0; i < i0 + n; i++) \
		{ \
			float in_l = blk->in_l[i], in_r = blk->in_r[i]; \
			tg_line_write(&st->line[0], pos, in_l); \
			tg_line_write(&st->line[1], pos, in_r); \
			filled += checked; \
 \
			float yl = checked ? tg_line_read(line_l, pos, d[0], filled) : tg_line_readu(line_l, pos, d[0]); \
			float yr = checked ? tg_line_read(line_r, pos, d[1], filled) : tg_line_readu(line_r, pos, d[1]); \
			d[0] += step[0]; \
			d[1] += step[1]; \
 \
			/* The band: high-pass at Base, low-pass at the top */ \
			hp_l += (yl - hp_l) * hp_coef; \
			hp_r += (yr - hp_r) * hp_coef; \
			lp_l += ((yl - hp_l) - lp_l) * lp_coef; \
			lp_r += ((yr - hp_r) - lp_r) * lp_coef; \
 \
			/* Hiss: one high-passed noise, inverted on the right */ \
			float nz = tg_noise(&seed); \
			nhp += (nz - nhp) * nhp_coef; \
			float hiss = (nz - nhp) * nlev * 0.05f; \
 \
			float wl = lp_l, wr = lp_r; \
			if (AGED) \
			{ \
				wl = tg_sat(wl * drive) * g; \
				wr = tg_sat(wr * drive) * g; \
				g += g_step; \
			} \
			blk->out_l[i] = in_l + (wl - in_l) * mix + hiss; \
			blk->out_r[i] = in_r + (wr - in_r) * mix - hiss; \
			mix += mix_step; \
			nlev += nlev_step; \
			pos++; \
		}
		if (aged)
		{
			// Age's gain (compressor times dropout) moves once every 16
			// frames, stepping evenly in between; the level is sampled here too
			gain0 += gain_step * (float)n;
			drop = drop_target + (drop - drop_target) * drop_keep;
			float g = st->g_now, g_step = (gain0 * drop * drive_norm - g) / (float)n;
			SPAN(1)
			st->g_now = g;
			lvl = fmaxf(lvl, fmaxf(fabsf(lp_l), fabsf(lp_r)));
		}
		else
		{
			float g = 1.0f, g_step = 0.0f;	// (Unused without Age)
			SPAN(0)
			(void)g;
		}
#undef SPAN
	}

	st->pos = pos;
	st->filled = filled;
	st->seed = seed;
	st->gain = gain1;
	st->drop = drop;
	st->level += (lvl - st->level) * ((st->level < lvl) ? 0.3f : 0.02f);	// Per block: quick up, about 150 ms down
	tg_ramp_end(&st->mix, p[kMix]);
	tg_ramp_end(&st->noise, p[kNoise]);
	st->hp[0] = tg_flush(hp_l);
	st->hp[1] = tg_flush(hp_r);
	st->lp[0] = tg_flush(lp_l);
	st->lp[1] = tg_flush(lp_r);
	st->nhp[0] = tg_flush(nhp);
}

const mp_fx_desc mp_tapewow_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.tapewow", "Tape Wow", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kDepth, kSpeed,
	sizeof(tapewow_state), 2u * kLineFrames * sizeof(short),
	tapewow_init, tapewow_reset, tapewow_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_tapewow_desc);
