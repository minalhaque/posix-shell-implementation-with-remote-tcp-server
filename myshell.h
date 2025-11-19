#ifndef MYSHELL_H
#define MYSHELL_H

#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <readline/readline.h>
#include <readline/history.h>

#define MAX_LINE    8192
#define MAX_CMDS    100
#define MAX_ARGS    1000
#define MAX_HISTORY 1000

//structures
struct Command_struct {
    char *com_pathname;
    int   argc;
    char *argv[MAX_ARGS + 1];
    char *redirect_in;
    char *redirect_out;
    char *redirect_err;
    char  com_suffix; // ' ' | '&' | ';' | '|'
};

struct Line {
    struct Command_struct cmds[MAX_CMDS];
    int cmd_count;
};

struct Tokens {
    char *t[2*MAX_ARGS];
    int n;
};

// globals
extern char  g_prompt[128];
extern char *g_history[MAX_HISTORY];
extern int   g_hist_count;

// prototypes
// utils.c
void die(const char *m);
char *xstrdup(const char *s);
int has_wild(const char *s);

// history.c
void history_add_ours(const char *line);
void builtin_history_print(void);
char* my_history_expand(const char *line);

// builtin.c
int is_builtin(struct Command_struct *C);
int run_builtin(struct Command_struct *C);

// parser.c
void tokenize(const char *line, struct Tokens *T);
void tokens_free(struct Tokens *T);
int parse(struct Tokens *T, struct Line *L);

// exec.c
void reset_sigs(void);
void apply_redirs(struct Command_struct *C);
int exec_job(struct Line *L, int start, int *next_idx, int background);
void sigchld_handler(int s);

#endif
