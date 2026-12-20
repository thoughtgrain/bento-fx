//
//  ratchet.c
//  Ratchet (MIDI FX): turns each note into a roll.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Every note you play (or the sequencer plays) becomes Count hits. Pattern
//  says how they're laid out:
//
//    Even     one every Rate
//    Burst    all of them squeezed into one Rate
//    Euclid   Count hits spread as evenly as they'll go over eight Rates
//    Flam     25 ms apart, climbing to the played velocity: two is a flam,
//             three a drag, four a ruff
//
//  Ramp fades the hits out (left) or in (right). Pitch moves each hit up or
//  down by semitones, kept in the project's key. Gate is each hit's length,
//  as a share of the gap to the next. Chance is how many notes roll at all;
//  the rest play as they were.
//
//  Repeat keeps the pattern going for as long as the key is held (a note
//  repeat). Roll, a button, does that for every note while it's down,
//  whatever Chance says.
//
//  The hits play out even if you let go first (except with Repeat or Roll,
//  which stop when the key comes up).
//

#include "../tg_midi.h"

enum { kCount, kRate, kPattern, kRamp, kGate, kPitch, kChance, kRepeat, kRoll, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "count",   "Count",   1.0f,   8.0f,  3.0f,  mp_unit_int,     mp_curve_linear },
	{ "rate",    "Rate",    0.0f,   12.0f, 1.0f,  mp_unit_choice,  mp_curve_linear },	// 1/32
	{ "pattern", "Pattern", 0.0f,   3.0f,  0.0f,  mp_unit_choice,  mp_curve_linear },
	{ "ramp",    "Ramp",    -1.0f,  1.0f,  -0.4f, mp_unit_percent, mp_curve_linear },
	{ "gate",    "Gate",    0.1f,   1.0f,  0.5f,  mp_unit_percent, mp_curve_linear },
	{ "pitch",   "Pitch",   -12.0f, 12.0f, 0.0f,  mp_unit_int,     mp_curve_linear },
	{ "chance",  "Chance",  0.0f,   1.0f,  1.0f,  mp_unit_percent, mp_curve_linear },
	{ "repeat",  "Repeat",  0.0f,   1.0f,  0.0f,  mp_unit_toggle,  mp_curve_linear },
	{ "roll",    "Roll",    0.0f,   1.0f,  0.0f,  mp_unit_button,  mp_curve_linear },
};

static const char* const k_pattern_names[] = { "Even", "Burst", "Euclid", "Flam" };
static const char* const* const k_choices[kParamCount] = { 0, k_tgm_div_names, k_pattern_names, 0, 0, 0, 0, 0, 0 };
enum { pat_even, pat_burst, pat_euclid, pat_flam };

#define kTrains		8u
#define kSlots		8u				// Euclid: Rates in a cycle
#define kFlamSeconds	0.025f

// A roll in progress
typedef struct
{
	float			next;			// Beats until its next slot
	unsigned char	note, vel, chan, flags;
	unsigned char	slot;			// Slots gone by
	unsigned char	hits;			// Hits played
	unsigned char	on;
	unsigned char	held;			// Its key is still down
} train;

typedef struct
{
	tgm_pool	pool;
	tgm_keys	keys;
	train		trains[kTrains];
	unsigned	seed;
} ratchet_state;

static void ratchet_reset(void* state)
{
	ratchet_state* st = (ratchet_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
}

static void ratchet_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Ratchet 1.0.0");
	ratchet_reset(state);
}

// Play the trains' hits that fall in the next `span` beats
static void run_trains(ratchet_state* st, const mp_note_block* blk, float span, float bps)
{
	const float* p = blk->params;
	unsigned count = tgm_choice(p[kCount], 8u);
	if (count == 0u)
		count = 1u;
	unsigned pattern = tgm_choice(p[kPattern], 3u);
	float rate = tgm_div(p[kRate]);
	float flam = kFlamSeconds * 48000.0f * bps;
	unsigned again = tgm_on(p[kRepeat])  ||  tgm_on(p[kRoll]);
	float ramp = tgm_clampf(p[kRamp], -1.0f, 1.0f), gate = tgm_clampf(p[kGate], 0.1f, 1.0f);
	int pitch = tgm_int(p[kPitch]);

	// The gap between slots, and how many slots make a cycle
	float gap = (pattern == pat_burst) ? rate / (float)count : (pattern == pat_flam) ? flam : rate;
	unsigned cycle = (pattern == pat_euclid) ? kSlots : count;

	for (unsigned i = 0; i < kTrains; i++)
	{
		train* t = &st->trains[i];
		if (!t->on)
			continue;
		while (t->on  &&  t->next < span)
		{
			// Repeating, and the key's up: that was the last hit
			if (again  &&  !t->held  &&  t->hits)
			{
				t->on = 0;
				break;
			}
			unsigned s = t->slot % cycle;
			unsigned hit = (pattern != pat_euclid)  ||  ((s * count) % kSlots < count);
			if (hit)
			{
				// Where this hit is in its cycle, 0 (first) to 1 (last)
				unsigned k = t->hits % count;
				float place = (1u < count) ? (float)k / (float)(count - 1u) : 0.0f;
				float level = (pattern == pat_flam) ? 0.45f + 0.55f * place
							: (ramp < 0.0f) ? 1.0f + ramp * place : 1.0f - ramp * (1.0f - place);
				int note = (int)t->note + pitch * (int)k;
				if (pitch != 0)
					note = tgm_snap(blk->transport, note);
				// A flam's last hit is the note itself, and rings a little
				float len = (pattern == pat_flam  &&  k + 1u == count) ? 4.0f * flam : gate * gap;
				tgm_add(&st->pool, t->next, len, note, (float)t->vel * level, t->chan, t->flags, 0);
				t->hits++;
			}
			t->slot++;
			t->next += gap;
			// The cycle is done: around again while the key's held, if asked
			if (t->slot % cycle == 0u  &&  !(again  &&  t->held))
				t->on = 0;
		}
		t->next -= span;
	}
}

static void ratchet_process(void* state, mp_note_block* blk)
{
	ratchet_state* st = (ratchet_state*)state;
	const float* p = blk->params;
	float bps = tgm_bps(blk->transport);
	unsigned at = 0;

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned offset = tgm_offset(blk, evt);
		if (at < offset)
		{
			run_trains(st, blk, (float)(offset - at) * bps, bps);
			tgm_step(&st->pool, &st->keys, blk, at, offset, bps);
			at = offset;
		}

		// Either way, whatever this key was doing ends
		float played = 0.0f;
		unsigned up = tgm_key_up(&st->keys, evt->note, evt->channel, &played);
		tgm_release(&st->pool, up, played);
		for (unsigned i = 0; i < kTrains; i++)
			if (st->trains[i].note == evt->note  &&  st->trains[i].chan == evt->channel)
				st->trains[i].held = 0;
		if (evt->type != MP_NOTE_ON)
			continue;

		unsigned rolls = tgm_on(p[kRoll])  ||  tgm_rnd(&st->seed) < p[kChance];
		train* t = 0;
		for (unsigned i = 0; rolls  &&  i < kTrains  &&  !t; i++)
			if (!st->trains[i].on)
				t = &st->trains[i];
		if (t)
		{
			t->next = 0.0f;
			t->note = evt->note;
			t->vel = evt->velocity;
			t->chan = evt->channel;
			t->flags = evt->flags;
			t->slot = t->hits = 0;
			t->on = 1;
			t->held = 1;
		}
		else
			// Not rolling (or no room): the note plays as it was
			tgm_add(&st->pool, 0.0f, TGM_HELD, evt->note, evt->velocity, evt->channel, evt->flags,
					tgm_key_down(&st->keys, evt->note, evt->channel));
	}
	run_trains(st, blk, (float)(blk->frames - at) * bps, bps);
	tgm_step(&st->pool, &st->keys, blk, at, blk->frames, bps);
}

const mp_note_desc mp_ratchet_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.ratchet", "Ratchet", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(ratchet_state),
	ratchet_init, ratchet_reset, ratchet_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_ARPEGGIATOR,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_ratchet_desc);
