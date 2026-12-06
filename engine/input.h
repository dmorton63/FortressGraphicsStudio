#ifndef INPUT_H
#define INPUT_H

#include <stdint.h>

enum {
    KEY_NONE = 0,
    KEY_BACKSPACE = 8,
    KEY_TAB = 9,
    KEY_ENTER = 10,
    KEY_ESCAPE = 27,
    KEY_UP = 0x100,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_DELETE,
    KEY_F1,
};

struct mouse_state {
    int x;
    int y;
    int dx;
    int dy;
    int wheel; /* Signed wheel detents this frame; positive zooms in. */
    int left;
    int right;
    int left_pressed;
    int left_released;
};

void input_init(int screen_w, int screen_h);
void input_poll(void);
/* Clears per-frame edge flags and motion deltas. */
void input_end_frame(void);
int input_next_key(void);
int input_activity(void);
const struct mouse_state *input_mouse(void);

#endif
