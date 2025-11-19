#include "myshell.h"

int is_builtin(struct Command_struct *C){
    if(C->argc==0) return 0;
    const char *cmd=C->argv[0];
    return !strcmp(cmd,"pwd")||!strcmp(cmd,"cd")||!strcmp(cmd,"prompt")||
           !strcmp(cmd,"history")||!strcmp(cmd,"exit");
}

int run_builtin(struct Command_struct *C){
    const char *cmd=C->argv[0];

    if(!strcmp(cmd,"pwd")){
        char buf[PATH_MAX]; 
        if(getcwd(buf,sizeof(buf))) puts(buf); 
        else perror("pwd");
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
