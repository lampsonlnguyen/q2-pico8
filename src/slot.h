/* SPDX-License-Identifier: GPL-3.0-or-later
 * Floppies and the disk insert, after Pocket Boy's cartridges (github.com/lampsonlnguyen/q2-boy):
 * Cover Flow shows each cart as a floppy with its label, and playing one drops the floppy
 * through a home computer's drive before the game starts. The scene is assets/slot-pc.q2s (made
 * by tools/make-disk-scene.py from a render of the computer); without it, plain covers. */
#ifndef Q2_SLOT_H
#define Q2_SLOT_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* text into target (Q2_WIDTH x Q2_HEIGHT, 0xRRGGBB); size 16, 20 or 24 */
    void (*text)(uint32_t *target, int x, int y, const char *s, uint32_t ink, int size);
    int (*text_width)(const char *s, int size);
    /* drain input: true when a press asks to skip */
    bool (*pump)(void);
} SlotHost;

/* Reads dir/slot-pc.q2s, unless a scene is already read. */
void slot_open(const char *dir, const SlotHost *host);
bool slot_ready(void);
/* A cart's floppy for Cover Flow, at most 140x116: art (0xAARRGGBB, w x h) as its label when
 * has_art, else a label with the title. out holds 140 x 116 pixels. */
void slot_dress(const uint32_t *art, unsigned w, unsigned h, bool has_art, const char *title,
                uint32_t *out, unsigned *out_w, unsigned *out_h);
/* Plays the insert over what the screen shows now. cover_rect: {x, y, w, h} of the floppy in
 * the middle of Cover Flow, where it starts; NULL starts it above the screen. Leaves the last
 * frame (the game on the monitor, the light on, "Loading...") on the screen. */
void slot_play(const uint32_t *art, unsigned w, unsigned h, bool has_art, const char *title,
               const int *cover_rect);
/* zlib's uncompress, through the player's miniz (covers.cpp). */
int q2_inflate(unsigned char *dest, unsigned long *dest_len, const unsigned char *src, unsigned long src_len);

#ifdef __cplusplus
}
#endif
#endif
