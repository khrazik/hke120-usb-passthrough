/* HKE120 transmitter, U17 = CH32X035G8U6: becomes whatever USB device is plugged into the receiver.
 * Polled, no interrupts: the USB block NAKs by itself while an event is pending (INT_BUSY). */
#include "ch32x035.h"
#include "ch32x035_usb.h"
#include "link.h"
void *memcpy(void*d,const void*s,unsigned n){mcpy(d,s,n);return d;}
void *memset(void*d,int c,unsigned n){uint8_t*a=d;while(n--)*a++=c;return d;}
#define MS 48000u
static uint32_t now(void){return *(volatile uint32_t*)0xE000F008;}

/* ---- link UART: USART1, PB10 out / PB11 in, receive by circular DMA ---- */
static uint8_t rb[512],tb[1024]; static unsigned rr,tw,tr;
static void tpump(void){while(tr!=tw&&(USART1->STATR&0x80)){USART1->DATAR=tb[tr%sizeof tb];tr++;}}
void ltx(uint8_t b){while(tw-tr>=sizeof tb)tpump();tb[tw%sizeof tb]=b;tw++;tpump();}
static void uart_init(void){
  RCC->APB2PCENR|=RCC_AFIOEN|RCC_IOPBEN|RCC_IOPCEN|RCC_USART1EN; RCC->AHBPCENR|=RCC_DMA1EN|(1u<<12);
  GPIOB->BSHR=1u<<10|1u<<11;                                   /* idle high, pull-up on the input */
  GPIOB->CFGHR=(GPIOB->CFGHR&~0xff00u)|0x8b00u;                /* PB10 AF push-pull, PB11 input pull-up */
  USART1->BRR=(48000000+LINK_BAUD/2)/LINK_BAUD; USART1->CTLR3=0x40;
  DMA1_Channel5->PADDR=(uint32_t)&USART1->DATAR; DMA1_Channel5->MADDR=(uint32_t)rb; DMA1_Channel5->CNTR=sizeof rb;
  DMA1_Channel5->CFGR=0x80|0x20|0x01;                          /* memory increment, circular, enable */
  USART1->CTLR1=0x200C; }

/* ---- USB device ---- */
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

static struct{uint8_t q[2][64],n[2],r,cnt,busy,recv,stall;}in[8];
static struct{uint8_t d[64],n,seq,pend,stall;uint32_t t;}out[8];
static uint8_t connected,gen,ep0=64,configured; static uint32_t seen,setups,busrst,spurious,lost;

static enum{IDLE,OUTDATA,WAIT,INDATA,STIN}cs; static uint8_t su[8],seq,ridx,addr,setaddr,zlp,tries;
static uint8_t cb[CTLMAX]; static int cn,cp; static uint32_t ct;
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
  AFIO->CTLR=(AFIO->CTLR&~0x4Fu)|0x88;                         /* 5 V supply: PHY regulator, 10k pull-up, USB pins on */
  USBFSD->BASE_CTRL=0; usb_ep_init(); USBFSD->DEV_ADDR=0; USBFSD->BASE_CTRL=USBFS_UC_DEV_PU_EN|USBFS_UC_INT_BUSY|USBFS_UC_DMA_EN;
  USBFSD->INT_FG=0xff; USBFSD->UDEV_CTRL=USBFS_UD_PD_DIS|USBFS_UD_PORT_EN; USBFSD->INT_EN=USBFS_UIE_BUS_RST|USBFS_UIE_TRANSFER; connected=1; }

static void ctl_send(void){ ridx=0;cn=(su[0]&0x80)?0:cn;ct=now();
  if(!(su[0]&0x80))for(int o=0,i=0;o<cn;o+=CHUNK,i++){uint8_t h[2]={seq,i};lsend('T',h,2,cb+o,cn-o>CHUNK?CHUNK:cn-o);}
  lsend('S',&seq,1,su,8); }
static void ctl_stall(void){*ctrl[0]=USBFS_UEP_T_RES_STALL|USBFS_UEP_R_RES_STALL|TTOG|RTOG;cs=IDLE;}
static void ctl_load(void){int n=cn-cp;if(n>ep0)n=ep0;mcpy(bufs[0],cb+cp,n);cp+=n;USBFSD->UEP0_TX_LEN=n;zlp=n==ep0&&cp==cn&&cn<WLEN;tres(0,USBFS_UEP_T_RES_ACK);}
static void ctl_done(int stall){
  if(stall){ctl_stall();return;}
  if(su[0]==0x80&&su[1]==6&&su[3]==2)parse_cfg(cb,cn);
  if((su[0]&0x7f)==0&&su[1]==9){eps_off();if(su[2]){configured=su[2];for(int d=0;d<2;d++)for(int e=1;e<8;e++)ep_reset_one(d,e);}}
  if(su[0]==1&&su[1]==11)for(int d=0;d<2;d++)for(int e=1;e<8;e++)if(epm[d][e].itf==su[4])ep_reset_one(d,e);
  if(su[0]==2&&su[1]==1&&!su[2])ep_reset_one(su[4]>>7,su[4]&7);
  if((su[0]&0x80)&&WLEN){if(cn>WLEN)cn=WLEN;cp=0;cs=INDATA;*ctrl[0]=TTOG|RTOG|TNAK|USBFS_UEP_R_RES_ACK;ctl_load();}
  else{cs=STIN;USBFSD->UEP0_TX_LEN=0;*ctrl[0]=TTOG|RTOG|USBFS_UEP_T_RES_ACK|RNAK;}}

static void usb_poll(void){
  uint8_t f=USBFSD->INT_FG; if(!connected)return;
  if(f&USBFS_UIF_TRANSFER){ uint8_t s=USBFSD->INT_ST,e=s&15,tok=s&USBFS_UIS_TOKEN_MASK;
    if(tok==USBFS_UIS_TOKEN_SETUP){ mcpy(su,bufs[0],8);*ctrl[0]=TTOG|RTOG|TNAK|RNAK;seq++;tries=0;cn=0;setaddr=0;setups++;
      if(su[0]==0&&su[1]==5){addr=su[2]&127;setaddr=1;cs=STIN;USBFSD->UEP0_TX_LEN=0;tres(0,USBFS_UEP_T_RES_ACK);}
      else if(!(su[0]&0x80)&&WLEN){if(WLEN>CTLMAX)ctl_stall();else{cs=OUTDATA;rres(0,USBFS_UEP_R_RES_ACK);}}
      else{cs=WAIT;ctl_send();} }
    else if(e==0&&tok==USBFS_UIS_TOKEN_OUT){
      if(cs==OUTDATA&&(s&USBFS_UIS_TOG_OK)){int n=USBFSD->RX_LEN;if(cn+n>CTLMAX)n=CTLMAX-cn;mcpy(cb+cn,bufs[0],n);cn+=n;*ctrl[0]^=RTOG;
        if(cn>=WLEN||n<ep0){rres(0,RNAK);cs=WAIT;ctl_send();}}
      else if(cs==INDATA){cs=IDLE;tres(0,TNAK);} }
    else if(e==0&&tok==USBFS_UIS_TOKEN_IN){
      if(cs==STIN){if(setaddr){USBFSD->DEV_ADDR=addr;setaddr=0;}cs=IDLE;tres(0,TNAK);}
      else if(cs==INDATA){*ctrl[0]^=TTOG;tres(0,TNAK);if(cp<cn||zlp)ctl_load();} }
    else if(e&&e<8&&tok==USBFS_UIS_TOKEN_IN){ if(in[e].busy){in[e].busy=0;in[e].r^=1;in[e].cnt--;*ctrl[e]^=TTOG;tres(e,TNAK);LS('i',e,in[e].recv,in[e].cnt);} }
    else if(e&&e<8&&tok==USBFS_UIS_TOKEN_OUT){ if(s&USBFS_UIS_TOG_OK){int n=USBFSD->RX_LEN;if(n>64)n=64;rres(e,RNAK);*ctrl[e]^=RTOG;
        mcpy(out[e].d,obuf(e),n);out[e].n=n;out[e].seq++;out[e].pend=1;out[e].t=now();uint8_t h[2]={e,out[e].seq};lsend('O',h,2,out[e].d,n);} }
    USBFSD->INT_FG=USBFS_UIF_TRANSFER; }
  else if(f&USBFS_UIF_BUS_RST){
    /* the flag also fires without a reset (seen while sending data): a real one holds both lines low for >=10 ms */
    for(uint32_t t=now();now()-t<MS/5;)if(USBFSD->UDEV_CTRL&(USBFS_UD_DP_PIN|USBFS_UD_DM_PIN)){spurious++;USBFSD->INT_FG=USBFS_UIF_BUS_RST;return;}
    busrst++;USBFSD->DEV_ADDR=0;usb_ep_init();USBFSD->INT_FG=USBFS_UIF_BUS_RST;}
  else if(f)USBFSD->INT_FG=f; }

static void to_bootloader(void){ usb_off(); FLASH->KEYR=0x45670123;FLASH->KEYR=0xCDEF89AB;FLASH->BOOT_MODEKEYR=0x45670123;FLASH->BOOT_MODEKEYR=0xCDEF89AB;
  FLASH->STATR|=1u<<14; FLASH->CTLR|=0x80; uint32_t t=now();while(now()-t<300*MS); NVIC->CFGR=0xBEEF0000u|0x80; for(;;); }

static void frame(lrx_t*r){ uint8_t*b=r->b,e=b[0]&7;
  switch(r->type){
  case 'A': if(r->len<3)break; seen=now(); if(connected&&(!b[0]||b[1]!=gen)){usb_off();ct=now();}
    if(b[0]&&!connected&&now()-ct>150*MS){gen=b[1];ep0=b[2];usb_on();} break;
  case 'C': if(cs!=WAIT||r->len<3||b[0]!=seq||b[1]!=ridx)break; ridx++;ct=now(); {int n=r->len-3;if(su[0]&0x80){if(cn+n>CTLMAX)n=CTLMAX-cn;mcpy(cb+cn,b+3,n);cn+=n;}}
    if(b[2]&F_LAST)ctl_done(b[2]&F_STALL); break;
  case 'I': if(r->len<2||!configured||!epm[1][e].used||in[e].cnt>1)break; {int w=(in[e].r+in[e].cnt)&1,n=r->len-2;lost+=(uint8_t)(b[1]-in[e].recv);if(n>64)n=64;mcpy(in[e].q[w],b+2,n);in[e].n[w]=n;in[e].cnt++;in[e].recv=b[1]+1;} break;
  case 'o': if(r->len>1&&out[e].pend&&b[1]==out[e].seq){out[e].pend=0;if(!out[e].stall)rres(e,USBFS_UEP_R_RES_ACK);} break;
  case 'X': if(b[0]&0x80){in[e].stall=1;tres(e,USBFS_UEP_T_RES_STALL);}else{out[e].stall=1;out[e].pend=0;rres(e,USBFS_UEP_R_RES_STALL);} break;
  case 'B': to_bootloader(); } }

int main(void){
  FLASH->ACTLR=(FLASH->ACTLR&~3u)|2; RCC->CFGR0&=~0xF0u; *(volatile uint32_t*)0xE000F000=5;      /* 48 MHz HSI, SysTick at HCLK */
  uart_init(); usb_off(); static lrx_t r; uint32_t th=now(),ti=th;
  for(;;){ tpump(); usb_poll();
    unsigned w=sizeof rb-DMA1_Channel5->CNTR; while(rr!=w%sizeof rb){uint8_t d=rb[rr];rr=(rr+1)%sizeof rb;if(lrx(&r,d)){frame(&r);usb_poll();}}
    for(int e=1;e<8;e++)if(configured&&in[e].cnt&&!in[e].busy&&!in[e].stall){int k=in[e].r;mcpy(ibuf(e),in[e].q[k],in[e].n[k]);*tlen[e]=in[e].n[k];in[e].busy=1;tres(e,USBFS_UEP_T_RES_ACK);}
    if(cs==WAIT&&now()-ct>600*MS){if(++tries>6)ctl_stall();else ctl_send();}
    for(int e=1;e<8;e++)if(out[e].pend&&now()-out[e].t>300*MS){out[e].t=now();uint8_t h[2]={e,out[e].seq};lsend('O',h,2,out[e].d,out[e].n);}
    if(connected&&now()-seen>1500*MS)usb_off();
    if(now()-ti>50*MS){ti=now();if(configured)for(int e=1;e<8;e++)if(epm[1][e].used)LS('i',e,in[e].recv,in[e].cnt);}
    if(now()-th>500*MS){th=now();LS('H',connected,configured,USBFSD->DEV_ADDR,(uint8_t)lost,(uint8_t)r.bad,(uint8_t)spurious,cs);} } }
void SystemInit(void){}
