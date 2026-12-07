//
//  morphfilter.c
//  Morph Filter: a resonant filter that morphs from low-pass through
//  band-pass to high-pass, with an ADSR envelope on the cutoff.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  As a track insert, each note-on starts the envelope and its note-off
//  releases it. Notes can go missing (the guide warns about that), so a held
//  envelope also releases by itself after eight seconds. A Live FX gets no
//  notes, so there Env does nothing; sweep Freq and Type on the pad instead.
//

#include "../tg_dsp.h"

#define kMaxHold	8.0f		// Seconds an envelope may sustain without a note-off

enum { kAttack, kDecay, kSustain, kRelease, kFreq, kReso, kType, kEnv, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "attack",  "Attack",  0.5f,   5000.0f,  5.0f,    mp_unit_ms,      mp_curve_exp },
	{ "decay",   "Decay",   5.0f,   10000.0f, 300.0f,  mp_unit_ms,      mp_curve_exp },
	{ "sustain", "Sustain", 0.0f,   1.0f,     0.3f,    mp_unit_percent, mp_curve_linear },
	{ "release", "Release", 5.0f,   10000.0f, 300.0f,  mp_unit_ms,      mp_curve_exp },
	{ "freq",    "Freq",    20.0f,  20000.0f, 800.0f,  mp_unit_hz,      mp_curve_exp },
	{ "reso",    "Reso",    0.0f,   1.0f,     0.4f,    mp_unit_percent, mp_curve_linear },
	{ "type",    "Type",    0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },	// 0 low-pass, 50% band-pass, 100% high-pass
	{ "env",     "Env",     -1.0f,  1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },	// Up to +-5 octaves
};

enum { env_idle, env_attack, env_decay, env_sustain, env_release };

typedef struct
{
	float		sample_rate;
	tg_svf		f[2];
	float		g, k;
	unsigned	primed;

	unsigned	stage;
	float		env;
	float		held;			// Seconds in sustain
	unsigned	note;			// The note holding the envelope open
} morphfilter_state;


static void morphfilter_reset(void* state)
{
	morphfilter_state* st = (morphfilter_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
}

static void morphfilter_init(void* state, const mp_init_info* info)
{
	((morphfilter_state*)state)->sample_rate = info->sample_rate;
	morphfilter_reset(state);
}

// Run the envelope for n frames
static void run_env(morphfilter_state* st, const float* p, unsigned n)
{
	if (n == 0)
		return;
	float frames = (float)n;
	float ms_to_frames = 0.001f * st->sample_rate;
	switch (st->stage)
	{
		case env_attack:
			st->env += frames / (p[kAttack] * ms_to_frames);
			if (1.0f <= st->env)
			{
				st->env = 1.0f;
				st->stage = env_decay;
			}
			break;
		case env_decay:
			// Exponential approach to sustain: about 99% there after Decay
			st->env = p[kSustain] + (st->env - p[kSustain]) * expf(-4.6f * frames / (p[kDecay] * ms_to_frames));
			if (fabsf(st->env - p[kSustain]) < 0.001f)
			{
				st->env = p[kSustain];
				st->stage = env_sustain;
			}
			break;
		case env_sustain:
			st->env = p[kSustain];
			st->held += frames / st->sample_rate;
			if (kMaxHold < st->held)
				st->stage = env_release;
			break;
		case env_release:
			st->env *= expf(-4.6f * frames / (p[kRelease] * ms_to_frames));
			if (st->env < 0.0005f)
			{
				st->env = 0.0f;
				st->stage = env_idle;
			}
			break;
		default:
			break;
	}
}

static void morphfilter_process(void* state, const mp_fx_block* blk)
{
	morphfilter_state* st = (morphfilter_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	// Envelope, at block rate, with notes at their offsets
	unsigned done = 0;
	for (unsigned n = 0; n < blk->note_count; n++)
	{
		const mp_note_evt* note = &blk->notes[n];
		unsigned at = (note->offset < frames) ? note->offset : frames;
		if (done < at)
		{
			run_env(st, p, at - done);
			done = at;
		}
		if (note->type == MP_NOTE_ON)
		{
			st->stage = env_attack;
			st->held = 0.0f;
			st->note = note->note;
		}
		else if (note->note == st->note  &&  st->stage != env_idle)
			st->stage = env_release;
	}
	run_env(st, p, frames - done);

	float hz = p[kFreq] * tg_exp2(5.0f * p[kEnv] * st->env);
	float g = tg_svf_g(hz, st->sample_rate);
	float k = 2.0f - 1.94f * p[kReso];
	if (!st->primed)
	{
		st->g = g;
		st->k = k;
		st->primed = 1;
	}
	float dg = (g - st->g) / (float)frames;
	float dk = (k - st->k) / (float)frames;
	float gg = st->g, kk = st->k;

	// The morph: low-pass -> band-pass -> high-pass. Band-pass is scaled by k
	// so its peak matches the other two.
	float t = tg_clamp(p[kType], 0.0f, 1.0f);
	float w_lp = (t < 0.5f) ? 1.0f - 2.0f * t : 0.0f;
	float w_hp = (0.5f < t) ? 2.0f * t - 1.0f : 0.0f;
	float w_bp = 1.0f - w_lp - w_hp;

	// Coefficients every 8 frames, state in locals
	tg_svf fl = st->f[0], fr = st->f[1];
	for (unsigned i0 = 0; i0 < frames; i0 += 8u)
	{
		unsigned n = (frames - i0 < 8u) ? frames - i0 : 8u;
		float half = 0.5f * (float)n;
		float k_mid = kk + dk * half;
		tg_svf_coef c = tg_svf_make(gg + dg * half, k_mid);
		float bp = w_bp * k_mid;
		for (unsigned i = i0; i < i0 + n; i++)
		{
			tg_svf_out o = tg_svf_tick(&fl, blk->in_l[i], &c);
			blk->out_l[i] = tg_safe(w_lp * o.lp + bp * o.bp + w_hp * o.hp);
			o = tg_svf_tick(&fr, blk->in_r[i], &c);
			blk->out_r[i] = tg_safe(w_lp * o.lp + bp * o.bp + w_hp * o.hp);
		}
		gg += dg * (float)n;
		kk += dk * (float)n;
	}
	st->f[0] = fl; st->f[1] = fr;
	st->g = g;
	st->k = k;
	tg_svf_flush(&st->f[0]);
	tg_svf_flush(&st->f[1]);
}

const mp_fx_desc mp_morphfilter_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.morphfilter", "Morph Filter", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	kFreq, kType,
	sizeof(morphfilter_state), 0,
	morphfilter_init, morphfilter_reset, morphfilter_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_morphfilter_desc);
