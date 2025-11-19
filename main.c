#include "myshell.h"

int main(void){
    struct sigaction sa; 
    memset(&sa,0,sizeof(sa));
    sa.sa_handler=sigchld_handler; 
    sigemptyset(&sa.sa_mask); 
    sa.sa_flags=SA_RESTART;
    if(sigaction(SIGCHLD,&sa,NULL)<0) die("sigaction");
    
    signal(SIGINT, SIG_IGN); 
    signal(SIGQUIT, SIG_IGN); 
    signal(SIGTSTP, SIG_IGN);

    extern int rl_catch_signals; 
    rl_catch_signals=0; 
    using_history();

    char linebuf[MAX_LINE];

    for(;;){
        char *rl = NULL;
        do {
            errno = 0;
            rl = readline(g_prompt);
        } while (!rl && errno == EINTR);
        
        if(!rl){ puts(""); break; }
        if(!*rl){ free(rl); continue; }

        add_history(rl);
        strncpy(linebuf, rl, sizeof(linebuf)-1);
        linebuf[sizeof(linebuf)-1]=0;
        free(rl);

        int is_bang_command = (linebuf[0] == '!');
        char *expanded = is_bang_command ? my_history_expand(linebuf) : xstrdup(linebuf);
        
        if (!*expanded) { 
            free(expanded); 
            continue; 
        }

        if (is_bang_command)
            fprintf(stderr,"%s\n", expanded);

        history_add_ours(expanded);

        struct Tokens T={0}; 
        tokenize(expanded,&T); 
        free(expanded);
        
        struct Line L={0}; 
        if(parse(&T,&L)<0){ 
            tokens_free(&T); 
            continue; 
        } 
        tokens_free(&T);

        int idx=0;
        while(idx<L.cmd_count){
            int j=idx; 
            while(j<L.cmd_count && L.cmds[j].com_suffix=='|') ++j;
            int bg = (L.cmds[j].com_suffix=='&');
            int next_idx=0; 
            exec_job(&L, idx, &next_idx, bg); 
            idx=next_idx;
        }

        for(int i=0;i<L.cmd_count;++i){
            struct Command_struct *C=&L.cmds[i];
            for(int a=0;a<C->argc;++a) free(C->argv[a]);
            free(C->redirect_in); 
            free(C->redirect_out); 
            free(C->redirect_err);
        }
    }

    for(int i=0;i<g_hist_count;++i) free(g_history[i]);
    return 0;
}
