//
//  fill.c
//  Fill (MIDI FX): plays a drum fill for you at the end of every few bars,
//  made from the drums the pattern is already using. Notes pass through.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  It listens to what the track plays and remembers the last eight
//  different notes (on a drum track, the pads in use). Then, for the last
//  Length of every Every bars, it plays a fill with them, a hit every Rate:
//
//    Roll      the newest note, over and over
//    Climb     up through the notes, lowest to highest, like toms
//    Fall      down through them
//    Scatter   any of them, at random
//    Build     the newest note, at half speed, then Rate, then double
//
//  Density is how many of the hits are played, and Crescendo how much it
//  grows from quiet to full across the fill. With Replace on (as it comes)
//  the pattern's own notes are left out while the fill plays; off, the fill
//  goes on top. Fill, a button, plays one for as long as you hold it,
//  whenever you like.
//
//  The automatic fills need the song to be playing: they're counted from
//  its bars. Every at Off leaves only the button.
//

#include "../tg_midi.h"

enum { kEvery, kLength, kRate, kStyle, kDensity, kCrescendo, kReplace, kFill, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "every",   "Every",    0.0f, 5.0f,  3.0f, mp_unit_choice,  mp_curve_linear },	// 4 bars
	{ "length",  "Length",   0.0f, 3.0f,  1.0f, mp_unit_choice,  mp_curve_linear },	// 1 beat
	{ "rate",    "Rate",     0.0f, 12.0f, 3.0f, mp_unit_choice,  mp_curve_linear },	// 1/16
	{ "style",   "Style",    0.0f, 4.0f,  1.0f, mp_unit_choice,  mp_curve_linear },	// Climb
	{ "density", "Density",  0.0f, 1.0f,  1.0f, mp_unit_percent, mp_curve_linear },
	{ "cresc",   "Crescend", 0.0f, 1.0f,  0.5f, mp_unit_percent, mp_curve_linear },
	{ "replace", "Replace",  0.0f, 1.0f,  1.0f, mp_unit_toggle,  mp_curve_linear },
	{ "fill",    "Fill",     0.0f, 1.0f,  0.0f, mp_unit_button,  mp_curve_linear },
};

static const char* const k_every_names[] = { "Off", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars" };
static const unsigned char k_every_bars[] = { 0, 1, 2, 4, 8, 16 };
static const char* const k_length_names[] = { "1/2 beat", "1 beat", "2 beats", "1 bar" };
static const char* const k_style_names[] = { "Roll", "Climb", "Fall", "Scatter", "Build" };
static const char* const* const k_choices[kParamCount] = { k_every_names, k_length_names, k_tgm_div_names, k_style_names, 0, 0, 0, 0 };
enum { style_roll, style_climb, style_fall, style_scatter, style_build };

#define kKit	8u

typedef struct
{
	unsigned char	note, vel, chan, spare;
} kit_note;

typedef struct
{
	tgm_pool		pool;
	tgm_keys		keys;
	mp_tick_counter	ticks;
	kit_note		kit[kKit];			// The notes in use, newest first
	unsigned		count;
	unsigned		seed;
	float			held;				// Beats the Fill button has been down
} fill_state;

static void fill_reset(void* state)
{
	fill_state* st = (fill_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
	mp_ticks_reset(&st->ticks);
}

static void fill_init(void* state, const mp_init_info* info)
{
	fill_reset(state);
}

// How far through a fill the song is at `pos` beats: 0 to 1, or less than 0 for not in one
static float fill_place(const mp_transport* tr, const float* p, double pos)
{
	unsigned bars = k_every_bars[tgm_choice(p[kEvery], 5u)];
	if (bars == 0u  ||  !tr->playing)
		return -1.0f;
	unsigned per_bar = tr->beats_per_bar ? tr->beats_per_bar : 4u;
	unsigned choice = tgm_choice(p[kLength], 3u);
	double cycle = (double)(bars * per_bar);
	double length = (choice == 0u) ? 0.5 : (choice == 1u) ? 1.0 : (choice == 2u) ? 2.0 : (double)per_bar;
	if (cycle < length)
		length = cycle;
	double into = pos - cycle * (double)mp_floor_int(pos / cycle) - (cycle - length);
	return (into < -1.0e-6) ? -1.0f : (float)((into < 0.0 ? 0.0 : into) / length);
}

static void fill_process(void* state, mp_note_block* blk)
{
	fill_state* st = (fill_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	float bps = tgm_bps(tr);
	unsigned button = tgm_on(p[kFill]), replace = tgm_on(p[kReplace]);
	unsigned at = 0;

	// The fill's hits, first, while the pool's clock is at the start of the
	// block. The clock runs at twice Rate, for Build's last third.
	float rate = tgm_div(p[kRate]), fine = 0.5f * rate;
	unsigned short offsets[16];
	int index[16];
	unsigned ticks = mp_clock_ticks(tr, blk->frames, (double)fine, &st->ticks, offsets, index, 16);
	unsigned style = tgm_choice(p[kStyle], 4u);

	// The kit from the lowest note up
	unsigned char order[kKit];
	for (unsigned i = 0; i < st->count; i++)
	{
		unsigned j = i;
		for (; 0u < j  &&  st->kit[i].note < st->kit[order[j - 1u]].note; j--)
			order[j] = order[j - 1u];
		order[j] = (unsigned char)i;
	}

	for (unsigned k = 0; st->count  &&  k < ticks; k++)
	{
		// How far through the fill: the song's, or for the button, a bar's worth and round again
		float x = fill_place(tr, p, (double)index[k] * (double)fine);
		if (button)
		{
			unsigned per_bar = tr->beats_per_bar ? tr->beats_per_bar : 4u;
			float turns = (st->held + (float)offsets[k] * bps) / (float)per_bar;
			x = turns - (float)mp_floor_int(turns);
		}
		if (x < 0.0f)
			continue;

		// Which of the fine ticks are hits: every other one, or for Build, every 4th, 2nd, then all
		unsigned every = (style != style_build) ? 2u : (x < 0.34f) ? 4u : (x < 0.67f) ? 2u : 1u;
		if (((unsigned)index[k] % every) != 0u  ||  p[kDensity] <= tgm_rnd(&st->seed))
			continue;
		unsigned pick = 0;
		if (style == style_climb  ||  style == style_fall)
		{
			pick = (unsigned)(x * (float)st->count);
			if (st->count <= pick)
				pick = st->count - 1u;
			pick = order[(style == style_fall) ? st->count - 1u - pick : pick];
		}
		else if (style == style_scatter)
			pick = (unsigned)(tgm_rnd(&st->seed) * (float)st->count) % st->count;
		const kit_note* hit = &st->kit[pick];
		float level = 1.0f - 0.6f * tgm_clampf(p[kCrescendo], 0.0f, 1.0f) * (1.0f - x);
		tgm_add(&st->pool, (float)offsets[k] * bps, 0.5f * fine * (float)every, hit->note, (float)hit->vel * level, hit->chan, 0, 0);
	}
	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned offset = tgm_offset(blk, evt);
		tgm_step(&st->pool, &st->keys, blk, at, offset, bps);
		at = (at < offset) ? offset : at;

		float played = 0.0f;
		unsigned up = tgm_key_up(&st->keys, evt->note, evt->channel, &played);
		tgm_release(&st->pool, up, played);
		if (evt->type != MP_NOTE_ON)
			continue;

		// Remember it: to the front of the kit, and out of wherever it was
		unsigned was = st->count;
		for (unsigned i = 0; i < st->count; i++)
			if (st->kit[i].note == evt->note  &&  st->kit[i].chan == evt->channel)
				was = i;
		if (was == st->count  &&  st->count < kKit)
			st->count++;
		for (unsigned i = (was < kKit) ? was : kKit - 1u; 0u < i; i--)
			st->kit[i] = st->kit[i - 1u];
		st->kit[0] = (kit_note){ evt->note, evt->velocity, evt->channel, 0 };

		// The pattern's note, unless a fill is taking its place. (A quarter
		// of a step early counts as in the fill.)
		double pos = tr->beat_pos + (double)offset * tr->beats_per_sample;
		unsigned filling = button  ||  0.0f <= fill_place(tr, p, pos + 0.25 * (double)tgm_div(p[kRate]));
		if (replace  &&  filling)
			continue;
		unsigned src = tgm_key_down(&st->keys, evt->note, evt->channel);
		tgm_add(&st->pool, (float)(offset - at) * bps, src ? TGM_HELD : 0.25f, evt->note, evt->velocity, evt->channel, evt->flags, src);
	}

	st->held = button ? st->held + (float)blk->frames * bps : 0.0f;
	tgm_step(&st->pool, &st->keys, blk, at, blk->frames, bps);
}

const mp_note_desc mp_fill_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.fill", "Fill", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(fill_state),
	fill_init, fill_reset, fill_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_GENERATOR,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_fill_desc);
