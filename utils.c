#include "myshell.h"

void die(const char *m){ perror(m); exit(EXIT_FAILURE); }

char *xstrdup(const char *s){
    char *p=strdup(s);
    if(!p) die("strdup");
    return p;
}

int has_wild(const char *s){
    for(;*s;++s) if(*s=='*'||*s=='?') return 1;
    return 0;
}
