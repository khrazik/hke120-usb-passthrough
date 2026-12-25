/* Framing shared by both ends of the cable: A5 type len payload crc16(type,len,payload), 8N1, least significant byte first.
 * Endpoint data (either way):  0x80|ep<<4|seq  data          RX resends IN data until acknowledged, TX resends OUT data
 * TX->RX: 0x10|ep  recv<<4|taken   IN data: next seq wanted, next seq the PC will take
 * RX->TX: 0x20|ep  seq             OUT data delivered to the device
 * RX->TX: 'A' attached,gen,ep0size (every 100 ms)   'C' seq,idx,flags,data (control reply)   'X' ep|dir stalled
 *         'R' divisor (change speed)   'P' data (please echo)   'B' go to the ROM bootloader
 * TX->RX: 'T' seq,idx,data (control OUT data)   'S' seq,setup[8] (run it)   'r' divisor   'p' data   'H' status */
#pragma once
#include <stdint.h>
#define BASE_DL 65               /* speed = 7.5 MHz / divisor; both ends start at 115200 */
#define BRR_OF(dl) (((dl)*64+5)/10)   /* the same speed for the CH32X035 at 48 MHz */
#define LMAX 68
#define CHUNK 60                 /* data bytes per control frame */
#define CTLMAX 4096              /* ponytail: control transfers above 4 KiB are cut */
#define F_LAST 1
#define F_STALL 2
void ltx(uint8_t b);
static inline uint16_t crc(uint16_t c,uint8_t d){uint8_t x=(c>>8)^d;x^=x>>4;return c<<8^(uint16_t)(x<<12)^(uint16_t)(x<<5)^x;}
typedef struct{uint8_t st,type,len,pos;uint16_t crc;uint8_t b[LMAX] __attribute__((aligned(4)));uint32_t bad;}lrx_t;
/* feed one byte; 1 = a complete valid frame is in r->type/len/b */
static int lrx(lrx_t*r,uint8_t d){
  switch(r->st){
  case 0: if(d==0xA5)r->st=1; return 0;
  case 1: r->type=d;r->crc=crc(0xffff,d);r->st=2; return 0;
  case 2: if(d>LMAX){r->st=0;r->bad++;return 0;} r->len=d;r->pos=0;r->crc=crc(r->crc,d);r->st=d?3:4; return 0;
  case 3: r->b[r->pos++]=d;r->crc=crc(r->crc,d);if(r->pos==r->len)r->st=4; return 0;
  case 4: r->st=5; if(d!=(r->crc&255)){r->st=0;r->bad++;} return 0;
  default: r->st=0; if(d==r->crc>>8)return 1; r->bad++; return 0;}
}
static int inject;               /* test aid: damage about one frame in this many */
static void lsend(uint8_t type,const uint8_t*h,int hn,const uint8_t*d,int dn){
  static uint32_t rnd=1; uint16_t c=crc(crc(0xffff,type),hn+dn); ltx(0xA5);ltx(type);ltx(hn+dn);
  for(int i=0;i<hn;i++){c=crc(c,h[i]);ltx(h[i]);} for(int i=0;i<dn;i++){c=crc(c,d[i]);ltx(d[i]);}
  if(inject){rnd=rnd*1103515245+12345;if((rnd>>16)%inject==0)c^=0x10;} ltx(c);ltx(c>>8);}
#define LS(type,...) do{uint8_t h_[]={__VA_ARGS__};lsend(type,h_,sizeof h_,0,0);}while(0)

/* endpoint map of the device shown to the PC, from its configuration descriptor */
typedef struct{uint8_t used,type,mps,itf;}epd_t;               /* [0]=OUT [1]=IN, index = endpoint number 1..7 */
static epd_t epm[2][8];
static void parse_cfg(const uint8_t*c,int n){
  if(n<9||c[1]!=2||n<(c[2]|c[3]<<8))return; for(int d=0;d<2;d++)for(int e=0;e<8;e++)epm[d][e].used=0;
  int itf=0; for(int i=0;i+1<n&&c[i]>1&&i+c[i]<=n;i+=c[i]){ if(c[i+1]==4&&c[i]>=9)itf=c[i+2];
    if(c[i+1]==5&&c[i]>=7){int e=c[i+2]&15,m=c[i+4]|(c[i+5]&7)<<8; if(!e||e>7||(c[i+3]&3)==1)continue;   /* ponytail: no isochronous, the cable is far too slow */
      epm[c[i+2]>>7][e]=(epd_t){1,c[i+3]&3,m>64?64:m,itf};}}}
static void mcpy(void*d,const void*s,int n){uint8_t*a=d;const uint8_t*b=s;while(n-->0)*a++=*b++;}
