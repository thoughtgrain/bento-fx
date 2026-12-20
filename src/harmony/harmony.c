//
//  harmony.c
//  Harmony: adds one or two voices above or below what's playing, a third,
//  a fifth, an octave, in the project's key. A lead becomes a duet or a
//  trio that stays in the scale.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Voice 1 and Voice 2 are the intervals, from an octave down to an octave
//  up. Amount is how loud the voices are, and Balance leans toward one or
//  the other. Dry is the level of your own sound.
//
//  With Key on, the intervals follow the scale: a third above C is E in C
//  major but E flat in C minor, and a third above D is F. To know which
//  note you're on, it reads the notes the track plays, so this is at its
//  best as an insert on a track playing one note at a time. (With no notes
//  to read, as a Live FX, it takes the project's root note.) With Key off
//  the intervals are fixed: major thirds and sixths, perfect fourths and
//  fifths.
//
//  Chords is what it does when the track plays more than one note at once,
//  when no single interval can be right for all of them:
//
//    Thicken    the voices stop harmonizing and sit a little either side
//               of the notes: a chorus, which suits any chord
//    Octaves    one voice an octave up, the other an octave down
//    Top Note   it harmonizes the highest note (a melody over held chords);
//               the notes under it move by as much, and may leave the key
//    Rest       the voices fade out, and come back for single notes
//
//  Detune puts the voices a few cents either side, so they don't sit dead
//  on the note. Width spreads them left and right. Tone darkens them so
//  they sit behind you, and Glide is how quickly a voice moves when its
//  interval changes.
//
//  Each voice is a pitch shifter: two read heads moving across a short
//  delay, crossfading as one hands over to the other. It works on a mono
//  sum at half the sample rate, so the voices are a little soft on top and
//  up to 30 ms behind you. A shifter like this is only cleanly in tune when
//  its window is a whole number of the sound's cycles, so it sets that from
//  the note the track played: with notes to read, the voices are clean and
//  on pitch. Without them (as a Live FX, or on a track playing chords) they
//  have a rougher, chorused edge, more so for wide intervals.
//

#include "../tg_dsp.h"

enum { kAmount, kVoice1, kVoice2, kBalance, kDry, kDetune, kWidth, kTone, kGlide, kChords, kKey, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "amount",  "Amount",  0.0f,  1.0f,    0.6f,    mp_unit_percent, mp_curve_linear },
	{ "v1",      "Voice 1", 0.0f,  10.0f,   6.0f,    mp_unit_choice,  mp_curve_linear },	// 3rd Up
	{ "v2",      "Voice 2", 0.0f,  10.0f,   8.0f,    mp_unit_choice,  mp_curve_linear },	// 5th Up
	{ "balance", "Balance", -1.0f, 1.0f,    0.0f,    mp_unit_percent, mp_curve_linear },
	{ "dry",     "Dry",     0.0f,  1.0f,    1.0f,    mp_unit_percent, mp_curve_linear },
	{ "detune",  "Detune",  0.0f,  30.0f,   6.0f,    mp_unit_none,    mp_curve_linear },	// Cents
	{ "width",   "Width",   0.0f,  1.0f,    0.6f,    mp_unit_percent, mp_curve_linear },
	{ "tone",    "Tone",    1000.0f, 10000.0f, 6000.0f, mp_unit_hz,   mp_curve_exp },
	{ "glide",   "Glide",   0.0f,  500.0f,  30.0f,   mp_unit_ms,      mp_curve_linear },
	{ "chords",  "Chords",  0.0f,  3.0f,    0.0f,    mp_unit_choice,  mp_curve_linear },
	TG_TOGGLE("key", "In Key", 1.0f),
};

static const char* const k_voice_names[] =
	{ "Off", "Oct Down", "6th Down", "5th Down", "4th Down", "3rd Down", "3rd Up", "4th Up", "5th Up", "6th Up", "Oct Up" };
static const signed char k_voice_steps[] = { 0, -7, -5, -4, -3, -2, 2, 3, 4, 5, 7 };		// Steps of the scale
static const signed char k_voice_semis[] = { 0, -12, -9, -7, -5, -4, 4, 5, 7, 9, 12 };		// Key off
static const char* const k_chords_names[] = { "Thicken", "Octaves", "Top Note", "Rest" };
static const char* const* const k_choices[kParamCount] = { 0, k_voice_names, k_voice_names, 0, 0, 0, 0, 0, 0, k_chords_names, 0 };
enum { chords_thicken, chords_octaves, chords_top, chords_rest };

#define kRing		2048u					// Half-rate frames (85 ms); a power of two
#define kMask		(kRing - 1u)
#define kWin		720.0f					// The shifter's window: 30 ms, or the even number of the note's cycles nearest that
#define kNear		6.0f					// The nearest a read head gets to the write head
#define kHeld		8u						// Notes it keeps track of at once
#define kThicken	0.10f					// Thicken: at least this far either side, semitones

typedef struct
{
	float	delay;			// The first head's distance behind the write head, kNear..kNear+kWin
	float	semis;			// Its shift now, gliding
	float	tone;			// Its low-pass
	float	was, now;		// Its last two outputs, for the way back up to the full rate
} voice;

typedef struct
{
	short*		ring;
	float		sample_rate;
	unsigned	write;			// Half-rate frames written
	unsigned	filled;			// ... since a reset, up to the ring's length: before that it holds whatever was there
	unsigned	second;			// 1 on the second frame of a pair
	float		half;			// The first frame of the pair
	voice		v[2];
	int			note;			// The note it goes by: the last played (in a chord, with Top Note, the highest), -1 for none
	unsigned char	held[kHeld];	// The notes that are down
	unsigned	count;
	float		rest;			// Rest: the voices' level, 1 for single notes, falling to 0 in a chord
	tg_ramp		amount, dry;
	unsigned	primed;
} harmony_state;

static void harmony_reset(void* state)
{
	harmony_state* st = (harmony_state*)state;
	short* ring = st->ring;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->ring = ring;
	st->sample_rate = sr;
	st->note = -1;
	st->rest = 1.0f;
	st->write = kRing;
	st->v[0].delay = st->v[1].delay = kNear + 0.5f * kWin;
}

static void harmony_init(void* state, const mp_init_info* info)
{
	harmony_state* st = (harmony_state*)state;
	st->ring = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	harmony_reset(state);
}

// Whether a note is in the scale: the project's, or major if it has none
static unsigned in_scale(const mp_transport* tr, int note)
{
	unsigned mask = tr->scale_mask & 0xFFFu;
	if (mask == 0u)
		mask = 0xAB5u;
	int degree = (note - (int)(tr->key_root % 12u)) % 12;
	if (degree < 0)
		degree += 12;
	return (mask >> degree) & 1u;
}

// How many semitones it is from a note to the one `steps` steps of the scale away
static int steps_to_semis(const mp_transport* tr, int note, int steps)
{
	for (int d = 0; d < 12  &&  !in_scale(tr, note); d++)
		note--;
	int to = note;
	for (; 0 < steps; steps--)
		for (int d = 0; d < 12; d++)
			if (in_scale(tr, ++to))
				break;
	for (; steps < 0; steps++)
		for (int d = 0; d < 12; d++)
			if (in_scale(tr, --to))
				break;
	return to - note;
}

// A head's level from its share g of the crossfade. With a note to go by
// the two heads are in step, and a straight crossfade keeps the level even.
// Without, they aren't, and it takes this curve (louder in the middle) to.
#define FADE(g)	((g) * (fade_a - fade_b * (g)))

// One head's sample: the ring, `delay` frames behind the write head
static inline float head(const short* ring, unsigned write, float delay)
{
	float at = (float)write - delay;
	// (write is kept well above the longest delay, so `at` is positive)
	unsigned i0 = (unsigned)at;
	float frac = at - (float)i0;
	float a = (float)ring[i0 & kMask], b = (float)ring[(i0 + 1u) & kMask];
	return a + (b - a) * frac;
}

static void harmony_process(void* state, const mp_fx_block* blk)
{
	harmony_state* st = (harmony_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	unsigned frames = blk->frames;
	float sr = st->sample_rate;
	short* const ring = st->ring;

	// The notes that are down, and which one to go by
	for (unsigned n = 0; n < blk->note_count; n++)
	{
		unsigned note = blk->notes[n].note, at = st->count;
		for (unsigned i = 0; i < st->count; i++)
			if (st->held[i] == note)
				at = i;
		if (at < st->count)
			st->held[at] = st->held[--st->count];		// (Off, or played again: out of the list)
		if (blk->notes[n].type == MP_NOTE_ON)
		{
			if (st->count == kHeld)
				st->count--;
			st->held[st->count++] = (unsigned char)note;
			st->note = (int)note;
		}
		else if (st->count == 1u)
			st->note = st->held[0];						// A chord let go down to one note: that one
	}
	unsigned chord = (2u <= st->count), chords = tg_choice(p[kChords]);
	if (chords_rest < chords)
		chords = chords_rest;
	if (chord  &&  chords == chords_top)
		for (unsigned i = 0; i < st->count; i++)
			if (st->note < (int)st->held[i])
				st->note = st->held[i];
	// (Thicken and Octaves treat every note alike, so there's no one note to tune the window to)
	unsigned tuned = (0 <= st->note)  &&  !(chord  &&  chords != chords_top);

	// The window. A shifter like this only lands exactly on pitch if its
	// window is a whole number of the sound's cycles (otherwise its partials
	// sit a few Hz off, and it sounds rough). With a note to go by, it is.
	float win = kWin;
	if (tuned)
	{
		// (An even number of cycles: the two heads are half a window apart, and have to agree too)
		float pair = sr / tg_pitch_to_hz((float)st->note);				// Two cycles, in half-rate frames
		win = pair * floorf(kWin / pair + 0.5f);
		win = (win < pair) ? pair : win;
		win = tg_clamp(win, 64.0f, (float)kRing - 64.0f);
	}
	const float inv_win = 1.0f / win, half_win = 0.5f * win;
	const float fade_a = tuned ? 1.0f : 2.0f, fade_b = fade_a - 1.0f;

	// Each voice's shift, and how far its heads move for every frame written
	unsigned key = tg_on(p[kKey]);
	int from = (0 <= st->note) ? st->note : 60 + (int)(tr->key_root % 12u);
	float detune = tg_clamp(p[kDetune], 0.0f, 30.0f) * 0.01f;
	float glide = tg_ms_coef(tg_clamp(p[kGlide], 0.0f, 500.0f) + 1.0f, sr / (float)frames);
	float balance = tg_clamp(p[kBalance], -1.0f, 1.0f), width = 0.5f * tg_clamp(p[kWidth], 0.0f, 1.0f);
	float tone_c = tg_onepole_coef(p[kTone], 0.5f * sr);
	float move[2], level[2], left[2], right[2];
	for (unsigned v = 0; v < 2u; v++)
	{
		unsigned choice = tg_choice(p[kVoice1 + v]);
		if (10u < choice)
			choice = 10u;
		int steps = k_voice_steps[choice];
		float semis = (!key  ||  steps == 7  ||  steps == -7) ? (float)k_voice_semis[choice] : (float)steps_to_semis(tr, from, steps);
		semis += (v ? -detune : detune) * (choice ? 1.0f : 0.0f);
		if (chord  &&  chords == chords_thicken)
			semis = (v ? -1.0f : 1.0f) * fmaxf(detune, kThicken);
		else if (chord  &&  chords == chords_octaves)
			semis = v ? -12.0f : 12.0f;
		if (!st->primed)
			st->v[v].semis = semis;
		st->v[v].semis += (semis - st->v[v].semis) * glide;
		move[v] = 1.0f - tg_exp2(st->v[v].semis / 12.0f);			// Faster than real time: the delay shrinks
		level[v] = choice ? ((v ? balance : -balance) < 0.0f ? 1.0f : 1.0f - (v ? balance : -balance)) * 0.8f : 0.0f;
		float pan = v ? width : -width;								// Voice 1 to the left, voice 2 to the right
		left[v] = level[v] * (1.0f - pan) * (1.0f / 32768.0f);
		right[v] = level[v] * (1.0f + pan) * (1.0f / 32768.0f);
	}

	// (The buffer isn't cleared on a reset, so the voices wait until the ring is all ours: 85 ms)
	st->rest += (((chord  &&  chords == chords_rest) ? 0.0f : 1.0f) - st->rest) * tg_ms_coef(40.0f, sr / (float)frames);
	float amount_to = (kRing <= st->filled) ? tg_clamp(p[kAmount], 0.0f, 1.0f) * st->rest : 0.0f;
	st->filled += (st->filled < kRing) ? (frames + 1u) / 2u : 0u;
	tg_ramp_begin(&st->amount, amount_to, frames, st->primed);
	tg_ramp_begin(&st->dry, tg_clamp(p[kDry], 0.0f, 1.0f), frames, st->primed);
	st->primed = 1;

	unsigned write = st->write, second = st->second;
	float half = st->half;
	voice v0 = st->v[0], v1 = st->v[1];
	// (A new note can make the window shorter: a head left outside it comes back in)
	while (kNear + win <= v0.delay)
		v0.delay -= win;
	while (kNear + win <= v1.delay)
		v1.delay -= win;

	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i], in_r = blk->in_r[i];
		float mono = 0.5f * (in_l + in_r);
		float a, b;
		if (!second)
		{
			// The first frame of a pair: halfway from the last output to the next
			half = mono;
			a = 0.5f * (v0.was + v0.now);
			b = 0.5f * (v1.was + v1.now);
		}
		else
		{
			// The second: the pair goes into the ring, and the voices take a step
			float x = 16384.0f * (half + mono);
			ring[write & kMask] = (short)tg_clamp(x, -32768.0f, 32767.0f);
			write++;

			float w0 = tg_clamp((v0.delay - kNear) * inv_win, 0.0f, 1.0f);		// 0..1 across the window
			float g0 = 1.0f - fabsf(2.0f * w0 - 1.0f);				// The first head's share
			float d0 = v0.delay + ((w0 < 0.5f) ? half_win : -half_win);
			float y0 = head(ring, write, v0.delay) * FADE(g0) + head(ring, write, d0) * FADE(1.0f - g0);
			v0.tone += (y0 - v0.tone) * tone_c;
			v0.was = v0.now;
			v0.now = v0.tone;
			v0.delay += move[0];
			v0.delay += (v0.delay < kNear) ? win : (kNear + win <= v0.delay) ? -win : 0.0f;

			float w1 = tg_clamp((v1.delay - kNear) * inv_win, 0.0f, 1.0f);
			float g1 = 1.0f - fabsf(2.0f * w1 - 1.0f);
			float d1 = v1.delay + ((w1 < 0.5f) ? half_win : -half_win);
			float y1 = head(ring, write, v1.delay) * FADE(g1) + head(ring, write, d1) * FADE(1.0f - g1);
			v1.tone += (y1 - v1.tone) * tone_c;
			v1.was = v1.now;
			v1.now = v1.tone;
			v1.delay += move[1];
			v1.delay += (v1.delay < kNear) ? win : (kNear + win <= v1.delay) ? -win : 0.0f;

			a = v0.was;
			b = v1.was;
		}
		second ^= 1u;

		float amount = tg_ramp_next(&st->amount), dry = tg_ramp_next(&st->dry);
		blk->out_l[i] = tg_safe(in_l * dry + (a * left[0] + b * left[1]) * amount);
		blk->out_r[i] = tg_safe(in_r * dry + (a * right[0] + b * right[1]) * amount);
	}

	// (Kept above the ring's length so a head's place never goes negative, and wrapped to match)
	st->write = (write & kMask) + kRing;
	st->second = second;
	st->half = half;
	v0.tone = tg_flush(v0.tone);
	v1.tone = tg_flush(v1.tone);
	st->v[0] = v0;
	st->v[1] = v1;
	tg_ramp_end(&st->amount, amount_to);
	tg_ramp_end(&st->dry, tg_clamp(p[kDry], 0.0f, 1.0f));
}

const mp_fx_desc mp_harmony_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.harmony", "Harmony", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kAmount, kVoice1,
	sizeof(harmony_state), kRing * sizeof(short),
	harmony_init, harmony_reset, harmony_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_harmony_desc);
