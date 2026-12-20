//
//  tg_probe.h
//  The two probe plugins' shared part: it watches what the bento hands a
//  plugin and writes it to the Plugins screen's Developer tab, a line at a
//  time and only when something changes.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The lines (`who` is "PROBE fx" or "PROBE midi"):
//
//    who start sr48000 buf1024 build 2026.12.20     when it's loaded
//    who reset #2 at block 5120                     reset() was called
//    who block128 min32 max256 engaged1             block size, or the pad
//    who play1 state1 bpm120 key2 mask0AB5 jumps3   the transport and key
//    who notes on3 off3 last60 vel100 ch0 flags01   notes in the last 1/4 s
//    who x50 y50 switch0 mark1                      its own controls
//
//  state is MP_TRANSPORT_* (0 stopped, 1 playing, 2 count-in, 3 recording).
//  jumps counts the times the clock jumped (a start, a locate, a loop).
//  flags 01 is a note played live; 00 came from the sequencer.
//
//  It sends one line a block at most, a tenth of a second apart, so it
//  can't crowd out other plugins' messages for long.
//

#ifndef TG_PROBE_H
#define TG_PROBE_H

#include "tg_log.h"

enum { probe_start = 1, probe_reset = 2, probe_block = 4, probe_transport = 8, probe_notes = 16, probe_params = 32 };

#define kProbeSettle	12000u		// Frames of quiet before notes or controls are reported (1/4 s)
#define kProbeGap		4800u		// Frames between lines

typedef struct
{
	const mp_host_api*	host;
	float		sample_rate;
	unsigned	buffer_bytes;
	unsigned	pending;
	unsigned	blocks, resets;
	unsigned	since;						// Frames since the last line
	unsigned	frames, min_frames, max_frames, engaged;
	unsigned	playing, state, key, mask, jumps;
	int			bpm;
	unsigned	ons, offs, last_note, last_vel, last_chan, last_flags, note_wait;
	float		seen[4];
	unsigned	have_seen, param_wait;
} tg_probe;

static inline void tg_probe_init(tg_probe* pr, const mp_init_info* info)
{
	memset(pr, 0, sizeof(*pr));
	pr->host = info->host;
	pr->sample_rate = info->sample_rate;
	pr->buffer_bytes = info->buffer_bytes;
	pr->pending = probe_start;
	pr->since = kProbeGap;
	pr->min_frames = ~0u;
}

// reset() keeps what it has seen: it only notes that it was called
static inline void tg_probe_reset(tg_probe* pr)
{
	pr->resets++;
	pr->pending |= probe_reset;
}

static inline void tg_probe_run(tg_probe* pr, const char* who, const mp_transport* tr, unsigned frames,
	const mp_note_evt* notes, unsigned note_count, const float* params, unsigned engaged)
{
	pr->blocks++;

	// The block size and the pad
	// (reported when the smallest or largest size seen changes, not on
	// every block of a different size)
	if (frames < pr->min_frames  ||  pr->max_frames < frames  ||  engaged != pr->engaged)
		pr->pending |= probe_block;
	pr->frames = frames;
	pr->engaged = engaged;
	if (frames < pr->min_frames)
		pr->min_frames = frames;
	if (pr->max_frames < frames)
		pr->max_frames = frames;

	// The transport and the key
	int bpm = (int)(tr->tempo_bpm + 0.5f);
	if (tr->playing != pr->playing  ||  tr->state != pr->state  ||  tr->key_root != pr->key  ||  tr->scale_mask != pr->mask
		||  bpm != pr->bpm  ||  tr->clock_jumped)
		pr->pending |= probe_transport;
	pr->playing = tr->playing;
	pr->state = tr->state;
	pr->key = tr->key_root;
	pr->mask = tr->scale_mask;
	pr->bpm = bpm;
	pr->jumps += (tr->clock_jumped != 0);

	// Notes: counted until a quarter second has passed since the first
	for (unsigned n = 0; n < note_count; n++)
	{
		if (notes[n].type == MP_NOTE_ON)
		{
			pr->ons++;
			pr->last_note = notes[n].note;
			pr->last_vel = notes[n].velocity;
			pr->last_chan = notes[n].channel;
			pr->last_flags = notes[n].flags;
		}
		else
			pr->offs++;
	}
	if (pr->ons  ||  pr->offs)
	{
		pr->note_wait += frames;
		if (kProbeSettle <= pr->note_wait)
			pr->pending |= probe_notes;
	}

	// Its own controls: reported a quarter second after they stop moving
	unsigned moved = 0;
	for (unsigned k = 0; k < 4u; k++)
	{
		moved |= (params[k] != pr->seen[k]);
		pr->seen[k] = params[k];
	}
	if (moved  &&  pr->have_seen)
		pr->param_wait = kProbeSettle;
	else if (pr->param_wait)
	{
		pr->param_wait = (frames < pr->param_wait) ? pr->param_wait - frames : 0u;
		if (pr->param_wait == 0u)
			pr->pending |= probe_params;
	}
	pr->have_seen = 1;

	// One line, if one's due
	pr->since += frames;
	if (!pr->pending  ||  pr->since < kProbeGap)
		return;
	pr->since = 0;
	tg_msg line;
	tg_msg_start(&line, who);
	if (pr->pending & probe_start)
	{
		pr->pending &= ~(unsigned)probe_start;
		tg_msg_item(&line, " start sr", (int)pr->sample_rate);
		tg_msg_item(&line, " buf", (int)pr->buffer_bytes);
		tg_msg_text(&line, " build " TG_BUILD);
	}
	else if (pr->pending & probe_reset)
	{
		pr->pending &= ~(unsigned)probe_reset;
		tg_msg_item(&line, " reset #", (int)pr->resets);
		tg_msg_item(&line, " at block ", (int)pr->blocks);
	}
	else if (pr->pending & probe_block)
	{
		pr->pending &= ~(unsigned)probe_block;
		tg_msg_item(&line, " block", (int)frames);
		tg_msg_item(&line, " min", (int)pr->min_frames);
		tg_msg_item(&line, " max", (int)pr->max_frames);
		tg_msg_item(&line, " engaged", (int)engaged);
	}
	else if (pr->pending & probe_transport)
	{
		pr->pending &= ~(unsigned)probe_transport;
		tg_msg_item(&line, " play", (int)pr->playing);
		tg_msg_item(&line, " state", (int)pr->state);
		tg_msg_item(&line, " bpm", bpm);
		tg_msg_item(&line, " key", (int)pr->key);
		tg_msg_text(&line, " mask");
		tg_msg_hex(&line, pr->mask, 4);
		tg_msg_item(&line, " jumps", (int)pr->jumps);
	}
	else if (pr->pending & probe_notes)
	{
		pr->pending &= ~(unsigned)probe_notes;
		tg_msg_item(&line, " notes on", (int)pr->ons);
		tg_msg_item(&line, " off", (int)pr->offs);
		tg_msg_item(&line, " last", (int)pr->last_note);
		tg_msg_item(&line, " vel", (int)pr->last_vel);
		tg_msg_item(&line, " ch", (int)pr->last_chan);
		tg_msg_text(&line, " flags");
		tg_msg_hex(&line, pr->last_flags, 2);
		pr->ons = pr->offs = pr->note_wait = 0;
	}
	else
	{
		pr->pending &= ~(unsigned)probe_params;
		tg_msg_item(&line, " x", (int)(params[0] * 100.0f + 0.5f));
		tg_msg_item(&line, " y", (int)(params[1] * 100.0f + 0.5f));
		tg_msg_item(&line, " switch", (int)(params[2] + 0.5f));
		tg_msg_item(&line, " mark", (int)(params[3] + 0.5f));
	}
	tg_log(pr->host, line.text);
}

// The probes' controls: two knobs (X and Y on the pad), a latching button
// and a hold button. They do nothing but get reported.
#define TG_PROBE_PARAMS \
	{ "x",      "X",      0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear }, \
	{ "y",      "Y",      0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear }, \
	{ "switch", "Switch", 0.0f, 1.0f, 0.0f, mp_unit_toggle,  mp_curve_linear }, \
	{ "mark",   "Mark",   0.0f, 1.0f, 0.0f, mp_unit_button,  mp_curve_linear }

#endif // TG_PROBE_H
