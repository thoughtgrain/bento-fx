//
//  combtine.c
//  Comb Tine: a stereo comb filter tuned to a pitch, with an LFO and
//  left/right detune. Plus feedback rings like a string; Minus sounds
//  hollow and an octave lower.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  A feedback comb with a feed-forward tap on the same delay:
//      y = x + fb * d,   out = y + fb * d,   d = lowpass(y, 1/freq ago)
//  which is H = (1 + fb z^-N) / (1 - fb z^-N): the feedback makes the peaks
//  ring, and the feed-forward digs the notches between them, so the comb
//  is deep across the whole spectrum. The fractional part of the delay is
//  an allpass, which keeps every harmonic at full strength (a linear
//  interpolation would dull the top a little more on every pass). The LFO
//  bends the tuning by up to an octave; its period is in sequencer steps.
//  Phase "Off" runs it free; other values restart it on each note (as a
//  track insert). The loop has a soft saturator, so high feedback stays
//  loud but bounded.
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
	{ "fdbk",   "Fdbk",   0.0f,   0.99f,    0.85f,    mp_unit_percent, mp_curve_linear },
	{ "lpf",    "LPF",    200.0f, 20000.0f, 20000.0f, mp_unit_hz,      mp_curve_exp },	// 20 kHz = open
	{ "mix",    "Mix",    0.0f,   1.0f,     1.0f,     mp_unit_percent, mp_curve_linear },
};

static const char* const k_sign_names[] = { "Plus", "Minus" };
static const char* const* const k_choices[kParamCount] = { 0, 0, k_tg_phase_names, 0, 0, k_sign_names, 0, 0, 0 };

typedef struct
{
	short*		ring;			// Interleaved stereo, kLineFrames frames
	float		sample_rate;
	unsigned	pos, filled;
	float		phase;
	float		delay[2];		// Smoothed delay, frames
	float		lp[2];			// Feedback low-pass
	float		ap[2];			// Allpass interpolator outputs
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
	st->ap[0] = st->ap[1] = 0.0f;
	st->mix.value = st->mix.step = 0.0f;
	st->primed = 0;
}

static void combtine_init(void* state, const mp_init_info* info)
{
	combtine_state* st = (combtine_state*)state;
	st->ring = (short*)info->buffer;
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
	float mix = st->primed ? st->mix.value : p[kMix];
	float mix_step = (p[kMix] - mix) / (float)frames;
	st->mix.value = p[kMix];
	st->primed = 1;
	float glide = 1.0f - expf(-1.0f / (0.005f * st->sample_rate));		// 5 ms
	// Keep the overall level about where it was: (1 + g z^-N) / (1 - g z^-N)
	// gains (1 + 3 g^2) / (1 - g^2) in power, averaged over all frequencies
	// (above 90% the saturator caps the ringing, so the gain stops falling there)
	float g2 = fb * fb;
	float out_gain = fmaxf(sqrtf((1.0f - g2) / (1.0f + 3.0f * g2)), 0.25f);

	// The allpass's coefficient, worked out exactly for each channel's tuned
	// pitch (a simple (1 - frac) / (1 + frac) runs flat near 4 kHz). Used
	// whenever the gliding delay sits on the target's whole-frame part.
	unsigned it[2];
	float a_exact[2];
	for (unsigned c = 0; c < 2; c++)
	{
		it[c] = (unsigned)(target[c] - 0.5f);
		float tau = target[c] - (float)it[c];					// 0.5 .. 1.5
		float w = TG_TWO_PI / target[c];						// The tuned pitch, radians per frame
		a_exact[c] = sinf(0.5f * w * (1.0f - tau)) / sinf(0.5f * w * (1.0f + tau));
	}
	unsigned open = (19900.0f <= p[kLPF]);		// LPF at the top: no filtering at all

	// Locals, so they stay in registers
	short* const ring = st->ring;
	unsigned pos = st->pos, filled = st->filled;
	float dl = st->delay[0], dr = st->delay[1];
	float lp_l = st->lp[0], lp_r = st->lp[1];
	float ap_l = st->ap[0], ap_r = st->ap[1];
	float tl = target[0], tr = target[1];
	const float scale = 1.0f / 32767.0f;

	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i], in_r = blk->in_r[i];
		dl += (tl - dl) * glide;
		dr += (tr - dr) * glide;

		// Each channel's sample one period back: a whole number of frames,
		// then the rest (0.5 .. 1.5 frames) through a first-order allpass,
		// which delays without dulling: y = a (x0 - y_prev) + x1
		unsigned il = (unsigned)(dl - 0.5f), ir = (unsigned)(dr - 0.5f);
		float fl = dl - (float)il, fr = dr - (float)ir;
		float al = (il == it[0]) ? a_exact[0] : (1.0f - fl) / (1.0f + fl);
		float ar = (ir == it[1]) ? a_exact[1] : (1.0f - fr) / (1.0f + fr);
		const short* x0l = ring + 2u * ((pos - il) & (kLineFrames - 1u));
		const short* x1l = ring + 2u * ((pos - il - 1u) & (kLineFrames - 1u));
		const short* x0r = ring + 2u * ((pos - ir) & (kLineFrames - 1u));
		const short* x1r = ring + 2u * ((pos - ir - 1u) & (kLineFrames - 1u));
		float s0l = (float)x0l[0] * scale, s1l = (float)x1l[0] * scale;
		float s0r = (float)x0r[1] * scale, s1r = (float)x1r[1] * scale;
		if (filled < kLineFrames)
		{
			if (filled <= il + 1u) s0l = s1l = 0.0f;
			if (filled <= ir + 1u) s0r = s1r = 0.0f;
			filled++;
		}
		ap_l = al * (s0l - ap_l) + s1l;
		ap_r = ar * (s0r - ap_r) + s1r;

		float back_l = ap_l, back_r = ap_r;
		if (!open)
		{
			lp_l += (ap_l - lp_l) * lp_coef;
			lp_r += (ap_r - lp_r) * lp_coef;
			back_l = lp_l;
			back_r = lp_r;
		}

		// Feedback into the line; the same delayed sample, fed forward, deepens the notches
		float yl = tg_sat(in_l + fb * back_l);
		float yr = tg_sat(in_r + fb * back_r);
		short* w = ring + 2u * (pos & (kLineFrames - 1u));
		w[0] = tg_to_short(yl);
		w[1] = tg_to_short(yr);
		float wl = (yl + fb * back_l) * out_gain;
		float wr = (yr + fb * back_r) * out_gain;

		blk->out_l[i] = tg_safe(in_l + (wl - in_l) * mix);
		blk->out_r[i] = tg_safe(in_r + (wr - in_r) * mix);
		mix += mix_step;
		pos++;
	}

	st->ap[0] = tg_flush(ap_l);
	st->ap[1] = tg_flush(ap_r);
	st->pos = pos;
	st->filled = filled;
	st->delay[0] = dl;
	st->delay[1] = dr;
	st->lp[0] = tg_flush(lp_l);
	st->lp[1] = tg_flush(lp_r);
}

const mp_fx_desc mp_combtine_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.combtine", "Comb Tine", MP_VERSION(1, 1, 1),
	kParamCount, k_params,
	kFreq, kFeedback,
	sizeof(combtine_state), 2u * kLineFrames * sizeof(short),
	combtine_init, combtine_reset, combtine_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_combtine_desc);
