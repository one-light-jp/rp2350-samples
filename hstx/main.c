// HSTX でテレビに映す: くるくる回るドーナツ
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "dvi.h"

#define AROUND 80       // 輪の 1 周を、いくつに分けるか
#define TUBE   32       // 管の 1 周を、いくつに分けるか
#define NEAR   256      // 奥から手前までを、何段階に分けるか

static float sa[AROUND], ca[AROUND], st[TUBE], ct[TUBE];
static uint16_t rainbow[AROUND][3];                     // 輪にそった色
typedef struct { int16_t x, y; float z; } point_t;
static point_t pt[AROUND][TUBE];
typedef struct { int16_t next; uint16_t color; } face_t;
static face_t face[AROUND * TUBE];                      // 四角形。奥にある物から順に描く
static int16_t first[NEAR];                             // 奥行きごとの、最初の四角形

static void background(uint16_t *p, int t) {
	for (int y = 0; y < DVI_H; y++) {
		uint16_t a = RGB(10, 14 + y / 8, 40 + y / 3), b = RGB(16, 24 + y / 7, 58 + y / 3);
		int v = (y + t / 2) / 20;
		for (int x = 0; x < DVI_W; x += 20) {
			uint16_t c = (x / 20 + v) & 1 ? a : b;
			for (int i = 0; i < 20; i++) *p++ = c;
		}
	}
}

static inline int lit(int c, int l, int w) { c = c * l / 256 + w; return c > 255 ? 255 : c; }

// 四角形を塗る。辺をたどって、行ごとの左端と右端を求める
static void __not_in_flash_func(quad)(uint16_t *img, const point_t *const p[4], uint16_t color) {
	static int16_t left[DVI_H], right[DVI_H];
	int top = p[0]->y, bottom = top;
	for (int i = 1; i < 4; i++) { if (p[i]->y < top) top = p[i]->y; if (p[i]->y > bottom) bottom = p[i]->y; }
	for (int y = top; y <= bottom; y++) left[y] = DVI_W, right[y] = 0;
	for (int i = 0; i < 4; i++) {
		const point_t *a = p[i], *b = p[(i + 1) & 3];
		if (a->y > b->y) { const point_t *t = a; a = b; b = t; }
		int n = b->y - a->y, x = (a->x << 16) + 0x8000, dx = n ? ((b->x - a->x) << 16) / n : 0;
		for (int y = a->y; y <= b->y; y++, x += dx) {
			int u = x >> 16;
			if (u < left[y]) left[y] = u;
			if (u > right[y]) right[y] = u;
		}
		if (b->x < left[b->y]) left[b->y] = b->x;
		if (b->x > right[b->y]) right[b->y] = b->x;
	}
	for (int y = top; y <= bottom; y++)
		for (uint16_t *q = img + y * DVI_W + left[y], *e = img + y * DVI_W + right[y]; q <= e; ) *q++ = color;
}

static void __not_in_flash_func(donut)(uint16_t *img, int t) {
	float ax = t * 0.021f, az = t * 0.013f;
	float sx = sinf(ax), cx = cosf(ax), sz = sinf(az), cz = cosf(az);
	float bx = sx * sz, by = -sx * cz, bz = cx;             // 輪の軸の向き (b)。x の軸と z の軸で回した後
	float bl = -0.5f * bx - 0.6f * by - 0.62f * bz;         // 光は、左上の手前から当てる
	memset(first, -1, sizeof first);
	for (int i = 0; i < AROUND; i++) {
		// 輪の中心から外への向き (o)。面の向きと場所は、o と b を混ぜるだけで決まる
		float y1 = sa[i] * cx, ox = ca[i] * cz - y1 * sz, oy = ca[i] * sz + y1 * cz, oz = sa[i] * sx;
		float ol = -0.5f * ox - 0.6f * oy - 0.62f * oz;
		for (int j = 0; j < TUBE; j++) {
			float c = ct[j], n = st[j], R = 2.0f + c, z = R * oz + n * bz, near = 1.0f / (z + 7.0f);
			point_t *p = &pt[i][j];
			p->x = (int)(160 + (R * ox + n * bx) * near * 230);
			p->y = (int)(120 + (R * oy + n * by) * near * 230);
			p->z = z;
			if (c * oz + n * bz > 0.45f) continue;          // 裏側は描かない
			float light = c * ol + n * bl;
			int l = light > 0 ? 60 + (int)(light * 195) : 60, w = light > 0.93f ? (int)((light - 0.93f) * 3000) : 0;
			int k = i * TUBE + j, d = (int)((3.2f - z) * (NEAR / 6.4f));
			face[k].color = RGB(lit(rainbow[i][0], l, w), lit(rainbow[i][1], l, w), lit(rainbow[i][2], l, w));
			face[k].next = first[d];
			first[d] = k;
		}
	}
	for (int d = 0; d < NEAR; d++)
		for (int k = first[d]; k >= 0; k = face[k].next) {
			int i = k / TUBE, j = k % TUBE, i2 = (i + 1) % AROUND, j2 = (j + 1) % TUBE;
			quad(img, (const point_t *const[]){ &pt[i][j], &pt[i2][j], &pt[i2][j2], &pt[i][j2] }, face[k].color);
		}
}

int main(void) {
	stdio_init_all();
	for (int i = 0; i < AROUND; i++) {
		sa[i] = sinf(i * 6.2831853f / AROUND), ca[i] = cosf(i * 6.2831853f / AROUND);
		int h = i * 6 * 256 / AROUND, s = h >> 8, f = h & 255;
		rainbow[i][0] = s == 0 || s == 5 ? 255 : s == 1 ? 255 - f : s == 4 ? f : 0;
		rainbow[i][1] = s == 1 || s == 2 ? 255 : s == 3 ? 255 - f : s == 0 ? f : 0;
		rainbow[i][2] = s == 3 || s == 4 ? 255 : s == 5 ? 255 - f : s == 2 ? f : 0;
	}
	for (int i = 0; i < TUBE; i++) st[i] = sinf(i * 6.2831853f / TUBE), ct[i] = cosf(i * 6.2831853f / TUBE);
	dvi_start();
	for (int t = 0; ; t++) {
		uint32_t t0 = time_us_32();
		uint16_t *img = dvi_back();
		background(img, t);
		donut(img, t);
		uint32_t us = time_us_32() - t0;
		dvi_flip();
		if (t % 120 == 0) printf("1 枚を描く時間: %lu us\n", (unsigned long)us);
	}
}
