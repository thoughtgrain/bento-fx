//
//  tg_ks.h
//  Plucked strings (Karplus-Strong) at half the sample rate, shared by Tone
//  Ring and Six String.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  A string is a delay line one period long with a gentle low-pass in the
//  loop: y = g * ((1 - d) x + d x[-1]) + drive, where x is the line's output
//  a period ago. The low-pass delays the loop by d samples, so the line is
//  set d shorter to keep the pitch true.
//
//  The strings run at 24 kHz to halve their cost: the loop's low-pass keeps
//  their harmonics well under 12 kHz anyway. tg_ks_down turns a block of
//  input into 24 kHz ticks (a 1/4, 1/2, 1/4 half-band filter, then every
//  second frame), and tg_ks_up turns the strings' ticks back into frames by
//  linear interpolation, a tick and a half late (31 us). Both keep their
//  place across blocks of any size, odd ones included.
//

#ifndef TG_KS_H
#define TG_KS_H

#include "tg_dsp.h"

typedef struct
{
	unsigned	ph;				// 1 when a pair of frames is half in
	float		acc;			// The first frame of that pair
	float		half;			// The half-band filter's last input
	float		p1[2], p2[2];	// The last two output ticks, per side
} tg_ks_rate;

// Input frames (mono) to ticks; returns how many (n / 2, give or take one)
static inline unsigned tg_ks_down(tg_ks_rate* rt, const float* in, unsigned n, float* ticks)
{
	unsigned m = 0;
	unsigned ph = rt->ph;
	float acc = rt->acc, half = rt->half;
	for (unsigned i = 0; i < n; i++)
	{
		if (!ph)
		{
			acc = in[i];
			ph = 1u;
		}
		else
		{
			ticks[m++] = 0.25f * (half + in[i]) + 0.5f * acc;
			half = in[i];
			ph = 0u;
		}
	}
	rt->acc = acc;
	rt->half = half;
	return m;
}

// The same from a stereo pair: their mono sum to ticks, and the input's
// energy (sum of squares, both sides) added into *energy
static inline unsigned tg_ks_down2(tg_ks_rate* rt, const float* in_l, const float* in_r, unsigned n, float* ticks,
								   float* energy)
{
	unsigned m = 0;
	unsigned ph = rt->ph;
	float acc = rt->acc, half = rt->half, e = 0.0f;
	for (unsigned i = 0; i < n; i++)
	{
		float l = in_l[i], r = in_r[i];
		float x = 0.5f * (l + r);
		e += l * l + r * r;
		if (!ph)
		{
			acc = x;
			ph = 1u;
		}
		else
		{
			ticks[m++] = 0.25f * (half + x) + 0.5f * acc;
			half = x;
			ph = 0u;
		}
	}
	rt->acc = acc;
	rt->half = half;
	*energy += e;
	return m;
}

// The strings' ticks back to frames, into out (n frames per side). Call with
// the same n as tg_ks_down, and only after it: it uses the phase that call
// started from (ph0).
static inline void tg_ks_up(tg_ks_rate* rt, unsigned ph0, const float* tl, const float* tr, unsigned n,
							float* out_l, float* out_r)
{
	float p1l = rt->p1[0], p2l = rt->p2[0], p1r = rt->p1[1], p2r = rt->p2[1];
	unsigned ph = ph0, k = 0;
	for (unsigned i = 0; i < n; i++)
	{
		if (!ph)
		{
			out_l[i] = 0.5f * (p1l + p2l);
			out_r[i] = 0.5f * (p1r + p2r);
			ph = 1u;
		}
		else
		{
			p2l = p1l;
			p2r = p1r;
			p1l = tl[k];
			p1r = tr[k];
			k++;
			out_l[i] = p2l;
			out_r[i] = p2r;
			ph = 0u;
		}
	}
	rt->p1[0] = tg_flush(p1l);
	rt->p2[0] = tg_flush(p2l);
	rt->p1[1] = tg_flush(p1r);
	rt->p2[1] = tg_flush(p2r);
	rt->ph = ph;
}

// Where a string reads: per ticks behind w, between r and r1 = r - 1
static inline unsigned tg_ks_tap(unsigned len, unsigned w, float per, float* fr)
{
	unsigned whole = (unsigned)per;
	*fr = per - (float)whole;
	int r = (int)w - (int)whole;
	return (unsigned)((r < 0) ? r + (int)len : r);
}

// One string over m ticks: reads per ticks behind the write index w (per at
// least 2, under len), adds drive[i] * kd, and pans its output into wl and
// wr with gains pl and pr. Returns its peak.
static inline float tg_ks_string(float* line, unsigned len, unsigned w, float per, float damp, float fb, float* zp,
								 const float* drive, float kd, unsigned m, float pl, float pr, float* wl, float* wr)
{
	float fr;
	unsigned r = tg_ks_tap(len, w, per, &fr);
	float b = line[(r == 0u) ? len - 1u : r - 1u];	// The sample before r; each read becomes the next b
	float z = *zp, peak = 0.0f;
	for (unsigned i = 0; i < m; i++)
	{
		float a = line[r];
		float out = a + (b - a) * fr;
		b = a;
		float s = out + (z - out) * damp;
		z = out;
		line[w] = tg_clamp(fb * s + drive[i] * kd, -1.5f, 1.5f);
		wl[i] += out * pl;
		wr[i] += out * pr;
		peak = fmaxf(peak, fabsf(out));
		if (++r == len)
			r = 0u;
		if (++w == len)
			w = 0u;
	}
	*zp = tg_flush(z);
	return peak;
}

// Two strings at once, the same as two tg_ks_string calls but with one pass
// over wl and wr, in stretches where no index wraps, and no peak. Each
// string has its own line, tap, loop gain and drive.
typedef struct
{
	float*			line;
	float			per, fb, pl, pr, kd;
	const float*	drive;
	float*			z;
} tg_ks_voice;

static inline void tg_ks_pair(tg_ks_voice* va, tg_ks_voice* vb, unsigned len, unsigned w, float damp, unsigned m,
							  float* wl, float* wr)
{
	float fa, fb_;
	unsigned ra = tg_ks_tap(len, w, va->per, &fa), rb = tg_ks_tap(len, w, vb->per, &fb_);
	float* la = va->line;
	float* lb = vb->line;
	float ba = la[(ra == 0u) ? len - 1u : ra - 1u], bb = lb[(rb == 0u) ? len - 1u : rb - 1u];
	float za = *va->z, zb = *vb->z;
	float ga = va->fb, gb = vb->fb, ka = va->kd, kb = vb->kd;
	float pla = va->pl, pra = va->pr, plb = vb->pl, prb = vb->pr;
	const float* da = va->drive;
	const float* db = vb->drive;
	unsigned i = 0;
	while (i < m)
	{
		// A stretch where no index wraps, so the loop just walks forward
		unsigned seg = m - i;
		if (len - ra < seg)
			seg = len - ra;
		if (len - rb < seg)
			seg = len - rb;
		if (len - w < seg)
			seg = len - w;
		const float* pa = la + ra;
		const float* pb = lb + rb;
		float* qa = la + w;
		float* qb = lb + w;
		for (unsigned k = 0; k < seg; k++, i++)
		{
			float a = pa[k], c = pb[k];
			float oa = a + (ba - a) * fa, ob = c + (bb - c) * fb_;
			ba = a;
			bb = c;
			float sa = oa + (za - oa) * damp, sb = ob + (zb - ob) * damp;
			za = oa;
			zb = ob;
			qa[k] = tg_clamp(ga * sa + da[i] * ka, -1.5f, 1.5f);
			qb[k] = tg_clamp(gb * sb + db[i] * kb, -1.5f, 1.5f);
			wl[i] += oa * pla + ob * plb;
			wr[i] += oa * pra + ob * prb;
		}
		ra += seg;
		rb += seg;
		w += seg;
		if (ra == len)
			ra = 0u;
		if (rb == len)
			rb = 0u;
		if (w == len)
			w = 0u;
	}
	*va->z = tg_flush(za);
	*vb->z = tg_flush(zb);
}

#endif
