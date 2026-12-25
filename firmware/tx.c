/* HKE120 transmitter, U17 = CH32X035G8U6: becomes whatever USB devices are plugged into the receiver.
 * USB is handled in the interrupt, because a SETUP cannot be NAKed: three unanswered tries and the PC reports an error.
 * The interrupt never touches the link; it leaves flags (ctlgo, ackq, outq) for the main loop. Shared state is changed by
 * the main loop only between di() and ei(). */
#include "ch32x035.h"
#include "ch32x035_usb.h"
#include "link.h"
void *memcpy(void*d,const void*s,unsigned n){mcpy(d,s,n);return d;}
void *memset(void*d,int c,unsigned n){uint8_t*a=d;while(n--)*a++=c;return d;}
#define MS 48000u
#define di() __asm__ volatile("csrc 0x800,%0\n fence.i"::"r"(0x88):"memory")
#define ei() __asm__ volatile("csrs 0x800,%0"::"r"(0x88):"memory")
static uint32_t now(void){return *(volatile uint32_t*)0xE000F008;}

/* ---- link UART: USART1, PB10 out / PB11 in, receive by circular DMA ---- */
static uint8_t rb[1024],tb[1024]; static unsigned rr,tw,tr; static uint8_t dl=BASE_DL;
static void tpump(void){while(tr!=tw&&(USART1->STATR&0x80)){USART1->DATAR=tb[tr%sizeof tb];tr++;}}
void ltx(uint8_t b){while(tw-tr>=sizeof tb)tpump();tb[tw%sizeof tb]=b;tw++;tpump();}
static void setspeed(uint8_t d){ while(tr!=tw)tpump(); while(!(USART1->STATR&0x40)); dl=d; USART1->BRR=BRR_OF(d); }
static void uart_init(void){
  RCC->APB2PCENR|=RCC_AFIOEN|RCC_IOPBEN|RCC_IOPCEN|RCC_USART1EN; RCC->AHBPCENR|=RCC_DMA1EN|(1u<<12);
  GPIOB->BSHR=1u<<10|1u<<11;                                   /* idle high, pull-up on the input */
  GPIOB->CFGHR=(GPIOB->CFGHR&~0xff00u)|0x8b00u;                /* PB10 AF push-pull, PB11 input pull-up */
  USART1->BRR=BRR_OF(BASE_DL); USART1->CTLR3=0x40;
  DMA1_Channel5->PADDR=(uint32_t)&USART1->DATAR; DMA1_Channel5->MADDR=(uint32_t)rb; DMA1_Channel5->CNTR=sizeof rb;
  DMA1_Channel5->CFGR=0x80|0x20|0x01;                          /* memory increment, circular, enable */
  USART1->CTLR1=0x200C; }

/* ---- USB device ---- */
static void wcpy(void*d,const void*s,int n){uint32_t*a=d;const uint32_t*b=s;for(;n>0;n-=4)*a++=*b++;}       /* both aligned */
static uint8_t bufs[8][192] __attribute__((aligned(4)));       /* ep0+ep4 share [0]; others: OUT at 0, IN at 64 */
static volatile uint16_t*const ctrl[8]={&USBFSD->UEP0_CTRL_H,&USBFSD->UEP1_CTRL_H,&USBFSD->UEP2_CTRL_H,&USBFSD->UEP3_CTRL_H,&USBFSD->UEP4_CTRL_H,&USBFSD->UEP5_CTRL_H,&USBFSD->UEP6_CTRL_H,&USBFSD->UEP7_CTRL_H};
static volatile uint16_t*const tlen[8]={&USBFSD->UEP0_TX_LEN,&USBFSD->UEP1_TX_LEN,&USBFSD->UEP2_TX_LEN,&USBFSD->UEP3_TX_LEN,&USBFSD->UEP4_TX_LEN,&USBFSD->UEP5_TX_LEN,&USBFSD->UEP6_TX_LEN,&USBFSD->UEP7_TX_LEN};
static uint8_t*obuf(int e){return e==4?bufs[0]+64:bufs[e];}
static uint8_t*ibuf(int e){return e==4?bufs[0]+128:e?bufs[e]+64:bufs[0];}
#define TM USBFS_UEP_T_RES_MASK
#define RM USBFS_UEP_R_RES_MASK
#define TNAK USBFS_UEP_T_RES_NAK
#define RNAK USBFS_UEP_R_RES_NAK
#define TTOG USBFS_UEP_T_TOG
#define RTOG USBFS_UEP_R_TOG
static void tres(int e,int v){*ctrl[e]=(*ctrl[e]&~TM)|v;}
static void rres(int e,int v){*ctrl[e]=(*ctrl[e]&~RM)|v;}

static volatile struct{uint8_t q[2][64],n[2],r,cnt,busy,recv,stall,stallat;}in[8] __attribute__((aligned(4)));      /* recv = next sequence number wanted */
static volatile struct{uint8_t d[64],n,seq,pend,stall;uint32_t t;}out[8] __attribute__((aligned(4)));
static volatile uint8_t ctlgo,ackq,outq;
static volatile uint8_t boot,connected,gen,ep0=64,configured; static uint32_t volts=8,off,seen,spurious,lost,valid;
static void ack(int e){di();uint8_t p=(in[e].recv&15)<<4|((in[e].recv-in[e].cnt)&15);ei();LS(0x10|e,p);}
static void osend(int e){out[e].t=now();lsend(0x80|e<<4|(out[e].seq&15),0,0,out[e].d,out[e].n);}

static volatile enum{IDLE,OUTDATA,WAIT,INDATA,STIN}cs; static volatile uint8_t su[8] __attribute__((aligned(4))),seq,ridx,addr,setaddr,zlp;
static uint8_t cb[CTLMAX] __attribute__((aligned(4))); static volatile int cn,cp; static volatile uint32_t ct,c0;
/* self-test (echotest.py): 40 B1 'HK' keeps its header and data here, C0 B1 'HK' returns them; the receiver never sees these */
static uint8_t eb[264] __attribute__((aligned(4))); static int en;
static uint8_t trc[48][4] __attribute__((aligned(4))); static volatile uint32_t tn,stuck,longest;
#define ECHO (su[1]==0xB1&&su[2]=='H'&&su[3]=='K')
#define WLEN (su[6]|su[7]<<8)

static void ep_reset_one(int d,int e){ if(!epm[d][e].used)return;
  if(d){in[e].cnt=in[e].busy=in[e].recv=in[e].stall=0;*ctrl[e]=(*ctrl[e]&~(TM|TTOG))|TNAK;}
  else{out[e].pend=out[e].stall=out[e].seq=0;*ctrl[e]=(*ctrl[e]&~(RM|RTOG))|USBFS_UEP_R_RES_ACK;}}
static void eps_off(void){configured=0;for(int e=1;e<8;e++){*ctrl[e]=TNAK|RNAK;in[e].cnt=in[e].busy=in[e].recv=in[e].stall=0;out[e].pend=out[e].seq=out[e].stall=0;}}
static void usb_ep_init(void){
  USBFSD->UEP4_1_MOD=0xCC;USBFSD->UEP2_3_MOD=0xCC;USBFSD->UEP567_MOD=0x3F;
  USBFSD->UEP0_DMA=(uint32_t)bufs[0];USBFSD->UEP1_DMA=(uint32_t)bufs[1];USBFSD->UEP2_DMA=(uint32_t)bufs[2];USBFSD->UEP3_DMA=(uint32_t)bufs[3];
  USBFSD->UEP5_DMA=(uint32_t)bufs[5];USBFSD->UEP6_DMA=(uint32_t)bufs[6];USBFSD->UEP7_DMA=(uint32_t)bufs[7];
  *ctrl[0]=TNAK|USBFS_UEP_R_RES_ACK; eps_off(); cs=IDLE;setaddr=0; }
static void usb_off(void){ AFIO->CTLR&=~0x8Fu; USBFSD->BASE_CTRL=USBFS_UC_RESET_SIE|USBFS_UC_CLR_ALL; uint32_t t=now();while(now()-t<MS/50); USBFSD->BASE_CTRL=0;
  GPIOC->CFGXR=(GPIOC->CFGXR&~0xffu)|0x44; connected=0; eps_off(); cs=IDLE; }
static void usb_on(void){ GPIOC->OUTDR|=1u<<17; GPIOC->CFGXR=(GPIOC->CFGXR&~0xffu)|0x84;       /* D- floating, D+ pull-up */
  AFIO->CTLR=(AFIO->CTLR&~0x4Fu)|(volts&8?0x88:0xCC);          /* USB pins on; above 4 V: driver regulated, 10k pull-up; at 3.3 V: driver direct, 1.5k */
  USBFSD->BASE_CTRL=0; usb_ep_init(); USBFSD->DEV_ADDR=0; USBFSD->BASE_CTRL=USBFS_UC_DEV_PU_EN|USBFS_UC_INT_BUSY|USBFS_UC_DMA_EN;
  USBFSD->INT_FG=0xff; USBFSD->UDEV_CTRL=USBFS_UD_PD_DIS|USBFS_UD_PORT_EN; USBFSD->INT_EN=USBFS_UIE_BUS_RST|USBFS_UIE_TRANSFER; connected=1; }

static void ctl_send(void){ di();ctlgo=0;uint8_t q=seq,s[8];int n=(su[0]&0x80)?0:cn;ridx=0;if(su[0]&0x80)cn=0;mcpy(s,su,8);ct=now();ei();
  for(int o=0,i=0;o<n&&q==seq;o+=CHUNK,i++){uint8_t h[2]={q,i};lsend('T',h,2,cb+o,n-o>CHUNK?CHUNK:n-o);}
  lsend('S',&q,1,s,8); ct=now(); }
/* hand the next queued IN packet to the USB block; a stall waits until all data before it has gone */
static void load(int e){ if(in[e].busy)return;
  if(in[e].cnt){int k=in[e].r,n=in[e].n[k];wcpy(ibuf(e),(const void*)in[e].q[k],n);                /* the interrupt leaves an idle endpoint alone */
    di();if(in[e].cnt&&in[e].r==k){*tlen[e]=n;in[e].busy=1;tres(e,USBFS_UEP_T_RES_ACK);}ei();}     /* unless there was a bus reset */
  else if(in[e].stall&&(in[e].recv&15)==in[e].stallat){di();tres(e,USBFS_UEP_T_RES_STALL);ei();}}
static void ctl_stall(void){*ctrl[0]=USBFS_UEP_T_RES_STALL|USBFS_UEP_R_RES_STALL|TTOG|RTOG;cs=IDLE;}
static void ctl_load(void){int n=cn-cp;if(n>ep0)n=ep0;wcpy(bufs[0],cb+cp,n);cp+=n;USBFSD->UEP0_TX_LEN=n;zlp=n==ep0&&cp==cn&&cn<WLEN;tres(0,USBFS_UEP_T_RES_ACK);}
static void ctl_done(int stall){
  if(stall){ctl_stall();return;}
  if((su[0]&0x7f)==0&&su[1]==9){eps_off();if(su[2]){configured=su[2];for(int d=0;d<2;d++)for(int e=1;e<8;e++)ep_reset_one(d,e);}}
  if(su[0]==1&&su[1]==11)for(int d=0;d<2;d++)for(int e=1;e<8;e++)if(epm[d][e].itf==su[4])ep_reset_one(d,e);
  if(su[0]==2&&su[1]==1&&!su[2])ep_reset_one(su[4]>>7,su[4]&7);
  if((su[0]&0x80)&&WLEN){if(cn>WLEN)cn=WLEN;cp=0;cs=INDATA;*ctrl[0]=TTOG|RTOG|TNAK|USBFS_UEP_R_RES_ACK;ctl_load();}
  else{cs=STIN;USBFSD->UEP0_TX_LEN=0;*ctrl[0]=TTOG|RTOG|USBFS_UEP_T_RES_ACK|RNAK;}}

static inline void clr(uint8_t s,int n){ USBFSD->INT_FG=USBFS_UIF_TRANSFER; uint8_t*q=trc[tn++%48];q[0]=s;q[1]=cs;q[2]=n;q[3]=0; }
/* While an event is pending every endpoint answers "busy", and a SETUP is not answered at all; after three tries the PC reports
 * -32 or -71. So this runs from RAM, stays short, and leaves the copying of IN data to the main loop. */
__attribute__((interrupt,section(".data.isr"))) void USBFS_IRQHandler(void){ uint8_t f; uint32_t t0=now();
  while((f=USBFSD->INT_FG)&(USBFS_UIF_TRANSFER|USBFS_UIF_BUS_RST)){
  if(f&USBFS_UIF_TRANSFER){ uint8_t s=USBFSD->INT_ST,e,tok; int n=USBFSD->RX_LEN; if(n>64)n=64;
    e=s&15;tok=s&USBFS_UIS_TOKEN_MASK;
    if(tok==USBFS_UIS_TOKEN_SETUP){ wcpy(su,bufs[0],8);*ctrl[0]=TTOG|RTOG|TNAK|RNAK;seq++;c0=now();cn=0;setaddr=0;
      if(su[0]==0x40&&su[1]==0xB0&&su[2]=='H'&&su[3]=='K'&&su[4]=='E'&&su[5]=='1')boot=1;      /* update over USB: txboot.py */
      if(su[0]==0xC0&&su[1]==0xB3&&su[2]=='H'&&su[3]=='K'){       /* clock: time, trim, calibration; wIndex 1..32 sets the trim to 0..31 */
        if(su[4]&&su[4]<33)RCC->CTLR=(RCC->CTLR&~0xF8u)|(uint32_t)(su[4]-1)<<3;
        if(su[5]==1)AFIO->CTLR&=~0x40u; if(su[5]==2&&!(volts&8))AFIO->CTLR|=0x40;                       /* USB driver for 5 V / for 3.3 V, the latter never at 5 V */
        uint32_t w[4]={now(),RCC->CTLR,volts,AFIO->CTLR};wcpy(cb,w,16);cn=16;ctl_done(0);}
      else if(su[0]==0xC0&&su[1]==0xB2&&su[2]=='H'&&su[3]=='K'){wcpy(cb,(const void*)&tn,4);wcpy(cb+4,(const void*)&stuck,4);wcpy(cb+8,(const void*)&longest,4);wcpy(cb+12,trc,sizeof trc);cn=12+sizeof trc;longest=0;ctl_done(0);}
      else if(su[0]==0xC0&&ECHO){cn=en;mcpy(cb,eb,en);ctl_done(0);}
      else if(su[0]==0&&su[1]==5){addr=su[2]&127;setaddr=1;cs=STIN;USBFSD->UEP0_TX_LEN=0;tres(0,USBFS_UEP_T_RES_ACK);}
      else if(!(su[0]&0x80)&&WLEN){if(WLEN>CTLMAX)ctl_stall();else{cs=OUTDATA;rres(0,USBFS_UEP_R_RES_ACK);}}
      else{cs=WAIT;ct=c0;ctlgo=1;} }
    else if(e==0&&tok==USBFS_UIS_TOKEN_OUT){
      if(cs==OUTDATA){ if(s&USBFS_UIS_TOG_OK){if(cn+n>CTLMAX)n=CTLMAX-cn;wcpy(cb+cn,bufs[0],n);cn+=n;*ctrl[0]^=RTOG;
        if(cn>=WLEN||n<ep0){rres(0,RNAK);
          if(su[0]==0x40&&ECHO){int k=cn>256?256:cn;wcpy(eb,(const void*)su,8);wcpy(eb+8,cb,k);en=8+k;cn=0;ctl_done(0);}else{cs=WAIT;ct=now();ctlgo=1;}}} }
      else if(cs==INDATA){cs=IDLE;tres(0,TNAK);} }
    else if(e==0&&tok==USBFS_UIS_TOKEN_IN){
      if(cs==STIN){if(setaddr){USBFSD->DEV_ADDR=addr;setaddr=0;}cs=IDLE;tres(0,TNAK);}
      else if(cs==INDATA){*ctrl[0]^=TTOG;tres(0,TNAK);if(cp<cn||zlp)ctl_load();} }
    else if(e<8&&tok==USBFS_UIS_TOKEN_IN){ if(in[e].busy){*ctrl[e]^=TTOG;tres(e,TNAK);clr(s,n);
        in[e].busy=0;in[e].r^=1;in[e].cnt--;ackq|=1<<e;continue;} }
    else if(e<8&&tok==USBFS_UIS_TOKEN_OUT&&(s&USBFS_UIS_TOG_OK)){ rres(e,RNAK);*ctrl[e]^=RTOG;clr(s,n);
        wcpy(out[e].d,obuf(e),n);out[e].n=n;out[e].seq++;out[e].t=now();out[e].pend=1;outq|=1<<e;continue; }
    clr(s,n); }
  else{ int real=1;
    /* the flag also fires without a reset (seen while sending data): a real one holds both lines low for >=10 ms */
    for(uint32_t t=now();now()-t<MS/5;)if(USBFSD->UDEV_CTRL&(USBFS_UD_DP_PIN|USBFS_UD_DM_PIN)){real=0;break;}
    if(real){USBFSD->DEV_ADDR=0;usb_ep_init();ctlgo=ackq=outq=0;}else spurious++;
    USBFSD->INT_FG=USBFS_UIF_BUS_RST; } }
  t0=now()-t0; if(t0>longest)longest=t0; }

/* supply voltage: bit i = above step i of the chip's voltage detector */
static uint32_t volt(void){ uint32_t v=0; RCC->APB1PCENR|=1u<<28; for(int i=0;i<4;i++){PWR->CTLR=(PWR->CTLR&~0x60u)|0x10|i<<5;uint32_t t=now();while(now()-t<MS);if(!(PWR->CSR&4))v|=1u<<i;} return v; }

static void to_bootloader(void){ di(); usb_off(); FLASH->KEYR=0x45670123;FLASH->KEYR=0xCDEF89AB;FLASH->BOOT_MODEKEYR=0x45670123;FLASH->BOOT_MODEKEYR=0xCDEF89AB;
  FLASH->STATR|=1u<<14; FLASH->CTLR|=0x80; uint32_t t=now();while(now()-t<300*MS); NVIC->CFGR=0xBEEF0000u|0x80; for(;;); }

static void frame(lrx_t*r){ uint8_t*b=r->b,t=r->type,e=b[0]&7; int n=r->len; valid=now();
  if(t&0x80){ e=t>>4&7; if(!configured||!epm[1][e].used)return;
    if((t&15)!=(in[e].recv&15)){lost++;ack(e);return;} if(in[e].cnt>1||n>64)return;     /* something is missing or repeated: say what is wanted */
    int w=(in[e].r+in[e].cnt)&1;mcpy(in[e].q[w],b,n);in[e].n[w]=n;           /* the interrupt does not change r+cnt */
    di();in[e].cnt++;in[e].recv++;ei();load(e);return; }
  if((t&0xf0)==0x20){ e=t&7; di();if(n&&out[e].pend&&b[0]==(out[e].seq&15)){out[e].pend=0;if(!out[e].stall)rres(e,USBFS_UEP_R_RES_ACK);}ei(); return; }
  switch(t){
  case 'R': LS('r',b[0]); if(b[0]>=5&&b[0]<=BASE_DL)setspeed(b[0]); break;
  case 'P': lsend('p',0,0,b,n); break;
  case 'A': if(r->len<3)break; seen=now(); if(connected&&(!b[0]||b[1]!=gen)){di();usb_off();ei();off=now();}
    if(b[0]&&!connected&&now()-off>250*MS){di();gen=b[1];ep0=b[2];usb_on();ei();} break;
  case 'C': { if(n<3)break; n-=3; int in_=su[0]&0x80; di();
    if(cs!=WAIT||b[0]!=seq||b[1]!=ridx){ei();break;}
    ridx++;ct=now(); if(in_){if(cn+n>CTLMAX)n=CTLMAX-cn;mcpy(cb+cn,b+3,n);cn+=n;}
    if(b[2]&F_LAST){ if(!(b[2]&F_STALL)&&su[0]==0x80&&su[1]==6&&su[3]==2)parse_cfg(cb,cn); ctl_done(b[2]&F_STALL); } ei(); break; }
  case 'X': if(n<2)break; di(); if(b[0]&0x80){if(configured&&epm[1][e].used){in[e].stall=1;in[e].stallat=b[1];}}
    else if(out[e].pend&&b[1]==(out[e].seq&15)){out[e].stall=1;out[e].pend=0;rres(e,USBFS_UEP_R_RES_STALL);} ei(); break;
  case 'B': to_bootloader(); } }

int main(void){
  FLASH->ACTLR=(FLASH->ACTLR&~3u)|2; RCC->CFGR0&=~0xF0u; *(volatile uint32_t*)0xE000F000=5;      /* 48 MHz HSI, SysTick at HCLK */
  __asm__ volatile("csrw 0x804,zero"); NVIC->IENR[USBFS_IRQn>>5]=1u<<(USBFS_IRQn&31);             /* plain interrupt entry, clang saves the registers */
  volts=volt(); uart_init(); di();usb_off();ei(); static lrx_t r; uint32_t th=now(),ti=th;
  for(;;){ __asm__ volatile("":::"memory"); tpump();
    unsigned w=sizeof rb-DMA1_Channel5->CNTR; while(rr!=w%sizeof rb){uint8_t d=rb[rr];rr=(rr+1)%sizeof rb;if(lrx(&r,d))frame(&r);}
    if(ctlgo)ctl_send();
    if(ackq|outq){di();uint8_t a=ackq,o=outq;ackq=outq=0;ei();for(int e=1;e<8;e++){if(a>>e&1){load(e);ack(e);}if(o>>e&1&&out[e].pend)osend(e);}}
    if(boot)to_bootloader();
    if(AFIO->CTLR&0x40&&!(PWR->CSR&4)){AFIO->CTLR&=~0x40u;volts=15;}     /* the supply rose above 4 V: never put that on the data lines */
    if(configured)for(int e=1;e<8;e++)load(e);
    {static uint32_t t;if(!(USBFSD->INT_FG&USBFS_UIF_TRANSFER))t=now();else if(now()-t>MS/2){t=now();stuck++;NVIC->IPSR[USBFS_IRQn>>5]=1u<<(USBFS_IRQn&31);}}   /* an event nobody picked up */
    di();uint32_t age=cs==WAIT&&!ctlgo?now()-ct:0,all=now()-c0;ei();
    if(age>150*MS){if(all>5500*MS){di();if(cs==WAIT)ctl_stall();ei();}else ctl_send();}
    if(dl!=BASE_DL&&now()-valid>500*MS){setspeed(BASE_DL);r.st=0;}                                 /* receiver gone or speed too high */
    for(int e=1;e<8;e++){di();int again=out[e].pend&&now()-out[e].t>100*MS;ei();if(again)osend(e);}
    if(connected&&now()-seen>3000*MS){di();usb_off();ei();off=now();}
    if(now()-ti>10*MS){ti=now();if(configured)for(int e=1;e<8;e++)if(epm[1][e].used)ack(e);}
    if(now()-th>500*MS){th=now();LS('H',connected,configured,USBFSD->DEV_ADDR,(uint8_t)lost,(uint8_t)r.bad,(uint8_t)spurious,cs,dl);} } }
void SystemInit(void){}
