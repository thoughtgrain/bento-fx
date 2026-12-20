//
//  ironverb.c
//  Iron Verb: a bright, dense character reverb in the spirit of early
//  digital plates, with wide-ranging controls that go from tight metal
//  boxes to long, shimmering washes.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Structure: pre-delay -> four input diffusers (Diffuse sets how much they
//  smear the attack) -> a "figure eight" tank: two branches, each an allpass,
//  a delay, damping (Bright) and a low cut, another allpass and a delay,
//  each branch feeding the other. Feedback sets how much goes round again;
//  Size scales every tank length. Output taps come from several points in
//  both branches, which is what makes it dense and wide. It runs at 12 kHz,
//  a quarter of the sample rate, in 16-bit lines, to fit an insert's 64 KB
//  and keep the work down. Air puts back the top the low rate leaves out: it
//  takes the wet signal's upper band (above 3 kHz), bends it to make
//  harmonics up to 18 kHz, and adds them in. As a Live FX it rings out after
//  release, with feedback capped so it always fades.
//
//  1.2: the two allpasses where each branch starts are read at slowly
//  moving fractional delays (Mod), which keeps long tails from ringing.
//  Freeze holds the tank (full feedback, no damping or low cut, no new
//  input) while engaged. The tank sleeps when the input and the tail are
//  below -80 dB.
//
//  1.3: Freeze is a latching button, and Wet, a button, takes the mix all
//  wet while it's held, for a wash out of a part.
//
//  Speed: every ring sits in the buffer at a fixed offset; lengths and taps
//  are worked out once a block; the tank ticks once every four frames; the
//  output steps toward each tick's value by a fixed amount per frame.
//

#include "../tg_dsp.h"

#define kPreSize	2048u		// 170 ms at 12 kHz
#define kModMax		8.0f		// Mod depth at 100%, ticks (0.67 ms)

enum { kSize, kMix, kFeedback, kBright, kPre, kDiffuse, kLowCut, kAir, kMod, kGate, kDuck, kWidth, kFreeze, kWet, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "size",  "Size",    0.3f,  1.0f,    0.8f,   mp_unit_percent, mp_curve_linear },
	{ "mix",   "Mix",     0.0f,  1.0f,    0.4f,   mp_unit_percent, mp_curve_linear },
	{ "fdbk",  "Fdbk",    0.0f,  0.98f,   0.7f,   mp_unit_percent, mp_curve_linear },
	{ "brit",  "Bright",  0.0f,  1.0f,    0.6f,   mp_unit_percent, mp_curve_linear },
	{ "pre",   "Pre",     0.0f,  150.0f,  10.0f,  mp_unit_ms,      mp_curve_linear },
	{ "diff",  "Diffuse", 0.0f,  1.0f,    0.7f,   mp_unit_percent, mp_curve_linear },
	{ "lowc",  "Low Cut", 20.0f, 1000.0f, 100.0f, mp_unit_hz,      mp_curve_exp },
	{ "air",   "Air",     0.0f,  1.0f,    0.3f,   mp_unit_percent, mp_curve_linear },
	{ "mod",   "Mod",     0.0f,  1.0f,    0.3f,   mp_unit_percent, mp_curve_linear },
	{ "gate",  "Gate",    0.0f,  1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },	// 0 = off
	{ "duck",  "Duck",    0.0f,  1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "width", "Width",   0.0f,  1.0f,    1.0f,   mp_unit_percent, mp_curve_linear },
	TG_TOGGLE("freeze", "Freeze", 0.0f),
	TG_BUTTON("wet", "Wet"),			// Held: all wet, the dry out (a wash)
};


static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

// Tank pieces at 12 kHz and full Size, their rings, and where the rings sit
enum { ap_a1, dl_a1, ap_a2, dl_a2, ap_b1, dl_b1, ap_b2, dl_b2, kTank };
static const unsigned k_len[kTank] = { 269, 1789, 727, 1499, 367, 1699, 1021, 1277 };
#define M_AP1	511u
#define M_DL	2047u
#define M_AP2	2047u
#define O_AP_A1	0u
#define O_DL_A1	512u
#define O_AP_A2	2560u
#define O_DL_A2	4608u
#define O_AP_B1	6656u
#define O_DL_B1	7168u
#define O_AP_B2	9216u
#define O_DL_B2	11264u
#define O_DIFF0	13312u			// Input diffusers: 59, 43, 149 and 113 ticks
#define O_DIFF1	13376u
#define O_DIFF2	13440u
#define O_DIFF3	13696u
#define O_PRE	13824u
#define kBufShorts	(O_PRE + kPreSize)

typedef struct
{
	short*		buf;			// Every ring, at the offsets above
	float		sample_rate, core_rate;
	unsigned	pos, filled, phase;
	float		pending;
	float		damp[2], lowc[2];
	float		cross[2];		// Each branch's output, fed into the other
	float		cur_l, cur_r;	// The tank's latest output
	float		dw_l, dw_r;		// Per-frame steps toward it
	float		w_l, w_r;		// The output now
	float		md[2];			// The modulated allpasses' delays now, ticks
	float		lfo;
	float		in_lp;
	float		air_hp;			// Air's band, above 3 kHz
	float		air_norm;		// 1 / the band's average size last block
	float		tail_peak;
	unsigned	quiet, hold;
	float		mix;
	float		wet_mk;			// The full-wet makeup (dB) last block ended on
	tg_duck		duck;
	float		in_peak;		// Last block's input peak (L + R), for Gate and Duck
	float		gate_left;		// Gate: frames until it closes
	float		gate_g;			// Its gain now, 0..1
	unsigned	primed;
} ironverb_state;

// Per-block settings for the tank
typedef struct
{
	unsigned	len[kTank];
	unsigned	tap[6];			// Output taps
	unsigned	pre;
	float		fb, dg, dg2, damp, lowc;
	float		md_step[2];
} core_set;


static void ironverb_reset(void* state)
{
	ironverb_state* st = (ironverb_state*)state;
	short* buf = st->buf;
	float sr = st->sample_rate, cr = st->core_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->buf = buf;
	st->sample_rate = sr;
	st->core_rate = cr;
	st->hold = hold;
	st->md[0] = (float)k_len[ap_a1];
	st->md[1] = (float)k_len[ap_b1];
}

static void ironverb_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Iron Verb 1.2.0");
	ironverb_state* st = (ironverb_state*)state;
	st->buf = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->core_rate = info->sample_rate * 0.25f;
	st->hold = tg_hold_blocks(0.45f, info->sample_rate);	// Pre-delay and a trip round the tank
	ironverb_reset(state);
}

// The network runs in short units (x 32767), so reads and writes need no scaling
#define RD(off, mask, d)	((checked && filled <= (d)) ? 0.0f : (float)buf[(off) + ((pos - (d)) & (mask))])
#define WR(off, mask, v)	(buf[(off) + (pos & (mask))] = tg_short_raw(v))
// Schroeder allpass on the ring at off, d ticks long, coefficient g
#define AP(off, mask, d, g, x) ({ \
		float d_ = RD(off, mask, d); \
		float v_ = (x) + (g) * d_; \
		WR(off, mask, v_); \
		d_ - (g) * v_; })
// The same, d a fractional delay (linear interpolation)
#define APF(off, mask, d, g, x) ({ \
		unsigned i_ = (unsigned)(d); \
		float f_ = (d) - (float)i_; \
		float a_ = RD(off, mask, i_); \
		float d_ = a_ + (RD(off, mask, i_ + 1u) - a_) * f_; \
		float v_ = (x) + (g) * d_; \
		WR(off, mask, v_); \
		d_ - (g) * v_; })

static inline __attribute__((always_inline)) void core_tick(ironverb_state* st, float x, const core_set* cs, unsigned checked)
{
	short* const buf = st->buf;
	unsigned pos = st->pos;
	unsigned filled = st->filled;
	x *= 32767.0f;
	const unsigned* len = cs->len;

	WR(O_PRE, kPreSize - 1u, x);
	if (cs->pre != 0u)
	{
		filled++;
		x = RD(O_PRE, kPreSize - 1u, cs->pre);
		filled--;
	}

	x = AP(O_DIFF0, 63u, 59u, cs->dg, x);
	x = AP(O_DIFF1, 63u, 43u, cs->dg, x);
	x = AP(O_DIFF2, 255u, 149u, cs->dg2, x);
	x = AP(O_DIFF3, 127u, 113u, cs->dg2, x);

	float fb = cs->fb;
	float md0 = st->md[0], md1 = st->md[1];
	st->md[0] = md0 + cs->md_step[0];
	st->md[1] = md1 + cs->md_step[1];

	// Branch A: the input plus branch B's output
	float v = APF(O_AP_A1, M_AP1, md0, -0.6f, x + fb * st->cross[1]);
	float d1 = RD(O_DL_A1, M_DL, len[dl_a1]);
	WR(O_DL_A1, M_DL, v);
	st->damp[0] += (d1 - st->damp[0]) * cs->damp;
	st->lowc[0] += (st->damp[0] - st->lowc[0]) * cs->lowc;
	d1 = AP(O_AP_A2, M_AP2, len[ap_a2], 0.5f, (st->damp[0] - st->lowc[0]) * fb);
	float out_a = RD(O_DL_A2, M_DL, len[dl_a2]);
	WR(O_DL_A2, M_DL, 32767.0f * tg_sat(d1 * (1.0f / 32767.0f)));

	// Branch B: the input plus branch A's output
	v = APF(O_AP_B1, M_AP1, md1, -0.6f, x + fb * st->cross[0]);
	d1 = RD(O_DL_B1, M_DL, len[dl_b1]);
	WR(O_DL_B1, M_DL, v);
	st->damp[1] += (d1 - st->damp[1]) * cs->damp;
	st->lowc[1] += (st->damp[1] - st->lowc[1]) * cs->lowc;
	d1 = AP(O_AP_B2, M_AP2, len[ap_b2], 0.5f, (st->damp[1] - st->lowc[1]) * fb);
	float out_b = RD(O_DL_B2, M_DL, len[dl_b2]);
	WR(O_DL_B2, M_DL, 32767.0f * tg_sat(d1 * (1.0f / 32767.0f)));

	st->cross[0] = out_a;
	st->cross[1] = out_b;

	// Taps from around the tank
	const unsigned* t = cs->tap;
	float l = 0.3f * (RD(O_DL_B1, M_DL, t[0]) + RD(O_DL_B1, M_DL, t[1]) - RD(O_DL_A2, M_DL, t[2])) + 0.2f * out_a;
	float r = 0.3f * (RD(O_DL_A1, M_DL, t[3]) + RD(O_DL_A1, M_DL, t[4]) - RD(O_DL_B2, M_DL, t[5])) + 0.2f * out_b;

	l *= 1.0f / 32767.0f;
	r *= 1.0f / 32767.0f;
	st->dw_l = (l - st->cur_l) * 0.25f;
	st->dw_r = (r - st->cur_r) * 0.25f;
	st->cur_l = l;
	st->cur_r = r;
	st->pos = pos + 1u;
	if (filled < kPreSize)
		st->filled = filled + 1u;
}

#undef RD
#undef WR
#undef AP
#undef APF

static __attribute__((noinline)) void tick_checked(ironverb_state* st, float x, const core_set* cs)
{
	core_tick(st, x, cs, 1u);
}

static __attribute__((noinline)) void tick_fast(ironverb_state* st, float x, const core_set* cs)
{
	core_tick(st, x, cs, 0u);
}

// The full-wet makeup, by Size (dB at 0, 25%, ... 100%), measured on a drum
// mix: at 100% Mix it came out 4-8 dB under the dry.
static const float k_wet_db[5] = { 3.3f, 3.3f, 6.8f, 6.2f, 7.0f };

static float full_wet_makeup(float size)
{
	float x = tg_clamp(size, 0.0f, 1.0f) * 4.0f;
	unsigned i = (unsigned)x;
	if (3u < i)
		i = 3u;
	return k_wet_db[i] + (k_wet_db[i + 1u] - k_wet_db[i]) * (x - (float)i);
}

// The wet's gain: full by 50% Mix (the dry stays full up to there), and past
// 50%, as the dry fades out, the makeup comes in, all of it at 100%
static float wet_gain(float mix, float mk_db)
{
	float over = tg_clamp(2.0f * mix - 1.0f, 0.0f, 1.0f);
	return tg_clamp(2.0f * mix, 0.0f, 1.0f) * tg_db(mk_db * over);
}

static void ironverb_process(void* state, const mp_fx_block* blk)
{
	ironverb_state* st = (ironverb_state*)state;
	const float* p = blk->params;
	float wet_copy[kParamCount];
	if (tg_on(p[kWet]))
		p = tg_override(p, wet_copy, kParamCount, kMix, 1.0f);
	unsigned frames = blk->frames;

	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;
	unsigned freeze = blk->engaged  &&  tg_choice(p[kFreeze]);

	float mix0 = st->primed ? st->mix : p[kMix];
	float mk1 = full_wet_makeup(p[kSize]);
	float mk0 = st->primed ? st->wet_mk : mk1;
	float dry = tg_clamp(2.0f - 2.0f * mix0, 0.0f, 1.0f), wet = wet_gain(mix0, mk0);
	float dry_step = (tg_clamp(2.0f - 2.0f * p[kMix], 0.0f, 1.0f) - dry) / (float)frames;
	float wet_step = (wet_gain(p[kMix], mk1) - wet) / (float)frames;
	st->mix = p[kMix];
	st->wet_mk = mk1;

	// Gate and Duck, folded into the wet's ramp. Gate: the gated plate. Any
	// input above -30 dB holds it open; when the input stops, the tail holds
	// for 500 ms (low Gate) down to 100 ms (100%), then shuts in 8 ms.
	{
		float pk = 0.5f * st->in_peak;
		float gate = p[kGate], g1 = 1.0f;
		if (0.0f < gate)
		{
			if (0.0316f < pk)
				st->gate_left = (0.5f - 0.4f * gate) * st->sample_rate;
			else
				st->gate_left -= (float)frames;
			float want = (0.0f < st->gate_left) ? 1.0f : 0.0f;
			float move = (float)frames / (0.008f * st->sample_rate);
			g1 = st->gate_g + tg_clamp(want - st->gate_g, -move, move);
		}
		float g0 = st->primed ? st->gate_g : g1;
		st->gate_g = g1;
		float dk_step, dk0 = tg_duck_run(&st->duck, pk, p[kDuck], frames, st->sample_rate, &dk_step);
		float wet1 = (wet + wet_step * (float)frames) * (dk0 + dk_step * (float)frames) * g1;
		wet *= dk0 * g0;
		wet_step = (wet1 - wet) / (float)frames;
	}
	st->primed = 1;

	// Asleep: input and tail below -80 dB long enough that nothing's in flight
	if (tg_idle(&st->quiet, st->hold, freeze ? 1.0f : st->tail_peak, blk))
	{
		for (unsigned i = 0; i < frames; i++)
		{
			out_l[i] = in_l[i] * dry;
			out_r[i] = in_r[i] * dry;
			dry += dry_step;
		}
		st->w_l = st->w_r = st->dw_l = st->dw_r = st->cur_l = st->cur_r = 0.0f;
		return;
	}

	core_set cs;
	cs.fb = freeze ? 0.999f : p[kFeedback];
	if (!blk->engaged  &&  0.8f < cs.fb)
		cs.fb = 0.8f;
	float size = tg_clamp(p[kSize], 0.3f, 1.0f);
	for (unsigned k = 0; k < kTank; k++)
		cs.len[k] = (unsigned)((float)k_len[k] * size);
	cs.tap[0] = cs.len[dl_b1] / 3u;
	cs.tap[1] = (cs.len[dl_b1] * 3u) / 4u;
	cs.tap[2] = cs.len[dl_a2] / 2u;
	cs.tap[3] = cs.len[dl_a1] / 3u;
	cs.tap[4] = (cs.len[dl_a1] * 3u) / 4u;
	cs.tap[5] = cs.len[dl_b2] / 2u;
	cs.pre = (unsigned)(p[kPre] * 0.001f * st->core_rate + 0.5f);
	cs.dg = 0.75f * p[kDiffuse];
	cs.dg2 = 0.85f * cs.dg;
	// Freeze: no damping, no low cut (a coefficient of 1 passes everything;
	// of 0 holds the low cut's state, so nothing is taken away)
	cs.damp = freeze ? 1.0f : tg_onepole_coef(fminf(1500.0f * tg_exp2(3.6f * p[kBright]), 0.45f * st->core_rate), st->core_rate);
	cs.lowc = freeze ? 0.0f : tg_onepole_coef(p[kLowCut], st->core_rate);
	if (freeze)
		st->lowc[0] = st->lowc[1] = 0.0f;

	// Mod: a slow LFO (0.7 Hz), branch B a quarter cycle behind; the delays
	// move linearly across the block
	float lfo = st->lfo + 0.7f * (float)frames / st->sample_rate;
	if (1.0f <= lfo)
		lfo -= 1.0f;
	st->lfo = lfo;
	float depth = 0.5f * kModMax * p[kMod];
	float ticks = (float)frames * 0.25f;
	cs.md_step[0] = ((float)cs.len[ap_a1] + depth * (1.0f + tg_sin1(lfo)) - st->md[0]) / ticks;
	cs.md_step[1] = ((float)cs.len[ap_b1] + depth * (1.0f + tg_sin1(tg_wrap(lfo + 0.25f))) - st->md[1]) / ticks;

	float in_coef = tg_onepole_coef(4500.0f, st->sample_rate);		// Anti-alias for the quarter-rate tank
	float feed = (blk->engaged  &&  !freeze) ? (0.5f * 0.25f) : 0.0f;	// Mono, averaged over four frames
	float width = p[kWidth];
	float air_coef = tg_onepole_coef(3000.0f, st->sample_rate);
	float air = p[kAir];
	float air_bend = 0.8f * air * st->air_norm;		// Harmonics, scaled to the band's level
	float air_sum = 0.0f;

	float in_lp = st->in_lp, acc = st->pending;
	float air_hp = st->air_hp;
	float wl = st->w_l, wr = st->w_r, dwl = st->dw_l, dwr = st->dw_r;
	unsigned phase = st->phase;				// 0..3: where we are in the four frames of a tick
	unsigned checked = (st->filled < kPreSize);
	float peak = 0.0f;

	// The tank ticks once every four frames; the output steps in a straight
	// line between ticks, four frames behind
	float in_pk = 0.0f;
	for (unsigned i = 0; i < frames; i++)
	{
		float xl = in_l[i], xr = in_r[i];
		in_pk = fmaxf(in_pk, fabsf(xl + xr));
		in_lp += ((xl + xr) - in_lp) * in_coef;
		acc += in_lp;

		wl += dwl;
		wr += dwr;
		if (++phase == 4u)
		{
			wl = st->cur_l;					// Exactly where the steps were heading
			wr = st->cur_r;
			if (checked)
			{
				tick_checked(st, acc * feed, &cs);
				checked = (st->filled < kPreSize);
			}
			else
				tick_fast(st, acc * feed, &cs);
			peak = fmaxf(peak, fmaxf(fabsf(st->cur_l), fabsf(st->cur_r)));
			dwl = st->dw_l;
			dwr = st->dw_r;
			acc = 0.0f;
			phase = 0;
		}

		// Air: lifts the mid's band above 3 kHz, and bends it (h |h|, scaled
		// by the band's average level) for harmonics up past 12 kHz; then
		// width and mix
		float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * width;
		float h = mid - air_hp;
		air_hp += h * air_coef;
		float ha = fabsf(h);
		air_sum += ha;
		mid += h * (0.6f * air + air_bend * ha);
		out_l[i] = tg_safe(xl * dry + (mid + side) * wet);
		out_r[i] = tg_safe(xr * dry + (mid - side) * wet);
		dry += dry_step;
		wet += wet_step;
	}
	st->in_peak = in_pk;
	st->phase = phase;
	st->pending = acc;
	st->w_l = wl;
	st->w_r = wr;
	st->air_hp = tg_flush(air_hp);
	st->air_norm = 1.0f / (air_sum / (float)frames + 1e-4f);

	st->tail_peak = peak;
	st->in_lp = tg_flush(in_lp);
	for (unsigned c = 0; c < 2; c++)
	{
		st->damp[c] = tg_flush(st->damp[c]);
		st->lowc[c] = tg_flush(st->lowc[c]);
		st->cross[c] = tg_flush(st->cross[c]);
	}
}

static unsigned ironverb_tail(void* state)
{
	return 0.0002f < ((ironverb_state*)state)->tail_peak;
}

const mp_fx_desc mp_ironverb_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.ironverb", "Iron Verb", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kSize, kMix,
	sizeof(ironverb_state), kBufShorts * sizeof(short),
	ironverb_init, ironverb_reset, ironverb_process, ironverb_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_REVERB,
};

MP_FX_ENTRY(mp_ironverb_desc);
