/* HKE120 receiver, U5 = CH582M: USB host. Passes the first device found on either port to the transmitter.
 * Console on HJ1 (115200): log output; 'v' toggles printing of input data, 'B' reboots the transmitter into its bootloader. */
#include "CH58x_common.h"
#include <stdarg.h>
#include "link.h"
#include "ISP583.h"
void *memcpy(void*d,const void*s,size_t n){mcpy(d,s,n);return d;}
void *memset(void*d,int c,size_t n){uint8_t*a=d;while(n--)*a++=c;return d;}
uint8_t Com_Buffer[256] __attribute__((aligned(4))),U2Com_Buffer[256] __attribute__((aligned(4)));   /* only the SDK's enumeration helpers use these */
#define MS 60000u
static uint32_t now(void){return (uint32_t)SysTick->CNT;}

/* ---- console: never blocks, drops output when full ---- */
static char lb[1024]; static unsigned lw,lr; static int verbose=1;
static void lpump(void){while(lr!=lw&&R8_UART1_TFC<UART_FIFO_SIZE){R8_UART1_THR=lb[lr%sizeof lb];lr++;}}
static void pc(char c){if(lw-lr<sizeof lb){lb[lw%sizeof lb]=c;lw++;}}
static void ph(uint32_t v,int n){while(n--)pc("0123456789abcdef"[(v>>(n*4))&15]);}
static void pf(const char*f,...){va_list a;va_start(a,f);for(;*f;f++){if(*f=='\n')pc('\r');if(*f!='%'){pc(*f);continue;}
  switch(*++f){case 'x':ph(va_arg(a,uint32_t),2);break;case 'd':{uint32_t v=va_arg(a,uint32_t);char b[11];int i=0;do b[i++]='0'+v%10;while(v/=10);while(i)pc(b[--i]);break;}
  case 's':{const char*s=va_arg(a,const char*);while(*s)pc(*s++);}}}va_end(a);}

/* ---- link: UART3, PA5 out / PA4 in, receive by interrupt ---- */
static volatile uint8_t qb[512]; static volatile unsigned qw; static unsigned qr;
__attribute__((interrupt)) void UART3_IRQHandler(void){while(R8_UART3_RFC){qb[qw%sizeof qb]=R8_UART3_RBR;qw++;}(void)R8_UART3_IIR;}
void ltx(uint8_t b){while(R8_UART3_TFC==UART_FIFO_SIZE)lpump();R8_UART3_THR=b;}

/* ---- USB host ports ---- */
typedef struct{const char*name;volatile uint8_t*R;uint8_t*rx,*tx;_RootHubDev*dev;uint8_t(*analyze)(void);void(*reset)(void);uint8_t(*enable)(void);void(*disable)(void);
  void(*speed)(uint8_t);void(*addr)(uint8_t);uint8_t(*xact)(uint8_t,uint8_t,uint32_t);}port_t;
static uint8_t m1r[64] __attribute__((aligned(4))),m1t[64] __attribute__((aligned(4))),m2r[64] __attribute__((aligned(4))),m2t[64] __attribute__((aligned(4)));
static const port_t P[2]={
 {"bottom",(volatile uint8_t*)0x40008000,m1r,m1t,&ThisUsbDev,AnalyzeRootHub,ResetRootHubPort,EnableRootHubPort,DisableRootHubPort,SetUsbSpeed,SetHostUsbAddr,USBHostTransact},
 {"top",(volatile uint8_t*)0x40008400,m2r,m2t,&ThisUsb2Dev,AnalyzeRootU2Hub,ResetRootU2HubPort,EnableRootU2HubPort,DisableRootU2HubPort,SetUsb2Speed,SetHostUsb2Addr,USB2HostTransact}};
#define RXLEN(p) ((p)->R[8])
#define TXLEN(p) ((p)->R[0x2c])
#define T1 (RB_UH_R_TOG|RB_UH_T_TOG)
#define NAK (USB_PID_NAK|ERR_USB_TRANSFER)
#define STALL (USB_PID_STALL|ERR_USB_TRANSFER)
static const port_t*act; static uint8_t gen,ep0=8;

/* A device may NAK a control stage for as long as it likes. Meanwhile keep the heartbeat, the link and the other
 * endpoints going, and give up as soon as the PC has moved on to another request. */
static int inctl,abortctl,stage; static void service(void);
static uint8_t xw(const port_t*p,uint8_t pid,uint8_t tog,const uint8_t*d,int n){
  uint32_t t=now(); uint8_t s; stage++;
  do{ if(pid!=USB_PID_IN<<4){mcpy(p->tx,d,n);TXLEN(p)=n;} if((s=p->xact(pid,tog,0))!=NAK)return s;
    service(); mDelayuS(100); }while(!abortctl&&now()-t<5000*MS);
  return s; }

/* one control transfer; *n = bytes received */
static uint8_t ctl(const port_t*p,const uint8_t*q,uint8_t*d,int max,int*n){
  int len=q[6]|q[7]<<8,got=0; uint8_t s,t=T1; stage=0; if(n)*n=0;
  if((s=xw(p,USB_PID_SETUP<<4,0,q,8)))return s;
  if(q[0]&0x80){ while(got<len){ if((s=xw(p,USB_PID_IN<<4,t,0,0)))return s; int k=RXLEN(p); for(int i=0;i<k;i++)if(got+i<max)d[got+i]=p->rx[i]; got+=k;t^=T1; if(k<ep0)break; }
    if(n)*n=got<max?got:max; return xw(p,len?USB_PID_OUT<<4:USB_PID_IN<<4,T1,0,0); }
  while(got<len){int k=len-got>ep0?ep0:len-got;if((s=xw(p,USB_PID_OUT<<4,t,d+got,k)))return s;got+=k;t^=T1;}
  return xw(p,USB_PID_IN<<4,T1,0,0); }

/* ---- endpoints ---- */
static struct{uint8_t tog,sent,recv,queued,stall;uint32_t t,poll;}in[8];
static struct{uint8_t tog,seq,done,pend,n,d[64];}out[8];
static uint8_t configured;
static void ep_reset(int d,int e){if(d){memset(&in[e],0,sizeof in[e]);}else{out[e].tog=out[e].pend=0;out[e].done=out[e].seq=0;}}

static uint8_t cb[CTLMAX],lastseq,have; static int cn; static uint8_t cflag;
static void reply(void){int o=0,i=0;do{int k=cn-o>CHUNK?CHUNK:cn-o;uint8_t h[3]={lastseq,i,o+k>=cn?F_LAST|cflag:0};lsend('C',h,3,cb+o,k);o+=k;i++;}while(o<cn);}
static void control(uint8_t seq,const uint8_t*q){
  if(have&&seq==lastseq){reply();return;}                       /* the transmitter asked again: same answer, no second run */
  int n=0,wl=q[6]|q[7]<<8; uint8_t s; lastseq=seq;have=1;cflag=0;
  if(!(q[0]&0x80)&&wl!=cn){have=0;return;}                      /* OUT data incomplete: let it retry */
  uint32_t t0=now(); uint8_t rq[8];mcpy(rq,q,8);q=rq;   /* q pointed into the link buffer, which service() reuses */
  inctl=1;abortctl=0;s=ctl(act,q,cb,CTLMAX,&n);inctl=0; if(s){n=0;cflag=F_STALL;}
  if(s)pf("ctl %x %x %x%x %x%x %d -> %s stage %d, %d ms\n",q[0],q[1],q[3],q[2],q[5],q[4],wl,s==STALL?"stall":s==NAK?"no answer":"error",stage,(now()-t0)/MS);
  else pf("ctl %x %x %x%x %x%x %d -> %d\n",q[0],q[1],q[3],q[2],q[5],q[4],wl,n);
  if(abortctl){have=0;cn=0;return;}
  if(!(q[0]&0x80))n=0;
  if(!s){ if(q[0]==0x80&&q[1]==6&&q[3]==2)parse_cfg(cb,n);
    if(q[0]==0&&q[1]==9){configured=q[2];for(int e=1;e<8;e++){ep_reset(0,e);ep_reset(1,e);if(configured)for(int d=0;d<2;d++)if(epm[d][e].used)pf("  endpoint %d %s, %d bytes\n",e,d?"in":"out",epm[d][e].mps);}}
    if(q[0]==1&&q[1]==11)for(int d=0;d<2;d++)for(int e=1;e<8;e++)if(epm[d][e].itf==q[4])ep_reset(d,e);
    if(q[0]==2&&q[1]==1&&!q[2])ep_reset(q[4]>>7,q[4]&7); }
  cn=n; reply(); cn=0; if(!(q[0]&0x80)||s)cn=0; else cn=n; }

static uint8_t hs[7]; static int hseen; static uint32_t ht;
static void frame(lrx_t*r){uint8_t*b=r->b,e=b[0]&7;
  if(r->type=='H'&&r->len==7){ht=now();if(!hseen||b[0]!=hs[0]||b[1]!=hs[1]||b[2]!=hs[2]||b[4]!=hs[4]||b[5]!=hs[5])pf("[tx] attached %d config %d address %d setups %d resets %d badframes %d state %d\n",b[0],b[1],b[2],b[3],b[4],b[5],b[6]);mcpy(hs,b,7);hseen=1;return;}
  if(!act)return;
  switch(r->type){
  case 'T': if(r->len>2){if(b[1]==0)cn=0;if(cn==b[1]*CHUNK&&cn+r->len-2<=CTLMAX&&!(have&&b[0]==lastseq)){mcpy(cb+cn,b+2,r->len-2);cn+=r->len-2;}} break;
  case 'S': if(r->len==9){if((b[7]|b[8])==0&&!(have&&b[0]==lastseq))cn=0;control(b[0],b+1);} break;
  case 'i': if(r->len>2){in[e].recv=b[1];in[e].queued=b[2];if(in[e].sent!=b[1]&&now()-in[e].t>100*MS)in[e].sent=b[1];} break;
  case 'O': if(r->len>1&&configured&&epm[0][e].used){if(b[1]==out[e].done&&!out[e].pend){LS('o',e,b[1]);break;}
      if(!out[e].pend){out[e].n=r->len-2>64?64:r->len-2;mcpy(out[e].d,b+2,out[e].n);out[e].seq=b[1];out[e].pend=1;}} break; } }

static void detach(void){act=0;configured=0;have=0;cn=0;gen++;LS('A',0,gen,0);}
static void attach(const port_t*p){ uint8_t s; int n; uint8_t d[18];
  pf("[%s] device in\n",p->name); mDelaymS(150); p->reset(); for(int i=0;i<100;i++){mDelaymS(1);if(p->enable()==ERR_SUCCESS)break;} mDelaymS(50); p->speed(p->dev->DeviceSpeed);
  static const uint8_t g8[8]={0x80,6,0,1,0,0,8,0},g18[8]={0x80,6,0,1,0,0,18,0},sa[8]={0,5,2,0,0,0,0,0}; p->addr(0); ep0=8;
  if((s=ctl(p,g8,d,18,&n)))goto bad; ep0=d[7]; if(ep0<8||ep0>64)ep0=8;
  if((s=ctl(p,sa,0,0,0)))goto bad; p->addr(2); mDelaymS(5); if((s=ctl(p,g18,d,18,&n)))goto bad;
  pf("[%s] id %x%x:%x%x, %s speed, ep0 %d\n",p->name,d[9],d[8],d[11],d[10],p->dev->DeviceSpeed?"full":"low",ep0);
  act=p;have=0;cn=0;configured=0;gen++;return;
bad: pf("[%s] enumeration error %x\n",p->name,s);p->disable();mDelaymS(300);}

static void data(void){ const port_t*p=act; if(!p||!configured)return; uint8_t s; p->speed(p->dev->DeviceSpeed);p->addr(2);
  for(int e=1;e<8;e++){
    if(epm[1][e].used&&!in[e].stall&&(uint8_t)(in[e].sent-in[e].recv)+in[e].queued<2&&(int32_t)(now()-in[e].poll)>=0){
      in[e].poll=now()+(epm[1][e].type==3?(epm[1][e].ival<1?1:epm[1][e].ival>32?32:epm[1][e].ival)*MS:MS/10);
      s=p->xact(USB_PID_IN<<4|e,in[e].tog,0);
      if(!s){int n=RXLEN(p);if(n>64)n=64;in[e].tog^=T1;uint8_t h[2]={e,in[e].sent};in[e].sent++;in[e].t=now();
        if(verbose&&lw-lr<sizeof lb/2){pf("in%d",e);for(int i=0;i<n&&i<20;i++)pf(" %x",p->rx[i]);pf("\n");} lsend('I',h,2,p->rx,n);}
      else if(s==STALL){in[e].stall=1;LS('X',e|0x80);pf("ep %d in stalled\n",e);} }
    if(out[e].pend){ mcpy(p->tx,out[e].d,out[e].n);TXLEN(p)=out[e].n; s=p->xact(USB_PID_OUT<<4|e,out[e].tog,0);
      if(!s){if(verbose&&lw-lr<sizeof lb/2){pf("out%d",e);for(int i=0;i<out[e].n&&i<20;i++)pf(" %x",out[e].d[i]);pf("\n");}
        out[e].tog^=T1;out[e].pend=0;out[e].done=out[e].seq;LS('o',e,out[e].seq);}
      else if(s==STALL){out[e].pend=0;LS('X',e);pf("ep %d out stalled\n",e);} } } }

/* erase the first page and restart: with no program the chip should stay in its serial bootloader. Must run from RAM. */
__HIGH_CODE __attribute__((noinline)) static void to_bootloader(void){ __asm__ volatile("csrci mstatus,8"); FLASH_ROM_ERASE(0,4096); SYS_ResetExecute(); for(;;); }

static lrx_t lk; static uint32_t ta; static uint8_t next[9]; static int hasnext;
static void service(void){ lpump();
  while(qr!=qw){uint8_t d=qb[qr%sizeof qb];qr++; if(!lrx(&lk,d))continue;
    if(inctl&&(lk.type=='S'||lk.type=='T')){ if(lk.type=='S'&&lk.len==9&&lk.b[0]!=lastseq){mcpy(next,lk.b,9);hasnext=1;abortctl=1;} }
    else frame(&lk); }
  if(now()-ta>100*MS){ta=now();LS('A',act!=0,gen,ep0);}
  data(); }

int main(void){
  SetSysClock(CLK_SOURCE_PLL_60MHz); __asm__ volatile("csrw 0x804,zero");     /* plain RISC-V interrupt entry, clang saves the registers */
  SysTick->CTLR=SysTick_CTLR_INIT|SysTick_CTLR_STCLK|SysTick_CTLR_STE;SysTick->CMP=~0ull;
  GPIOA_SetBits(GPIO_Pin_9);GPIOA_ModeCfg(GPIO_Pin_8,GPIO_ModeIN_PU);GPIOA_ModeCfg(GPIO_Pin_9,GPIO_ModeOut_PP_5mA);UART1_DefInit();
  GPIOA_SetBits(GPIO_Pin_5);GPIOA_ModeCfg(GPIO_Pin_4,GPIO_ModeIN_PU);GPIOA_ModeCfg(GPIO_Pin_5,GPIO_ModeOut_PP_5mA);UART3_DefInit();UART3_BaudRateCfg(LINK_BAUD);
  R8_UART3_FCR=RB_FCR_TX_FIFO_CLR|RB_FCR_RX_FIFO_CLR|RB_FCR_FIFO_EN|(1<<6);R8_UART3_IER=RB_IER_TXD_EN|RB_IER_RECV_RDY;R8_UART3_MCR=RB_MCR_INT_OE;PFIC_EnableIRQ(UART3_IRQn);
  pHOST_RX_RAM_Addr=m1r;pHOST_TX_RAM_Addr=m1t;USB_HostInit();pU2HOST_RX_RAM_Addr=m2r;pU2HOST_TX_RAM_Addr=m2t;USB2_HostInit();
  pf("\n\nHKE120 passthrough rx 2\n"); uint32_t tp=ta=now();
  for(;;){ service();
    if(hasnext){hasnext=0;cn=0;if(act)control(next[0],next+1);}      /* the request that interrupted the previous one */
    if(now()-tp>MS){tp=now(); if(act){if(act->analyze()||!(act->R[1]&RB_UH_PORT_EN)){   /* gone, or swapped so fast that the port was switched off */ pf("[%s] device out\n",act->name);detach();}}
      else for(int i=0;i<2&&!act;i++)if(P[i].analyze()==ERR_USB_CONNECT)attach(&P[i]);}
    if(hseen&&now()-ht>3000*MS){hseen=0;pf("[tx] silent\n");}
    while(R8_UART1_RFC){char c=R8_UART1_RBR;if(c=='v'){verbose^=1;pf("input printing %d\n",verbose);}if(c=='Z'){pf("receiver going to its bootloader\n");while(lr!=lw)lpump();mDelaymS(20);to_bootloader();}
      if(c=='B'){LS('B',0);pf("transmitter told to enter its bootloader\n");}} } }
