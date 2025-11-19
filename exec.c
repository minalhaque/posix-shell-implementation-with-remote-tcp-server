#include "myshell.h"

void reset_sigs(void){
    signal(SIGINT,  SIG_DFL);
    signal(SIGQUIT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL);
}

void apply_redirs(struct Command_struct *C){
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

int exec_job(struct Line *L, int start, int *next_idx, int background){
    int end=start; 
    while(end<L->cmd_count && L->cmds[end].com_suffix=='|') ++end;
    int n=end-start+1;

    if(n==1 && is_builtin(&L->cmds[start])){ 
        *next_idx=end+1; 
        return run_builtin(&L->cmds[start]); 
    }

    int pipes[MAX_CMDS-1][2];
    for(int k=0;k<n-1;++k) if(pipe(pipes[k])<0) die("pipe");

    pid_t pids[MAX_CMDS];
    for(int k=0;k<n;++k){
        struct Command_struct *C=&L->cmds[start+k];
        pid_t pid=fork(); 
        if(pid<0) die("fork");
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
    
    if(!background){ 
        int s; 
        for(int k=0;k<n;++k) (void)waitpid(pids[k],&s,0); 
    }
    
    *next_idx=end+1; 
    return 0;
}

void sigchld_handler(int s){
    (void)s; 
    int saved=errno, st;
    while(waitpid(-1,&st,WNOHANG)>0) {}
    errno=saved;
}
