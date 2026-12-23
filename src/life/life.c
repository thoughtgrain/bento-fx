//
//  life.c
//  Life (MIDI FX): a generator that grows its own patterns. A small grid
//  of cells lives by the rules of Conway's Game of Life, and every pass
//  across it is played as notes in the project's key.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The grid is 8 by 8. It's read a column at a time, one column every
//  Rate: each live cell in the column plays a note, the bottom row the
//  lowest. After the eighth column the cells live or die by their
//  neighbours (a live cell with two or three neighbours stays; a dead one
//  with exactly three comes alive; the edges wrap round), and the next
//  pass plays the new grid. Patterns drift, pulse, collide and settle.
//
//  The rows are steps of the scale from the note it starts from, Spread
//  steps apart. Voices is the most notes a column plays at once (the lowest
//  cells win). Evolve is how often the grid moves on after a pass: at 100%
//  every pass is new, lower holds a pattern for a few passes, and at 0 it's
//  frozen into a loop.
//
//  Chance is how likely each of those notes is to play: under 100% some
//  are left out, so a pattern that's settled into a loop still varies. The
//  grid itself isn't touched.
//
//  When the grid dies out, or stops changing, it's sown again at random:
//  Seed is how much of it starts alive. Reseed, a button, does that now.
//
//  What it starts from: the lowest key you hold, like an arpeggiator. With
//  no key held it starts from Note, while the song plays (or with Free on,
//  all the time). The input notes themselves aren't played.
//

#include "../tg_midi.h"

enum {kEvolve, kRate, kNote, kSpread, kVoices, kSeed, kGate, kVel, kChance, kReseed, kFree, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "evolve", "Evolve",   0.0f, 1.0f,   1.0f,   mp_unit_percent, mp_curve_linear },
	{ "rate",   "Rate",     0.0f, 12.0f,  3.0f,   mp_unit_choice,  mp_curve_linear },	// 1/16
	{ "note",   "Note",     0.0f, 127.0f, 48.0f,  mp_unit_int,     mp_curve_linear },
	{ "spread", "Step",   1.0f, 3.0f,   2.0f,   mp_unit_int,     mp_curve_linear },	// Scale steps a row
	{ "voices", "Voices",   1.0f, 4.0f,   2.0f,   mp_unit_int,     mp_curve_linear },
	{ "seed",   "Seed",     0.1f, 0.6f,   0.3f,   mp_unit_percent, mp_curve_linear },
	{ "gate",   "Gate",     0.1f, 1.0f,   0.6f,   mp_unit_percent, mp_curve_linear },
	{ "vel",    "Velocity", 1.0f, 127.0f, 100.0f, mp_unit_int,     mp_curve_linear },
	{ "chance", "Chance",   0.0f, 1.0f,   1.0f,   mp_unit_percent, mp_curve_linear },
	{ "reseed", "Reroll",   0.0f, 1.0f,   0.0f,   mp_unit_button,  mp_curve_linear },
	{ "free",   "Free",     0.0f, 1.0f,   0.0f,   mp_unit_toggle,  mp_curve_linear },
};

static const char* const* const k_choices[kParamCount] = { [kRate] = k_tgm_div_names };

#define kSize	8u

typedef struct
{
	tgm_pool		pool;
	mp_held_notes	held;
	mp_tick_counter	ticks;
	unsigned char	grid[kSize];		// A byte a column: bit r is row r, 0 the bottom
	unsigned char	before[kSize];		// The grid two generations back, to spot one that's stuck
	unsigned		seed;
	unsigned char	sown, reseed_was, stuck;
} life_state;

static void life_reset(void* state)
{
	life_state* st = (life_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
	mp_held_clear(&st->held);
	mp_ticks_reset(&st->ticks);
}

static void life_init(void* state, const mp_init_info* info)
{
	life_reset(state);
}

// Sow the grid at random: `share` of the cells alive
static void life_sow(life_state* st, float share)
{
	for (unsigned c = 0; c < kSize; c++)
	{
		st->grid[c] = 0;
		for (unsigned r = 0; r < kSize; r++)
			if (tgm_rnd(&st->seed) < share)
				st->grid[c] |= (unsigned char)(1u << r);
		st->before[c] = 0;
	}
	st->sown = 1;
	st->stuck = 0;
}

// One generation. Returns 0 if the grid is now empty, or the same as it
// was one or two generations ago (still, or blinking in place).
static unsigned life_step(life_state* st)
{
	unsigned char next[kSize];
	unsigned alive = 0, same = 1, same_before = 1;
	for (unsigned c = 0; c < kSize; c++)
	{
		next[c] = 0;
		for (unsigned r = 0; r < kSize; r++)
		{
			unsigned around = 0;
			for (unsigned dc = kSize - 1u; dc <= kSize + 1u; dc++)
				for (unsigned dr = kSize - 1u; dr <= kSize + 1u; dr++)
					if (dc != kSize  ||  dr != kSize)
						around += (st->grid[(c + dc) % kSize] >> ((r + dr) % kSize)) & 1u;
			unsigned live = (st->grid[c] >> r) & 1u;
			if (around == 3u  ||  (live  &&  around == 2u))
				next[c] |= (unsigned char)(1u << r);
		}
		alive |= next[c];
		same &= (next[c] == st->grid[c]);
		same_before &= (next[c] == st->before[c]);
	}
	for (unsigned c = 0; c < kSize; c++)
	{
		st->before[c] = st->grid[c];
		st->grid[c] = next[c];
	}
	return alive  &&  !same  &&  !same_before;
}

static void life_process(void* state, mp_note_block* blk)
{
	life_state* st = (life_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	float bps = tgm_bps(tr);

	mp_held_update(&st->held, blk);
	unsigned char order[MP_MAX_HELD];
	unsigned held = mp_held_sorted(&st->held, order);

	float share = tgm_clampf(p[kSeed], 0.1f, 0.6f);
	if (tgm_pressed(&st->reseed_was, p[kReseed])  ||  !st->sown)
		life_sow(st, share);

	float rate = tgm_div(p[kRate]);
	float len = tgm_clampf(p[kGate], 0.1f, 1.0f) * rate;
	int spread = tgm_int(p[kSpread]);
	unsigned voices = tgm_choice(p[kVoices], 4u);
	unsigned short offsets[16];
	int index[16];
	unsigned ticks = mp_clock_ticks(tr, blk->frames, (double)rate, &st->ticks, offsets, index, 16);
	unsigned running = held  ||  tr->playing  ||  tgm_on(p[kFree]);

	for (unsigned k = 0; running  &&  k < ticks; k++)
	{
		unsigned column = (unsigned)(((index[k] % (int)kSize) + (int)kSize) % (int)kSize);

		// A new pass: the grid moves on (and is sown again once it's been stuck for two passes)
		if (column == 0u  &&  tgm_rnd(&st->seed) < p[kEvolve])
		{
			st->stuck = life_step(st) ? 0 : (unsigned char)(st->stuck + 1u);
			if (2u <= st->stuck)
				life_sow(st, share);
		}

		int base = held ? (int)st->held.note[order[0]] : tgm_int(p[kNote]);
		float vel = held ? (float)st->held.velocity[order[0]] : p[kVel];
		unsigned chan = held ? st->held.channel[order[0]] : 0u;
		unsigned played = 0;
		for (unsigned r = 0; r < kSize  &&  played < voices; r++)
		{
			if (!((st->grid[column] >> r) & 1u))
				continue;
			int note = tgm_move_steps(tr, base, (int)r * spread);
			// (At 100% no number is drawn, so the grid grows just as it did before Chance)
			if (note <= 127  &&  (1.0f <= p[kChance]  ||  tgm_rnd(&st->seed) < p[kChance]))
				tgm_add(&st->pool, (float)offsets[k] * bps, len, note, vel, chan, 0, 0);
			played++;
		}
	}
	tgm_run(&st->pool, blk, 0, blk->frames, bps);
}

const mp_note_desc mp_life_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.life", "Life", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	sizeof(life_state),
	life_init, life_reset, life_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_GENERATOR,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_life_desc);
