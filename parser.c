#include "myshell.h"

static void init_cmd(struct Command_struct *C){
    memset(C,0,sizeof(*C));
    C->com_suffix = ' ';
}

static void tokens_push(struct Tokens *T, char *s){ T->t[T->n++] = s; }

void tokens_free(struct Tokens *T){ 
    for(int i=0;i<T->n;++i) free(T->t[i]); 
    T->n=0; 
}

void tokenize(const char *line, struct Tokens *T){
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
            char q=*p++; 
            while(*p && *p!=q){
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

static int append_arg(struct Command_struct *C, const char *tok){
    if(C->argc >= MAX_ARGS){
        fprintf(stderr, "Error: Too many arguments (max %d)\n", MAX_ARGS);
        return -1;
    }
    if(!has_wild(tok)){ 
        C->argv[C->argc++] = xstrdup(tok); 
        return 0; 
    }
    glob_t g={0};
    int gr = glob(tok, 0, NULL, &g);
    if(gr == 0 && g.gl_pathc > 0){
        if(C->argc + g.gl_pathc > MAX_ARGS){
            fprintf(stderr, "Error: Wildcard expansion would exceed MAX_ARGS\n");
            globfree(&g);
            return -1;
        }
        for(size_t i=0; i<g.gl_pathc; ++i)
            C->argv[C->argc++] = xstrdup(g.gl_pathv[i]);
        globfree(&g);
    } else {
        if(gr == 0) globfree(&g);
        C->argv[C->argc++] = xstrdup(tok);
    }
    return 0;
}

int parse(struct Tokens *T, struct Line *L){
    L->cmd_count=0; if(T->n==0) return 0;
    struct Command_struct *C=NULL; int expect_cmd=1;

    for(int i=0;i<T->n;++i){
        char *tok=T->t[i];
        if(expect_cmd){
            if(strchr("|;&<>",*tok)){ fprintf(stderr,"syntax error: %s\n", tok); return -1; }
            if(L->cmd_count>=MAX_CMDS){ fprintf(stderr,"Too many commands\n"); return -1; }
            C=&L->cmds[L->cmd_count++]; init_cmd(C);
            if(append_arg(C,tok) < 0) return -1;
            C->com_pathname=C->argv[0]; 
            expect_cmd=0; 
            continue;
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
        if(append_arg(C,tok) < 0) return -1;
    }
    for(int i=0;i<L->cmd_count;++i) L->cmds[i].argv[L->cmds[i].argc]=NULL;
    return 0;
}
