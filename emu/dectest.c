#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cskydec.h"
static unsigned char *img; static unsigned base, sz;
static uint16_t f16(uint32_t a){ a-=base; return a+1<sz? img[a]|img[a+1]<<8 : 0; }
int main(int argc,char**argv){
  FILE*f=fopen(argv[1],"rb"); fseek(f,0,2); sz=ftell(f); rewind(f); img=malloc(sz); fread(img,1,sz,f); fclose(f);
  base=strtoul(argv[2],0,0);
  FILE*d=fopen(argv[3],"r"); char line[512]; long n=0,bad=0,badv=0;
  while(fgets(line,sizeof line,d)){
    unsigned a; char hex[32], mn[64], rest[400]; rest[0]=0;
    if(sscanf(line," %x:\t%31s \t%63s %399[^\n]",&a,hex,mn,rest)<3) continue;
    if(mn[0]=='.') continue;
    Ins in; csky_decode(a,f16,&in); n++;
    if(!in.mn||strcmp(in.mn,mn)){ if(bad++<15) printf("MN %08x %s: mine=%s objdump=%s %s\n",a,hex,in.mn?in.mn:"-",mn,rest); continue; }
    /* wartości: dla lrw porównaj stałą, dla skoków cel */
    char *p=strstr(rest,"0x");
    for(int i=0;i<in.n;i++){
      unsigned v=0;
      if(in.o[i].k==K_LIT && !strcmp(mn,"lrw")){ unsigned la=in.o[i].v-base; v= la+3<sz? img[la]|img[la+1]<<8|img[la+2]<<16|(unsigned)img[la+3]<<24:0;
        if(p && strtoul(p,0,16)!=v){ if(badv++<15) printf("LIT %08x %s %s mine=%08x\n",a,mn,rest,v);} }
      if(in.o[i].k==K_ADDR){ char*q=strrchr(rest,'x'); /* ostatni 0x... w // */
        char*c=strstr(rest,"//"); unsigned t=c?strtoul(strstr(c,"0x"),0,16):0;
        if(c && t!=in.o[i].v){ if(badv++<15) printf("ADR %08x %s %s mine=%08x\n",a,mn,rest,in.o[i].v);} }
    }
  }
  printf("instrukcji: %ld, różny mnemonik: %ld, różna wartość: %ld\n",n,bad,badv);
}
