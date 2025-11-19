#include "myshell.h"

char  g_prompt[128] = "% ";
char *g_history[MAX_HISTORY];
int   g_hist_count = 0;

void history_add_ours(const char *line){
    if(!line||!*line) return;
    if(g_hist_count==MAX_HISTORY){
        free(g_history[0]);
        memmove(&g_history[0], &g_history[1], sizeof(char*)*(MAX_HISTORY-1));
        g_hist_count--;
    }
    g_history[g_hist_count++] = xstrdup(line);
}

void builtin_history_print(void){
    for(int i=0;i<g_hist_count;++i)
        printf("%d %s\n", i+1, g_history[i]);
}

char* my_history_expand(const char *line){
    if(!line || line[0] != '!') return xstrdup(line);

    if(strcmp(line,"!!")==0){
        if(g_hist_count==0){ 
            fprintf(stderr,"No previous command.\n"); 
            return xstrdup(""); 
        }
        return xstrdup(g_history[g_hist_count-1]);
    }
    
    if(isdigit((unsigned char)line[1])){
        int n = atoi(line+1);
        if(n<=0 || n>g_hist_count){ 
            fprintf(stderr,"No such command: %d\n", n); 
            return xstrdup(""); 
        }
        return xstrdup(g_history[n-1]);
    }
    
    const char *prefix = line+1; 
    size_t plen=strlen(prefix);
    
    for(int i=g_hist_count-1; i>=0; --i){
        if (g_history[i][0] == '!') continue;
        if(strncmp(g_history[i], prefix, plen)==0)
            return xstrdup(g_history[i]);
    }
    
    fprintf(stderr,"No match for !%s\n", prefix);
    return xstrdup("");
}
