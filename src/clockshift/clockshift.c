//
//  clockshift.c
//  Clock Shift: a delay and micro-looper run by one clock. Turn the clock
//  down and everything gets longer, lower and grainier; freeze it into a
//  loop and play the loop backwards, at half speed or double.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The memory is a line of cells written at the clock's rate (each cell the
//  average of the samples since the last) and read by straight lines between
//  cells. Clock picks that rate in musical steps, from 48 kHz down to 2 kHz:
//  octaves, with fifths and fourths between. Halving it doubles every time
//  in the line, and whatever's already in the line drops an octave, like
//  slowing a tape. Glide sets how fast the clock gets to a new step, so the
//  change is a tape-like swoop rather than a jump.
//
//  Delay side: an echo Time along the line (a share of its length, so lower
//  clocks give longer echoes: 0.34 s of line at 48 kHz, 8 s at 2 kHz), fed
//  back through Tone and a soft clip.
//
//  Loop side: always listening. Loop On stops the writing and plays the
//  last Length of the line round and round (with a short crossfade at the
//  seam). Speed plays it forward, backward, at half or double speed. Change
//  the clock while it loops and the loop changes pitch with it.
//
//  Stereo cells, 16 bits, 64 KB.
//
//  1.3: Loop is a latching button. Runaway, held, takes the feedback all
//  the way up; let go and it decays at Fdbk.
//

#include "../tg_dsp.h"

#define kCells		16384u				// Stereo cells (one 32-bit word each)
#define kFade		128.0f				// The loop's seam crossfade, in cells

enum { kClock, kFeedback, kGlide, kTime, kLoop, kLength, kSpeed, kTone, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kRunaway, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "clock",  "Clock",  0.0f,   12.0f,    5.0f,    mp_unit_choice,  mp_curve_linear },	// 16k
	{ "fdbk",   "Fdbk",   0.0f,   1.0f,     0.45f,   mp_unit_percent, mp_curve_linear },
	{ "glide",  "Glide",  0.0f,   1.0f,     0.3f,    mp_unit_percent, mp_curve_linear },
	{ "time",   "Time",   0.02f,  1.0f,     0.35f,   mp_unit_percent, mp_curve_exp },
	TG_TOGGLE("loop", "Loop", 0.0f),
	{ "length", "Length", 0.02f,  1.0f,     0.25f,   mp_unit_percent, mp_curve_exp },
	{ "speed",  "Speed",  0.0f,   4.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "tone",   "Tone",   500.0f, 16000.0f, 6000.0f, mp_unit_hz,      mp_curve_exp },
	{ "mix",    "Mix",    0.0f,   1.0f,     0.4f,    mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(7),
	TG_BUTTON("runaway", "Runaway"),	// Held: feedback all the way, so it builds; let go and it decays
};

// The mod LFO's destinations (Dest 1, 2, ...)
static const unsigned char k_mod_to[] = { kClock, kGlide, kTime, kFeedback, kLength, kTone, kMix };
static const char* const k_mod_names[] = { "Off", "Clock", "Glide", "Time", "Fdbk", "Length", "Tone", "Mix" };
static const char* const k_clock_names[] =
	{ "48k", "36k", "32k", "24k", "18k", "16k", "12k", "9k", "8k", "6k", "4k", "3k", "2k" };
static const float k_clock_hz[] =
	{ 48000.0f, 36000.0f, 32000.0f, 24000.0f, 18000.0f, 16000.0f, 12000.0f, 9000.0f, 8000.0f, 6000.0f, 4000.0f, 3000.0f, 2000.0f };
static const char* const k_speed_names[] = { "Forward", "Reverse", "Half", "Double", "Half Rev" };
static const float k_speed[] = { 1.0f, -1.0f, 0.5f, 2.0f, -0.5f };
static const char* const* const k_choices[kParamCount] =
	{ k_clock_names, 0, 0, 0, 0, 0, k_speed_names, 0, 0, TG_MOD_CHOICES(k_mod_names), 0 };

typedef struct
{
	unsigned*	cells;
	float		sample_rate;
	float		w;				// The write head, in cells
	unsigned	filled;			// Cells written since reset (stops counting at kCells)
	float		acc_l, acc_r, acc_n;	// The samples since the last cell
	float		rate;			// The clock now, in cells per frame
	float		len;			// The echo's distance in cells, gliding
	unsigned	looping;		// 1 while Loop is on
	float		loop_end;		// The write head where the loop was caught
	float		lpos;			// The loop's play position, cells into it
	float		lp[2];			// Tone, in the loop
	float		e[2];			// The last echo (fed back)
	float		tail;
	tg_ramp		mix;
	unsigned	primed;
	unsigned	quiet, hold;
	tg_mod		mod;			// The mod LFO
} clockshift_state;


static void clockshift_reset(void* state)
{
	clockshift_state* st = (clockshift_state*)state;
	unsigned* cells = st->cells;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->cells = cells;
	st->sample_rate = sr;
	st->hold = hold;
}

static void clockshift_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Clock Shift 1.2.0");
	clockshift_state* st = (clockshift_state*)state;
	st->cells = (unsigned*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(8.0f, info->sample_rate);		// The longest line, at 2 kHz
	clockshift_reset(state);
}

static inline unsigned pack2(float l, float r)
{
	return (unsigned)(unsigned short)tg_to_short(l) | ((unsigned)(unsigned short)tg_to_short(r) << 16);
}

// Both channels pos cells along the line (0 <= pos < kCells), between two cells
static inline void tap(const unsigned* cells, float pos, float* l, float* r)
{
	unsigned i = (unsigned)pos;
	float f = pos - (float)i;
	unsigned a = cells[i & (kCells - 1u)], b = cells[(i + 1u) & (kCells - 1u)];
	float al = (float)(short)(a & 0xFFFFu), ar = (float)(short)(a >> 16);
	float bl = (float)(short)(b & 0xFFFFu), br = (float)(short)(b >> 16);
	*l = (al + (bl - al) * f) * (1.0f / 32767.0f);
	*r = (ar + (br - ar) * f) * (1.0f / 32767.0f);
}

static void clockshift_process(void* state, const mp_fx_block* blk)
{
	clockshift_state* st = (clockshift_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	float run_copy[kParamCount];
	if (tg_on(p[kRunaway]))
		p = tg_override(p, run_copy, kParamCount, kFeedback, 1.0f);
	unsigned frames = blk->frames;
	float sr = st->sample_rate;
	unsigned loop_on = blk->engaged  &&  tg_choice(p[kLoop]);

	// Asleep: no input, no loop, nothing left in the line
	if (!loop_on  &&  tg_idle(&st->quiet, st->hold, st->tail, blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->filled = 0;
		st->primed = 0;
		st->looping = 0;
		return;
	}

	// The clock: from a step's rate (in cells per frame) toward the next,
	// covering the gap in up to 2 s at Glide 100%
	unsigned ci = tg_choice(p[kClock]);
	if (12u < ci)
		ci = 12u;
	float target = k_clock_hz[ci] / sr;
	if (!st->primed)
		st->rate = target;
	float glide_s = 0.002f + 2.0f * p[kGlide] * p[kGlide];
	float k = 1.0f - expf(-(float)frames / (glide_s * sr));
	float rate0 = st->rate, rate1 = rate0 + (target - rate0) * k;
	float rate_step = (rate1 - rate0) / (float)frames;

	// The echo's distance along the line, gliding (in cells)
	float len = tg_clamp(p[kTime], 0.02f, 1.0f) * ((float)kCells - 8.0f);
	if (!st->primed)
		st->len = len;
	float len0 = st->len, len1 = len0 + (len - len0) * 0.2f;
	float len_step = (len1 - len0) / (float)frames;

	// The loop: caught when Loop goes on
	if (loop_on  &&  !st->looping)
	{
		st->loop_end = st->w;
		st->lpos = 0.0f;
	}
	st->looping = loop_on;
	float loop_len = tg_clamp(p[kLength], 0.02f, 1.0f) * ((float)kCells - 8.0f);
	if ((float)st->filled < loop_len + 2.0f)
		loop_len = fmaxf((float)st->filled - 2.0f, 0.0f);		// No more than it has heard
	unsigned si = tg_choice(p[kSpeed]);
	float speed = k_speed[(si <= 4u) ? si : 0u];
	float fade = fminf(kFade, 0.25f * loop_len);

	float fb = tg_clamp(p[kFeedback], 0.0f, 1.0f) * 1.05f;
	float in_gain = blk->engaged ? 1.0f : 0.0f;
	if (!blk->engaged  &&  0.85f < fb)
		fb = 0.85f;					// Ringing out as a Live FX: no input, and it ends
	float tone_c = tg_onepole_coef(p[kTone], sr);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	// Locals, so they stay in registers
	unsigned* const cells = st->cells;
	float w = st->w, rate = rate0, clen = len0;
	unsigned filled = st->filled;
	float acc_l = st->acc_l, acc_r = st->acc_r, acc_n = st->acc_n;
	float lp_l = st->lp[0], lp_r = st->lp[1], e_l = st->e[0], e_r = st->e[1];
	// Mix: the dry stays whole up to halfway and the echoes reach full by
	// halfway, like the other delays (each gain stepped across the block)
	float mix0 = st->mix.value, mix1 = mix0 + st->mix.step * (float)frames;
	float dg = tg_clamp(2.0f - 2.0f * mix0, 0.0f, 1.0f), wg = tg_clamp(2.0f * mix0, 0.0f, 1.0f);
	float dg_step = (tg_clamp(2.0f - 2.0f * mix1, 0.0f, 1.0f) - dg) / (float)frames;
	float wg_step = (tg_clamp(2.0f * mix1, 0.0f, 1.0f) - wg) / (float)frames;
	float tail = 0.0f;
	const float cells_f = (float)kCells;

	if (loop_on  &&  2.0f < loop_len)
	{
		// The loop: [loop_end - loop_len, loop_end), round and round
		float lpos = st->lpos, start = st->loop_end - loop_len;
		for (unsigned i = 0; i < frames; i++)
		{
			float in_l = blk->in_l[i], in_r = blk->in_r[i];
			lpos += rate * speed;
			while (loop_len <= lpos)
				lpos -= loop_len;
			while (lpos < 0.0f)
				lpos += loop_len;
			float pos = start + lpos;
			pos = (pos < 0.0f) ? pos + cells_f : pos;
			float yl, yr;
			tap(cells, pos, &yl, &yr);
			if (loop_len - fade < lpos)
			{
				// The seam: fade toward the same point a loop earlier
				float kf = (lpos - (loop_len - fade)) / fade;
				float pos2 = pos - loop_len;
				pos2 = (pos2 < 0.0f) ? pos2 + cells_f : pos2;
				float zl, zr;
				tap(cells, pos2, &zl, &zr);
				yl += (zl - yl) * kf;
				yr += (zr - yr) * kf;
			}
			lp_l += (yl - lp_l) * tone_c;
			lp_r += (yr - lp_r) * tone_c;
			blk->out_l[i] = in_l * dg + lp_l * wg;
			blk->out_r[i] = in_r * dg + lp_r * wg;
			dg += dg_step;
			wg += wg_step;
			rate += rate_step;
		}
		st->lpos = lpos;
		tail = 1.0f;
	}
	else
	{
		for (unsigned i = 0; i < frames; i++)
		{
			float in_l = blk->in_l[i], in_r = blk->in_r[i];

			// The echo, clen cells behind the write head
			float yl = 0.0f, yr = 0.0f;
			if (filled == kCells  ||  clen + 2.0f < (float)filled)
			{
				float r = w - clen;
				tap(cells, (r < 0.0f) ? r + cells_f : r, &yl, &yr);
			}
			lp_l += (yl - lp_l) * tone_c;
			lp_r += (yr - lp_r) * tone_c;
			e_l = lp_l;
			e_r = lp_r;

			// Write: the input and the echo fed back, averaged into the next cell
			acc_l += in_l * in_gain + tg_sat(e_l * fb);
			acc_r += in_r * in_gain + tg_sat(e_r * fb);
			acc_n += 1.0f;
			float w_next = w + rate;
			if ((unsigned)w_next != (unsigned)w)
			{
				float kn = 1.0f / acc_n;
				cells[(unsigned)w_next & (kCells - 1u)] = pack2(acc_l * kn, acc_r * kn);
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
	st->e[0] = e_l;
	st->e[1] = e_r;
	st->tail = tail;
	tg_ramp_end(&st->mix, p[kMix]);
}

static unsigned clockshift_tail(void* state)
{
	return 0.0002f < ((clockshift_state*)state)->tail;
}

const mp_fx_desc mp_clockshift_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.clockshift", "Clock Shift", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kClock, kFeedback,
	sizeof(clockshift_state), kCells * sizeof(unsigned),
	clockshift_init, clockshift_reset, clockshift_process, clockshift_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_DELAY_LOOP,
};

MP_FX_ENTRY(mp_clockshift_desc);
