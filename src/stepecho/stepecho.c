//
//  stepecho.c
//  Step Echo: a delay whose clock steps through a short sequence of
//  intervals, so the repeats come back at new pitches: echoes as melodies.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  This works the way a bucket-brigade delay does when you change its clock.
//  The line is a fixed number of cells; a write head and a read head move
//  through it together at the clock's rate. Anything recorded at one clock
//  and played back at another comes out shifted by the ratio between them:
//  raise the clock a fifth and what's in the line plays a fifth up (and the
//  delay gets shorter by the same ratio, as on the real thing). With
//  feedback, each repeat that crosses a step picks up that step's change, so
//  a sequence of 0, +7, +12 turns one note into a rising arpeggio.
//
//  The sequence: Steps picks how many of Int A, B and C it cycles through
//  (1 holds A), and Rate how long each step lasts, in time with the song.
//  Glide slides the clock from one step to the next (0 jumps; at 100% it
//  takes the whole step). Time is the delay at A = 0, as a note value.
//
//  The cells run at half the sample rate (24 kHz at 0 semitones, down to
//  12 kHz an octave below), written as the average of the samples between
//  them and read by straight lines between cells: a bucket-brigade's
//  softness. Tone darkens the repeats further; a soft clip in the loop keeps
//  high Fdbk musical. 64 KB holds 0.68 s at A = 0: longer settings halve.
//
//  1.3: Runaway, a button, takes the feedback all the way up while it's
//  held, so the melody builds; let go and it decays at Fdbk.
//

#include "../tg_dsp.h"

#define kCells		16384u				// Stereo cells (one 32-bit word each): 64 KB
#define kBaseRate	0.5f				// Cells per frame at 0 semitones (24 kHz)

enum { kFeedback, kIntB, kTime, kIntA, kIntC, kSteps, kRate, kGlide, kTone, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kRunaway, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "fdbk",  "Fdbk",   0.0f,   1.0f,     0.55f,   mp_unit_percent, mp_curve_linear },
	{ "intb",  "Int B",  -12.0f, 12.0f,    7.0f,    mp_unit_int,     mp_curve_linear },
	{ "time",  "Time",   0.0f,   12.0f,    6.0f,    mp_unit_choice,  mp_curve_linear },	// 1/8
	{ "inta",  "Int A",  -12.0f, 12.0f,    0.0f,    mp_unit_int,     mp_curve_linear },	// Semitones
	{ "intc",  "Int C",  -12.0f, 12.0f,    12.0f,   mp_unit_int,     mp_curve_linear },
	{ "steps", "Steps",  0.0f,   2.0f,     1.0f,    mp_unit_choice,  mp_curve_linear },	// 1, 2 or 3
	{ "rate",  "Rate",   0.0f,   12.0f,    9.0f,    mp_unit_choice,  mp_curve_linear },	// 1/4
	{ "glide", "Glide",  0.0f,   1.0f,     0.1f,    mp_unit_percent, mp_curve_linear },
	{ "tone",  "Tone",   800.0f, 12000.0f, 5000.0f, mp_unit_hz,      mp_curve_exp },
	{ "mix",   "Mix",    0.0f,   1.0f,     0.3f,    mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(8),
	TG_BUTTON("runaway", "Runaway"),	// Held: feedback all the way, so it builds; let go and it decays
};

// The mod LFO's destinations (Dest 1, 2, ...)
static const unsigned char k_mod_to[] = { kFeedback, kIntA, kIntB, kIntC, kGlide, kTone, kMix, kSteps };
static const char* const k_mod_names[] = { "Off", "Fdbk", "Int A", "Int B", "Int C", "Glide", "Tone", "Mix", "Steps" };
static const char* const k_steps_names[] = { "1", "2", "3" };
static const char* const* const k_choices[kParamCount] = { 0, 0, k_tg_div_names, 0, 0, k_steps_names, k_tg_div_names, 0, 0, 0, TG_MOD_CHOICES(k_mod_names), 0 };

typedef struct
{
	unsigned*	cells;
	float		sample_rate;
	float		w;				// The write head, in cells (0 .. kCells)
	unsigned	filled;			// Cells written since reset (stops counting at kCells)
	float		acc_l, acc_r;	// The samples since the last cell, summed
	float		acc_n;			// ... and how many
	float		rate;			// The clock now (cells per frame)
	float		len;			// The line's length in cells (Time), gliding
	float		lp[2];			// Tone, in the loop
	float		prev[2];		// Last frame's echo (fed back)
	float		to_step;		// Frames to the next step
	unsigned	step;			// Which interval the sequence is on
	float		tail;			// The echoes' level (for sleeping)
	tg_ramp		mix;
	unsigned	primed;
	unsigned	quiet, hold;
	tg_mod		mod;			// The mod LFO
} stepecho_state;


static void stepecho_reset(void* state)
{
	stepecho_state* st = (stepecho_state*)state;
	unsigned* cells = st->cells;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->cells = cells;
	st->sample_rate = sr;
	st->hold = hold;
	st->rate = kBaseRate;
}

static void stepecho_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Step Echo 1.2.0");
	stepecho_state* st = (stepecho_state*)state;
	st->cells = (unsigned*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(1.4f, info->sample_rate);		// The longest line, an octave down
	stepecho_reset(state);
}

static inline unsigned pack2(float l, float r)
{
	return (unsigned)(unsigned short)tg_to_short(l) | ((unsigned)(unsigned short)tg_to_short(r) << 16);
}

static void stepecho_process(void* state, const mp_fx_block* blk)
{
	stepecho_state* st = (stepecho_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	float run_copy[kParamCount];
	if (tg_on(p[kRunaway]))
		p = tg_override(p, run_copy, kParamCount, kFeedback, 1.0f);
	unsigned frames = blk->frames;
	float sr = st->sample_rate;
	float step_frames = tg_step_frames(blk->transport, sr);

	// Time: the line's length in cells, as a note value at 0 semitones
	unsigned div = tg_choice(p[kTime]);
	if (TG_DIV_COUNT <= div)
		div = TG_DIV_COUNT - 1u;
	float len = kBaseRate * tg_fit_time(k_tg_div_steps[div], step_frames, ((float)kCells - 8.0f) / kBaseRate);

	// Asleep: no input and nothing left in the line
	if (tg_idle(&st->quiet, st->hold, st->tail, blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->filled = 0;
		st->primed = 0;
		return;
	}
	if (!st->primed)
		st->len = len;

	// The sequence: a new step every Rate
	unsigned rdiv = tg_choice(p[kRate]);
	if (TG_DIV_COUNT <= rdiv)
		rdiv = TG_DIV_COUNT - 1u;
	float step_len = k_tg_div_steps[rdiv] * step_frames;
	unsigned steps = tg_choice(p[kSteps]) + 1u;
	if (3u < steps)
		steps = 3u;
	if (blk->transport->playing)
	{
		// Playing: the step comes from the song position, so the sequence
		// lands in the same place in the bar every time through
		unsigned step_ticks = (unsigned)(k_tg_div_steps[rdiv] * (float)(MP_TICKS_PER_BEAT / 4u));
		if (step_ticks < 1u)
			step_ticks = 1u;
		st->step = (unsigned)(mp_ticks_mod(blk->transport->song_ticks, step_ticks * steps) / step_ticks);
		st->to_step = step_len;
	}
	else
	{
		// Stopped: it runs on at the same rate
		if (!st->primed)
		{
			st->step = 0;
			st->to_step = step_len;
		}
		st->to_step -= (float)frames;
		if (st->to_step <= 0.0f)
		{
			st->to_step += step_len;
			if (st->to_step <= 0.0f)
				st->to_step = step_len;
			st->step++;
		}
	}
	if (steps <= st->step)
		st->step = 0;
	const unsigned k_int[3] = { kIntA, kIntB, kIntC };
	float semis = (float)(int)floorf(p[k_int[st->step]] + 0.5f);		// Whole semitones
	float target = kBaseRate * tg_pow2(semis * (1.0f / 12.0f));
	// Glide: the clock covers the gap in Glide x the step (0: within a block)
	float glide_frames = fmaxf(p[kGlide] * step_len, (float)frames);
	float rate_k = tg_clamp((float)frames / glide_frames, 0.0f, 1.0f);
	float rate0 = st->rate;
	float rate1 = rate0 + (target - rate0) * rate_k;
	float rate_step = (rate1 - rate0) / (float)frames;
	float len0 = st->len, len1 = len0 + (len - len0) * 0.25f;		// Time glides over a few blocks
	float len_step = (len1 - len0) / (float)frames;

	float fb = tg_clamp(p[kFeedback], 0.0f, 1.0f) * 1.05f;			// (Just past 1 at 100%: the clip holds it)
	// Ringing out as a Live FX: no new input, and the feedback capped so it ends
	float in_gain = blk->engaged ? 1.0f : 0.0f;
	if (!blk->engaged  &&  0.85f < fb)
		fb = 0.85f;
	float tone_c = tg_onepole_coef(p[kTone], sr);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	// Locals, so they stay in registers
	unsigned* const cells = st->cells;
	float w = st->w, rate = rate0, clen = len0;
	unsigned filled = st->filled;
	float acc_l = st->acc_l, acc_r = st->acc_r, acc_n = st->acc_n;
	float lp_l = st->lp[0], lp_r = st->lp[1];
	float e_l = st->prev[0], e_r = st->prev[1];
	// Mix: the dry stays whole up to halfway and the echoes reach full by
	// halfway, like the other delays (each gain stepped across the block)
	float mix0 = st->mix.value, mix1 = mix0 + st->mix.step * (float)frames;
	float dg = tg_clamp(2.0f - 2.0f * mix0, 0.0f, 1.0f), wg = tg_clamp(2.0f * mix0, 0.0f, 1.0f);
	float dg_step = (tg_clamp(2.0f - 2.0f * mix1, 0.0f, 1.0f) - dg) / (float)frames;
	float wg_step = (tg_clamp(2.0f * mix1, 0.0f, 1.0f) - wg) / (float)frames;
	float tail = 0.0f;
	const float s16 = 1.0f / 32767.0f;
	const float cells_f = (float)kCells;

	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i], in_r = blk->in_r[i];
		unsigned valid = (filled == kCells)  ||  (clen + 2.0f < (float)filled);

		// Read: clen cells behind the write head, between two cells
		float r = w - clen;
		if (r < 0.0f)
			r += cells_f;
		unsigned ri = (unsigned)r;
		float f = r - (float)ri;
		float yl = 0.0f, yr = 0.0f;
		if (valid)
		{
			unsigned a = cells[ri & (kCells - 1u)], b = cells[(ri + 1u) & (kCells - 1u)];
			float al = (float)(short)(a & 0xFFFFu), ar = (float)(short)(a >> 16);
			float bl = (float)(short)(b & 0xFFFFu), br = (float)(short)(b >> 16);
			yl = (al + (bl - al) * f) * s16;
			yr = (ar + (br - ar) * f) * s16;
		}
		// The loop's tone and a soft clip
		lp_l += (yl - lp_l) * tone_c;
		lp_r += (yr - lp_r) * tone_c;
		e_l = lp_l;
		e_r = lp_r;

		// Write: in plus the echo fed back, averaged into the next cell
		acc_l += in_l * in_gain + tg_sat(e_l * fb);
		acc_r += in_r * in_gain + tg_sat(e_r * fb);
		acc_n += 1.0f;
		float w_next = w + rate;
		if ((unsigned)w_next != (unsigned)w)
		{
			float k = 1.0f / acc_n;
			cells[(unsigned)w_next & (kCells - 1u)] = pack2(acc_l * k, acc_r * k);
			acc_l = acc_r = acc_n = 0.0f;
			if (filled < kCells)
				filled++;
		}
		w = (cells_f <= w_next) ? w_next - cells_f : w_next;
		rate += rate_step;
		clen += len_step;

		blk->out_l[i] = in_l * dg + e_l * wg;
		blk->out_r[i] = in_r * dg + e_r * wg;
		dg += dg_step;
		wg += wg_step;
		tail = fmaxf(tail, fabsf(e_l) + fabsf(e_r));
	}

	st->w = w;
	st->filled = filled;
	st->acc_l = acc_l;
	st->acc_r = acc_r;
	st->acc_n = acc_n;
	st->rate = rate1;
	st->len = len1;
	st->lp[0] = tg_flush(lp_l);
	st->lp[1] = tg_flush(lp_r);
	st->prev[0] = e_l;
	st->prev[1] = e_r;
	st->tail = tail;
	tg_ramp_end(&st->mix, p[kMix]);
}

static unsigned stepecho_tail(void* state)
{
	return 0.0002f < ((stepecho_state*)state)->tail;
}

const mp_fx_desc mp_stepecho_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.stepecho", "Step Echo", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kFeedback, kIntB,
	sizeof(stepecho_state), kCells * sizeof(unsigned),
	stepecho_init, stepecho_reset, stepecho_process, stepecho_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_DELAY_LOOP,
};

MP_FX_ENTRY(mp_stepecho_desc);
