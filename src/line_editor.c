#include "line_editor.h"
#include "signals.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

static void make_prompt(bool secondary, char *buf, size_t size) {
    if (secondary) {
        snprintf(buf, size, "> ");
        return;
    }
    char cwd[4096];
    if (getcwd(cwd, sizeof(cwd)) != NULL) {
        snprintf(buf, size, "%s$ ", cwd);
    } else {
        snprintf(buf, size, "$ ");
    }
}

static bool set_raw_mode(struct termios *orig) {
    if (tcgetattr(STDIN_FILENO, orig) == -1) {
        return false;
    }
    struct termios raw = *orig;
    raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_iflag &= ~(tcflag_t)(IXON | ICRNL);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    return tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == 0;
}

static void redraw(const char *prompt, const char *buf, size_t len, size_t pos) {
    write_all(STDERR_FILENO, "\r", 1);
    write_all(STDERR_FILENO, prompt, strlen(prompt));
    if (len > 0) {
        write_all(STDERR_FILENO, buf, len);
    }
    write_all(STDERR_FILENO, "\x1b[K", 3);

    if (pos < len) {
        char seq[32];
        int n = snprintf(seq, sizeof(seq), "\x1b[%zuD", len - pos);
        if (n > 0) {
            write_all(STDERR_FILENO, seq, (size_t)n);
        }
    }
}

static ssize_t read_char(char *ch) {
    for (;;) {
        ssize_t n = read(STDIN_FILENO, ch, 1);
        if (n == -1 && errno == EINTR) {
            if (signals_consume_sigint()) {
                errno = EINTR;
                return -1;
            }
            continue;
        }
        return n;
    }
}

static ReadStatus read_plain(char **out_line) {
    size_t cap = 128;
    size_t len = 0;
    char *buf = xmalloc(cap);

    for (;;) {
        char ch = '\0';
        ssize_t n = read(STDIN_FILENO, &ch, 1);
        if (n == -1) {
            if (errno == EINTR) {
                continue;
            }
            free(buf);
            return READ_ERROR;
        }
        if (n == 0) {
            if (len == 0) {
                free(buf);
                return READ_EOF;
            }
            break;
        }
        if (len + 2 >= cap) {
            cap *= 2;
            buf = xrealloc(buf, cap);
        }
        buf[len++] = ch;
        if (ch == '\n') {
            break;
        }
    }

    buf[len] = '\0';
    *out_line = buf;
    return READ_OK;
}

static ReadStatus read_interactive(bool secondary, char **out_line) {
    char prompt[4112];
    make_prompt(secondary, prompt, sizeof(prompt));

    struct termios orig;
    if (!set_raw_mode(&orig)) {
        return read_plain(out_line);
    }

    signals_clear_sigint();
    write_all(STDERR_FILENO, prompt, strlen(prompt));

    size_t cap = 128;
    size_t len = 0;
    size_t pos = 0;
    char *buf = xmalloc(cap);
    buf[0] = '\0';

    for (;;) {
        char c = '\0';
        ssize_t n = read_char(&c);
        if (n == -1) {
            tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig);
            free(buf);
            if (errno == EINTR) {
                write_all(STDERR_FILENO, "^C\n", 3);
                return READ_INTERRUPTED;
            }
            return READ_ERROR;
        }
        if (n == 0) {
            tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig);
            if (len == 0) {
                free(buf);
                return READ_EOF;
            }
            buf[len] = '\0';
            *out_line = buf;
            return READ_OK;
        }

        if (c == 3) {
            write_all(STDERR_FILENO, "^C\n", 3);
            tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig);
            free(buf);
            return READ_INTERRUPTED;
        }

        if (c == 4) {
            if (len == 0) {
                write_all(STDERR_FILENO, "\n", 1);
                tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig);
                free(buf);
                return READ_EOF;
            }
            continue;
        }

        if (c == 26 || c == 28) {
            continue;
        }

        if (c == '\r' || c == '\n') {
            write_all(STDERR_FILENO, "\n", 1);
            if (len + 2 >= cap) {
                cap *= 2;
                buf = xrealloc(buf, cap);
            }
            buf[len++] = '\n';
            buf[len] = '\0';
            tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig);
            *out_line = buf;
            return READ_OK;
        }

        if (c == 127 || c == 8) {
            if (pos > 0) {
                memmove(buf + pos - 1, buf + pos, len - pos);
                pos--;
                len--;
                buf[len] = '\0';
                redraw(prompt, buf, len, pos);
            }
            continue;
        }

        if (c == 27) {
            char b1 = '\0';
            char b2 = '\0';
            if (read_char(&b1) == 1 && b1 == '[' && read_char(&b2) == 1) {
                if (b2 == 'D' && pos > 0) {
                    pos--;
                    redraw(prompt, buf, len, pos);
                } else if (b2 == 'C' && pos < len) {
                    pos++;
                    redraw(prompt, buf, len, pos);
                }
            }
            continue;
        }

        if (c >= ' ' && c <= '~') {
            if (len + 2 >= cap) {
                cap *= 2;
                buf = xrealloc(buf, cap);
            }
            memmove(buf + pos + 1, buf + pos, len - pos);
            buf[pos] = c;
            pos++;
            len++;
            buf[len] = '\0';
            redraw(prompt, buf, len, pos);
        }
    }
}

ReadStatus line_editor_read(Shell *sh, bool secondary, char **out_line) {
    *out_line = NULL;
    if (sh->is_interactive) {
        return read_interactive(secondary, out_line);
    }
    return read_plain(out_line);
}
