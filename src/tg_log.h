//
//  tg_log.h
//  Messages for the bento's Plugins screen (its Developer tab), which shows
//  the newest eight from all plugins together.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  A message is 63 characters at most, and the host drops any past two a
//  block, so these are for things that happen once or rarely:
//
//  - TG_HELLO: each plugin says its name, version and build when it starts,
//    so a photo of the screen shows exactly which copy is on the card.
//  - tg_msg: a line built from text and numbers (the host has no printf),
//    for the probe plugins and for anything worth reporting.
//

#ifndef TG_LOG_H
#define TG_LOG_H

#include "1010music_plugin.h"

// The build, bumped whenever the plugins on main change. The version in each
// descriptor only moves with a release, so this is what tells two copies of
// "1.2.0" apart.
#define TG_BUILD	"2026.12.20"

static inline void tg_log(const mp_host_api* host, const char* message)
{
	if (host  &&  host->log)
		host->log(message);
}

// In init(): "Kit Glitch 1.2.0, build 2026.12.20"
#define TG_HELLO(info, name_and_version)	tg_log((info)->host, name_and_version ", build " TG_BUILD)

// A line of text and numbers, cut off at 63 characters
typedef struct
{
	char		text[64];
	unsigned	used;
} tg_msg;

static inline void tg_msg_start(tg_msg* line, const char* text)
{
	line->used = 0;
	while (*text  &&  line->used < 63u)
		line->text[line->used++] = *text++;
	line->text[line->used] = 0;
}

static inline void tg_msg_text(tg_msg* line, const char* text)
{
	while (*text  &&  line->used < 63u)
		line->text[line->used++] = *text++;
	line->text[line->used] = 0;
}

static inline void tg_msg_int(tg_msg* line, int value)
{
	char digits[12];
	unsigned count = 0, n = (value < 0) ? 0u - (unsigned)value : (unsigned)value;
	do
	{
		digits[count++] = (char)('0' + n % 10u);
		n /= 10u;
	} while (n);
	if (value < 0  &&  line->used < 63u)
		line->text[line->used++] = '-';
	while (count  &&  line->used < 63u)
		line->text[line->used++] = digits[--count];
	line->text[line->used] = 0;
}

static inline void tg_msg_hex(tg_msg* line, unsigned value, unsigned digits)
{
	while (digits  &&  line->used < 63u)
	{
		digits--;
		line->text[line->used++] = "0123456789ABCDEF"[(value >> (4u * digits)) & 15u];
	}
	line->text[line->used] = 0;
}

// " label" then a number: tg_msg_item(&line, " bpm", 120) adds " bpm120"
static inline void tg_msg_item(tg_msg* line, const char* label, int value)
{
	tg_msg_text(line, label);
	tg_msg_int(line, value);
}

#endif // TG_LOG_H
