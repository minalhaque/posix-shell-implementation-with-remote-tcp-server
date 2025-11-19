// myshell.c
// UNIX-like shell — Part 1 (CORRECTED)
// Features: prompt, pwd, cd, history (!!, !N, !prefix), exit,
// ; & |, redirections < > 2>, wildcards (*, ?) via glob(),
// arrow keys (GNU Readline), SIGCHLD reaping, EINTR-safe input.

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

// ---------- Command structures ----------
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

// ---------- Globals ----------
static char  g_prompt[128] = "% ";
static char *g_history[MAX_HISTORY];
static int   g_hist_count = 0;

// ---------- Utils ----------
static void die(const char *m){ perror(m); exit(EXIT_FAILURE); }
static char *xstrdup(const char *s){ char *p=strdup(s); if(!p) die("strdup"); return p; }
static int has_wild(const char *s){ for(;*s;++s) if(*s=='*'||*s=='?') return 1; return 0; }

// ---------- Our history (builtin + expansion) ----------
static void history_add_ours(const char *line){
    if(!line||!*line) return;
    if(g_hist_count==MAX_HISTORY){
        free(g_history[0]);
        memmove(&g_history[0], &g_history[1], sizeof(char*)*(MAX_HISTORY-1));
        g_hist_count--;
    }
    g_history[g_hist_count++] = xstrdup(line);
}
static void builtin_history_print(void){
    for(int i=0;i<g_hist_count;++i) printf("%d %s\n", i+1, g_history[i]);
}
static char* my_history_expand(const char *line){
    if(!line || line[0] != '!') return xstrdup(line);

    if(strcmp(line,"!!")==0){
        if(g_hist_count==0){ fprintf(stderr,"No previous command.\n"); return xstrdup(""); }
        return xstrdup(g_history[g_hist_count-1]);
    }
    if(isdigit((unsigned char)line[1])){
        int n = atoi(line+1);
        if(n<=0 || n>g_hist_count){ fprintf(stderr,"No such command: %d\n", n); return xstrdup(""); }
        return xstrdup(g_history[n-1]);
    }
    const char *prefix = line+1; size_t plen=strlen(prefix);
    for(int i=g_hist_count-1;i>=0;--i){
        if (g_history[i][0] == '!') continue;           
        if(strncmp(g_history[i], prefix, plen)==0) return xstrdup(g_history[i]);
    }
    fprintf(stderr,"No match for %s\n", prefix);
    return xstrdup("");
}

// ---------- Tokenizer ----------
struct Tokens{ char *t[2*MAX_ARGS]; int n; };
static void tokens_push(struct Tokens *T, char *s){ T->t[T->n++] = s; }
static void tokens_free(struct Tokens *T){ for(int i=0;i<T->n;++i) free(T->t[i]); T->n=0; }

static void tokenize(const char *line, struct Tokens *T){
    const char *p=line;
    while(*p){
        while(isspace((unsigned char)*p)) ++p;
        if(!*p) break;

        if(p[0]=='2' && p[1]=='>'){ tokens_push(T, xstrdup("2>")); p+=2; continue; }
        if(*p=='|' || *p=='&' || *p==';' || *p=='<' || *p=='>'){
            char b[3]={*p,0,0}; tokens_push(T, xstrdup(b)); ++p; continue;
        }

        char buf[MAX_LINE]; size_t k=0;
        if(*p=='\'' || *p=='"'){
            char q=*p++; while(*p && *p!=q){
                if(*p=='\\' && p[1]==q){ buf[k++]=q; p+=2; }
                else buf[k++]=*p++;
                if(k>=sizeof(buf)-1) break;
            }
            if(*p==q) ++p;
        }else{
            while(*p && !isspace((unsigned char)*p) && !strchr("|;&<>",*p)){
                if(*p=='\\' && p[1]){ buf[k++]=p[1]; p+=2; }
                else buf[k++]=*p++;
                if(k>=sizeof(buf)-1) break;
            }
        }
        buf[k]=0;
        tokens_push(T, xstrdup(buf));
    }
}

// ---------- Parser ----------
static void init_cmd(struct Command_struct *C){
    memset(C,0,sizeof(*C));
    C->com_suffix = ' ';
}
static int append_arg(struct Command_struct *C, const char *tok){
    if(!has_wild(tok)){ C->argv[C->argc++] = xstrdup(tok); return 0; }
    glob_t g={0};
    if(glob(tok, 0, NULL, &g)==0 && g.gl_pathc>0){
        for(size_t i=0;i<g.gl_pathc;++i) C->argv[C->argc++] = xstrdup(g.gl_pathv[i]);
        globfree(&g);
    }else C->argv[C->argc++] = xstrdup(tok);
    return 0;
}
static int parse(struct Tokens *T, struct Line *L){
    L->cmd_count=0; if(T->n==0) return 0;
    struct Command_struct *C=NULL; int expect_cmd=1;

    for(int i=0;i<T->n;++i){
        char *tok=T->t[i];
        if(expect_cmd){
            if(strchr("|;&<>",*tok)){ fprintf(stderr,"syntax error: %s\n", tok); return -1; }
            if(L->cmd_count>=MAX_CMDS){ fprintf(stderr,"Too many commands\n"); return -1; }
            C=&L->cmds[L->cmd_count++]; init_cmd(C);
            append_arg(C,tok); C->com_pathname=C->argv[0]; expect_cmd=0; continue;
        }
        if(!strcmp(tok,"<") || !strcmp(tok,">") || !strcmp(tok,"2>")){
            if(i+1>=T->n){ fprintf(stderr,"redirection missing target\n"); return -1; }
            char *path=T->t[++i];
            if(!strcmp(tok,"<"))      C->redirect_in  = xstrdup(path);
            else if(!strcmp(tok,">")) C->redirect_out = xstrdup(path);
            else                      C->redirect_err = xstrdup(path);
            continue;
        }
        if(!strcmp(tok,"|") || !strcmp(tok,"&") || !strcmp(tok,";")){
            C->com_suffix=tok[0]; expect_cmd=1; continue;
        }
        append_arg(C,tok);
    }
    for(int i=0;i<L->cmd_count;++i) L->cmds[i].argv[L->cmds[i].argc]=NULL;
    return 0;
}

// ---------- Builtins ----------
static int is_builtin(struct Command_struct *C){
    if(C->argc==0) return 0;
    const char *cmd=C->argv[0];
    return !strcmp(cmd,"pwd")||!strcmp(cmd,"cd")||!strcmp(cmd,"prompt")||
           !strcmp(cmd,"history")||!strcmp(cmd,"exit");
}
static int run_builtin(struct Command_struct *C){
    const char *cmd=C->argv[0];

    if(!strcmp(cmd,"pwd")){
        char buf[PATH_MAX]; if(getcwd(buf,sizeof(buf))) puts(buf); else perror("pwd");
        return 0;
    }
    if(!strcmp(cmd,"cd")){
        const char *path=(C->argc<2)?getenv("HOME"):C->argv[1];
        if(chdir(path)) perror("cd");
        return 0;
    }
    if(!strcmp(cmd,"prompt")){
        snprintf(g_prompt,sizeof(g_prompt), "%s ", (C->argc>=2)?C->argv[1]:"%");
        return 0;
    }
    if(!strcmp(cmd,"history")){
        builtin_history_print();
        return 0;
    }
    if(!strcmp(cmd,"exit")) exit(0);
    return -1;
}

// ---------- Execution helpers ----------
static void reset_sigs(void){
    signal(SIGINT,  SIG_DFL);
    signal(SIGQUIT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL);
}
static void apply_redirs(struct Command_struct *C){
    if(C->redirect_in){
        int fd=open(C->redirect_in,O_RDONLY);
        if(fd<0){ perror("<"); _exit(127); }
        dup2(fd,0); close(fd);
    }
    if(C->redirect_out){
        int fd=open(C->redirect_out,O_WRONLY|O_CREAT|O_TRUNC,0666);
        if(fd<0){ perror(">"); _exit(127); }
        dup2(fd,1); close(fd);
    }
    if(C->redirect_err){
        int fd=open(C->redirect_err,O_WRONLY|O_CREAT|O_TRUNC,0666);
        if(fd<0){ perror("2>"); _exit(127); }
        dup2(fd,2); close(fd);
    }
}
static int exec_job(struct Line *L, int start, int *next_idx, int background){
    int end=start; while(end<L->cmd_count && L->cmds[end].com_suffix=='|') ++end;
    int n=end-start+1;

    if(n==1 && is_builtin(&L->cmds[start])){ *next_idx=end+1; return run_builtin(&L->cmds[start]); }

    int pipes[MAX_CMDS-1][2];
    for(int k=0;k<n-1;++k) if(pipe(pipes[k])<0) die("pipe");

    pid_t pids[MAX_CMDS];
    for(int k=0;k<n;++k){
        struct Command_struct *C=&L->cmds[start+k];
        pid_t pid=fork(); if(pid<0) die("fork");
        if(pid==0){
            reset_sigs();
            if(k>0)   dup2(pipes[k-1][0],0);
            if(k<n-1) dup2(pipes[k][1],1);
            for(int m=0;m<n-1;++m){ close(pipes[m][0]); close(pipes[m][1]); }
            apply_redirs(C);
            execvp(C->com_pathname, C->argv);
            perror(C->com_pathname);
            _exit(127);
        }
        pids[k]=pid;
    }
    for(int k=0;k<n-1;++k){ close(pipes[k][0]); close(pipes[k][1]); }
    if(!background){ int s; for(int k=0;k<n;++k) (void)waitpid(pids[k],&s,0); }
    *next_idx=end+1; return 0;
}

// ---------- SIGCHLD ----------
static void sigchld_handler(int s){
    (void)s; int saved=errno, st;
    while(waitpid(-1,&st,WNOHANG)>0) {}
    errno=saved;
}

// ---------- Main ----------
int main(void){
    // Signals
    struct sigaction sa; memset(&sa,0,sizeof(sa));
    sa.sa_handler=sigchld_handler; sigemptyset(&sa.sa_mask); sa.sa_flags=SA_RESTART;
    if(sigaction(SIGCHLD,&sa,NULL)<0) die("sigaction");
    signal(SIGINT, SIG_IGN); signal(SIGQUIT, SIG_IGN); signal(SIGTSTP, SIG_IGN);

    // Readline
    extern int rl_catch_signals; rl_catch_signals=0; using_history();

    char linebuf[MAX_LINE];

    for(;;){
        char *rl = readline(g_prompt);
        if(!rl){ puts(""); break; }           // Ctrl-D
        if(!*rl){ free(rl); continue; }       // empty

        add_history(rl);                      // for ↑/↓ navigation
        strncpy(linebuf, rl, sizeof(linebuf)-1);
        linebuf[sizeof(linebuf)-1]=0;
        free(rl);

        // --- History expansion ---
        char *expanded = (linebuf[0]=='!') ? my_history_expand(linebuf) : xstrdup(linebuf);
        if (!*expanded) { free(expanded); continue; }

        // FIXED: Show expansion to stdout (not stderr)
        if (linebuf[0] == '!') printf("%s\n", expanded);

        // Track in our builtin history (NOT the ! command itself, only the expansion)
        if (linebuf[0] != '!') {
            history_add_ours(linebuf);
        } else {
            history_add_ours(expanded);
        }

        // Parse & execute expanded command
        struct Tokens T={0}; tokenize(expanded,&T); free(expanded);
        struct Line   L={0}; if(parse(&T,&L)<0){ tokens_free(&T); continue; } tokens_free(&T);

        // IMPROVED: Handle mixed & and ; properly
        int idx=0;
        while(idx<L.cmd_count){
            // Find the end of current pipeline
            int j=idx; 
            while(j<L.cmd_count && L.cmds[j].com_suffix=='|') ++j;
            
            // Check if this job should run in background
            int bg = (L.cmds[j].com_suffix=='&');
            
            // Execute the job
            int next_idx=0; 
            exec_job(&L, idx, &next_idx, bg); 
            idx=next_idx;
            
            // For foreground jobs (';' or last command), we already waited in exec_job
            // For background jobs ('&'), we continue immediately
        }

        // Free per-line allocations
        for(int i=0;i<L.cmd_count;++i){
            struct Command_struct *C=&L.cmds[i];
            for(int a=0;a<C->argc;++a) free(C->argv[a]);
            free(C->redirect_in); free(C->redirect_out); free(C->redirect_err);
        }
    }

    for(int i=0;i<g_hist_count;++i) free(g_history[i]);
    return 0;
}