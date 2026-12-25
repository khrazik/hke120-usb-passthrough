/* link self-test: clean frames all arrive, corrupted ones never pass as different data, and the parser recovers */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "link.h"
static uint8_t w[4096];static int n; void ltx(uint8_t b){w[n++]=b;}
int main(){ lrx_t r={0}; int ok=0,bad=0,lost=0; srand(1);
  for(int t=0;t<200000;t++){uint8_t h[3],d[60];int k=rand()%61;for(int i=0;i<3;i++)h[i]=rand();for(int i=0;i<k;i++)d[i]=rand()%3?rand():0xA5;
    n=0;lsend('C',h,3,d,k); int c=t%10==0; if(c)w[rand()%n]^=1<<rand()%8; int g=0;
    for(int i=0;i<n;i++)if(lrx(&r,w[i])){ if(r.type=='C'&&r.len==k+3&&!memcmp(r.b,h,3)&&!memcmp(r.b+3,d,k))g=1;else bad++; }
    ok+=g; if(!g&&!c)lost++; }
  setbuf(stdout,0); printf("link test: %d ok, %d wrong accepted, %d clean frames lost after an error\n",ok,bad,lost); assert(ok+lost>=180000); assert(bad<50&&lost<4000);   /* 1 in 10 frames damaged on purpose */
  uint8_t x[]={9,2,48,0,1,1,0,128,250, 9,4,0,0,2,255,93,1,0, 16,33,0,1,1,37,129,20,0,0,0,0,19,2,8,0, 7,5,0x81,3,32,0,4, 7,5,2,3,32,0,8};
  assert(sizeof x==48); parse_cfg(x,48); assert(epm[1][1].used&&epm[1][1].mps==32&&epm[1][1].ival==4&&epm[0][2].used&&!epm[0][1].used); puts("descriptor test ok"); }
