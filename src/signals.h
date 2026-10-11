#ifndef SIGNALS_H
#define SIGNALS_H

#include <stdbool.h>

void signals_init_interactive(void);
void signals_init_noninteractive(void);
void signals_reset_child(void);

bool signals_consume_sigchld(void);
bool signals_consume_sigint(void);
void signals_clear_sigint(void);

#endif
