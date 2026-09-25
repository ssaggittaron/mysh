#ifndef LINE_EDITOR_H
#define LINE_EDITOR_H

#include "shell.h"

#include <stdbool.h>

typedef enum {
    READ_OK,
    READ_EOF,
    READ_INTERRUPTED,
    READ_ERROR
} ReadStatus;

ReadStatus line_editor_read(Shell *sh, bool secondary, char **out_line);

#endif
