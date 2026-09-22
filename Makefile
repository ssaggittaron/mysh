CC = gcc
CFLAGS = -std=c23 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Isrc -O2
DEBUG_FLAGS = -std=c23 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Isrc -g -fsanitize=address,undefined

SRCS = src/main.c src/shell.c src/signals.c src/jobs.c src/lexer.c \
       src/ast.c src/parser.c src/redir.c src/builtins.c \
       src/executor.c src/line_editor.c
OBJS = $(SRCS:.c=.o)

.PHONY: all debug clean

all: mysh

mysh: $(OBJS)
	$(CC) $(CFLAGS) -o mysh $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

debug: clean
	$(CC) $(DEBUG_FLAGS) -o mysh $(SRCS)

clean:
	rm -f $(OBJS) mysh
