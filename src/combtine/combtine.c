//
//  combtine.c
//  Comb Tine: a stereo comb filter tuned to a pitch, with an LFO and
//  left/right detune. Plus feedback rings like a string; Minus sounds
//  hollow and an octave lower.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  y = x + fb * lowpass(y delayed by 1/freq). The LFO bends the tuning by up
//  to an octave; its period is in sequencer steps. Phase "Off" runs it free;
//  other values restart it on each note (as a track insert). The comb output
//  goes through a soft saturator, so high feedback stays loud but bounded.
//

#include "../tg_dsp.h"

#define kLineFrames		8192u		// 170 ms: down to 20 Hz an octave below

enum { kSpeed, kDepth, kPhase, kDetune, kFreq, kSign, kFeedback, kLPF, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "speed",  "Speed",  0.125f, 64.0f,    8.0f,    mp_unit_none,    mp_curve_exp },	// Steps per cycle
	{ "depth",  "Depth",  0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
	{ "phase",  "Phase",  0.0f,   4.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "detune", "Detune", 0.0f,   1.0f,     0.1f,    mp_unit_percent, mp_curve_linear },	// Up to a semitone apart
	{ "freq",   "Freq",   20.0f,  4000.0f,  220.0f,  mp_unit_hz,      mp_curve_exp },
	{ "sign",   "Sign",   0.0f,   1.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "fdbk",   "Fdbk",   0.0f,   0.99f,    0.8f,    mp_unit_percent, mp_curve_linear },
	{ "lpf",    "LPF",    200.0f, 20000.0f, 8000.0f, mp_unit_hz,      mp_curve_exp },
	{ "mix",    "Mix",    0.0f,   1.0f,     0.5f,    mp_unit_percent, mp_curve_linear },
};

static const char* const k_sign_names[] = { "Plus", "Minus" };
static const char* const* const k_choices[kParamCount] = { 0, 0, k_tg_phase_names, 0, 0, k_sign_names, 0, 0, 0 };

typedef struct
{
	tg_line		line[2];
	float		sample_rate;
	unsigned	pos, filled;
	float		phase;
	float		delay[2];		// Smoothed delay, frames
	float		lp[2];			// Feedback low-pass
	tg_ramp		mix;
	unsigned	primed;
} combtine_state;


static void combtine_reset(void* state)
{
	combtine_state* st = (combtine_state*)state;
	st->pos = 0;
	st->filled = 0;
	st->phase = 0.0f;
	st->delay[0] = st->delay[1] = 0.0f;
	st->lp[0] = st->lp[1] = 0.0f;
	st->mix.value = st->mix.step = 0.0f;
	st->primed = 0;
}

static void combtine_init(void* state, const mp_init_info* info)
{
	combtine_state* st = (combtine_state*)state;
	short* at = (short*)info->buffer;
	at = tg_line_init(&st->line[0], at, kLineFrames);
	tg_line_init(&st->line[1], at, kLineFrames);
	st->sample_rate = info->sample_rate;
	combtine_reset(state);
}

static void combtine_process(void* state, const mp_fx_block* blk)
{
	combtine_state* st = (combtine_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	float start = tg_start_phase(p[kPhase]);
	if (0.0f <= start  &&  tg_note_on(blk))
		st->phase = start;
	st->phase = tg_wrap(st->phase + (float)frames / (p[kSpeed] * tg_step_frames(blk->transport, st->sample_rate)));
	float lfo = tg_sin1(st->phase);

	float sign = (tg_choice(p[kSign]) == 1u) ? -1.0f : 1.0f;
	float fb = sign * p[kFeedback];
	float lp_coef = tg_onepole_coef(p[kLPF], st->sample_rate);

	// Target delays: the period of the tuned pitch, bent by the LFO and detune
	float target[2];
	for (unsigned c = 0; c < 2; c++)
	{
		float det = (c ? 0.5f : -0.5f) * p[kDetune] / 12.0f;
		float hz = p[kFreq] * tg_exp2(p[kDepth] * lfo + det);
		target[c] = tg_clamp(st->sample_rate / hz, 2.0f, (float)(kLineFrames - 4u));
	}
	if (!st->primed)
	{
		st->delay[0] = target[0];
		st->delay[1] = target[1];
	}
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;
	float glide = 1.0f - expf(-1.0f / (0.005f * st->sample_rate));		// 5 ms

	for (unsigned i = 0; i < frames; i++)
	{
		float in[2] = { blk->in_l[i], blk->in_r[i] };
		float out[2];
		float mix = tg_ramp_next(&st->mix);
		for (unsigned c = 0; c < 2; c++)
		{
			st->delay[c] += (target[c] - st->delay[c]) * glide;
			float back = tg_line_read(&st->line[c], st->pos, st->delay[c], st->filled);
			back = tg_lp1(&st->lp[c], back, lp_coef);
			float y = tg_sat(in[c] + fb * back);
			tg_line_write(&st->line[c], st->pos, y);
			out[c] = in[c] + (y * (1.0f - 0.5f * p[kFeedback]) - in[c]) * mix;
		}
		blk->out_l[i] = tg_safe(out[0]);
		blk->out_r[i] = tg_safe(out[1]);
		st->pos++;
		if (st->filled < kLineFrames)
			st->filled++;
	}
	tg_ramp_end(&st->mix, p[kMix]);
	st->lp[0] = tg_flush(st->lp[0]);
	st->lp[1] = tg_flush(st->lp[1]);
}

const mp_fx_desc mp_combtine_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.combtine", "Comb Tine", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kFreq, kFeedback,
	sizeof(combtine_state), 2u * kLineFrames * sizeof(short),
	combtine_init, combtine_reset, combtine_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_combtine_desc);
