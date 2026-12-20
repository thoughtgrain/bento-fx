//
//  probe.c
//  TG Probe: a test tool, not an effect. The sound passes through untouched,
//  and it keeps count of what the bento hands a plugin: the block size, the
//  transport and key, the notes it gets, and its own controls. Press its
//  Mark button and it writes them to the Plugins screen's Developer tab, in
//  four lines. By itself it only writes when it's loaded and when it's
//  reset. See tg_probe.h for the lines.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  It's for answering questions I can't answer on the desktop, such as
//  whether a track insert gets the notes a MIDI FX makes: put Ratchet in a
//  track's MIDI FX slot and this in its insert, play one note, press Mark,
//  and read "notes on3" (it does) or "notes on1" (it gets what you played).
//
//  It asks for a 1 KB buffer only to report what it's given.
//

#include <string.h>
#include "../tg_probe.h"

enum { kX, kY, kSwitch, kMark, kParamCount };

static const mp_param_desc k_params[kParamCount] = { TG_PROBE_PARAMS };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0 };

static void probe_init(void* state, const mp_init_info* info)
{
	tg_probe_init((tg_probe*)state, info);
}

static void probe_reset_fn(void* state)
{
	tg_probe_reset((tg_probe*)state);
}

static void probe_process(void* state, const mp_fx_block* blk)
{
	memmove(blk->out_l, blk->in_l, blk->frames * sizeof(float));
	memmove(blk->out_r, blk->in_r, blk->frames * sizeof(float));
	tg_probe_run((tg_probe*)state, "PROBE fx", blk->transport, blk->frames, blk->notes, blk->note_count, blk->params, blk->engaged);
}

const mp_fx_desc mp_probe_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.probe", "TG Probe", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kX, kY,
	sizeof(tg_probe), 1024,
	probe_init, probe_reset_fn, probe_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_OTHER,
};

MP_FX_ENTRY(mp_probe_desc);
