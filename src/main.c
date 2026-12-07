#include "ast.h"
#include "executor.h"
#include "jobs.h"
#include "lexer.h"
#include "line_editor.h"
#include "parser.h"
#include "shell.h"

#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define READ_CHUNK_SIZE 4096

static char *read_all_stdin(void) {
    size_t cap = READ_CHUNK_SIZE;
    size_t len = 0;
    char *buf = xmalloc(cap);

    for (;;) {
        if (len + READ_CHUNK_SIZE + 1 > cap) {
            cap *= 2;
            buf = xrealloc(buf, cap);
        }
        ssize_t n = read(STDIN_FILENO, buf + len, READ_CHUNK_SIZE);
        if (n == -1) {
            if (errno == EINTR) {
                continue;
            }
            shell_perror("read", errno);
            free(buf);
            return NULL;
        }
        if (n == 0) {
            break;
        }
        len += (size_t)n;
    }

    buf[len] = '\0';
    return buf;
}

static char *append_string(char *base, const char *addition) {
    if (base == NULL) {
        return xstrdup(addition);
    }
    size_t base_len = strlen(base);
    size_t add_len = strlen(addition);
    char *combined = xrealloc(base, base_len + add_len + 1);
    memcpy(combined + base_len, addition, add_len + 1);
    return combined;
}

static int run_dump_tokens(const char *input) {
    TokenList tokens;
    LexStatus ls = lexer_tokenize(input, &tokens);
    if (ls != LEX_OK) {
        shell_error(NULL, "syntax error");
        return EXIT_SYNTAX_ERROR;
    }
    token_list_dump(&tokens);
    token_list_free(&tokens);
    return EXIT_OK;
}

static int run_dump_ast(const char *input) {
    TokenList tokens;
    LexStatus ls = lexer_tokenize(input, &tokens);
    if (ls != LEX_OK) {
        shell_error(NULL, "syntax error");
        return EXIT_SYNTAX_ERROR;
    }

    AstNode *ast = NULL;
    ParseStatus ps = parser_parse(&tokens, &ast);
    token_list_free(&tokens);

    if (ps == PARSE_EMPTY) {
        return EXIT_OK;
    }
    if (ps != PARSE_OK) {
        shell_error(NULL, "syntax error");
        return EXIT_SYNTAX_ERROR;
    }

    ast_dump(ast);
    ast_free(ast);
    return EXIT_OK;
}

static int run_command_string(Shell *sh, const char *cmd) {
    TokenList tokens;
    LexStatus ls = lexer_tokenize(cmd, &tokens);
    if (ls != LEX_OK) {
        shell_error(NULL, "syntax error");
        return EXIT_SYNTAX_ERROR;
    }

    AstNode *ast = NULL;
    ParseStatus ps = parser_parse(&tokens, &ast);
    token_list_free(&tokens);

    if (ps == PARSE_EMPTY) {
        return EXIT_OK;
    }
    if (ps != PARSE_OK) {
        shell_error(NULL, "syntax error");
        return EXIT_SYNTAX_ERROR;
    }

    sh->last_status = executor_run(sh, ast);
    ast_free(ast);
    return sh->should_exit ? sh->exit_code : sh->last_status;
}

static int run_loop(Shell *sh) {
    char *pending = NULL;

    while (!sh->should_exit) {
        if (pending == NULL) {
            jobs_notify(sh->is_interactive);
        }

        char *line = NULL;
        ReadStatus rs = line_editor_read(sh, pending != NULL, &line);

        if (rs == READ_INTERRUPTED) {
            free(pending);
            pending = NULL;
            sh->last_status = EXIT_SIGNAL_BASE + SIGINT;
            sh->exit_warned = false;
            continue;
        }

        if (rs == READ_EOF) {
            if (pending != NULL) {
                shell_error(NULL, "syntax error: unexpected end of file");
                sh->last_status = EXIT_SYNTAX_ERROR;
                free(pending);
                pending = NULL;
            }
            break;
        }

        if (rs == READ_ERROR) {
            free(pending);
            pending = NULL;
            break;
        }

        pending = append_string(pending, line);
        free(line);

        TokenList tokens;
        LexStatus ls = lexer_tokenize(pending, &tokens);
        if (ls == LEX_INCOMPLETE) {
            continue;
        }
        if (ls != LEX_OK) {
            shell_error(NULL, "syntax error");
            sh->last_status = EXIT_SYNTAX_ERROR;
            free(pending);
            pending = NULL;
            if (!sh->is_interactive) {
                break;
            }
            continue;
        }

        AstNode *ast = NULL;
        ParseStatus ps = parser_parse(&tokens, &ast);
        token_list_free(&tokens);

        if (ps == PARSE_INCOMPLETE) {
            continue;
        }

        free(pending);
        pending = NULL;

        if (ps == PARSE_EMPTY) {
            continue;
        }

        if (ps != PARSE_OK) {
            shell_error(NULL, "syntax error");
            sh->last_status = EXIT_SYNTAX_ERROR;
            if (!sh->is_interactive) {
                break;
            }
            continue;
        }

        sh->last_status = executor_run(sh, ast);
        ast_free(ast);
    }

    free(pending);
    return sh->should_exit ? sh->exit_code : sh->last_status;
}

int main(int argc, char **argv) {
    const char *cmd_string = NULL;
    bool dump_tokens = false;
    bool dump_ast = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0) {
            if (i + 1 >= argc) {
                shell_error("-c", "option requires an argument");
                return EXIT_SYNTAX_ERROR;
            }
            cmd_string = argv[++i];
        } else if (strcmp(argv[i], "--dump-tokens") == 0) {
            dump_tokens = true;
        } else if (strcmp(argv[i], "--dump-ast") == 0) {
            dump_ast = true;
        } else {
            shell_error(argv[i], "unknown option");
            return EXIT_SYNTAX_ERROR;
        }
    }

    if (dump_tokens || dump_ast) {
        char *owned_input = NULL;
        const char *input = cmd_string;
        if (input == NULL) {
            owned_input = read_all_stdin();
            if (owned_input == NULL) {
                return EXIT_GENERAL_ERROR;
            }
            input = owned_input;
        }
        int status = dump_tokens ? run_dump_tokens(input) : run_dump_ast(input);
        free(owned_input);
        return status;
    }

    jobs_init();
    Shell sh;
    shell_init(&sh, cmd_string != NULL);

    int status = EXIT_OK;
    if (cmd_string != NULL) {
        status = run_command_string(&sh, cmd_string);
    } else {
        status = run_loop(&sh);
    }

    if (sh.is_interactive) {
        jobs_send_hup_all();
    }
    jobs_reap();
    jobs_free_all();

    return status;
}
