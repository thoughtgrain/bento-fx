//
//  grainshift.c
//  Grain Shift: a granular pitch shifter with an LFO on the pitch,
//  feedback for climbing or falling cascades, and filters on the wet sound.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Two read heads move through a delay line at the new speed, half a grain
//  apart. Each one fades in and out over its grain (a Hann window), and the
//  two windows add up to one, so a head always jumps back while it's silent.
//  Window sets the grain length: short is tight and buzzy, long is smooth
//  and smeared. Feedback sends the shifted sound back in, so each pass
//  shifts again.
//
//  1.2: Spray starts each grain at a random extra delay (up to half a
//  Window), which smears the pitch into a cloud. Scale snaps the shift (Tune
//  plus Mod) to a Major, Minor or Pentatonic interval above or below, so the
//  Mod LFO steps through notes instead of sliding. Reverse plays each grain
//  backwards. Spread pans each grain somewhere random as it starts, so the
//  shifted sound scatters across the stereo field. The window is now a rotating pair (no sine per frame) and the
//  heads' delays a line worked out once a block. With no input and the ring
//  played out, it sleeps.
//
//  1.3: Reverse is a latching button. Scale's last choice, Key, snaps the
//  shift to the steps of the project's scale (counted from the original
//  pitch, like the others).
//

#include "../tg_dsp.h"

#define kLineFrames		16384u		// 341 ms: room for a 200 ms grain at up to two octaves up

// The heads read both channels of a frame with one 32-bit load and the
// M7's 16-bit multiply-accumulates (TG_MAC_L/R, in tg_dsp.h)
#define MAC_L	TG_MAC_L
#define MAC_R	TG_MAC_R

enum { kTune, kFeedback, kWindow, kSpray, kScale, kModDepth, kModSpeed, kSpread, kHPF, kLPF, kMix, kReverse, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "tune",  "Tune",  -24.0f, 24.0f,    7.0f,     mp_unit_int,     mp_curve_linear },	// Semitones
	{ "fdbk",  "Fdbk",  0.0f,   0.95f,    0.0f,     mp_unit_percent, mp_curve_linear },
	{ "win",   "Window", 10.0f, 200.0f,   60.0f,    mp_unit_ms,      mp_curve_exp },
	{ "spray", "Spray", 0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	{ "scale", "Scale", 0.0f,   4.0f,     0.0f,     mp_unit_choice,  mp_curve_linear },
	{ "dep",   "Mod",   0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },	// Up to +-1 semitone
	{ "spd",   "Speed", 0.05f,  10.0f,    0.5f,     mp_unit_hz,      mp_curve_exp },
	{ "spread", "Spread", 0.0f,  1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	{ "hpf",   "HPF",   20.0f,  4000.0f,  20.0f,    mp_unit_hz,      mp_curve_exp },
	{ "lpf",   "LPF",   200.0f, 20000.0f, 20000.0f, mp_unit_hz,      mp_curve_exp },
	{ "mix",   "Mix",   0.0f,   1.0f,     0.5f,     mp_unit_percent, mp_curve_linear },
	TG_TOGGLE("rev", "Reverse", 0.0f),
};


static const char* const k_scale_names[] = { "Chrom", "Major", "Minor", "Penta", "Key" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, k_scale_names, 0, 0, 0, 0, 0, 0, 0 };

// Scales as semitone sets (bit n: n semitones above the root, the original pitch)
static const unsigned k_scales[] = { 0xFFFu, 0xAB5u, 0x5ADu, 0x295u };

typedef struct
{
	short*		ring;			// Interleaved stereo, kLineFrames frames
	float		sample_rate;
	unsigned	pos, filled;
	float		grain;			// Grain phase, 0..1
	float		lfo;
	float		ratio;			// Smoothed playback speed
	float		hp[2], lp[2];
	float		fb[2];
	tg_ramp		mix;
	unsigned	primed;
	float		off1, off2;		// Spray: each head's extra delay for its current grain
	float		pan1, pan2;		// Spread: each head's pan for its current grain, -1..1
	unsigned	seed;
	unsigned	quiet, hold;
} grainshift_state;


static void grainshift_reset(void* state)
{
	grainshift_state* st = (grainshift_state*)state;
	short* ring = st->ring;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->ring = ring;
	st->sample_rate = sr;
	st->hold = hold;
	st->ratio = 1.0f;
	st->seed = 0x6A09E667u;
}

static void grainshift_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Grain Shift 1.2.0");
	grainshift_state* st = (grainshift_state*)state;
	st->ring = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(0.36f, info->sample_rate);	// The ring
	grainshift_reset(state);
}

// The nearest semitone in a scale (as a set of 12 bits), any octave
static float quantize(float semis, unsigned set)
{
	float best = 0.0f, err = 1e9f;
	float base = tg_floor(semis / 12.0f) * 12.0f;
	for (int o = -1; o <= 1; o++)
		for (unsigned n = 0; n < 12u; n++)
			if (set & (1u << n))
			{
				float c = base + 12.0f * (float)o + (float)n;
				float e = fabsf(c - semis);
				if (e < err)
				{
					err = e;
					best = c;
				}
			}
	return best;
}

static void grainshift_run(void* state, const mp_fx_block* blk)
{
	grainshift_state* st = (grainshift_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	// Asleep: no input, nothing still in the ring or the feedback
	if (tg_idle(&st->quiet, st->hold, fabsf(st->lp[0]) + fabsf(st->lp[1]), blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->mix.value = p[kMix];
		st->filled = 0;
		return;
	}

	float window = p[kWindow] * 0.001f * st->sample_rate;
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	float lp_coef = tg_onepole_coef(p[kLPF], st->sample_rate);
	float fbk = p[kFeedback];

	// Pitch for this block: Tune plus the LFO, snapped to the scale
	st->lfo = tg_wrap(st->lfo + (float)frames * p[kModSpeed] / st->sample_rate);
	float semis = (float)(int)(p[kTune] + (p[kTune] < 0.0f ? -0.5f : 0.5f)) + p[kModDepth] * tg_sin1(st->lfo);
	unsigned scale_choice = tg_choice(p[kScale]);
	if (4u <= scale_choice)
		semis = quantize(semis, tg_key_mask(blk->transport));		// Key: the project's scale
	else if (scale_choice)
		semis = quantize(semis, k_scales[scale_choice]);
	float ratio = tg_exp2(semis / 12.0f);
	if (!st->primed)
		st->ratio = ratio;
	float mix = st->primed ? st->mix.value : p[kMix];
	float mix_step = (p[kMix] - mix) / (float)frames;
	st->mix.value = p[kMix];
	st->primed = 1;

	// Playback speed v: the ratio, or its negative in Reverse. The delay
	// changes by 1 - v a frame, and a grain covers Window of that change, so
	// the grain moves |1 - v| / Window a frame. The heads' delays are a
	// straight line in the grain phase: growing (v < 1) or shrinking.
	unsigned reverse = tg_choice(p[kReverse]);
	float v0 = reverse ? -st->ratio : st->ratio, v1 = reverse ? -ratio : ratio;
	float inv_window = 1.0f / window;
	float dg = fabsf(1.0f - v0) * inv_window;
	float dg_step = (fabsf(1.0f - v1) * inv_window - dg) / (float)frames;
	unsigned down = (0.5f * (v0 + v1) <= 1.0f);
	float d_base = down ? 1.0f : 1.0f + window;
	float d_slope = down ? window : -window;
	float spray = p[kSpray] * window;
	unsigned spraying = (0.0f < spray);

	// The window: Hann, w1 = (1 - cos 2 pi g) / 2 for the first head and
	// 1 - w1 for the second. cos is a rotating pair, turned by the block's
	// mean grain step each frame and set exactly at the start of each block.
	float g = st->grain;
	float c = tg_sin1(tg_wrap(g + 0.25f)), sn = tg_sin1(g);
	float ang = TG_TWO_PI * (dg + 0.5f * dg_step * (float)frames);
	float cr = 1.0f - 0.5f * ang * ang, sr = ang * (1.0f - ang * ang * (1.0f / 6.0f));

	// Locals, so they stay in registers
	short* const ring = st->ring;
	unsigned pos = st->pos, filled = st->filled;
	float hp_l = st->hp[0], hp_r = st->hp[1], lp_l = st->lp[0], lp_r = st->lp[1];
	float fb_l = st->fb[0], fb_r = st->fb[1];
	float off1 = st->off1, off2 = st->off2;
	// Spread: each grain is panned somewhere random as it starts, up to all
	// the way out; the output's pan follows the two heads' windows
	float spread = p[kSpread];
	float pan1 = st->pan1, pan2 = st->pan2;
	const float scale = 1.0f / (32767.0f * 32767.0f);		// Q15 samples times Q15 weights
	unsigned checked = (filled < kLineFrames);

	// In segments between grain boundaries (the phase crossing 0.5 or 1):
	// inside one, the second head's offset is fixed and nothing wraps, so
	// the frame loop has no checks; at a boundary a head starts its grain
	// (silent then), maybe with a new spray
	float wet_l[256], wet_r[256];				// (Blocks over 256 frames run in parts: see grainshift_process)
	unsigned i = 0;
	while (i < frames)
	{
		float edge = (g < 0.5f) ? 0.5f : 1.0f;
		float h2_off = (g < 0.5f) ? 0.5f : -0.5f;
		// Frames to the boundary, from the mean step over the rest of the block
		unsigned n = frames - i;
		float mean_dg = dg + 0.5f * dg_step * (float)n;
		if (1e-9f < mean_dg)
		{
			float need = (edge - g) / mean_dg;
			if (need < (float)n)
				n = (unsigned)need + 1u;
		}
		// Spread's pan across this segment: it follows the heads' windows, so
		// work it out at both ends and ramp the left gain (the right is 2 - it)
		float w1a = 0.5f - 0.5f * c;
		float g_end = g + mean_dg * (float)n;
		float w1b = 0.5f - 0.5f * tg_sin1(tg_wrap(g_end + 0.25f));
		float gl0 = 1.0f - (pan2 + (pan1 - pan2) * w1a);
		float gl1 = 1.0f - (pan2 + (pan1 - pan2) * w1b);
		// The wet's gains carry Mix and the pan together, ramped over the segment
		float mix1 = mix + mix_step * (float)n;
		float wgl = mix * gl0, wgr = mix * (2.0f - gl0);
		float wgl_step = (mix1 * gl1 - wgl) / (float)n, wgr_step = (mix1 * (2.0f - gl1) - wgr) / (float)n;
		unsigned i_seg = i;
		for (unsigned end = i + n; i < end; i++)
		{
			float xl = blk->in_l[i], xr = blk->in_r[i];
			short* w = ring + 2u * (pos & (kLineFrames - 1u));
			// (tg_sat keeps it within +-1, so the 16-bit store needs no clamp)
			w[0] = (short)tg_round_int(32767.0f * tg_sat(xl + fbk * fb_l));
			w[1] = (short)tg_round_int(32767.0f * tg_sat(xr + fbk * fb_r));

			// The heads, the second half a grain behind
			float d1 = d_base + d_slope * g + off1;
			float d2 = d_base + d_slope * (g + h2_off) + off2;
			float w1 = 0.5f - 0.5f * c;
			float w2 = 1.0f - w1;

			unsigned i1 = (unsigned)d1, i2 = (unsigned)d2;
			float f1 = d1 - (float)i1, f2 = d2 - (float)i2;
			if (checked)			// Only in the first third of a second: silent where nothing's written yet
			{
				filled++;
				if (filled <= i1 + 1u) w1 = 0.0f;
				if (filled <= i2 + 1u) w2 = 0.0f;
				checked = (filled < kLineFrames);
			}
			const unsigned* frame = (const unsigned*)ring;
			unsigned a1 = frame[(pos - i1) & (kLineFrames - 1u)], b1 = frame[(pos - i1 - 1u) & (kLineFrames - 1u)];
			unsigned a2 = frame[(pos - i2) & (kLineFrames - 1u)], b2 = frame[(pos - i2 - 1u) & (kLineFrames - 1u)];
			// Weights in Q15 (the four sum to 1, so the sums can't overflow)
			w1 *= 32767.0f;
			w2 *= 32767.0f;
			int wa1 = (int)(w1 - w1 * f1), wb1 = (int)(w1 * f1);
			int wa2 = (int)(w2 - w2 * f2), wb2 = (int)(w2 * f2);
			int acc_l = MAC_L(MAC_L(MAC_L(MAC_L(0, a1, wa1), b1, wb1), a2, wa2), b2, wb2);
			int acc_r = MAC_R(MAC_R(MAC_R(MAC_R(0, a1, wa1), b1, wb1), a2, wa2), b2, wb2);
			float wl = (float)acc_l * scale, wr = (float)acc_r * scale;

			hp_l += (wl - hp_l) * hp_coef;
			hp_r += (wr - hp_r) * hp_coef;
			wl -= hp_l;
			wr -= hp_r;
			lp_l += (wl - lp_l) * lp_coef;
			lp_r += (wr - lp_r) * lp_coef;
			fb_l = lp_l;
			fb_r = lp_r;

			// No safety limiter needed: the heads' windows sum to 1 and the
			// filters only cut, so nothing here builds up past the input
			wet_l[i] = lp_l;						// Out in a pass of its own, below
			wet_r[i] = lp_r;

			// Advance the grain and turn the window's cos
			g += dg;
			dg += dg_step;
			float c2 = c * cr - sn * sr;
			sn = sn * cr + c * sr;
			c = c2;
			pos++;
		}
		// The segment out: dry plus the wet, with Mix and Spread's pan
		{
			float dry = 1.0f - mix;
			for (unsigned k = i_seg; k < i; k++)
			{
				blk->out_l[k] = blk->in_l[k] * dry + wet_l[k] * wgl;
				blk->out_r[k] = blk->in_r[k] * dry + wet_r[k] * wgr;
				dry -= mix_step;
				wgl += wgl_step;
				wgr += wgr_step;
			}
		}
		mix = mix1;
		if (edge <= g)
		{
			if (1.0f <= g)
			{
				g -= 1.0f;
				if (spraying)		// Head 1 starts a grain: a new spray
					off1 = spray * 0.5f * (tg_noise(&st->seed) + 1.0f);
				pan1 = spread * tg_noise(&st->seed);
			}
			else
			{
				if (spraying)		// Head 2 starts a grain
					off2 = spray * 0.5f * (tg_noise(&st->seed) + 1.0f);
				pan2 = spread * tg_noise(&st->seed);
			}
		}
	}
	if (!spraying)
		off1 = off2 = 0.0f;

	st->pos = pos;
	st->filled = filled;
	st->grain = g;
	st->ratio = ratio;
	st->off1 = off1;
	st->off2 = off2;
	st->pan1 = pan1;
	st->pan2 = pan2;
	st->hp[0] = tg_flush(hp_l);
	st->hp[1] = tg_flush(hp_r);
	st->lp[0] = tg_flush(lp_l);
	st->lp[1] = tg_flush(lp_r);
	st->fb[0] = tg_flush(fb_l);
	st->fb[1] = tg_flush(fb_r);
}

// Blocks of up to 256 frames at a time (the output pass keeps the wet in
// two arrays that size)
static void grainshift_process(void* state, const mp_fx_block* blk)
{
	if (blk->frames <= 256u)
	{
		grainshift_run(state, blk);
		return;
	}
	for (unsigned i0 = 0; i0 < blk->frames; i0 += 256u)
	{
		mp_fx_block part = *blk;
		part.in_l = blk->in_l + i0;
		part.in_r = blk->in_r + i0;
		part.out_l = blk->out_l + i0;
		part.out_r = blk->out_r + i0;
		part.frames = (blk->frames - i0 < 256u) ? blk->frames - i0 : 256u;
		part.note_count = 0;
		grainshift_run(state, &part);
	}
}

const mp_fx_desc mp_grainshift_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.grainshift", "Grain Shift", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kTune, kFeedback,
	sizeof(grainshift_state), 2u * kLineFrames * sizeof(short),
	grainshift_init, grainshift_reset, grainshift_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_grainshift_desc);
