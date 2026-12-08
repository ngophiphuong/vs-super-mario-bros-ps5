/* ps5_menu.h - the Vietnamese options menu (Touchpad), drawn into the UI layer */
#ifndef PS5_MENU_H
#define PS5_MENU_H
#include <stdint.h>

enum { MK_UP = 1, MK_DOWN = 2, MK_LEFT = 4, MK_RIGHT = 8, MK_OK = 16, MK_BACK = 32, MK_PREV_TAB = 64, MK_NEXT_TAB = 128 };

void menu_open(void);
void menu_close(void);   /* app_menu_close calls it: the menu stops drawing */
int  menu_is_open(void);
/* keys: MK_* pressed this frame (with auto-repeat for the directions) */
void menu_input(unsigned keys);
void menu_draw(void);
void menu_set_info(const char *display_desc, int pro);
#endif
