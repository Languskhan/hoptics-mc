// reads lines on stdin; prints the parse (or the built lines) the way chq_page_test.js does
#include "../../hoptics/ui/chq_fmt.h"
static void pr(const char *s){ for(;*s;s++){ if(*s=='\\'||*s=='|') putchar('\\'); putchar(*s);} }
// "build" mode: tab-separated commands on stdin, one built line (or "X") out for each
static int split(char *l, char **f, int max){ int n=0; f[n++]=l; for(char*p=l;*p&&n<max;p++) if(*p=='\t'){*p=0; f[n++]=p+1;} return n; }
static int build(void){
  static char line[4096], o[512];
  while (fgets(line, sizeof line, stdin)) {
    size_t n = strlen(line); if (n && line[n-1]=='\n') line[--n]=0;
    char *f[24]; int nf = split(line, f, 24); o[0]=0;
    if (!strcmp(f[0],"pos") && nf==4) chq_make_pos(o,sizeof o,atof(f[1]),atof(f[2]),atoi(f[3]));
    else if (!strcmp(f[0],"stat") && nf==3) chq_make_stat(o,sizeof o,atoi(f[1]),f[2]);
    else if (!strcmp(f[0],"labels") && nf==8) { char l[CHQ_LABELS][CHQ_LABEL+1]; for(int i=0;i<7;i++) snprintf(l[i],sizeof l[i],"%s",f[1+i]); chq_make_labels(o,sizeof o,l); }
    else if (!strcmp(f[0],"roll") && nf==2) chq_make_roll(o,sizeof o,atoi(f[1]));
    else if (!strcmp(f[0],"reroll") && nf>=2) { const char *nm[22]; for(int i=2;i<nf;i++) nm[i-2]=f[i]; int d; chq_make_reroll(o,sizeof o,atoi(f[1]),nm,nf-2,&d); printf("%d ",d); }
    else if (!strcmp(f[0],"know") && nf==3) chq_make_know(o,sizeof o,atoi(f[1]),f[2]);
    else if (!strcmp(f[0],"qlist")) { chq_quick_t q[CHQ_QUICKS]; int t=0; for(int i=1;i<nf&&t<CHQ_QUICKS;i++){ char *e=strchr(f[i],'='); if(!e) continue; *e=0; snprintf(q[t].key,sizeof q[t].key,"%s",f[i]); snprintf(q[t].text,sizeof q[t].text,"%s",e+1); t++; }
      int k=0; for(int part=0;part<4;part++){ char b[160]; if(!chq_make_qlist(b,sizeof b,q,t,part)) break; k+=snprintf(o+k,sizeof o-k,"%s%s",part?" || ":"",b); } }
    else if (!strcmp(f[0],"mark") && nf==6) chq_make_mark(o,sizeof o,f[1],atoi(f[2]),atof(f[3]),atof(f[4]),f[5]);
    else if (!strcmp(f[0],"unmark") && nf==2) chq_make_unmark(o,sizeof o,f[1]);
    else if (!strcmp(f[0],"code") && nf==2 && strlen(f[1])==32) { uint8_t k[16]; for(int i=0;i<16;i++){ unsigned v; sscanf(f[1]+2*i,"%2x",&v); k[i]=(uint8_t)v; } char c[34]; chq_code_make(k,c); snprintf(o,sizeof o,"%s",c); }
    else if (!strcmp(f[0],"codep") && nf==2) { uint8_t k[16]; if (chq_code_parse(f[1],k)) chq_hex(k,16,o); else snprintf(o,sizeof o,"X"); }
    else snprintf(o,sizeof o,"?");
    puts(o);
  }
  return 0;
}
int main(int argc, char **argv){
  if (argc > 1 && !strcmp(argv[1], "build")) return build();
  static char line[4096];
  while (fgets(line, sizeof line, stdin)) {
    size_t n = strlen(line); if (n && line[n-1]=='\n') line[--n]=0;
    chq_msg_t m;
    if (!chq_parse(line, &m)) { puts("X"); continue; }
    printf("%d|%d|%d|%d|", m.type, m.st, m.kind, m.has_pos);
    if (m.has_pos) printf("%.5f|%.5f|", m.lat, m.lon); else printf("-|-|");
    printf("%d|", m.seq); pr(m.id); putchar('|'); pr(m.note); putchar('|');
    if (m.type == CQ_LABELS) for (int i=0;i<CHQ_LABELS;i++){ pr(m.labels[i]); putchar(';'); }
    putchar('|'); pr(m.key); putchar('|'); pr(m.names); printf("|%d|%d|", m.qfirst, m.qtotal);
    for (int i=0;i<m.qn;i++){ pr(m.quick[i].key); putchar('='); pr(m.quick[i].text); putchar(';'); }
    putchar('\n');
  }
  return 0;
}
