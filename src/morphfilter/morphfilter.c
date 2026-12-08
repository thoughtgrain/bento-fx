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
//  notes, so there Env does nothing with Source on Notes; sweep Freq and
//  Type on the pad, or set Source to Input.
//
//  1.2: Source picks what drives the envelope. Notes: the ADSR above.
//  Input: the input's own level, followed with Attack and Release, for an
//  auto-wah or a filter that opens on every hit, as a Live FX too.
//  Keytrk moves the cutoff with the notes (C4 plays Freq as set). Poles: 2
//  (12 dB/octave, as before) or 4 (24, a second stage in front, without
//  resonance). Drive saturates the input and the resonance, as in Dusk LP.
//  With no input and nothing ringing, it sleeps.
//

#include "../tg_dsp.h"

#define kMaxHold	8.0f		// Seconds an envelope may sustain without a note-off

enum { kAttack, kDecay, kSustain, kRelease, kFreq, kReso, kType, kEnv, kSource, kKeytrk, kPoles, kDrive, kMRate, kMSync, kMShape, kMDepth, kMDest, kParamCount };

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
	{ "src",     "Source",  0.0f,   1.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "key",     "Keytrk",  0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "poles",   "Poles",   0.0f,   1.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "drive",   "Drive",   0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(9),
};

// The mod LFO's destinations (Dest 1, 2, ...): Freq, Reso, Type, Env, Drive, Attack, Decay, Sustain, Release
static const unsigned char k_mod_to[] = { 4, 5, 6, 7, 11, 0, 1, 2, 3 };
static const char* const k_mod_names[] = { "Off", "Freq", "Reso", "Type", "Env", "Drive", "Attack", "Decay", "Sustain", "Release" };

static const char* const k_source_names[] = { "Notes", "Input" };
static const char* const k_poles_names[] = { "2", "4" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, 0, k_source_names, 0, k_poles_names, 0, TG_MOD_CHOICES(k_mod_names) };

enum { env_idle, env_attack, env_decay, env_sustain, env_release };

typedef struct
{
	float		sample_rate;
	tg_svf		f[2];
	tg_svf		pre[2];			// The front stage, with Poles at 4
	float		g, k;
	unsigned	primed;

	unsigned	stage;
	float		env;
	float		held;			// Seconds in sustain
	unsigned	note;			// The note holding the envelope open
	float		note_ratio;		// The last note, relative to C4
	float		peak;			// How much is still in the filter
	unsigned	quiet, hold;
	tg_mod		mod;			// The mod LFO
} morphfilter_state;


static void morphfilter_reset(void* state)
{
	morphfilter_state* st = (morphfilter_state*)state;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->hold = hold;
	st->note_ratio = 1.0f;
}

static void morphfilter_init(void* state, const mp_init_info* info)
{
	((morphfilter_state*)state)->sample_rate = info->sample_rate;
	((morphfilter_state*)state)->hold = tg_hold_blocks(0.25f, info->sample_rate);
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
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMRate, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;

	int last = tg_last_note(blk);
	if (0 <= last)
		st->note_ratio = tg_note_ratio((unsigned)last);
	unsigned follow = tg_choice(p[kSource]);

	// Asleep: no input, nothing ringing, and the follower (if it's the
	// source) at rest
	if (tg_idle(&st->quiet, st->hold, st->peak + (follow ? st->env : 0.0f), blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		return;
	}

	// Envelope, at block rate. Input: follow the block's peak (doubled, so a
	// hit near full scale opens it all the way) with Attack and Release.
	// Notes: the ADSR, with notes at their offsets.
	unsigned done = frames;
	if (follow)
	{
		float peak = 0.0f;
		for (unsigned i = 0; i < frames; i++)
			peak = fmaxf(peak, fmaxf(fabsf(blk->in_l[i]), fabsf(blk->in_r[i])));
		float target = fminf(2.0f * peak, 1.0f);
		float ms = (st->env < target) ? p[kAttack] : p[kRelease];
		st->env += (target - st->env) * (1.0f - expf(-(float)frames / (ms * 0.001f * st->sample_rate)));
		st->stage = env_idle;
	}
	else
		done = 0;
	for (unsigned n = 0; !follow  &&  n < blk->note_count; n++)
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

	float key = tg_pow2(p[kKeytrk] * tg_log2(st->note_ratio));
	float hz = p[kFreq] * key * tg_exp2(5.0f * p[kEnv] * st->env);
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

	// Drive: into the input (soft), and on the band state, where the
	// resonance lives
	float drive = p[kDrive];
	unsigned driven = (0.0f < drive);
	float in_gain = 1.0f + 3.0f * drive, in_norm = 1.0f / sqrtf(in_gain);
	float res_gain = 0.25f + 1.25f * drive, res_norm = 1.0f / res_gain;
	unsigned four = tg_choice(p[kPoles]);

	// Coefficients every 8 frames, state in locals
	tg_svf fl = st->f[0], fr = st->f[1], pl = st->pre[0], pr = st->pre[1];
	for (unsigned i0 = 0; i0 < frames; i0 += 8u)
	{
		unsigned n = (frames - i0 < 8u) ? frames - i0 : 8u;
		float half = 0.5f * (float)n;
		float k_mid = kk + dk * half;
		float g_mid = gg + dg * half;
		tg_svf_coef c = tg_svf_make(g_mid, k_mid);
		tg_svf_coef c0 = tg_svf_make(g_mid, 1.414f);
		float bp = w_bp * k_mid;
		float bp0 = w_bp * 1.414f;
		for (unsigned i = i0; i < i0 + n; i++)
		{
			float xl = blk->in_l[i], xr = blk->in_r[i];
			if (driven)
			{
				xl = tg_sat_soft(xl * in_gain) * in_norm;
				xr = tg_sat_soft(xr * in_gain) * in_norm;
			}
			if (four)
			{
				// The front stage morphs the same way, without resonance
				tg_svf_out o = tg_svf_tick(&pl, xl, &c0);
				xl = w_lp * o.lp + bp0 * o.bp + w_hp * o.hp;
				o = tg_svf_tick(&pr, xr, &c0);
				xr = w_lp * o.lp + bp0 * o.bp + w_hp * o.hp;
			}
			tg_svf_out o = tg_svf_tick(&fl, xl, &c);
			blk->out_l[i] = tg_safe(w_lp * o.lp + bp * o.bp + w_hp * o.hp);
			o = tg_svf_tick(&fr, xr, &c);
			blk->out_r[i] = tg_safe(w_lp * o.lp + bp * o.bp + w_hp * o.hp);
			if (driven)
			{
				fl.ic1 = tg_sat(fl.ic1 * res_gain) * res_norm;
				fr.ic1 = tg_sat(fr.ic1 * res_gain) * res_norm;
			}
		}
		gg += dg * (float)n;
		kk += dk * (float)n;
	}
	st->f[0] = fl; st->f[1] = fr; st->pre[0] = pl; st->pre[1] = pr;
	tg_svf_flush(&st->pre[0]);
	tg_svf_flush(&st->pre[1]);
	st->peak = fabsf(fl.ic1) + fabsf(fl.ic2) + fabsf(fr.ic1) + fabsf(fr.ic2) + fabsf(pl.ic2) + fabsf(pr.ic2);
	st->g = g;
	st->k = k;
	tg_svf_flush(&st->f[0]);
	tg_svf_flush(&st->f[1]);
}

const mp_fx_desc mp_morphfilter_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.morphfilter", "Morph Filter", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kFreq, kType,
	sizeof(morphfilter_state), 0,
	morphfilter_init, morphfilter_reset, morphfilter_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_morphfilter_desc);
