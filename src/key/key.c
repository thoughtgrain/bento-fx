//
//  key.c
//  Key (MIDI FX): everything to do with the project's key. It keeps notes
//  in key, moves a pattern to the key you play, and adds a harmony.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Lock is for wrong notes: Snap moves a note that's out of key to the
//  nearest one that's in it, and Filter leaves it out.
//
//  Shift moves every note up or down by that many steps of the scale, so a
//  pattern keeps its shape and stays in key (a third up, a fifth down).
//
//  Follow, a latching button, lets you play that shift: the keys you play
//  stop sounding and transpose what the sequencer plays instead. Base is
//  the key that means "no change" (middle C); play the D above it and the
//  pattern moves up a step, and so on. With Hold on the shift stays when
//  you let go; with it off the pattern goes home. One pattern becomes a
//  chord progression you play with a finger.
//
//  Harmony adds a second voice in key (a third or a fifth above, an octave,
//  both for a triad, or below), or a whole chord: 7th and 9th stack thirds
//  on the triad, and Open spreads a triad wide (the fifth, and the third an
//  octave up). H Chance is how often, and H Level how loud it is next to
//  the note. Invert turns the chord over: at 1 its lowest note goes up an
//  octave, at 2 the lowest two, and so on.
//
//  A project with no scale counts as major for the steps, and Lock has
//  nothing to do.
//

#include "../tg_midi.h"

enum { kLock, kShift, kFollow, kHold, kBase, kHarmony, kHChance, kHLevel, kInvert, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "lock",    "Lock",     0.0f,   2.0f,   1.0f,  mp_unit_choice,  mp_curve_linear },	// Snap
	{ "shift",   "Shift",    -14.0f, 14.0f,  0.0f,  mp_unit_int,     mp_curve_linear },	// Scale steps
	{ "follow",  "Follow",   0.0f,   1.0f,   0.0f,  mp_unit_toggle,  mp_curve_linear },
	{ "hold",    "Hold",     0.0f,   1.0f,   1.0f,  mp_unit_toggle,  mp_curve_linear },
	{ "base",    "Base",     0.0f,   127.0f, 60.0f, mp_unit_int,     mp_curve_linear },
	{ "harmony", "Harmony",  0.0f,   9.0f,   1.0f,  mp_unit_choice,  mp_curve_linear },	// 3rd
	{ "hchance", "H Chance", 0.0f,   1.0f,   1.0f,  mp_unit_percent, mp_curve_linear },
	{ "hlevel",  "H Level",  0.0f,   1.0f,   0.7f,  mp_unit_percent, mp_curve_linear },
	{ "invert",  "Invert",   0.0f,   3.0f,   0.0f,  mp_unit_int,     mp_curve_linear },
};

static const char* const k_lock_names[] = { "Off", "Snap", "Filter" };
static const char* const k_harmony_names[] = { "Off", "3rd", "5th", "Octave", "Triad", "3rd Below", "Oct Below", "7th", "9th", "Open" };
static const char* const* const k_choices[kParamCount] = { k_lock_names, 0, 0, 0, 0, k_harmony_names, 0, 0, 0 };
enum { lock_off, lock_snap, lock_filter };
enum { harm_off, harm_third, harm_fifth, harm_octave, harm_triad, harm_third_below, harm_octave_below, harm_seventh, harm_ninth, harm_open };

typedef struct
{
	tgm_pool	pool;
	tgm_keys	keys;			// The keys that sound
	tgm_keys	steer;			// The keys that transpose (Follow)
	int			follow;			// Scale steps, from the last of those
	unsigned	seed;
} key_state;

static void key_reset(void* state)
{
	key_state* st = (key_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
}

static void key_init(void* state, const mp_init_info* info)
{
	key_reset(state);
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

// A note moved by that many steps of the scale. (One that's out of the
// scale starts from the scale note below it.)
static int move_steps(const mp_transport* tr, int note, int steps)
{
	for (int d = 0; d < 12  &&  !in_scale(tr, note); d++)
		note--;
	for (; 0 < steps  &&  note < 127; steps--)
		for (int d = 0; d < 12  &&  note < 127; d++)
			if (in_scale(tr, ++note))
				break;
	for (; steps < 0  &&  0 < note; steps++)
		for (int d = 0; d < 12  &&  0 < note; d++)
			if (in_scale(tr, --note))
				break;
	return note;
}

// How many steps of the scale it is from one note up (or down) to another
static int steps_between(const mp_transport* tr, int from, int to)
{
	int steps = 0;
	for (int n = from + 1; n <= to; n++)
		steps += (int)in_scale(tr, n);
	for (int n = to; n < from; n++)
		steps -= (int)in_scale(tr, n);
	return steps;
}

static void key_process(void* state, mp_note_block* blk)
{
	key_state* st = (key_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	float bps = tgm_bps(tr);
	unsigned follow = tgm_on(p[kFollow]), lock = tgm_choice(p[kLock], 2u);
	unsigned at = 0;
	if (!follow)
		st->follow = 0;

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned offset = tgm_offset(blk, evt);
		tgm_step(&st->pool, &st->keys, blk, at, offset, bps);
		at = (at < offset) ? offset : at;

		// A key up: its notes end. Or it was steering, and the shift goes
		// home unless it's held.
		float played = 0.0f;
		unsigned up = tgm_key_up(&st->keys, evt->note, evt->channel, &played);
		tgm_release(&st->pool, up, played);
		if (!up  &&  tgm_key_up(&st->steer, evt->note, evt->channel, &played)
				&&  !tgm_on(p[kHold])  &&  tgm_keys_down(&st->steer) == 0u)
			st->follow = 0;
		if (evt->type != MP_NOTE_ON)
			continue;

		// Follow: a played key transposes, and isn't heard
		if (follow  &&  (evt->flags & MP_NOTE_PERFORMED))
		{
			tgm_key_down(&st->steer, evt->note, evt->channel);
			st->follow = steps_between(tr, tgm_int(p[kBase]), evt->note);
			continue;
		}

		int note = evt->note;
		unsigned out = !tgm_in_key(tr, note);
		if (out  &&  lock == lock_filter)
			continue;
		int steps = tgm_int(p[kShift]) + st->follow;
		if (lock == lock_snap)
			note = tgm_snap(tr, note);
		if (steps != 0)
		{
			// (Lock off: a note that's out of key stays as far out of it)
			int below = move_steps(tr, note, 0);
			note = move_steps(tr, below, steps) + (note - below);
		}

		unsigned src = tgm_key_down(&st->keys, evt->note, evt->channel);
		float len = src ? TGM_HELD : 0.25f;

		// The chord: the note, and what Harmony adds to it
		int tones[5] = { note, -1, -1, -1, -1 };
		unsigned harmony = tgm_choice(p[kHarmony], 9u);
		if (harmony != harm_off  &&  tgm_rnd(&st->seed) < p[kHChance])
			switch (harmony)
			{
				case harm_third:		tones[1] = move_steps(tr, note, 2); break;
				case harm_fifth:		tones[1] = move_steps(tr, note, 4); break;
				case harm_octave:		tones[1] = note + 12; break;
				case harm_third_below:	tones[1] = move_steps(tr, note, -2); break;
				case harm_octave_below:	tones[1] = note - 12; break;
				case harm_open:			tones[1] = move_steps(tr, note, 4); tones[2] = move_steps(tr, note, 2) + 12; break;
				default:				// A triad, and for 7th and 9th the thirds stacked on it
					tones[1] = move_steps(tr, note, 2);
					tones[2] = move_steps(tr, note, 4);
					if (harmony == harm_seventh  ||  harmony == harm_ninth)
						tones[3] = move_steps(tr, note, 6);
					if (harmony == harm_ninth)
						tones[4] = move_steps(tr, note, 8);
					break;
			}

		// Invert: the lowest note goes up an octave, that many times
		unsigned chord = 0;
		for (unsigned h = 1; h < 5u; h++)
			chord |= (0 <= tones[h]  &&  tones[h] <= 127);
		for (unsigned turn = tgm_choice(p[kInvert], 3u); chord  &&  0u < turn; turn--)
		{
			unsigned lowest = 0;
			for (unsigned h = 1; h < 5u; h++)
				if (0 <= tones[h]  &&  tones[h] <= 127  &&  tones[h] < tones[lowest])
					lowest = h;
			if (tones[lowest] + 12 <= 127)
				tones[lowest] += 12;
		}

		float vel = (float)evt->velocity * tgm_clampf(p[kHLevel], 0.0f, 1.0f);
		tgm_add(&st->pool, 0.0f, len, tones[0], evt->velocity, evt->channel, evt->flags, src);
		for (unsigned h = 1; h < 5u; h++)
		{
			unsigned twice = 0;
			for (unsigned g = 0; g < h; g++)
				twice |= (tones[g] == tones[h]);
			if (0 <= tones[h]  &&  tones[h] <= 127  &&  !twice)
				tgm_add(&st->pool, 0.0f, len, tones[h], vel, evt->channel, evt->flags, src);
		}
	}
	tgm_step(&st->pool, &st->keys, blk, at, blk->frames, bps);
}

const mp_note_desc mp_key_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.key", "Key", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	sizeof(key_state),
	key_init, key_reset, key_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_CHORD,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_key_desc);
