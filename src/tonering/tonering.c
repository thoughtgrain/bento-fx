//
//  tonering.c
//  Tone Ring: a string resonator you play from the X/Y pad. X picks a note
//  from a scale, left to right over three octaves, and every time you slide
//  onto a new note it pings the string, which rings at that pitch while the
//  sound going through keeps it singing. Y is how long it rings and how far
//  it takes over the mix.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Live FX only. One file, five entries that share this code, so they load
//  together and cost one slot: four with a scale of their own (Minor, Major,
//  Minor Penta, Dorian), started on the project's root, and Tone Ring Key,
//  which plays the project's scale from its root. (Before SDK 1.3 a plugin
//  couldn't see the key, so the four were all in C. A project in C still
//  sounds exactly as it did.)
//
//  How it works:
//
//    - The string is a Karplus-Strong loop: a delay line one period long,
//      with a gentle low-pass in the loop, fed back with a gain set for the
//      decay time. Whatever goes in comes out as a tone at that pitch.
//    - There are four strings (voices). A new note takes the oldest one:
//      it fades out over one block (about 2.7 ms), is cleared, retuned, then
//      pinged with a short burst of noise. The strings you just left keep
//      ringing, so a slide leaves a trail of notes behind it, like plucking
//      up a harp. A string that has died away costs nothing.
//    - Only the newest string hears the input. The input is scaled by
//      sqrt(1 - g^2), the inverse of the loop's gain for noise, so a long
//      decay doesn't make it louder, it just makes it ring.
//    - Even so, a long, narrow ring catches little of a sound that isn't on
//      its note, so a slow makeup (0.4 s, up to +26 dB) holds the ring at
//      about the input's level, but never so high that the ring's peak
//      passes 0.6 (each block's own peak counts, so a sudden hot ring is
//      caught before it's heard). It only listens while there's input, so a
//      ring-out after the music stops keeps its gain.
//    - The strings run at 24 kHz (see tg_ks.h), which halves their cost.
//    - The strings are mono, panned alternately left and right of center,
//      so a slide spreads its trail across the stereo field. (A stereo pair
//      per string sounded wider but cost twice the CPU.)
//    - Let go of the pad and the input stops feeding it: the strings ring
//      out (the host keeps the output wet while they do), then it's dry.
//
//  The pad:
//
//    X, Note: the scale over three octaves, from the root above C2. A note holds until you're a fifth of
//      a step into the next, so resting on a boundary doesn't flutter.
//    Y, Ring: decay from 0.12 s (a dry pluck) to 8 s (a held tone), and the
//      wet from 30% to 90% while the dry dips to 55%, so at the top the
//      strings take over. The loop gets a little brighter as it rises.
//

#include "../tg_ks.h"

enum { kNote, kRing, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "note", "Note", 0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear },
	{ "ring", "Ring", 0.0f, 1.0f, 0.4f, mp_unit_percent, mp_curve_linear },
};

#define kVoices		4u
#define kOctaves	3u
#define kLowHz		65.406395f			// C2
#define kLowestHz	60.0f				// Line length is set for this
#define kPingMs		3.0f				// Length of the ping
#define kPingAmp	1.1f
#define kMakeMin	0.7f				// Makeup range on the ring
#define kMakeMax	20.0f
#define kPeakMax	0.6f				// Where the makeup stops, at the ring's peak
#define kMaxFrames	128u				// Longer blocks run in parts
#define kTicks		(kMaxFrames / 2u + 1u)
#define kDead		1e-5f				// A string quieter than this is done

static const unsigned char k_minor[] = { 0, 2, 3, 5, 7, 8, 10 };
static const unsigned char k_major[] = { 0, 2, 4, 5, 7, 9, 11 };
static const unsigned char k_penta[] = { 0, 3, 5, 7, 10 };
static const unsigned char k_dorian[] = { 0, 2, 3, 5, 7, 9, 10 };
static const float k_pan_l[kVoices] = { 0.86f, 0.5f, 0.97f, 0.71f };	// Equal-power pans
static const float k_pan_r[kVoices] = { 0.5f, 0.86f, 0.71f, 0.97f };	// (left, right, ...)

typedef struct
{
	float					sample_rate;		// The strings run at half of it
	float*					buf;				// kVoices lines of len floats
	unsigned				len;
	unsigned				w;					// Write index, shared by every line
	tg_ks_rate				rate;
	const unsigned char*	scale;
	unsigned				scale_len;
	unsigned				root;				// The project's root, semitones over C
	unsigned				follow;				// Tone Ring Key: the scale is the project's
	unsigned char			key_scale[12];		// ... built here from its scale

	float		period[kVoices];				// Loop length, in ticks
	float		z[kVoices];						// Loop filter memory
	float		peak[kVoices];					// Last block's peak, to skip dead strings
	unsigned	ping[kVoices];					// Ticks left of the ping
	int			pending[kVoices];				// Note to retune to after a fade, or -1
	int			voice_note[kVoices];			// What each string is tuned to, -1 if none

	int			note;							// Current note, -1 before the first
	unsigned	active;							// The string the input feeds
	unsigned	next;							// The one to take next
	unsigned	was_engaged;
	unsigned	seed;
	float		hp, hp_c;						// Input high-pass (at the tick rate)
	float		wet, dry;						// As heard (ramped)
	float		level;							// Last block's ring peak, for the tail
	float		in_ms, wet_ms;					// Slow levels, for the makeup
	float		makeup;							// As heard
	float		wet_pk;							// The ring's recent peak, before the makeup
} ring_state;


static void ring_reset(void* state)
{
	ring_state* st = (ring_state*)state;
	for (unsigned v = 0; v < kVoices; v++)
	{
		st->z[v] = st->peak[v] = 0.0f;
		st->ping[v] = 0u;
		st->pending[v] = st->voice_note[v] = -1;
		st->period[v] = 100.0f;
	}
	memset(&st->rate, 0, sizeof(st->rate));
	st->w = 0u;
	st->note = -1;
	st->active = st->next = 0u;
	st->was_engaged = 0u;
	st->seed = 0x2545F491u;
	st->hp = 0.0f;
	st->wet = st->dry = -1.0f;					// Set on the first block
	st->level = 0.0f;
	st->in_ms = st->wet_ms = 0.0f;
	st->makeup = 1.0f;
	st->wet_pk = 0.0f;
	// The buffer isn't cleared here: a string's line is cleared when it's
	// tuned, before it's ever read, and none is tuned yet.
}

static void ring_init(void* state, const mp_init_info* info, const unsigned char* scale, unsigned scale_len)
{
	ring_state* st = (ring_state*)state;
	st->sample_rate = info->sample_rate;
	st->buf = (float*)info->buffer;
	st->len = (unsigned)(0.5f * info->sample_rate / kLowestHz) + 8u;
	if (kVoices * st->len * sizeof(float) > info->buffer_bytes)
		st->len = info->buffer_bytes / (kVoices * sizeof(float));
	st->hp_c = tg_onepole_coef(90.0f, 0.5f * info->sample_rate);
	st->scale = scale;
	st->scale_len = scale_len;
	st->root = 0;
	st->follow = 0;
	ring_reset(state);
}

static void init_minor(void* s, const mp_init_info* i)	{ TG_HELLO(i, "Tone Ring Minor 1.2.0"); ring_init(s, i, k_minor, sizeof(k_minor)); }
static void init_major(void* s, const mp_init_info* i)	{ TG_HELLO(i, "Tone Ring Major 1.2.0"); ring_init(s, i, k_major, sizeof(k_major)); }
static void init_penta(void* s, const mp_init_info* i)	{ TG_HELLO(i, "Tone Ring Penta 1.2.0"); ring_init(s, i, k_penta, sizeof(k_penta)); }
static void init_dorian(void* s, const mp_init_info* i)	{ TG_HELLO(i, "Tone Ring Dorian 1.2.0"); ring_init(s, i, k_dorian, sizeof(k_dorian)); }
static void init_key(void* s, const mp_init_info* i)
{
	TG_HELLO(i, "Tone Ring Key 1.2.0");
	ring_init(s, i, k_major, sizeof(k_major));		// Until the first block says what the key is
	((ring_state*)s)->follow = 1;
}

// The note under X, with a little hysteresis around the current one
static int pick_note(const ring_state* st, float x)
{
	unsigned count = kOctaves * st->scale_len + 1u;
	float raw = tg_clamp(x, 0.0f, 1.0f) * (float)count;
	int n = (int)raw;
	if ((int)count <= n)
		n = (int)count - 1;
	if (0 <= st->note  &&  (float)st->note - 0.2f < raw  &&  raw < (float)st->note + 1.2f)
		return st->note;
	return n;
}

static float note_hz(const ring_state* st, int n)
{
	unsigned oct = (unsigned)n / st->scale_len, deg = (unsigned)n % st->scale_len;
	float semis = (oct < kOctaves) ? 12.0f * (float)oct + (float)st->scale[deg] : 12.0f * (float)kOctaves;
	return kLowHz * tg_pow2((semis + (float)st->root) * (1.0f / 12.0f));
}

// Retune a string that has faded out: clear it, set its pitch, ping it
static void retune(ring_state* st, unsigned v, float damp, unsigned ping_len)
{
	int n = st->pending[v];
	st->pending[v] = -1;
	memset(st->buf + v * st->len, 0, st->len * sizeof(float));
	st->period[v] = 0.5f * st->sample_rate / note_hz(st, n) - damp;	// The loop filter adds damp ticks
	st->z[v] = 0.0f;
	st->voice_note[v] = n;
	st->ping[v] = ping_len;
	st->peak[v] = 1.0f;
}

static void ring_run(ring_state* st, const mp_fx_block* blk, unsigned i0, unsigned n)
{
	const float* p = blk->params;
	float sr2 = 0.5f * st->sample_rate;
	unsigned len = st->len;
	unsigned engaged = blk->engaged;
	const float* in_l = blk->in_l + i0;
	const float* in_r = blk->in_r + i0;

	// Y: decay, brightness and the blend
	float y = tg_clamp(p[kRing], 0.0f, 1.0f);
	float t60 = 0.12f * tg_pow2(6.06f * y);				// 0.12 .. 8 s
	float damp = 0.45f - 0.15f * y;						// Loop low-pass: delay and darkness
	float wet = 0.3f + 0.6f * y;
	float dry = 1.0f - 0.45f * y;
	if (st->wet < 0.0f)
	{
		st->wet = wet;
		st->dry = dry;
	}
	unsigned ping_len = (unsigned)(kPingMs * 0.001f * sr2) + 1u;

	// Notes: a new one under X, or touching the pad, takes the oldest
	// string; it fades out over this block and is retuned at its end
	if (engaged)
	{
		int nn = pick_note(st, p[kNote]);
		if (nn != st->note  ||  !st->was_engaged)
		{
			unsigned v = st->next;
			st->next = (v + 1u) % kVoices;
			st->active = v;
			st->note = nn;
			st->pending[v] = nn;
			if (st->voice_note[v] < 0  ||  st->peak[v] < kDead)
				retune(st, v, damp, ping_len);			// Nothing to fade
		}
	}
	st->was_engaged = engaged;

	// The input the newest string hears: mono, at the tick rate, high-passed
	float tick_in[kTicks], tl[kTicks], tr[kTicks];
	float e_in = 0.0f;
	unsigned ph0 = st->rate.ph;
	unsigned m = tg_ks_down2(&st->rate, in_l, in_r, n, tick_in, &e_in);
	float hp = st->hp, hp_c = st->hp_c;
	for (unsigned i = 0; i < m; i++)
	{
		hp += (tick_in[i] - hp) * hp_c;
		tick_in[i] -= hp;
	}
	st->hp = tg_flush(hp);

	float mk = st->makeup;
	memset(tl, 0, m * sizeof(float));
	memset(tr, 0, m * sizeof(float));
	float ex[kTicks], fl[kTicks], fr[kTicks];
	for (unsigned v = 0; v < kVoices; v++)
	{
		if (st->voice_note[v] < 0  ||  (st->peak[v] < kDead  &&  st->pending[v] < 0  &&  !st->ping[v]  &&  !(engaged  &&  v == st->active)))
			continue;
		unsigned fading = (0 <= st->pending[v]);
		float fb = tg_pow2(-9.9657843f * (st->period[v] + damp) / (t60 * sr2));	// 10^(-3 P / (T sr))
		unsigned feeds = engaged  &&  v == st->active  &&  !fading;
		float k_in = feeds ? sqrtf(fmaxf(1.0f - fb * fb, 0.0f)) : 0.0f;	// The loop's noise gain, undone

		// Its drive: the input if it's the newest, and the ping
		const float* drive = tick_in;
		float kd = k_in;
		if (st->ping[v])
		{
			float scale = kPingAmp / (mk * (float)ping_len);	// Heard the same, whatever the makeup
			unsigned pg = st->ping[v];
			for (unsigned i = 0; i < m; i++)
			{
				float e = pg ? scale * (float)pg * tg_noise(&st->seed) : 0.0f;
				if (pg)
					pg--;
				ex[i] = tick_in[i] * k_in + e;
			}
			st->ping[v] = pg;
			drive = ex;
			kd = 1.0f;
		}
		else if (!feeds)
			kd = 0.0f;

		float* line = st->buf + v * len;
		if (!fading)
			st->peak[v] = tg_ks_string(line, len, st->w, st->period[v], damp, fb, &st->z[v], drive, kd, m,
									   k_pan_l[v], k_pan_r[v], tl, tr);
		else
		{
			// Fading out before a retune: ramp it to nothing over the block
			memset(fl, 0, m * sizeof(float));
			memset(fr, 0, m * sizeof(float));
			tg_ks_string(line, len, st->w, st->period[v], damp, fb, &st->z[v], drive, kd, m,
						 k_pan_l[v], k_pan_r[v], fl, fr);
			float g = 1.0f, gs = 1.0f / (float)(m ? m : 1u);
			for (unsigned i = 0; i < m; i++)
			{
				g -= gs;
				tl[i] += fl[i] * g;
				tr[i] += fr[i] * g;
			}
			retune(st, v, damp, ping_len);
		}
	}
	st->w = (st->w + m) % len;

	// The ring's level and peak, at the tick rate
	float e_wet = 0.0f, pk = 0.0f;
	for (unsigned i = 0; i < m; i++)
	{
		e_wet += tl[i] * tl[i] + tr[i] * tr[i];
		pk = fmaxf(pk, fmaxf(fabsf(tl[i]), fabsf(tr[i])));
	}
	e_wet *= 2.0f;
	st->wet_pk = fmaxf(pk, st->wet_pk * tg_clamp(1.0f - (float)n / (0.5f * st->sample_rate), 0.0f, 1.0f));

	// Makeup: the ring at about the input's level, whatever it catches, but
	// its peak no higher than kPeakMax (this block's own peak counts). It
	// only follows while there's input, so a tail keeps its gain.
	float target = mk;
	if (1e-7f < st->in_ms  &&  1e-9f < st->wet_ms)
		target = tg_clamp(sqrtf(st->in_ms / st->wet_ms), kMakeMin, kMakeMax);
	float cap = (1e-6f < st->wet_pk) ? kPeakMax / st->wet_pk : kMakeMax;
	target = fminf(target, cap);
	mk = fminf(mk, cap);
	float mk1 = mk + (target - mk) * 0.05f;				// ~50 ms to settle

	// Back to frames (a tick and a half late, see tg_ks.h) and the mix. The
	// wet's gain carries the blend and the makeup, ramped across the block.
	float gw = st->wet * mk, gw1 = wet * mk1;
	float gws = (gw1 - gw) / (float)n, ds = (dry - st->dry) / (float)n;
	float cd = st->dry;
	float* out_l = blk->out_l + i0;
	float* out_r = blk->out_r + i0;
	tg_ks_rate* rt = &st->rate;
	float p1l = rt->p1[0], p2l = rt->p2[0], p1r = rt->p1[1], p2r = rt->p2[1];
#define RING_OUT(i, wl, wr) \
	{ \
		gw += gws; \
		cd += ds; \
		float l_ = in_l[i], r_ = in_r[i]; \
		out_l[i] = tg_safe(l_ * cd + (wl) * gw); \
		out_r[i] = tg_safe(r_ * cd + (wr) * gw); \
	}
	unsigned i = 0, k = 0;
	if (ph0  &&  0u < n)
	{
		p2l = p1l; p2r = p1r; p1l = tl[k]; p1r = tr[k]; k++;
		RING_OUT(0, p2l, p2r)
		i = 1u;
	}
	for (; i + 1u < n; i += 2u)
	{
		RING_OUT(i, 0.5f * (p1l + p2l), 0.5f * (p1r + p2r))
		p2l = p1l; p2r = p1r; p1l = tl[k]; p1r = tr[k]; k++;
		RING_OUT(i + 1u, p2l, p2r)
	}
	unsigned ph = 0u;
	if (i < n)
	{
		RING_OUT(i, 0.5f * (p1l + p2l), 0.5f * (p1r + p2r))
		ph = 1u;
	}
#undef RING_OUT
	rt->p1[0] = tg_flush(p1l);
	rt->p2[0] = tg_flush(p2l);
	rt->p1[1] = tg_flush(p1r);
	rt->p2[1] = tg_flush(p2r);
	rt->ph = ph;

	st->wet = wet;
	st->dry = dry;
	st->makeup = mk1;
	st->level = pk * fmaxf(mk, mk1);
	if (1e-7f < e_in / (float)n)
	{
		float c = tg_clamp((float)n / (0.4f * st->sample_rate), 0.0f, 1.0f);	// 0.4 s
		st->in_ms += (e_in / (float)n - st->in_ms) * c;
		st->wet_ms += (e_wet / (float)n - st->wet_ms) * c;
	}
}

static void ring_process(void* state, const mp_fx_block* blk)
{
	ring_state* st = (ring_state*)state;
	unsigned frames = blk->frames;

	// The project's key: every Tone Ring starts on its root, and Tone Ring
	// Key plays its scale too (a new key applies to the next note)
	const mp_transport* tr = blk->transport;
	st->root = tr->key_root % 12u;
	if (st->follow)
	{
		unsigned mask = tg_key_mask(tr), count = 0;
		for (unsigned d = 0; d < 12u; d++)
			if ((mask >> d) & 1u)
				st->key_scale[count++] = (unsigned char)d;
		st->scale = st->key_scale;
		st->scale_len = count;
	}

	if (!blk->engaged  &&  st->level < 1e-5f)
	{
		memmove(blk->out_l, blk->in_l, frames * sizeof(float));
		memmove(blk->out_r, blk->in_r, frames * sizeof(float));
		st->was_engaged = 0u;
		return;
	}
	for (unsigned i0 = 0; i0 < frames; i0 += kMaxFrames)
		ring_run(st, blk, i0, (frames - i0 < kMaxFrames) ? frames - i0 : kMaxFrames);
}

static unsigned ring_tail(void* state)
{
	return 1e-4f < ((ring_state*)state)->level;
}

#define RING_DESC(sym, id, name, init) \
	const mp_fx_desc sym = \
	{ \
		MP_ABI_VERSION, id, name, MP_VERSION(1, 2, 0), \
		kParamCount, k_params, \
		kNote, kRing, \
		sizeof(ring_state), 4u * 808u * sizeof(float), \
		init, ring_reset, ring_process, ring_tail, \
		MP_FX_CONTEXT_LIVE, \
		0, "Thoughtgrain", MP_CATEGORY_FILTER, \
	};

RING_DESC(mp_ringminor_desc, "com.thoughtgrain.tonering.minor", "Tone Ring Minor", init_minor)
RING_DESC(mp_ringmajor_desc, "com.thoughtgrain.tonering.major", "Tone Ring Major", init_major)
RING_DESC(mp_ringpenta_desc, "com.thoughtgrain.tonering.penta", "Tone Ring Penta", init_penta)
RING_DESC(mp_ringdorian_desc, "com.thoughtgrain.tonering.dorian", "Tone Ring Dorian", init_dorian)
RING_DESC(mp_ringkey_desc, "com.thoughtgrain.tonering.key", "Tone Ring Key", init_key)

MP_FX_LIST(&mp_ringminor_desc, &mp_ringmajor_desc, &mp_ringpenta_desc, &mp_ringdorian_desc, &mp_ringkey_desc);
