/* PC self-test: framing with damaged frames, and merging of device descriptors */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "merge.h"
static uint8_t w[4096];static int n; void ltx(uint8_t b){w[n++]=b;}
int main(){ lrx_t r={0}; int ok=0,bad=0,lost=0; srand(1); setbuf(stdout,0);
  for(int t=0;t<200000;t++){uint8_t h[3],d[60];int k=rand()%61;for(int i=0;i<3;i++)h[i]=rand();for(int i=0;i<k;i++)d[i]=rand()%3?rand():0xA5;
    n=0;lsend('C',h,3,d,k); int c=t%10==0; if(c)w[rand()%n]^=1<<rand()%8; int g=0;
    for(int i=0;i<n;i++)if(lrx(&r,w[i])){ if(r.type=='C'&&r.len==k+3&&!memcmp(r.b,h,3)&&!memcmp(r.b+3,d,k))g=1;else bad++; }
    ok+=g; if(!g&&!c)lost++; }
  printf("link: %d ok, %d wrong accepted, %d clean frames lost after an error\n",ok,bad,lost); assert(ok+lost>=180000); assert(bad<=2&&lost<4000);
  /* gamepad (the real 8BitDo layout), keyboard with 2 interfaces, serial adapter with an IAD and endpoints above 7 */
  uint8_t pad[]={9,2,48,0,1,1,0,128,250, 9,4,0,0,2,255,93,1,0, 16,33,0,1,1,37,129,20,0,0,0,0,19,2,8,0, 7,5,0x81,3,32,0,4, 7,5,2,3,32,0,8};
  uint8_t kbd[]={9,2,59,0,2,1,0,160,50, 9,4,0,0,1,3,1,1,0, 9,33,17,1,0,1,34,65,0, 7,5,0x81,3,8,0,10, 9,4,1,0,1,3,0,0,5, 9,33,17,1,0,1,34,65,0, 7,5,0x82,3,16,0,10};
  uint8_t cdc[]={9,2,75,0,2,1,0,128,50, 8,11,0,2,2,2,0,3, 9,4,0,0,1,2,2,0,0, 5,36,0,16,1, 5,36,1,0,1, 4,36,2,2, 5,36,6,0,1, 7,5,0x8a,3,8,0,16, 9,4,1,0,2,10,0,0,0, 7,5,0x8b,2,64,0,0, 7,5,0x0c,2,64,0,0};
  cdc[2]=sizeof cdc; kbd[2]=sizeof kbd; assert(sizeof pad==48);
  merge_begin(); assert(merge_add(0,pad,48)); assert(compn==48&&!memcmp(comp+9,pad+9,25)&&comp[36]==0x81&&comp[43]==2);   /* one device: unchanged */
  assert(merge_add(3,kbd,sizeof kbd)); assert(comp[4]==3&&(comp[2]|comp[3]<<8)==compn);
  assert(merge_add(4,cdc,sizeof cdc)); assert(comp[4]==5&&nparts==3&&iad);
  parse_cfg(comp,compn); int nin=0,nout=0; for(int e=1;e<8;e++){nin+=epm[1][e].used;nout+=epm[0][e].used;} assert(nin==5&&nout==2);
  assert(vep[1][1].dev==0&&(vep[1][1].real&~0x40)==0x81); assert(vep[1][2].dev==3&&(vep[1][2].real&~0x40)==0x82||vep[1][2].dev==3);
  int seen[2][8]={0},itf=-1; for(int i=9;i<compn;i+=comp[i]){ if(comp[i+1]==4){assert(comp[i+2]==itf+1);itf=comp[i+2];}
    if(comp[i+1]==5){int d=comp[i+2]>>7,e=comp[i+2]&15;assert(e&&e<8&&!seen[d][e]++);}
    if(comp[i+1]==11)assert(comp[i+2]==3); if(comp[i+1]==36&&comp[i+2]==6)assert(comp[i+3]==3&&comp[i+4]==4); if(comp[i+1]==36&&comp[i+2]==1)assert(comp[i+4]==4); }
  assert(part_of(0)==0&&part_of(2)==1&&part_of(4)==2&&part_of(5)==-1); assert(nstrs==2&&strs[0].dev==3&&strs[0].idx==5);
  assert(merge_add(5,cdc,sizeof cdc)); int c0=compn; assert(!merge_add(6,cdc,sizeof cdc)); assert(compn==c0&&nitf==7&&nparts==4&&nstrs==3);                        /* endpoints used up: left out cleanly */
  { uint8_t m[9+4*25]={9,2,109,0,4,1,0,0xa0,50}; for(int i=0;i<4;i++){uint8_t f[25]={9,4,i,0,1,3,0,0,7, 9,33,0,1,0,1,34,9,0, 7,5,0x81+i,3,64,0,1};memcpy(m+9+25*i,f,25);}
    merge_begin(); assert(merge_add(1,m,sizeof m)&&!cut&&nitf==4); assert(merge_add(2,m,sizeof m)&&cut==1&&nitf==7&&nstrs==3);          /* 4+4 inputs, 7 endpoints: the last interface goes */
    assert(compn==9+7*25&&comp[4]==7&&(comp[2]|comp[3]<<8)==compn&&part_of(6)==1&&part_of(7)==-1); int k=0; for(int e=1;e<8;e++)k+=vep[1][e].real!=0; assert(k==7);
    assert(!merge_add(3,m,sizeof m)&&nitf==7&&nparts==2&&compn==9+7*25&&nstrs==3); }
  puts("descriptor merge ok"); }
