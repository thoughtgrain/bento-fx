//
//  combtine.c
//  Comb Tine: a lo-fi stereo comb filter tuned to a pitch, with an LFO and
//  left/right detune. Plus rings like a string; Minus sounds hollow and an
//  octave lower.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  A feedback comb with a feed-forward tap on the same delay:
//      y = x + fb * d,   out = y + fb * d,   d = lowpass(y, 1/freq ago)
//  which is H = (1 + fb z^-N) / (1 - fb z^-N): the feedback makes the peaks
//  ring, and the feed-forward digs the notches between them, so the comb is
//  deep across the whole spectrum.
//
//  It's lo-fi on purpose, which also keeps it cheap:
//  - The comb runs at half the sample rate (24 kHz), on pairs of frames.
//  - Delays are whole samples at that rate, so high pitches tune in small
//    steps, like an old sampler's comb.
//  - Each comb sample is held for two output frames, which adds a little
//    grit up top.
//  - When the pitch moves, the delay slides one sample per tick toward its
//    new length rather than jumping, so sweeps bend instead of clicking.
//
//  The LFO bends the tuning by up to an octave; its period is in sequencer
//  steps. Phase "Off" runs it free; other values restart it on each note
//  (as a track insert). The loop has a soft saturator, so high feedback
//  stays loud but bounded.
//
//  1.2: Keytrk moves the tuning with the notes on the track (C4 plays Freq
//  as set; 100% follows the keyboard exactly). Low keeps everything below
//  it out of the comb and dry, so a kick keeps its weight while the top
//  rings. With no input and no ringing, it sleeps.
//
//  1.3: Bits is back (it went when plugins were capped at 16 controls): the
//  comb's line is stored at fewer bits, for grit in the ringing. In Key, a
//  button, tunes the comb to the nearest note in the project's key, after
//  Keytrk, Env and the LFO, so it can move and still land on the scale.
//

#include "../tg_dsp.h"

#define kLineTicks		4096u		// 170 ms at 24 kHz: down to 20 Hz an octave below

enum { kFreq, kFeedback, kDetune, kLPF, kLow, kEnv, kKeytrk, kSign, kBits, kSpeed, kDepth, kShape, kMix, kPhase, kInKey, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "freq",   "Freq",   20.0f,  4000.0f,  220.0f,   mp_unit_hz,      mp_curve_exp },
	{ "fdbk",   "Fdbk",   0.0f,   0.99f,    0.85f,    mp_unit_percent, mp_curve_linear },
	{ "detune", "Detune", 0.0f,   1.0f,     0.1f,     mp_unit_percent, mp_curve_linear },	// Up to a semitone apart
	{ "lpf",    "LPF",    200.0f, 20000.0f, 20000.0f, mp_unit_hz,      mp_curve_exp },	// 20 kHz = open
	{ "low",    "Low",    20.0f,  1000.0f,  20.0f,    mp_unit_hz,      mp_curve_exp },	// 20 Hz = everything goes through the comb
	{ "env",    "Env",    -1.0f,  1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },	// The input's level moves it
	{ "key",    "Keytrk", 0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	{ "sign",   "Sign",   0.0f,   1.0f,     0.0f,     mp_unit_choice,  mp_curve_linear },
	{ "bits",   "Bits",   4.0f,   16.0f,    16.0f,    mp_unit_none,    mp_curve_linear },	// The line's bits: 16 = clean
	{ "speed",  "Speed",  0.125f, 64.0f,    8.0f,     mp_unit_none,    mp_curve_exp },	// Steps per cycle
	{ "depth",  "Depth",  0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	{ "shape",  "Shape",  0.0f,   5.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "mix",    "Mix",    0.0f,   1.0f,     1.0f,     mp_unit_percent, mp_curve_linear },
	{ "phase",  "Phase",  0.0f,   4.0f,     0.0f,     mp_unit_choice,  mp_curve_linear },
	TG_TOGGLE("inkey", "In Key", 0.0f),			// Tune to the nearest note in the project's key
};


static const char* const k_sign_names[] = { "Plus", "Minus" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, k_sign_names, 0, 0, 0, k_tg_lfo_names, 0, k_tg_phase_names, 0 };

typedef struct
{
	short*		ring;			// Interleaved stereo, kLineTicks ticks at 24 kHz
	float		sample_rate;
	unsigned	pos, filled;	// In ticks
	unsigned	len[2];			// Each channel's delay, ticks (slides toward its target)
	unsigned	odd;			// The second frame of a pair is next
	float		pend_l, pend_r;	// The first frame of a pair
	float		wet_l, wet_r;	// The comb's latest output, held for two frames
	float		lp[2];			// Feedback low-pass
	float		phase;
	float		mix;
	unsigned	primed;
	float		note_ratio;		// The last note's pitch, relative to C4
	float		low[2];			// Low's split: the dry lows (one pole)
	float		low2[2];		// A second pole off the comb's input
	float		lowo[2];		// And one off its output
	float		tail_peak;
	unsigned	quiet, hold;
	float		envf;			// Env's follower
	float		held;			// The LFO's S&H value
	unsigned	seed;
} combtine_state;


static void combtine_reset(void* state)
{
	combtine_state* st = (combtine_state*)state;
	short* ring = st->ring;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->ring = ring;
	st->sample_rate = sr;
	st->hold = hold;
	st->note_ratio = 1.0f;
}

static void combtine_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Comb Tine 1.2.0");
	combtine_state* st = (combtine_state*)state;
	st->ring = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(0.2f, info->sample_rate);	// The longest delay
	combtine_reset(state);
}

static void combtine_process(void* state, const mp_fx_block* blk)
{
	combtine_state* st = (combtine_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;
	float tick_rate = 0.5f * st->sample_rate;

	// Asleep: no input and no ringing, for longer than the longest delay
	if (tg_idle(&st->quiet, st->hold, st->tail_peak, blk))
	{
		float g = 1.0f - p[kMix];				// The comb's output is silence
		for (unsigned i = 0; i < frames; i++)
		{
			blk->out_l[i] = blk->in_l[i] * g;
			blk->out_r[i] = blk->in_r[i] * g;
		}
		st->mix = p[kMix];
		st->filled = 0;
		st->wet_l = st->wet_r = 0.0f;
		return;
	}

	int note = tg_last_note(blk);
	if (0 <= note)
		st->note_ratio = tg_note_ratio((unsigned)note);
	float key = tg_pow2(p[kKeytrk] * tg_log2(st->note_ratio));	// note_ratio ^ Keytrk

	float start = tg_start_phase(p[kPhase]);
	if (0.0f <= start  &&  tg_note_on(blk))
		st->phase = start;
	float next = st->phase + (float)frames / (p[kSpeed] * tg_step_frames(blk->transport, st->sample_rate));
	if (1.0f <= next)
		st->held = tg_noise(&st->seed);
	st->phase = tg_wrap(next);
	unsigned shape = tg_choice(p[kShape]);
	if (TG_LFO_SH < shape)
		shape = TG_LFO_SH;
	float lfo = tg_lfo(st->phase, shape, st->held);
	// Env: the input's level moves the tuning, up to an octave either way
	float env_oct = (p[kEnv] != 0.0f) ? p[kEnv] * tg_env_run(&st->envf, tg_block_peak(blk), frames, st->sample_rate) : 0.0f;

	float fb = ((tg_choice(p[kSign]) == 1u) ? -1.0f : 1.0f) * p[kFeedback];
	unsigned open = (19900.0f <= p[kLPF]);		// LPF at the top: no filtering at all
	float lp_coef = tg_onepole_coef(fminf(p[kLPF], 0.45f * tick_rate), tick_rate);

	// Each channel's delay: the tuned pitch's period, in whole ticks
	unsigned target[2];
	float center = p[kFreq] * key * tg_exp2(p[kDepth] * lfo + env_oct);
	if (tg_on(p[kInKey]))
		center = tg_key_snap_hz(blk->transport, center);
	for (unsigned c = 0; c < 2; c++)
	{
		float det = (c ? 0.5f : -0.5f) * p[kDetune] / 12.0f;
		float hz = center * tg_exp2(det);
		target[c] = (unsigned)tg_clamp(tick_rate / hz + 0.5f, 2.0f, (float)(kLineTicks - 2u));
	}
	if (!st->primed)
	{
		st->len[0] = target[0];
		st->len[1] = target[1];
	}

	// Keep the overall level about where it was: (1 + g z^-N) / (1 - g z^-N)
	// gains (1 + 3 g^2) / (1 - g^2) in power, averaged over all frequencies
	// (above 90% the saturator caps the ringing, so the gain stops falling
	// there), and +2.6 dB for the top octave the half-rate comb leaves out
	float g2 = fb * fb;
	float out_gain = 1.35f * fmaxf(sqrtf((1.0f - g2) / (1.0f + 3.0f * g2)), 0.25f);

	// Low: a one-pole split at 24 kHz; below it stays dry
	unsigned split = (20.5f < p[kLow]);
	float low_coef = tg_onepole_coef(p[kLow], tick_rate);
	float low_l = st->low[0], low_r = st->low[1];
	float low2_l = st->low2[0], low2_r = st->low2[1], lowo_l = st->lowo[0], lowo_r = st->lowo[1];

	// Bits: the line's step, 2^-(bits - 1)
	unsigned crush = (p[kBits] < 15.95f);
	float q_up = tg_pow2(p[kBits] - 1.0f), q_down = 1.0f / q_up;
	float peak = 0.0f;

	float mix = st->primed ? st->mix : p[kMix];
	float mix_step = (p[kMix] - mix) / (float)frames;
	st->mix = p[kMix];
	st->primed = 1;

	// Locals, so they stay in registers
	short* const ring = st->ring;
	unsigned pos = st->pos, filled = st->filled, odd = st->odd;
	unsigned nl = st->len[0], nr = st->len[1];
	float pend_l = st->pend_l, pend_r = st->pend_r;
	float wet_l = st->wet_l, wet_r = st->wet_r;
	float lp_l = st->lp[0], lp_r = st->lp[1];
	const float scale = 1.0f / 32767.0f;

	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i], in_r = blk->in_r[i];

		if (!odd)
		{
			pend_l = in_l;
			pend_r = in_r;
			odd = 1;
		}
		else
		{
			// One comb tick for the pair, at 24 kHz
			float xl = 0.5f * (pend_l + in_l), xr = 0.5f * (pend_r + in_r);
			float dry_l = 0.0f, dry_r = 0.0f;
			if (split)
			{
				// The comb's own peak at the bottom would swamp a gentle
				// split, so it gets three high-pass poles (two in, one out)
				// while the dry lows come from one
				low_l += (xl - low_l) * low_coef;
				low_r += (xr - low_r) * low_coef;
				dry_l = low_l;
				dry_r = low_r;
				xl -= low_l;
				xr -= low_r;
				low2_l += (xl - low2_l) * low_coef;
				low2_r += (xr - low2_r) * low_coef;
				xl -= low2_l;
				xr -= low2_r;
			}
			nl += (nl < target[0]) - (target[0] < nl);		// Slide toward the target, a tick at a time
			nr += (nr < target[1]) - (target[1] < nr);
			float bl = (nl < filled) ? (float)ring[2u * ((pos - nl) & (kLineTicks - 1u))] * scale : 0.0f;
			float br = (nr < filled) ? (float)ring[2u * ((pos - nr) & (kLineTicks - 1u)) + 1u] * scale : 0.0f;
			if (!open)
			{
				lp_l += (bl - lp_l) * lp_coef;
				lp_r += (br - lp_r) * lp_coef;
				bl = lp_l;
				br = lp_r;
			}

			// Feedback into the line; the same delayed sample, fed forward, digs the notches
			float yl = tg_sat(xl + fb * bl), yr = tg_sat(xr + fb * br);
			if (crush)
			{
				yl = (float)tg_round_int(yl * q_up) * q_down;
				yr = (float)tg_round_int(yr * q_up) * q_down;
			}
			short* w = ring + 2u * (pos & (kLineTicks - 1u));
			w[0] = tg_to_short(yl);
			w[1] = tg_to_short(yr);
			float cl = (yl + fb * bl) * out_gain, cr = (yr + fb * br) * out_gain;
			if (split)
			{
				lowo_l += (cl - lowo_l) * low_coef;
				lowo_r += (cr - lowo_r) * low_coef;
				cl -= lowo_l;
				cr -= lowo_r;
			}
			peak = fmaxf(peak, fmaxf(fabsf(cl), fabsf(cr)));
			wet_l = cl + dry_l;
			wet_r = cr + dry_r;
			pos++;
			filled += (filled < kLineTicks);
			odd = 0;
		}

		// The comb's output is held across both frames of a pair
		blk->out_l[i] = tg_safe(in_l + (wet_l - in_l) * mix);
		blk->out_r[i] = tg_safe(in_r + (wet_r - in_r) * mix);
		mix += mix_step;
	}

	st->pos = pos;
	st->filled = filled;
	st->odd = odd;
	st->len[0] = nl;
	st->len[1] = nr;
	st->pend_l = pend_l;
	st->pend_r = pend_r;
	st->wet_l = wet_l;
	st->wet_r = wet_r;
	st->lp[0] = tg_flush(lp_l);
	st->lp[1] = tg_flush(lp_r);
	st->low[0] = tg_flush(low_l);
	st->low[1] = tg_flush(low_r);
	st->low2[0] = tg_flush(low2_l);
	st->low2[1] = tg_flush(low2_r);
	st->lowo[0] = tg_flush(lowo_l);
	st->lowo[1] = tg_flush(lowo_r);
	st->tail_peak = peak;
}

const mp_fx_desc mp_combtine_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.combtine", "Comb Tine", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kFreq, kFeedback,
	sizeof(combtine_state), 2u * kLineTicks * sizeof(short),
	combtine_init, combtine_reset, combtine_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_combtine_desc);
