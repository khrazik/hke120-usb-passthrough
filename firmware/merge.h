/* Merges the configuration descriptors of several devices into one. The first device added keeps its strings. */
#pragma once
#include "link.h"
#define NDEV 8
static uint8_t comp[CTLMAX]; static int compn,nitf,iad;
static struct{uint8_t dev,real;}vep[2][8];                     /* shown endpoint -> device slot + its own address; real 0 = free */
static struct{uint8_t dev,first,n;}part[NDEV]; static int nparts;
static struct{uint8_t dev,idx;}strs[64]; static int nstrs;     /* string 0x80+i belongs to a later device */

static void merge_begin(void){compn=9;nitf=iad=nparts=nstrs=0;for(int i=0;i<9;i++)comp[i]=0;for(int d=0;d<2;d++)for(int e=0;e<8;e++)vep[d][e].real=0;}
static uint8_t mapep(uint8_t dev,uint8_t a){ int d=a>>7,f=0; if(!(a&15))return 0;
  for(int e=1;e<8;e++)if(vep[d][e].real==(a|0x40)&&vep[d][e].dev==dev)return d<<7|e;      /* 0x40 marks "in use", so that 0 can mean free */
  if((a&15)<8&&!vep[d][a&15].real)f=a&15; else for(int e=7;e;e--)if(!vep[d][e].real)f=e;
  if(!f)return 0; vep[d][f].dev=dev;vep[d][f].real=a|0x40; return d<<7|f; }
static uint8_t mapstr(uint8_t dev,uint8_t i){ if(!i||!nparts)return i; if(nstrs==64)return 0; strs[nstrs].dev=dev;strs[nstrs].idx=i; return 0x80+nstrs++; }
static void unmap(uint8_t dev){for(int d=0;d<2;d++)for(int e=0;e<8;e++)if(vep[d][e].real&&vep[d][e].dev==dev)vep[d][e].real=0;}
static int cut;                                                /* interfaces of the last device that did not fit */
/* append one device; 0 = it does not fit and was left out. The chip has 7 endpoints each way; HID interfaces work without each
 * other, so when they run out, the ones at the end (mice and keyboards keep their settings there) are dropped */
static int merge_add(uint8_t dev,const uint8_t*c,int n){
  int o=compn,s0=nstrs,top=0,cls=0,sub=0,io=0,is=0,hid=1; cut=0; if(n<9||c[1]!=2||nparts==NDEV)return 0; if(n>(c[2]|c[3]<<8))n=c[2]|c[3]<<8;
  for(int i=c[0],l;i+1<n;i+=l){ l=c[i]; if(l<2||i+l>n)break; if(o+l>CTLMAX)goto no; uint8_t*p=comp+o; mcpy(p,c+i,l);o+=l;
    switch(p[1]){
    case 4: if(l<9)break; if(!p[3]){io=o-l;is=nstrs;} if(p[5]!=3)hid=0; if(p[2]>=top)top=p[2]+1; p[2]+=nitf;cls=p[5];sub=p[6];p[8]=mapstr(dev,p[8]); break;
    case 5: if(l<7||!(p[2]=mapep(dev,p[2]))){if(!hid||top<2)goto no; goto full;} if((p[3]&3)==3)p[6]=1; break;          /* ask the PC to look every 1 ms */
    case 11: if(l<8)break; iad=1;p[2]+=nitf;p[7]=mapstr(dev,p[7]); break;
    case 0x24: if(cls==2&&p[2]==6)for(int j=3;j<l;j++)p[j]+=nitf; if(cls==2&&p[2]==1&&l>4)p[4]+=nitf;
      if(cls==1&&sub==1&&p[2]==1)for(int j=8;j<l;j++)p[j]+=nitf; } }
  if(0){ full: top--; cut=c[4]-top; nstrs=is;                                 /* free what the dropped interface already took */
    for(int d=0;d<2;d++)for(int e=1;e<8;e++)if(vep[d][e].real&&vep[d][e].dev==dev){ int used=0;
      for(int i=compn;i<io;i+=comp[i])if(comp[i+1]==5&&comp[i+2]==(d<<7|e))used=1; if(!used)vep[d][e].real=0; }
    o=io; }
  if(!nparts){mcpy(comp,c,9);comp[0]=9;comp[7]|=0x80;if(comp[8]>50)comp[8]=50;}                  /* it draws no power from the PC */
  part[nparts].dev=dev;part[nparts].first=nitf;part[nparts].n=top;nparts++;nitf+=top;compn=o;
  comp[2]=compn;comp[3]=compn>>8;comp[4]=nitf; return 1;
no: unmap(dev);nstrs=s0; return 0; }
static int part_of(uint8_t itf){for(int i=0;i<nparts;i++)if(itf>=part[i].first&&itf<part[i].first+part[i].n)return i;return -1;}
