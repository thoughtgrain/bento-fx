//
//  feel.c
//  Feel (MIDI FX): the timing and touch of what you play. It tightens
//  playing onto the grid as you play it, or loosens a stiff sequence.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Grid holds each note until the next grid line, so what reaches the
//  instrument is in time. It can only make a note later, never earlier, so
//  Forgive decides about notes that were a little late already: within that
//  share of a grid step after a line, a note plays at once instead of
//  waiting for the next line.
//
//  Swing pushes every other grid line later (50% is straight). It moves
//  sequenced notes too, since they sit on those lines.
//
//  Loosen makes each note up to 30 ms late, at random. Vel Rand scatters the
//  velocities, and Vel Crv squeezes them toward a medium touch (left) or
//  spreads them apart (right). Chance lets only that share of the notes
//  through. Length, above zero, gives every note the same length: that many
//  grid steps (16ths with Grid off).
//
//  Accent leans on some places in the bar: the downbeat, the backbeats (2
//  and 4), the offbeats (the "and"s) or every beat. Acc Amt is how hard:
//  notes there get louder and the rest quieter. Where Vel Rand scatters,
//  this is on purpose.
//
//  Wave is a slow shape laid over the bar: nothing at its start, most in
//  the middle, nothing again at the end, over Wave (a beat, two, a bar or
//  two bars). Wv Time makes notes later by that shape (up to a 16th), so
//  the playing drags into the middle of the bar and catches up. Wv Vel
//  makes them louder there (right) or quieter (left), and Wv Pitch moves
//  them up or down by up to that many semitones, kept in the project's key.
//
//  A note keeps its length: its note-off is as late as its note-on was.
//

#include "../tg_midi.h"

enum { kGrid, kForgive, kSwing, kLoosen, kVelRand, kVelCurve, kLength, kChance, kAccent, kAccAmt, kWave, kWaveTime, kWaveVel, kWavePitch, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "grid",    "Grid",     0.0f,  5.0f,  3.0f,  mp_unit_choice,  mp_curve_linear },	// 1/16
	{ "forgive", "Forgive",  0.0f,  0.5f,  0.25f, mp_unit_percent, mp_curve_linear },
	{ "swing",   "Swing",    0.5f,  0.75f, 0.5f,  mp_unit_percent, mp_curve_linear },
	{ "loosen",  "Loosen",   0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "velrand", "Vel Rand", 0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "velcrv",  "Vel Crv",  -1.0f, 1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "length",  "Length",   0.0f,  2.0f,  0.0f,  mp_unit_none,    mp_curve_linear },	// Grid steps; 0 = as played
	{ "chance",  "Chance",   0.0f,  1.0f,  1.0f,  mp_unit_percent, mp_curve_linear },
	{ "accent",  "Accent",   0.0f,  3.0f,  0.0f,  mp_unit_choice,  mp_curve_linear },
	{ "accamt",  "Acc Amt",  0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "wave",    "Wave",     0.0f,  3.0f,  2.0f,  mp_unit_choice,  mp_curve_linear },	// 1 bar
	{ "wtime",   "Wv Time",  0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "wvel",    "Wv Vel",   -1.0f, 1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "wpitch",  "Wv Pitch", -12.0f, 12.0f, 0.0f, mp_unit_int,     mp_curve_linear },
};

static const char* const k_grid_names[] = { "Off", "1/8", "1/8t", "1/16", "1/16t", "1/32" };
static const float k_grid_beats[] = { 0.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f };
static const char* const k_accent_names[] = { "Downbeat", "Backbeat", "Offbeat", "Beats" };
static const char* const k_wave_names[] = { "1 beat", "2 beats", "1 bar", "2 bars" };
static const char* const* const k_choices[kParamCount] = { k_grid_names, 0, 0, 0, 0, 0, 0, 0, k_accent_names, 0, k_wave_names, 0, 0, 0 };
enum { acc_down, acc_back, acc_off, acc_beats };

#define kLoosenSeconds	0.03f

typedef struct
{
	tgm_pool	pool;
	tgm_keys	keys;
	unsigned	seed;
} feel_state;

static void feel_reset(void* state)
{
	feel_state* st = (feel_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
}

static void feel_init(void* state, const mp_init_info* info)
{
	feel_reset(state);
}

// How long a note at `pos` (beats) waits for its grid line
static float grid_wait(double pos, float grid, float forgive, float swing)
{
	if (grid <= 0.0f)
		return 0.0f;
	double lines = pos / (double)grid;
	int index = mp_floor_int(lines);
	float into = (float)(lines - (double)index);			// 0..1 past line `index`
	// Odd lines sit later by the swing (as a share of a step)
	float late = (index & 1) ? swing : 0.0f, late_next = (index & 1) ? 0.0f : swing;
	if (into < late)
		return (late - into) * grid;						// Before this line's swung place: wait for it
	if (into - late <= forgive)
		return 0.0f;										// Just after it: close enough
	return (1.0f + late_next - into) * grid;				// Wait for the next line
}

static void feel_process(void* state, mp_note_block* blk)
{
	feel_state* st = (feel_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	float bps = tgm_bps(tr);
	float grid = k_grid_beats[tgm_choice(p[kGrid], 5u)];
	float forgive = tgm_clampf(p[kForgive], 0.0f, 0.5f);
	float swing = 2.0f * (tgm_clampf(p[kSwing], 0.5f, 0.75f) - 0.5f);		// 0..0.5 of a step
	float fixed = tgm_clampf(p[kLength], 0.0f, 2.0f) * ((0.0f < grid) ? grid : 0.25f);
	unsigned at = 0;

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned offset = tgm_offset(blk, evt);
		tgm_step(&st->pool, &st->keys, blk, at, offset, bps);
		at = (at < offset) ? offset : at;

		float played = 0.0f;
		unsigned up = tgm_key_up(&st->keys, evt->note, evt->channel, &played);
		tgm_release(&st->pool, up, played);
		if (evt->type != MP_NOTE_ON  ||  p[kChance] <= tgm_rnd(&st->seed))
			continue;

		float wait = grid_wait(tr->beat_pos + (double)offset * tr->beats_per_sample, grid, forgive, swing);
		wait += tgm_clampf(p[kLoosen], 0.0f, 1.0f) * tgm_rnd(&st->seed) * kLoosenSeconds * 48000.0f * bps;

		// The wave: 0 at the start of its span, 1 in the middle, 0 at the end
		unsigned bar = tr->beats_per_bar ? tr->beats_per_bar : 4u;
		unsigned wave_choice = tgm_choice(p[kWave], 3u);
		double wave_span = (wave_choice == 0u) ? 1.0 : (wave_choice == 1u) ? 2.0 : (double)bar * ((wave_choice == 2u) ? 1.0 : 2.0);
		double turns = (tr->beat_pos + (double)offset * tr->beats_per_sample + (double)wait) / wave_span;
		float x = (float)(turns - (double)mp_floor_int(turns));
		x = (x < 0.5f) ? 2.0f * x : 2.0f - 2.0f * x;
		float wave = x * x * (3.0f - 2.0f * x);
		wait += wave * tgm_clampf(p[kWaveTime], 0.0f, 1.0f) * 0.25f;
		int note = evt->note, lift = tgm_int(wave * p[kWavePitch]);
		if (lift != 0)
			note = tgm_snap(tr, note + lift);

		// Velocity: the curve around a medium touch (80), then the scatter
		float vel = (float)evt->velocity;
		float curve = tgm_clampf(p[kVelCurve], -1.0f, 1.0f);
		vel = 80.0f + (vel - 80.0f) * ((curve < 0.0f) ? 1.0f + curve : 1.0f + 1.5f * curve);
		// The accent: where the note lands, to the nearest eighth
		float amount = tgm_clampf(p[kAccAmt], 0.0f, 1.0f);
		if (0.0f < amount)
		{
			double eighths = 2.0 * (tr->beat_pos + (double)offset * tr->beats_per_sample + (double)wait);
			int e = mp_floor_int(eighths + 0.5);
			unsigned near = (eighths - (double)e < 0.2)  &&  ((double)e - eighths < 0.2);
			unsigned per_bar = tr->beats_per_bar ? tr->beats_per_bar : 4u;
			int beat = ((e >> 1) % (int)per_bar + (int)per_bar) % (int)per_bar;
			unsigned on_beat = !(e & 1), accent = tgm_choice(p[kAccent], 3u);
			unsigned hit = near  &&  ((accent == acc_down) ? (on_beat  &&  beat == 0)
									: (accent == acc_back) ? (on_beat  &&  (beat & 1))
									: (accent == acc_off) ? !on_beat : on_beat);
			vel *= hit ? 1.0f + 0.35f * amount : 1.0f - 0.55f * amount;
		}
		vel *= 1.0f + 0.6f * wave * tgm_clampf(p[kWaveVel], -1.0f, 1.0f);
		vel += tgm_clampf(p[kVelRand], 0.0f, 1.0f) * 50.0f * (2.0f * tgm_rnd(&st->seed) - 1.0f);

		unsigned src = tgm_key_down(&st->keys, evt->note, evt->channel);
		float len = (0.0f < fixed) ? fixed : src ? TGM_HELD : 0.25f;
		tgm_add(&st->pool, wait, len, note, vel, evt->channel, evt->flags, (0.0f < fixed) ? 0u : src);
	}
	tgm_step(&st->pool, &st->keys, blk, at, blk->frames, bps);
}

const mp_note_desc mp_feel_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.feel", "Feel", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	sizeof(feel_state),
	feel_init, feel_reset, feel_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_OTHER,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_feel_desc);
