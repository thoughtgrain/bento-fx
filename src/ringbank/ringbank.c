//
//  ringbank.c
//  Ring Bank: a resonant filterbank. Seven bandpass filters side by side,
//  each with its own level, that ring as you raise the resonance and sing
//  on their own at the top of it.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The bands sit about 1.1 octaves apart, 60 Hz to 6 kHz:
//      60, 130, 280, 600, 1.3k, 2.8k, 6k
//  Each is a two-pole bandpass with its peak held at 0 dB (the classic
//  "constant peak" biquad), so raising the resonance makes the bands
//  narrower and longer-ringing, not louder. Its level is folded into its
//  input coefficient, so a band costs three multiplies a tick. A
//  level of 50% is 0 dB; 100% boosts by 12 dB; 0 takes the band out.
//
//  Reso (X) does two things. It narrows every band (Q from 1 to 32), and,
//  over its top half, feeds the bank's output back into its input through a
//  soft clip. From about 80% the loop gain passes 1, so the loudest band
//  keeps ringing after the sound stops, and with nothing coming in, it
//  sings. The clip holds that at a steady level (about -6 to -13 dBFS,
//  whatever the Contour) instead of running away. (As a
//  Live FX, when you let go, the feedback is held below that point, so the
//  ring dies away.)
//
//  Contour lays a shape over the levels, and Sweep (Y) moves it along the
//  bank, so the bank plays like a multimode filter:
//      Manual: just the levels. Sweep slides the shape you set up or down
//          the bank (by up to three bands either way; 50% leaves it).
//      Low, High: everything below (or above) Sweep, with about a band and
//          a half of slope.
//      Band: a peak at Sweep, about two bands wide. Notch: a dip there.
//  A filterbank sweeps in steps you can hear (the bands don't move, the
//  levels do), which is the sound of the hardware ones.
//
//  One limit: the feedback comes back a tick (1/24000 s) late, which is a
//  quarter of a cycle at 6 kHz. That pulls the loop off the top band's
//  center, so the 6k band rings with Reso but won't sing on its own. Solving the loop without the delay would cost more CPU
//  than there's room for.
//
//  The mod LFO has one more Wave here: Env, an envelope follower on the
//  input. Loud input moves the Dest up (down with negative Amt), by the
//  whole range at 100%. Rate sets how fast it falls back (1 Hz is about a
//  second); it rises in a few milliseconds.
//
//  CPU: the bands run at half the sample rate (24 kHz). The input goes
//  through a small half-band filter first (so what's above 12 kHz doesn't
//  fold down into the 6k band) and the output is interpolated back up.
//
//  1.3: In Key, a latching button, moves each band to the nearest note in
//  the project's key (the labels stay as they are), so the bank rings in
//  tune with the song.
//

#include "../tg_dsp.h"

enum
{
	kB1, kB2, kB3, kB4, kB5, kB6, kB7,
	kReso, kContour, kSweep, kMix,
	kMDest, kMDepth, kMRate, kMSync, kMShape, kInKey, kParamCount
};

#define kBands	7u
#define BAND(key, label)	{ key, label, 0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear }

static const mp_param_desc k_params[kParamCount] =
{
	BAND("b60", "60"), BAND("b130", "130"), BAND("b280", "280"), BAND("b600", "600"),
	BAND("b1k3", "1.3k"), BAND("b2k8", "2.8k"), BAND("b6k", "6k"),
	{ "reso",    "Reso",     0.0f,  1.0f,  0.5f, mp_unit_percent, mp_curve_linear },
	{ "contour", "Contour",  0.0f,  4.0f,  0.0f, mp_unit_choice,  mp_curve_linear },
	{ "sweep",   "Sweep",    0.0f,  1.0f,  0.5f, mp_unit_percent, mp_curve_linear },
	{ "mix",     "Mix",      0.0f,  1.0f,  1.0f, mp_unit_percent, mp_curve_linear },
	// The mod LFO, as TG_MOD_PARAMS but with a seventh shape (Env)
	{ "mdest",  "LFO Dest",  0.0f,  10.0f, 0.0f, mp_unit_choice,  mp_curve_linear },
	{ "mdepth", "LFO Amt", -1.0f, 1.0f,  0.0f, mp_unit_percent, mp_curve_linear },
	{ "mrate",  "LFO Rate",  0.02f, 10.0f, 1.0f, mp_unit_hz,      mp_curve_exp },
	{ "msync",  "LFO Sync",  0.0f,  (float)(TG_SYNC_COUNT - 1), 0.0f, mp_unit_choice, mp_curve_linear },
	{ "mshape", "LFO Wave", 0.0f,  6.0f,  0.0f, mp_unit_choice,  mp_curve_linear },
	TG_TOGGLE("inkey", "In Key", 0.0f),	// Tune each band to the nearest note in the project's key
};

static const float k_band_hz[kBands] = { 60.0f, 130.0f, 280.0f, 600.0f, 1300.0f, 2800.0f, 6000.0f };

enum { kManual, kLow, kBand, kHigh, kNotch };
static const char* const k_contour_names[] = { "Manual", "Low", "Band", "High", "Notch" };
#define kShapeEnv	6u
static const char* const k_shape_names[] = { "Sine", "Tri", "Saw", "Ramp", "Square", "S&H", "Env" };

// The mod LFO's destinations (Dest 1, 2, ...)
static const unsigned char k_mod_to[] = { kSweep, kReso, kMix, kB1, kB2, kB3, kB4, kB5, kB6, kB7 };
static const char* const k_mod_names[] = { "Off", "Sweep", "Reso", "Mix", "60", "130", "280", "600", "1.3k", "2.8k", "6k" };

static const char* const* const k_choices[kParamCount] =
{
	0, 0, 0, 0, 0, 0, 0,
	0, k_contour_names, 0, 0,
	k_mod_names, 0, 0, k_tg_sync_names, k_shape_names, 0 };

// The makeup (dB) per Contour, measured on pink noise (equal energy in
// every octave, so no band is favored) with Sweep in the middle: Manual
// and Notch land within 2 dB of the dry level, and Band (which passes about two bands of
// seven) within 2 dB. They still get quieter toward the ends of Sweep, as a
// filter does when it closes
static const float k_contour_db[5] = { 0.0f, 2.0f, 7.0f, 3.0f, 2.0f };

typedef struct
{
	float		sample_rate;
	tg_mod		mod;
	float		env;				// The Env shape's follower
	float		y1[2][kBands], y2[2][kBands];	// The bands' last two outputs, per side
	float		x1[2], x2[2];		// The last two inputs to the bank, per side
	float		cw[kBands], sw[kBands];	// cos and sin of each band's center
	unsigned	tuned;				// The tuning cw and sw are set for: 0 as labeled, else In Key's key (+1)
	float		half[2];			// The half-band filter's last input, per side
	float		acc[2];				// The first frame of a pair, waiting for the second
	float		fb[2];				// The bank's last output, for the feedback
	float		prev[2], cur[2];	// The last two outputs, for the interpolation
	unsigned	ph;					// 1 when a pair is half in
	float		tail;
	unsigned	quiet;
} ringbank_state;


// Each band's center: as labeled, or moved to the nearest note in the key
static void tune_bands(ringbank_state* st, unsigned tuned, const mp_transport* tr)
{
	for (unsigned b = 0; b < kBands; b++)
	{
		float hz = tuned ? tg_key_snap_hz(tr, k_band_hz[b]) : k_band_hz[b];
		float w = 2.0f * TG_PI * hz / (0.5f * st->sample_rate);
		st->cw[b] = cosf(w);
		st->sw[b] = sinf(w);
	}
	st->tuned = tuned;
}

static void ringbank_reset(void* state)
{
	ringbank_state* st = (ringbank_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	tune_bands(st, 0, 0);
}

static void ringbank_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Ring Bank 1.2.0");
	((ringbank_state*)state)->sample_rate = info->sample_rate;
	ringbank_reset(state);
}

// Moves control t by v the way the mod LFO does (v of 1 = half the range;
// in octaves on exponential controls)
static void mod_move(const mp_param_desc* d, float* x, float v)
{
	if (d->curve == mp_curve_exp  &&  0.0f < d->min)
		*x *= tg_pow2(0.5f * v * tg_log2(d->max / d->min));
	else
		*x += 0.5f * v * (d->max - d->min);
	*x = tg_clamp(*x, d->min, d->max);
}

// The weight Contour gives band i, with Sweep at band position pos (0..6)
static float contour_weight(unsigned contour, float i, float pos)
{
	float d = i - pos;
	switch (contour)
	{
	case kLow:		return tg_clamp(0.5f - d * (1.0f / 1.5f), 0.0f, 1.0f);
	case kHigh:		return tg_clamp(0.5f + d * (1.0f / 1.5f), 0.0f, 1.0f);
	case kBand:		return tg_clamp(1.0f - fabsf(d) * (1.0f / 1.2f), 0.0f, 1.0f);
	case kNotch:	return tg_clamp(fabsf(d) * (1.0f / 1.2f), 0.0f, 1.0f);
	default:		return 1.0f;
	}
}

static void ringbank_process(void* state, const mp_fx_block* blk)
{
	ringbank_state* st = (ringbank_state*)state;
	unsigned frames = blk->frames;
	float sr = st->sample_rate;

	// The envelope follower (for the Env shape), on the input: only when
	// Env is the shape (it reads the whole block)
	const float* bp = blk->params;
	unsigned env_on = (tg_choice(bp[kMShape]) == kShapeEnv);
	if (env_on)
	{
		float peak = 0.0f;
		for (unsigned i = 0; i < frames; i++)
			peak = fmaxf(peak, fabsf(blk->in_l[i]) + fabsf(blk->in_r[i]));
		peak *= 0.5f;
		float fall_s = 1.0f / tg_clamp(bp[kMRate], 0.02f, 10.0f);
		float k_up = 1.0f - expf(-(float)frames / (0.004f * sr));
		float k_down = 1.0f - expf(-(float)frames / (fall_s * sr));
		st->env += (peak - st->env) * ((st->env < peak) ? k_up : k_down);
		st->env = tg_flush(st->env);
	}
	else
		st->env = 0.0f;

	// Asleep: no input and nothing ringing
	if (tg_idle(&st->quiet, tg_hold_blocks(1.0f, sr), st->tail + st->env, blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		return;
	}

	// In Key: retune when it's turned on or off, or the key changes
	const mp_transport* tr = blk->transport;
	unsigned tuned = tg_on(bp[kInKey]) ? 1u + (tr->key_root % 12u) + 12u * tg_key_mask(tr) : 0u;
	if (tuned != st->tuned)
		tune_bands(st, tuned, tr);

	// The mod LFO (Env is this effect's own; the rest are the shared one's)
	float mod_copy[kParamCount];
	const float* p;
	unsigned dest = tg_choice(bp[kMDest]);
	if (env_on)
	{
		p = bp;
		if (dest  &&  dest <= sizeof(k_mod_to)  &&  bp[kMDepth] != 0.0f)
		{
			// Env: -48 dB and below is 0, full scale is 1
			float e = tg_clamp((6.0206f * tg_log2(fmaxf(st->env, 1e-6f)) + 48.0f) * (1.0f / 48.0f), 0.0f, 1.0f);
			for (unsigned i = 0; i < kParamCount; i++)
				mod_copy[i] = bp[i];
			unsigned t = k_mod_to[dest - 1u];
			mod_move(&k_params[t], &mod_copy[t], 2.0f * bp[kMDepth] * e);
			p = mod_copy;
		}
	}
	else
		p = tg_mod_run(&st->mod, blk, sr, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);

	// Reso: Q 1..32, and the feedback over its top half (past 1 near the
	// top: it sings). Ringing out as a Live FX, the feedback stays under 1
	float reso = tg_clamp(p[kReso], 0.0f, 1.0f);
	float k = tg_pow2(-5.0f * reso);					// 1/Q
	float fb = 1.8f * tg_clamp((reso - 0.5f) * 2.0f, 0.0f, 1.0f);
	float in_gain = 1.0f;
	if (!blk->engaged)
	{
		in_gain = 0.0f;
		fb = fminf(fb, 0.7f);
	}

	// The bands' levels, under the Contour swept by Sweep
	unsigned contour = tg_choice(p[kContour]);
	if (kNotch < contour)
		contour = kNotch;
	float pos = tg_clamp(p[kSweep], 0.0f, 1.0f) * (float)(kBands - 1u);
	// Makeup, on the output (not in the loop, where it would add to the
	// feedback): per Contour, and for the narrower bands (they pass less, by
	// the square root of Q) up to halfway, where the feedback takes over
	float makeup = tg_db(k_contour_db[contour]) * tg_pow2(2.5f * fminf(reso, 0.5f));
	float target[kBands], a1[kBands], a2[kBands];
	for (unsigned b = 0; b < kBands; b++)
	{
		float lvl;
		if (contour != kManual)
			lvl = p[kB1 + b];
		else
		{
			// Slide the levels: band b plays the level set at b - shift
			float src = tg_clamp((float)b - (pos - 3.0f), 0.0f, (float)(kBands - 1u));
			unsigned i = (unsigned)src;
			if (kBands - 2u < i)
				i = kBands - 2u;
			float f = src - (float)i;
			lvl = p[kB1 + i] + (p[kB1 + i + 1u] - p[kB1 + i]) * f;
		}
		lvl = 2.0f * tg_clamp(lvl, 0.0f, 1.0f);
		lvl *= lvl;
		// (The Contour weighs the gain, not the level, so a Sweep that sits
		// between two bands still has enough of them to sing)
		if (contour != kManual)
			lvl *= contour_weight(contour, (float)b, pos);

		// The bandpass: y = b0 (x - x2) + a1 y1 - a2 y2, with its peak at 0 dB
		// (alpha = sin w / 2Q; everything over 1 + alpha). The level goes into b0
		float alpha = 0.5f * k * st->sw[b];
		float n = 1.0f / (1.0f + alpha);
		target[b] = lvl * alpha * n;
		a1[b] = 2.0f * st->cw[b] * n;
		a2[b] = (1.0f - alpha) * n;
	}

	// (The levels step once a block: each scales a band's input, and the
	// resonance smooths the step)
	// The feedback's clip, scaled by the makeup so that singing comes out
	// at about the same level whatever the Contour
	float fb_in = 3.0f * makeup, fb_out = fb / fb_in;
	float mix = tg_clamp(p[kMix], 0.0f, 1.0f);
	float x1l = st->x1[0], x1r = st->x1[1], x2l = st->x2[0], x2r = st->x2[1];
	float half_l = st->half[0], half_r = st->half[1];
	float acc_l = st->acc[0], acc_r = st->acc[1];
	float fb_l = st->fb[0], fb_r = st->fb[1];
	float prev_l = st->prev[0], prev_r = st->prev[1], cur_l = st->cur[0], cur_r = st->cur[1];
	float* y1l = st->y1[0];
	float* y1r = st->y1[1];
	float* y2l = st->y2[0];
	float* y2r = st->y2[1];
	float tail = 0.0f;
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;

	// One tick of the bank: the pair (acc, x) in, a new output (cur) out
#define TICK(xl, xr) \
	{ \
		float xl_ = (xl) * in_gain, xr_ = (xr) * in_gain; \
		/* The half-band filter (1/4, 1/2, 1/4) down to 24 kHz, and the */ \
		/* feedback: the last output, soft-clipped, back in */ \
		float ul = 0.25f * (half_l + xl_) + 0.5f * acc_l + fb_out * tg_sat(fb_in * fb_l); \
		float ur = 0.25f * (half_r + xr_) + 0.5f * acc_r + fb_out * tg_sat(fb_in * fb_r); \
		half_l = xl_; \
		half_r = xr_; \
		float dl = ul - x2l, dr = ur - x2r; \
		x2l = x1l; x2r = x1r; x1l = ul; x1r = ur; \
		float yl = 0.0f, yr = 0.0f; \
		for (unsigned b = 0; b < kBands; b++) \
		{ \
			float vl = target[b] * dl + a1[b] * y1l[b] - a2[b] * y2l[b]; \
			float vr = target[b] * dr + a1[b] * y1r[b] - a2[b] * y2r[b]; \
			y2l[b] = y1l[b]; y2r[b] = y1r[b]; \
			y1l[b] = vl; y1r[b] = vr; \
			yl += vl; yr += vr; \
		} \
		fb_l = yl; fb_r = yr; \
		prev_l = cur_l; prev_r = cur_r; cur_l = yl; cur_r = yr; \
		tail = fmaxf(tail, fabsf(yl) + fabsf(yr)); \
	}
#define OUT(i, dl_, dr_, wl, wr) \
	{ \
		out_l[i] = tg_clamp((dl_) + ((wl) * makeup - (dl_)) * mix, -1.5f, 1.5f); \
		out_r[i] = tg_clamp((dr_) + ((wr) * makeup - (dr_)) * mix, -1.5f, 1.5f); \
	}

	// The output runs a tick behind: the first frame of a pair plays halfway
	// between the last two outputs, the second the older of them. (Inputs
	// are read before outputs are written: the buffers can be the same.)
	unsigned i = 0;
	if (st->ph  &&  0u < frames)
	{
		float al = in_l[0], ar = in_r[0];
		TICK(al, ar)
		OUT(0, al, ar, prev_l, prev_r)
		i = 1;
	}
	for (; i + 1u < frames; i += 2u)
	{
		float al = in_l[i], ar = in_r[i], bl = in_l[i + 1u], br = in_r[i + 1u];
		OUT(i, al, ar, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r))
		acc_l = al * in_gain;
		acc_r = ar * in_gain;
		TICK(bl, br)
		OUT(i + 1u, bl, br, prev_l, prev_r)
	}
	unsigned ph = 0;
	if (i < frames)
	{
		float al = in_l[i], ar = in_r[i];
		OUT(i, al, ar, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r))
		acc_l = al * in_gain;
		acc_r = ar * in_gain;
		ph = 1;
	}
#undef TICK
#undef OUT

	for (unsigned b = 0; b < kBands; b++)
	{
		for (unsigned c = 0; c < 2u; c++)
		{
			st->y1[c][b] = tg_flush(st->y1[c][b]);
			st->y2[c][b] = tg_flush(st->y2[c][b]);
		}
	}
	st->x1[0] = x1l;
	st->x1[1] = x1r;
	st->x2[0] = x2l;
	st->x2[1] = x2r;
	st->half[0] = half_l;
	st->half[1] = half_r;
	st->acc[0] = acc_l;
	st->acc[1] = acc_r;
	st->fb[0] = tg_flush(fb_l);
	st->fb[1] = tg_flush(fb_r);
	st->prev[0] = prev_l;
	st->prev[1] = prev_r;
	st->cur[0] = cur_l;
	st->cur[1] = cur_r;
	st->ph = ph;
	st->tail = tail;
}

static unsigned ringbank_tail(void* state)
{
	return 0.0002f < ((ringbank_state*)state)->tail;
}

const mp_fx_desc mp_ringbank_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.ringbank", "Ring Bank", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kReso, kSweep,
	sizeof(ringbank_state), 0,
	ringbank_init, ringbank_reset, ringbank_process, ringbank_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_ringbank_desc);
