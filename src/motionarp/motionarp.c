//
//  motionarp.c
//  Motion Arp (MIDI FX): an arpeggiator that also sends a controller in
//  time with itself, so one plugin plays the notes and moves the sound: a
//  filter that plucks on every note, or opens over four bars.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The arp: hold keys and it plays them one at a time, a note every Rate.
//  Mode is the order (Up, Down, Up/Down, Random, As Played, or Chord for
//  all of them on every step), Octaves how many octaves it climbs through,
//  Gate each note's length and Swing how late the off-steps are. Chance is
//  how likely each step is to play: under 100% some steps rest, the arp
//  carries on from where it would have been, and a motion that runs once
//  a note waits for the next note that does play. Latch, a
//  latching button, keeps it going after you let go, until you play the
//  next chord. It's locked to the song's clock, and runs whenever keys are
//  held, playing or stopped.
//
//  The motion: Dest is what it sends (a controller, number CC; pitch bend;
//  or channel pressure). Shape and CC Rate say how it moves, between
//  Center - Depth/2 and Center + Depth/2:
//
//    CC Rate at Note   the shape runs once for every note the arp plays.
//                      Fall is an envelope (top at the note, down by the
//                      next), Rise a swell, S&H a new value for each note
//    CC Rate at a      the shape runs over that span of the song, wherever
//    length            the arp is: Rise over 4 bars is a slow opening
//
//  Depth starts at 0, and at 0 nothing is sent. Like CC Motion it doesn't
//  sweep through controller numbers while you turn CC, can't send 120-127,
//  and skips bank select, data entry and the RPN controllers.
//
//  The bento applies what a MIDI FX sends at the start of the next block,
//  so the arp's notes are held back one block (under 3 ms): each note's
//  controller value is in place when it starts.
//
//  The input notes themselves aren't played: they're what it plays with.
//

#include "../tg_midi.h"

enum {kMode, kRate, kOctaves, kGate, kSwing, kChance, kDest, kCC, kShape, kCCRate, kDepth, kCenter, kLatch, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "mode",    "Order",    0.0f, 5.0f,   0.0f, mp_unit_choice,  mp_curve_linear },
	{ "rate",    "Rate",    0.0f, 12.0f,  3.0f, mp_unit_choice,  mp_curve_linear },	// 1/16
	{ "octaves", "Octaves", 1.0f, 4.0f,   1.0f, mp_unit_int,     mp_curve_linear },
	{ "gate",    "Gate",    0.1f, 1.0f,   0.5f, mp_unit_percent, mp_curve_linear },
	{ "swing",   "Swing",   0.5f, 0.75f,  0.5f, mp_unit_percent, mp_curve_linear },
	{ "chance",  "Chance",  0.0f, 1.0f,   1.0f, mp_unit_percent, mp_curve_linear },
	{ "dest",    "Dest",    0.0f, 2.0f,   0.0f, mp_unit_choice,  mp_curve_linear },
	{ "cc",      "CC",      1.0f, 119.0f, 1.0f, mp_unit_int,     mp_curve_linear },	// Mod wheel
	{ "shape",   "Shape",   0.0f, 4.0f,   0.0f, mp_unit_choice,  mp_curve_linear },
	{ "ccrate",  "CC Rate", 0.0f, 6.0f,   0.0f, mp_unit_choice,  mp_curve_linear },	// Note
	{ "depth",   "Depth",   0.0f, 1.0f,   0.0f, mp_unit_percent, mp_curve_linear },	// Sends nothing until it's raised
	{ "center",  "Center",  0.0f, 1.0f,   0.5f, mp_unit_percent, mp_curve_linear },
	{ "latch",   "Latch",   0.0f, 1.0f,   0.0f, mp_unit_toggle,  mp_curve_linear },
};

static const char* const k_mode_names[] = { "Up", "Down", "Up/Down", "Random", "As Played", "Chord" };
static const char* const k_dest_names[] = { "CC", "Pitch Bend", "Pressure" };
static const char* const k_shape_names[] = { "Fall", "Rise", "Sine", "Triangle", "S&H" };
static const char* const k_ccrate_names[] = { "Note", "1/4", "1/2", "1 bar", "2 bars", "4 bars", "8 bars" };
static const float k_ccrate_beats[] = { 0.0f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f };
static const char* const* const k_choices[kParamCount] =
	{ k_mode_names, k_tgm_div_names, 0, 0, 0, 0, k_dest_names, 0, k_shape_names, k_ccrate_names, 0, 0, 0 };
enum { mode_up, mode_down, mode_updown, mode_random, mode_played, mode_chord };
enum { dest_cc, dest_bend, dest_pressure };
enum { shape_fall, shape_rise, shape_sine, shape_tri, shape_sh };

#define kChord	12u

// A key in the chord, in the order they were played
typedef struct
{
	unsigned char	note, vel, chan, down;		// down: the key is still held (Latch keeps the rest)
} chord_key;

typedef struct
{
	tgm_pool		pool;
	mp_tick_counter	ticks;
	chord_key		chord[kChord];
	unsigned		count, down;		// Keys in the chord, and how many of them are held
	unsigned		turn;				// Steps played since the chord started
	unsigned		seed;
	unsigned		latch_was;

	// The motion
	double			note_at;			// When the newest note sounds, in song beats
	float			note_len;			// ... and how long its step is
	int				cycle;				// The cycle S&H's value is for
	float			held;
	unsigned		notes;				// Notes so far
	int				sent;				// The last value sent, -1 for none
	unsigned		sent_as, chan;
	unsigned		target, asked, have_target, wait, settle, moving;
} motionarp_state;

static void motionarp_reset(void* state)
{
	motionarp_state* st = (motionarp_state*)state;
	unsigned settle = st->settle;
	memset(st, 0, sizeof(*st));
	st->settle = settle;
	st->seed = 0x2545F491u;
	st->sent = -1;
	st->cycle = -0x7FFFFFFF;
	mp_ticks_reset(&st->ticks);
}

static void motionarp_init(void* state, const mp_init_info* info)
{
	motionarp_reset(state);
	((motionarp_state*)state)->settle = (unsigned)(info->sample_rate / 3.0f);
}

// Controllers that aren't for modulating: bank select, data entry, RPN and NRPN
static unsigned cc_reserved(unsigned cc)
{
	return cc == 6u  ||  cc == 32u  ||  cc == 38u  ||  (96u <= cc  &&  cc <= 101u)  ||  119u < cc;
}

// sin(2 pi x) for x in 0..1, near enough for a controller
static float sine1(float x)
{
	float y = 2.0f * x - 1.0f;
	y = 4.0f * y * (1.0f - ((y < 0.0f) ? -y : y));
	return -(0.225f * (y * ((y < 0.0f) ? -y : y) - y) + y);
}

// A key leaves the chord
static void chord_remove(motionarp_state* st, unsigned i)
{
	st->down -= st->chord[i].down;
	for (unsigned j = i; j + 1u < st->count; j++)
		st->chord[j] = st->chord[j + 1u];
	st->count--;
}

// The chord's keys from the lowest up (into `order`, as indexes)
static void chord_sorted(const motionarp_state* st, unsigned char* order)
{
	for (unsigned i = 0; i < st->count; i++)
	{
		unsigned j = i;
		for (; 0u < j  &&  st->chord[i].note < st->chord[order[j - 1u]].note; j--)
			order[j] = order[j - 1u];
		order[j] = (unsigned char)i;
	}
}

static void motionarp_process(void* state, mp_note_block* blk)
{
	motionarp_state* st = (motionarp_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	float bps = tgm_bps(tr);
	float one_block = (float)blk->frames * bps;
	unsigned latch = tgm_on(p[kLatch]);

	// Latch off: the keys that were only latched go
	if (st->latch_was  &&  !latch)
		for (unsigned i = st->count; 0u < i; i--)
			if (!st->chord[i - 1u].down)
				chord_remove(st, i - 1u);
	st->latch_was = latch;

	// The keys. (They change the chord for the whole block: a step that
	// falls earlier in the same block as a new key plays the new chord.)
	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		int at = -1;
		for (unsigned i = 0; i < st->count; i++)
			if (st->chord[i].note == evt->note  &&  st->chord[i].chan == evt->channel)
				at = (int)i;
		if (evt->type != MP_NOTE_ON)
		{
			if (0 <= at  &&  st->chord[at].down)
			{
				st->chord[at].down = 0;
				st->down--;
				if (!latch)
					chord_remove(st, (unsigned)at);
			}
			continue;
		}
		// Latched, and this is the first key of a new chord: the old one goes
		if (latch  &&  st->down == 0u)
			st->count = 0;
		else if (0 <= at)
			chord_remove(st, (unsigned)at);			// Played again: it moves to the end
		if (st->count == 0u)
			st->turn = 0;
		if (st->count < kChord)
		{
			st->chord[st->count++] = (chord_key){ evt->note, evt->velocity, evt->channel, 1 };
			st->down++;
			st->chan = evt->channel;
		}
	}

	// The arp
	float rate = tgm_div(p[kRate]);
	float len = tgm_clampf(p[kGate], 0.1f, 1.0f) * rate;
	float late = (2.0f * tgm_clampf(p[kSwing], 0.5f, 0.75f) - 1.0f) * rate;		// How late the off-steps are
	unsigned mode = tgm_choice(p[kMode], 5u), octaves = tgm_choice(p[kOctaves], 4u);
	if (octaves == 0u)
		octaves = 1u;
	unsigned short offsets[16];
	int index[16];
	unsigned ticks = mp_clock_ticks(tr, blk->frames, (double)rate, &st->ticks, offsets, index, 16);
	unsigned char order[kChord];
	if (st->count)
		chord_sorted(st, order);

	for (unsigned k = 0; st->count  &&  k < ticks; k++)
	{
		// (One block late, so the controller's value for the note gets there first)
		float when = (float)offsets[k] * bps + ((index[k] & 1) ? late : 0.0f) + one_block;
		unsigned span = st->count * octaves, first = 0, last = 0;
		if (mode == mode_chord)
		{
			first = 0;
			last = st->count - 1u;
		}
		else
		{
			unsigned pick = st->turn % span;
			if (mode == mode_down)
				pick = span - 1u - pick;
			else if (mode == mode_updown  &&  1u < span)
			{
				pick = st->turn % (2u * span - 2u);
				if (span <= pick)
					pick = 2u * span - 2u - pick;
			}
			else if (mode == mode_random)
				pick = (unsigned)(tgm_rnd(&st->seed) * (float)span) % span;
			first = last = pick;
		}
		// A rest: the step is skipped, and the arp moves on as if it had played.
		// (At 100% no number is drawn, so Random plays just as it did before Chance.)
		if (p[kChance] < 1.0f  &&  p[kChance] <= tgm_rnd(&st->seed))
		{
			st->turn++;
			continue;
		}
		for (unsigned pick = first; pick <= last; pick++)
		{
			unsigned octave = (mode == mode_chord) ? st->turn % octaves : pick / st->count;
			const chord_key* key = &st->chord[(mode == mode_played  ||  mode == mode_chord) ? pick % st->count : order[pick % st->count]];
			int note = (int)key->note + 12 * (int)octave;
			if (note <= 127)
				tgm_add(&st->pool, when, len, note, key->vel, key->chan, 0, 0);
		}
		st->turn++;
		st->notes++;
		st->note_at = tr->beat_pos + (double)when;
		st->note_len = rate;
	}
	tgm_run(&st->pool, blk, 0, blk->frames, bps);

	// The motion: where its shape is at the start of the next block, which
	// is when what's sent now takes effect
	unsigned rate_choice = tgm_choice(p[kCCRate], 6u), shape = tgm_choice(p[kShape], 4u);
	double then = tr->beat_pos + (double)one_block;
	float x;
	int cycle;
	if (rate_choice == 0u)
	{
		// Once a note: 0 as the note starts, 1 a step later (and until the next)
		cycle = (int)(st->notes & 0xFFFFu);
		x = (st->notes == 0u) ? 1.0f : tgm_clampf((float)(then - st->note_at) / st->note_len, 0.0f, 1.0f);
	}
	else
	{
		double turns = then / (double)k_ccrate_beats[rate_choice];
		cycle = mp_floor_int(turns);
		x = (float)(turns - (double)cycle);
	}
	if (cycle != st->cycle)
	{
		st->held = 2.0f * tgm_rnd(&st->seed) - 1.0f;
		st->cycle = cycle;
	}
	float y;
	switch (shape)
	{
		case shape_fall:	y = 1.0f - 2.0f * x; break;
		case shape_rise:	y = 2.0f * x - 1.0f; break;
		case shape_sine:	y = sine1(x); break;
		case shape_tri:		y = (x < 0.5f) ? 4.0f * x - 1.0f : 3.0f - 4.0f * x; break;
		default:			y = st->held; break;
	}
	float level = tgm_clampf(p[kCenter] + 0.5f * p[kDepth] * y, 0.0f, 1.0f);

	// Where to. A change of Dest or CC waits for the knob to rest, and
	// nothing is sent meanwhile, so the numbers on the way are left alone.
	unsigned want_dest = tgm_choice(p[kDest], 2u);
	unsigned want_cc = (unsigned)tgm_clampf(p[kCC] + 0.5f, 1.0f, 119.0f);
	unsigned want = (want_dest << 8) | ((want_dest == dest_cc) ? want_cc : 0u);
	if (!st->have_target)
	{
		st->target = st->asked = want;		// As loaded: nothing to wait for
		st->have_target = 1;
	}
	else if (want != st->asked)
	{
		st->asked = want;
		st->wait = st->settle;
	}
	if (st->wait)
	{
		st->wait = (blk->frames < st->wait) ? st->wait - blk->frames : 0;
		if (st->wait)
			return;
		st->target = st->asked;
	}
	unsigned dest = st->target >> 8, cc = st->target & 0xFFu;
	if (dest == dest_cc  &&  cc_reserved(cc))
		return;

	// Depth at 0: nothing, but for Center once if it had been moving
	unsigned still = (p[kDepth] <= 0.0f);
	if (still  &&  !st->moving)
		return;

	int value = (int)(level * ((dest == dest_bend) ? 16383.0f : 127.0f) + 0.5f);
	unsigned as = st->target | (st->chan << 16);
	if (value == st->sent  &&  as == st->sent_as)
	{
		st->moving = !still;
		return;
	}
	unsigned ok = (dest == dest_cc) ? mp_cc_out(blk, 0, st->chan, cc, (unsigned)value)
				: mp_midi_out(blk, 0, st->chan, (dest == dest_bend) ? MP_MIDI_PITCH_BEND : MP_MIDI_CHANNEL_PRESSURE, 0, (unsigned)value);
	if (ok)
	{
		st->sent = value;
		st->sent_as = as;
		st->moving = !still;
	}
}

const mp_note_desc mp_motionarp_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.motionarp", "Motion Arp", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	sizeof(motionarp_state),
	motionarp_init, motionarp_reset, motionarp_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_ARPEGGIATOR,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_motionarp_desc);
