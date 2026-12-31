#pragma once
#include <stdbool.h>
bool keyboard_init(void);
/* -1 means empty/error; releases and modifier keys return zero. */
int keyboard_poll(void);
bool keyboard_ready(void);
