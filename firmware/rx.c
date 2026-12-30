/* HKE120 receiver, U5 = CH582M: USB host on both ports, hubs included. One device is passed to the transmitter as it is,
 * several are merged into one composite device (merge.h).
 * Console on HJ1 (115200): log output. Keys: s statistics, v data to the devices / everything / off, d devices, L measure the cable again, R reconnect USB to the PC,
 * E damage 1 frame in 50 (test), B transmitter to its bootloader, U new receiver firmware (rxupdate.py). */
#include "CH58x_common.h"
#include <stdarg.h>
#include "merge.h"
#include "ISP583.h"
void *memcpy(void*d,const void*s,size_t n){mcpy(d,s,n);return d;}
void *memset(void*d,int c,size_t n){uint8_t*a=d;while(n--)*a++=c;return d;}
uint8_t Com_Buffer[256] __attribute__((aligned(4))),U2Com_Buffer[256] __attribute__((aligned(4)));   /* only the SDK's enumeration helpers use these */
#define MS 60000u
static uint32_t now(void){return (uint32_t)SysTick->CNT;}

/* ---- console: never blocks, drops output when full ---- */
static char lb[1024]; static unsigned lw,lr; static int verbose=0;
static void lpump(void){while(lr!=lw&&R8_UART1_TFC<UART_FIFO_SIZE){R8_UART1_THR=lb[lr%sizeof lb];lr++;}}
static void pc(char c){if(lw-lr<sizeof lb){lb[lw%sizeof lb]=c;lw++;}}
static void ph(uint32_t v,int n){while(n--)pc("0123456789abcdef"[(v>>(n*4))&15]);}
static void pf(const char*f,...){va_list a;va_start(a,f);for(;*f;f++){if(*f=='\n')pc('\r');if(*f!='%'){pc(*f);continue;}
  switch(*++f){case 'x':ph(va_arg(a,uint32_t),2);break;case 'd':{uint32_t v=va_arg(a,uint32_t);char b[11];int i=0;do b[i++]='0'+v%10;while(v/=10);while(i)pc(b[--i]);break;}
  case 's':{const char*s=va_arg(a,const char*);while(*s)pc(*s++);}}}va_end(a);}

/* ---- link: UART3, PA5 out / PA4 in, both directions by interrupt ---- */
static volatile uint8_t qb[2048],tq[2048]; static volatile unsigned qw,tw,tr; static unsigned qr;
#define IER_RX (RB_IER_TXD_EN|RB_IER_RECV_RDY)
static inline void fill(void){while(tr!=tw&&R8_UART3_TFC<UART_FIFO_SIZE){R8_UART3_THR=tq[tr%sizeof tq];tr++;}}
__attribute__((interrupt)) void UART3_IRQHandler(void){ (void)R8_UART3_IIR; while(R8_UART3_RFC){qb[qw%sizeof qb]=R8_UART3_RBR;qw++;}
  if(R8_UART3_IER&RB_IER_THR_EMPTY){fill();if(tr==tw)R8_UART3_IER=IER_RX;} }             /* bit clear = the main program is filling */
static void kick(void){if(tr!=tw){R8_UART3_IER=IER_RX;fill();R8_UART3_IER=IER_RX|RB_IER_THR_EMPTY;}}
void ltx(uint8_t b){while(tw-tr>=sizeof tq){kick();lpump();}tq[tw%sizeof tq]=b;tw++;}
static lrx_t lk;
static void setspeed(uint8_t d){while(tr!=tw)kick();while(!(R8_UART3_LSR&RB_LSR_TX_ALL_EMP));R16_UART3_DL=d;}

/* ---- USB host ports ---- */
typedef struct{const char*name;volatile uint8_t*R;uint8_t*rx,*tx;_RootHubDev*dev;uint8_t(*analyze)(void);void(*reset)(void);uint8_t(*enable)(void);void(*disable)(void);
  uint8_t(*xact)(uint8_t,uint8_t,uint32_t);}port_t;
static uint8_t m1r[64] __attribute__((aligned(4))),m1t[64] __attribute__((aligned(4))),m2r[64] __attribute__((aligned(4))),m2t[64] __attribute__((aligned(4)));
static const port_t P[2]={
 {"bottom",(volatile uint8_t*)0x40008000,m1r,m1t,&ThisUsbDev,AnalyzeRootHub,ResetRootHubPort,EnableRootHubPort,DisableRootHubPort,USBHostTransact},
 {"top",(volatile uint8_t*)0x40008400,m2r,m2t,&ThisUsb2Dev,AnalyzeRootU2Hub,ResetRootU2HubPort,EnableRootU2HubPort,DisableRootU2HubPort,USB2HostTransact}};
#define RXLEN(p) ((p)->R[8])
#define TXLEN(p) ((p)->R[0x2c])
#define T1 (RB_UH_R_TOG|RB_UH_T_TOG)
#define NAK (USB_PID_NAK|ERR_USB_TRANSFER)
#define STALL (USB_PID_STALL|ERR_USB_TRANSFER)

typedef struct{uint8_t used,port,addr,full,ep0,parent,hport,hub,vendor,cfgv,ready,dd[18];uint16_t intr;}dev_t;    /* hub = number of its ports, parent = slot+1 of the hub it is on, ready = configured, intr = its interrupt IN endpoints */
static dev_t D[NDEV]; static uint8_t shown,gen,configured,ep0=8,dirty; static uint32_t tchg;
static unsigned reconnects,config_retries;
static void changed(void){dirty=1;tchg=now();reconnects=0;config_retries=0;}
static void sel(const dev_t*d){ const port_t*p=&P[d->port]; p->R[3]=d->addr;                  /* a low speed device behind a hub needs the PRE prefix */
  if(d->full)p->R[0]&=~RB_UC_LOW_SPEED;else p->R[0]|=RB_UC_LOW_SPEED;
  if(!d->full&&d->parent)p->R[0x26]|=RB_UH_PRE_PID_EN;else p->R[0x26]&=~RB_UH_PRE_PID_EN;}

/* A hub switches a port off when its device is still talking at the end of a 1 ms frame. So behind a hub nothing is started
 * that cannot finish in time. The frame timer runs from the same clock as now(); its phase is measured every 2 s. */
static uint8_t hubbed[2]; static uint32_t sof[2],cal[2],offs;
static void sofcal(int i){volatile uint8_t*R=P[i].R;uint32_t t=now();R[6]=RB_UIF_HST_SOF;while(!(R[6]&RB_UIF_HST_SOF)&&now()-t<3*MS);sof[i]=now();cal[i]=sof[i]|1;}
static uint8_t xact(const dev_t*d,uint8_t pid,uint8_t tog){ int i=d->port; sel(d);
  if(hubbed[i]){ if(!cal[i]||now()-cal[i]>2000*MS)sofcal(i); while((int32_t)(now()-sof[i])>=0)sof[i]+=MS;
    if(sof[i]-now()<(d->full?90:250)*(MS/1000))while((int32_t)(now()-sof[i])<0); }
  return P[i].xact(pid,tog,0); }

/* A device may NAK a control stage for as long as it likes. Meanwhile keep the heartbeat, the link and the other
 * endpoints going, and give up as soon as the PC has moved on to another request. */
static int pcctl,abortctl,stage; static void idle(void),service(void);
static void delay(int ms){uint32_t t=now();while(now()-t<ms*MS)idle();}
static uint8_t xw(const dev_t*d,uint8_t pid,uint8_t tog,const uint8_t*b,int n){
  const port_t*p=&P[d->port]; uint32_t t=now(); uint8_t s; stage++;
  do{ if(pid!=USB_PID_IN<<4){mcpy(p->tx,b,n);TXLEN(p)=n;} if((s=xact(d,pid,tog))!=NAK)return s;
    if(pcctl)service();else idle(); mDelayuS(50); }while(!(pcctl&&abortctl)&&now()-t<(pcctl?5000:500)*MS);
  return s; }
/* one control transfer; *n = bytes received */
static uint8_t ctl(const dev_t*d,const uint8_t*q,uint8_t*b,int max,int*n){
  const port_t*p=&P[d->port]; int len=q[6]|q[7]<<8,got=0; uint8_t s,t=T1; stage=0; if(n)*n=0;
  if((s=xw(d,USB_PID_SETUP<<4,0,q,8)))return s;
  if(q[0]&0x80){ while(got<len){ if((s=xw(d,USB_PID_IN<<4,t,0,0)))return s; int k=RXLEN(p); for(int i=0;i<k;i++)if(got+i<max)b[got+i]=p->rx[i]; got+=k;t^=T1; if(k<d->ep0)break; }
    if(n)*n=got<max?got:max; return xw(d,len?USB_PID_OUT<<4:USB_PID_IN<<4,T1,0,0); }
  while(got<len){int k=len-got>d->ep0?d->ep0:len-got;if((s=xw(d,USB_PID_OUT<<4,t,b+got,k)))return s;got+=k;t^=T1;}
  return xw(d,USB_PID_IN<<4,T1,0,0); }
static uint8_t req(const dev_t*d,uint8_t t,uint8_t r,int v,int i,int l,uint8_t*b,int*n){uint8_t q[8]={t,r,v,v>>8,i,i>>8,l,l>>8};return ctl(d,q,b,l,n);}

/* ---- endpoints, numbered as the PC sees them ---- */
static struct{uint8_t tog,sent,recv,taken,stall,held,hn,n[2],d[2][64],hd[64];uint32_t t,poll,gap,prog;}in[8];         /* sent/recv/taken are sequence numbers modulo 16 */
static struct{uint8_t tog,done,pend,seq,n,d[64];uint32_t poll,gap;}out[8];
/* poll = last try, gap = pause after it. Never store the time of the NEXT try: now() wraps every 71.6 s, so on an endpoint that
 * has been idle such a time lies "in the future" for up to 36 s, and the endpoint is dead for that long */
static struct{uint32_t n,h[5],last,max,wait,w0,err,again,bytes,t;}st; static int stats;
static void ep_reset(int d,int e){if(d)memset(&in[e],0,sizeof in[e]);else memset(&out[e],0,sizeof out[e]);}
static void insend(int e,uint8_t q){lsend(0x80|e<<4|q,0,0,in[e].d[q&1],in[e].n[q&1]);in[e].t=now();}

static void inqueue(int e,const uint8_t*b,int n){uint8_t q=in[e].sent;if(q==in[e].taken)in[e].prog=now();mcpy(in[e].d[q&1],b,n);in[e].n[q&1]=n;in[e].sent=(q+1)&15;insend(e,q);}
/* The 8BitDo dongle ignores control requests and restarts after 4 s if nobody reads its input. So interrupt endpoints are read
 * all the time: here while the PC has not configured us, and in data() while the PC does not collect (the newest report is held). */
static void drain(void){ static uint32_t t; if(now()-t<4*MS)return; t=now();
  for(int i=0;i<NDEV;i++)if(D[i].used&&D[i].ready)for(int e=1;e<16;e++)if(D[i].intr>>e&1)xact(&D[i],USB_PID_IN<<4|e,0); }
static void data(void){ static uint8_t first; if(!configured){drain();return;} uint8_t s; first=first%7+1;
  for(int i=0;i<7;i++){ int e=(first+i-1)%7+1;
    if(epm[1][e].used&&vep[1][e].real&&!in[e].stall&&now()-in[e].poll>=in[e].gap&&tw-tr<24){          /* reading late keeps the data fresh */
      int full=((in[e].sent-in[e].taken)&15)>1;
      if(full&&!st.w0)st.w0=now()|1;
      if(!full&&in[e].held){in[e].held=0;inqueue(e,in[e].hd,in[e].hn);}
      else if(!full||(epm[1][e].type==3&&now()-in[e].prog>100*MS)){ const dev_t*d=&D[vep[1][e].dev];const port_t*p=&P[d->port]; int intr=epm[1][e].type==3;
        if(!full&&st.w0){st.wait+=now()-st.w0;st.w0=0;}
        s=xact(d,USB_PID_IN<<4|(vep[1][e].real&15),in[e].tog); in[e].poll=now();in[e].gap=s&&s!=NAK?10*MS:full?4*MS:intr?MS:s?MS/10:0;
        if(!s&&full){in[e].tog^=T1;in[e].hn=RXLEN(p)>64?64:RXLEN(p);mcpy(in[e].hd,p->rx,in[e].hn);in[e].held=1;}
        else if(!s){ int n=RXLEN(p);if(n>64)n=64; in[e].tog^=T1;inqueue(e,p->rx,n);
          uint32_t g=(now()-st.last)/MS;st.last=now();st.n++;st.bytes+=n;st.h[g<=8?0:g<=14?1:g<=20?2:g<=30?3:4]++;if(g>st.max)st.max=g;
          if(verbose>1&&lw-lr<sizeof lb/2){pf("in%d",e);for(int j=0;j<n&&j<20;j++)pf(" %x",in[e].d[(in[e].sent-1)&1][j]);pf("\n");} }
        else if(s==STALL){in[e].stall=1;LS('X',e|0x80,in[e].sent);pf("ep %d in stalled\n",e);} else if(s!=NAK)st.err++; } }
    if(out[e].pend&&vep[0][e].real&&now()-out[e].poll>=out[e].gap){ const dev_t*d=&D[vep[0][e].dev];const port_t*p=&P[d->port];
      mcpy(p->tx,out[e].d,out[e].n);TXLEN(p)=out[e].n; s=xact(d,USB_PID_OUT<<4|(vep[0][e].real&15),out[e].tog); out[e].poll=now();out[e].gap=s&&s!=NAK?10*MS:s?MS/10:0;
      if(!s){if(verbose&&lw-lr<sizeof lb/2){pf("out%d n%d",e,out[e].n);pc(' ');for(int j=0;j<out[e].n&&j<(verbose>1?20:8);j++)pf("%x",out[e].d[j]);pf("\n");}
        st.bytes+=out[e].n;out[e].tog^=T1;out[e].pend=0;out[e].done=out[e].seq;LS(0x20|e,out[e].seq);}
      else if(s==STALL){out[e].pend=0;LS('X',e,out[e].seq);pf("ep %d out stalled\n",e);} else if(s!=NAK)st.err++; } }
  kick(); }

/* ---- requests from the PC ---- */
static uint8_t cb[CTLMAX],lastseq,have,cflag; static int cn;
static void reply(void){int o=0,i=0;do{int k=cn-o>CHUNK?CHUNK:cn-o;uint8_t h[3]={lastseq,i,o+k>=cn?F_LAST|cflag:0};lsend('C',h,3,cb+o,k);kick();o+=k;i++;}while(o<cn);}
static int give(const uint8_t*b,int n,int wl){cn=n<wl?n:wl;mcpy(cb,b,cn);return 0;}
/* returns 0 = done, cn bytes in cb; else the error */
static uint8_t handle(uint8_t*q,int wl){
  int type=q[0]&0x60,rec=q[0]&31,one=nparts==1,n=0; uint8_t s,dev=part[0].dev;
  if(!nparts)return STALL;
  if(q[0]==0x80&&q[1]==6){
    if(q[3]==1){uint8_t d[18];mcpy(d,D[dev].dd,18);d[17]=1; if(!one){d[2]=0;d[3]=2;d[4]=iad?0xEF:0;d[5]=iad?2:0;d[6]=iad?1:0;d[7]=64;} return give(d,18,wl);}
    if(q[3]==2)return q[2]?STALL:give(comp,compn,wl);
    if(q[3]==3&&q[2]>=0x80&&q[2]-0x80<nstrs){dev=strs[q[2]-0x80].dev;q[2]=strs[q[2]-0x80].idx;}
    else if(q[3]!=3&&!one)return STALL; }
  if(q[0]==0x80&&q[1]==8)return give(&configured,1,wl);
  if(q[0]==0&&q[1]==9){ if(q[2]&&q[2]!=comp[5])return STALL; s=0;
    for(int i=0;i<nparts;i++){dev_t*d=&D[part[i].dev]; if(d->used){d->ready=0;uint8_t r=req(d,0,9,q[2]?d->cfgv:0,0,0,0,0);if(!i)s=r;}}
    cn=0; if(s)return s; configured=q[2]; for(int i=0;i<nparts;i++)D[part[i].dev].ready=configured!=0; for(int e=1;e<8;e++){ep_reset(0,e);ep_reset(1,e);if(configured)for(int d=0;d<2;d++)if(epm[d][e].used)pf("  endpoint %d %s, %d bytes, device %d\n",e,d?"in":"out",epm[d][e].mps,vep[d][e].dev);}
    return 0; }
  uint8_t itf=q[4],ep=q[4];
  if(rec==1){int i=part_of(itf);if(i<0)return STALL;dev=part[i].dev;q[4]=itf-part[i].first;}
  if(rec==2&&(ep&15)){int d=ep>>7,e=ep&7;if(!vep[d][e].real)return STALL;dev=vep[d][e].dev;q[4]=vep[d][e].real&0x8f;}
  if(!D[dev].used)return STALL;
  pcctl=1;abortctl=0;s=ctl(&D[dev],q,cb,CTLMAX,&n);pcctl=0; cn=q[0]&0x80?n:0;
  if(!s&&!type&&rec==1&&q[1]==11)for(int d=0;d<2;d++)for(int e=1;e<8;e++)if(epm[d][e].used&&epm[d][e].itf==itf)ep_reset(d,e);
  if(!s&&!type&&rec==2&&q[1]==1&&!q[2])ep_reset(ep>>7,ep&7);
  return s; }
static void control(uint8_t seq,const uint8_t*b){
  if(have&&seq==lastseq){reply();return;}                       /* the transmitter asked again: same answer, no second run */
  uint8_t q[8],s; mcpy(q,b,8); int wl=q[6]|q[7]<<8; uint32_t t0=now(); lastseq=seq;have=0;cflag=0;stage=0;
  if(!(q[0]&0x80)&&wl!=cn){if(verbose>1)pf("ctl data incomplete %d of %d\n",cn,wl);cn=0;return;}     /* it will be sent again */
  s=handle(q,wl);
  if(s){cn=0;cflag=F_STALL;pf("ctl %x %x %x%x %x%x %d -> %s stage %d, %d ms\n",b[0],b[1],b[3],b[2],b[5],b[4],wl,s==STALL?"stall":s==NAK?"no answer":"error",stage,(now()-t0)/MS);}
  else if(verbose>1)pf("ctl %x %x %x%x %x%x %d -> %d\n",b[0],b[1],b[3],b[2],b[5],b[4],wl,cn);
  if(abortctl){pf("ctl %x %x given up by the PC after %d ms, stage %d\n",b[0],b[1],(now()-t0)/MS,stage);abortctl=0;cn=0;return;}
  have=1; reply(); }

/* ---- frames from the transmitter ---- */
static int cur; static uint8_t hs[8],next[9],hasnext; static int hseen; static uint32_t ht;
static void frame(lrx_t*r){uint8_t*b=r->b,t=r->type,e=t&7; int n=r->len;
  if(t=='H'&&n==8){ht=now();if(!hseen||b[0]!=hs[0]||b[1]!=hs[1]||b[2]!=hs[2]||b[3]!=hs[3]||b[4]!=hs[4])pf("[tx] attached %d config %d address %d lost %d badframes %d falseresets %d state %d\n",b[0],b[1],b[2],b[3],b[4],b[5],b[6]);
    if(!hseen)mcpy(hs,b,8); st.again+=(uint8_t)(b[3]-hs[3]);mcpy(hs,b,8);hseen=1;return;}
  if(!shown)return;
  if((t&0xf0)==0x10&&n&&e&&configured){ uint8_t nr=b[0]>>4,nt=b[0]&15,s=in[e].sent; if(((s-nt)&15)>2||((nr-nt)&15)>2||((s-nr)&15)>2)return;    /* from before a reset */
    in[e].recv=nr;if(nt!=in[e].taken)in[e].prog=now();in[e].taken=nt; if(nr!=s&&now()-in[e].t>(cur>3?8:20)*MS){for(;nr!=s;nr=(nr+1)&15)insend(e,nr);kick();} else if(in[e].stall){LS('X',e|0x80,s);kick();} return; }
  if(t&0x80){ e=t>>4&7; uint8_t q=t&15; if(!configured||!epm[0][e].used||n>64)return; if(!out[e].pend){ if(q==out[e].done){LS(0x20|e,q);kick();return;}
      out[e].n=n;mcpy(out[e].d,b,n);out[e].seq=q;out[e].pend=1;} return; }
  if(pcctl){ if(t=='S'&&n==9&&b[0]!=lastseq){mcpy(next,b,9);hasnext=1;abortctl=1;} return; }     /* the PC gave up on the running request */
  if(t=='T'&&n>2){if(b[1]==0)cn=0;if(cn==b[1]*CHUNK&&cn+n-2<=CTLMAX&&!(have&&b[0]==lastseq)){mcpy(cb+cn,b+2,n-2);cn+=n-2;}}
  if(t=='S'&&n==9){if((b[7]|b[8])==0&&!(have&&b[0]==lastseq))cn=0;control(b[0],b+1);} }

static uint32_t ta;
static void idle(void){ lpump(); if(now()-ta>100*MS){ta=now();LS('A',shown,gen,ep0);} data(); kick(); }
static void service(void){ while(qr!=qw){uint8_t d=qb[qr%sizeof qb];qr++;if(lrx(&lk,d))frame(&lk);} idle(); }

/* ---- finding the fastest speed the cable carries ---- */
static const uint8_t rates[]={65,55,50,45,40,35,30,25,20,15,10,5}; static int cap=sizeof rates-1;                      /* cur = index of the speed in use */
static int wait_for(uint8_t type,int ms){uint32_t t=now();while(now()-t<ms*MS){lpump();kick();while(qr!=qw){uint8_t d=qb[qr%sizeof qb];qr++;if(lrx(&lk,d)&&lk.type==type)return 1;}}return 0;}
/* n frames of 40 bytes there and back, both directions busy at once; returns how many came back intact */
static int trial(int n,int giveup){ static uint32_t x=1; uint8_t want[8][40]; int ok=0,w=0,r=0; uint32_t t=now(); lk.st=0;
  while(r<n&&now()-t<60*MS){ if(w<n&&w-r<4){for(int i=0;i<40;i++){x=x*1103515245+12345;want[w&7][i]=i&8?x>>16:(i&1?0x55:0xff)*(x>>20&1);}want[w&7][0]=w;lsend('P',0,0,want[w&7],40);kick();w++;}
    lpump();kick(); while(qr!=qw){uint8_t d=qb[qr%sizeof qb];qr++;if(!lrx(&lk,d)||lk.type!='p'||lk.len!=40)continue;
      while(r<w&&want[r&7][0]!=lk.b[0])r++; if(r<w){int same=1;for(int i=0;i<40;i++)same&=want[r&7][i]==lk.b[i];ok+=same;r++;t=now();}} 
    if(giveup&&ok<r)return ok; }
  return ok; }
static int shift(int i){for(int k=0;k<4;k++){LS('R',rates[i]);if(wait_for('r',60)&&lk.b[0]==rates[i]){uint32_t t=now();while(now()-t<2*MS);setspeed(rates[i]);cur=i;return 1;}}return 0;}
static void base(void){setspeed(BASE_DL);cur=0;uint32_t t=now();while(now()-t<600*MS){lpump();qr=qw;}lk.st=0;}           /* silence makes the transmitter return to the base speed */
static void baud(int i){pf("%d",7500000/rates[i]);}
static int train(void){ int best=0,i; hseen=0; base(); if(trial(8,0)<6)return 0;
  for(i=1;i<=cap;i++){ if(!shift(i)){base();break;} int k=trial(60,0); pf("[link] ");baud(i);pf(" baud: %d of 60\n",k); if(k==60)best=i;else{base();break;} }
  for(i=best;i;i--){ if(cur!=i&&!shift(i)){base();continue;} int k=trial(400,1); if(k==400)break; pf("[link] ");baud(i);pf(" baud failed the long test after %d\n",k);base(); }
  pf("[link] running at ");baud(cur);pf(" baud\n"); ht=now(); lk.bad=0; return 1; }

/* ---- finding devices ---- */
static uint8_t root[2]={0xff,0xff},tries[2]; static uint32_t lasttry[2];
static void drop(uint8_t s){ if(!D[s].used)return; for(int i=0;i<NDEV;i++)if(D[i].used&&D[i].parent==s+1)drop(i);
  pf("device %d out\n",s); for(int d=0;d<2;d++)for(int e=1;e<8;e++)if(vep[d][e].real&&vep[d][e].dev==s)vep[d][e].real=0; for(int i=0;i<nparts;i++)if(part[i].dev==s){changed();break;}         /* the PC never saw one that was left out */
  D[s].used=0; }
/* a device has just been reset and answers at address 0; returns its slot or 0xff */
static uint8_t enumerate(uint8_t port,uint8_t full,uint8_t parent,uint8_t hport){ uint8_t s=0xff,i; int n; static uint8_t c[256];
  for(i=0;i<NDEV&&D[i].used;i++); if(i==NDEV){pf("too many devices\n");return 0xff;}
  dev_t*d=&D[i]; memset(d,0,sizeof *d); d->port=port;d->full=full;d->parent=parent;d->hport=hport;d->ep0=8;
  if((s=req(d,0x80,6,0x100,0,8,d->dd,&n))||n<8)goto bad; d->ep0=d->dd[7]<8||d->dd[7]>64?8:d->dd[7];
  if((s=req(d,0,5,i+2,0,0,0,0)))goto bad; d->addr=i+2; delay(5);
  if((s=req(d,0x80,6,0x100,0,18,d->dd,&n))||n<18)goto bad; if((s=req(d,0x80,6,0x200,0,255,c,&n))||n<9)goto bad;
  d->cfgv=c[5]; d->vendor=d->dd[4]==0xff; for(int j=0;j+6<n&&c[j]>1;j+=c[j]){ if(c[j+1]==4&&c[j+5]==0xff)d->vendor=1; if(c[j+1]==5&&(c[j+3]&3)==3&&c[j+2]&0x80)d->intr|=1<<(c[j+2]&15); }
  pf("[%s] device %d: %x%x:%x%x, %s speed%s\n",P[port].name,i,d->dd[9],d->dd[8],d->dd[11],d->dd[10],full?"full":"low",parent?", behind a hub":"");
  if(d->dd[4]==9){ uint8_t h[8]; if((s=req(d,0,9,d->cfgv,0,0,0,0))||(s=req(d,0xA0,6,0x2900,0,8,h,&n)))goto bad;
    d->hub=h[2]>8?8:h[2]; if(!parent){cal[port]=0;hubbed[port]=1;} for(int k=1;k<=d->hub;k++)req(d,0x23,3,8,k,0,0,0); pf("  a hub with %d ports\n",d->hub); d->used=1; delay(100); return i; }
  d->used=1; changed(); return i;
bad: pf("[%s] device does not answer properly (%x)\n",P[port].name,s); return 0xff; }
static void rootport(int i){ const port_t*p=&P[i];
  if(root[i]!=0xff){
    if(p->analyze()||!(p->R[1]&RB_UH_PORT_EN)){
      drop(root[i]);
      root[i]=0xff;
      hubbed[i]=0;
      /* analyze() may have consumed CONNECT for a replacement device. */
      p->disable();
      lasttry[i]=now();
      tries[i]=0;
    }
    return;
  }
  /* CONNECT is edge-triggered on an enabled port. Wait before consuming it. */
  if(now()-lasttry[i]<tries[i]*500*MS)return;
  uint8_t a=p->analyze();
  if(a!=ERR_USB_CONNECT){tries[i]=0;return;}
  delay(150); p->reset(); for(int k=0;k<100;k++){delay(1);if(p->enable()==ERR_SUCCESS)break;} delay(50);
  root[i]=enumerate(i,p->dev->DeviceSpeed,0,0);
  if(root[i]==0xff){
    p->disable();
    if(tries[i]<8)tries[i]++;
    lasttry[i]=now();
  }else tries[i]=0;
}
static void hubport(uint8_t s,int k){ dev_t*d=&D[s]; uint8_t b[4]; int n; if(req(d,0xA3,0,0,k,4,b,&n)||n<4||!(b[2]&3))return;       /* nothing plugged, unplugged or switched off */
  if(b[2]&2){req(d,0x23,1,17,k,0,0,0);if(!(b[2]&1)){if(b[0]&2||!(b[0]&1))return;offs++;pf("the hub switched port %d off, switching it on again\n",k);}}
  req(d,0x23,1,16,k,0,0,0); for(int i=0;i<NDEV;i++)if(D[i].used&&D[i].parent==s+1&&D[i].hport==k)drop(i);
  if(!(b[0]&1))return; delay(150); req(d,0x23,3,4,k,0,0,0);
  for(int i=0;i<20;i++){delay(10);if(!req(d,0xA3,0,0,k,4,b,&n)&&b[2]&0x10)break;} req(d,0x23,1,20,k,0,0,0); delay(20);
  if(req(d,0xA3,0,0,k,4,b,&n)||!(b[0]&2))return; enumerate(d->port,!(b[1]&2),s+1,k); }

/* A dongle changing identity can briefly stop answering after SET_ADDRESS. */
static int read_config(dev_t *d){
  for(int attempt=0;attempt<3;attempt++){
    int n;
    if(attempt)delay(100);
    if(req(d,0x80,6,0x200,0,9,cb,&n)||n<9)continue;
    int total=cb[2]|cb[3]<<8;
    if(total<9||total>CTLMAX)return 0;
    if(!req(d,0x80,6,0x200,0,total,cb,&n)&&n==total)return n;
  }
  return 0;
}

/* decide what the PC gets to see */
static void compose(void){ int n,failed=0; dirty=0;configured=0;have=0;cn=0;shown=0;merge_begin();
  for(int pass=0;pass<2;pass++)for(int i=0;i<NDEV;i++)if(D[i].used&&!D[i].hub&&D[i].vendor==!pass){      /* one that needs its own driver keeps its identity */
    n=read_config(&D[i]);
    if(!n){failed=1;pf("device %d left out: configuration read failed\n",i);continue;}
    if(!merge_add(i,cb,n))pf("device %d left out: the transmitter has only 7 endpoints each way\n",i); else if(cut)pf("device %d: its last %d interface(s) left out, no endpoints free\n",i,cut); }
  /* Retry a late dongle without disconnecting any successfully merged device. */
  if(failed&&!nparts&&config_retries<2){
    config_retries++;
    dirty=1;
    tchg=now();
    pf("[usb] retry configuration read %d of 2\n",config_retries);
  }
  cn=0; gen++; if(!nparts){LS('A',0,gen,0);pf("nothing plugged in\n");return;}
  parse_cfg(comp,compn); ep0=nparts==1?D[part[0].dev].ep0:64; shown=1; pf("showing the PC %d device(s), %d interfaces, as %x%x:%x%x\n",nparts,nitf,D[part[0].dev].dd[9],D[part[0].dev].dd[8],D[part[0].dev].dd[11],D[part[0].dev].dd[10]); }

/* TX drops its pull-up when the generation changes. Keep polling the dongle
 * while the host enumerates again. No cable retraining or downstream reset. */
static void reconnect(void){
  configured=0;
  have=0;
  hasnext=0;
  cn=0;
  gen++;
  LS('A',shown,gen,ep0);
}

/* Only retry a single unconfigured USB device. Silence from an input endpoint
 * is normal. Require fresh TX status and rearm after sustained success. */
static void check_configuration(void){
  static uint32_t since;
  static int tracking,healthy;
  uint32_t t=now();
  if(dirty||!shown||nparts!=1||!hseen||t-ht>1000*MS||!hs[0]){
    tracking=0;
    return;
  }
  int ready=hs[1]&&configured;
  if(!tracking||ready!=healthy){
    tracking=1;
    healthy=ready;
    since=t;
    return;
  }
  if(ready){
    if(t-since>=5000*MS)reconnects=0;
  }else if(reconnects<2&&t-since>=8000*MS){
    reconnects++;
    pf("[usb] unconfigured, reconnect %d of 2\n",reconnects);
    tracking=0;
    reconnect();
  }
}

/* ---- update over the console (rxupdate.py): the image goes to a spare part of the flash, is checked, and is then copied into
 * place by code that runs from RAM. A power failure during the copy (about 1 s) needs the BOOT wire. ---- */
#define SPARE 0x20000
static uint32_t ub[64];
__HIGH_CODE __attribute__((noinline)) static void install(uint32_t len){
  for(uint32_t a=0;a<len;a+=256){ if(!(a&4095))FLASH_ROM_ERASE(a,4096);
    for(int i=0;i<64;i++)ub[i]=((volatile uint32_t*)(SPARE+a))[i]; FLASH_ROM_WRITE(a,ub,256); }
  SYS_ResetExecute(); for(;;); }
static int uget(uint8_t*b,int n){uint32_t t=now();while(n){if(R8_UART1_RFC){*b++=R8_UART1_RBR;n--;t=now();}else if(now()-t>1000*MS)return 0;}return 1;}
static void say(const char*x){while(*x){while(R8_UART1_TFC==UART_FIFO_SIZE);R8_UART1_THR=*x++;}}
static void update(void){ while(lr!=lw)lpump(); say("\r\nUPDATE\r\n"); uint8_t h[6]; uint16_t c=0xffff;
  if(!uget(h,6)){say("no data\r\n");return;} uint32_t len=h[0]|h[1]<<8|h[2]<<16; uint16_t want=h[4]|h[5]<<8;      /* whole image, padded to 256 bytes */
  if(!len||len>0x18000||len&255||FLASH_ROM_ERASE(SPARE,(len+4095)&~4095u)){say("refused\r\n");return;} say("K");
  for(uint32_t a=0;a<len;a+=256){ if(!uget((uint8_t*)ub,256)||FLASH_ROM_WRITE(SPARE+a,ub,256)){say("failed\r\n");return;} say("K"); }
  for(uint32_t a=0;a<len;a++)c=crc(c,((volatile uint8_t*)SPARE)[a]);
  if(c!=want){say("damaged, not installed\r\n");return;} say("OK\r\n"); mDelaymS(10); PFIC_DisableIRQ(UART3_IRQn); install(len); }

int main(void){
  SetSysClock(CLK_SOURCE_PLL_60MHz); __asm__ volatile("csrw 0x804,zero");     /* plain RISC-V interrupt entry, clang saves the registers */
  SysTick->CTLR=SysTick_CTLR_INIT|SysTick_CTLR_STCLK|SysTick_CTLR_STE;SysTick->CMP=~0ull;
  GPIOA_SetBits(GPIO_Pin_9);GPIOA_ModeCfg(GPIO_Pin_8,GPIO_ModeIN_PU);GPIOA_ModeCfg(GPIO_Pin_9,GPIO_ModeOut_PP_5mA);UART1_DefInit();
  GPIOA_SetBits(GPIO_Pin_5);GPIOA_ModeCfg(GPIO_Pin_4,GPIO_ModeIN_PU);GPIOA_ModeCfg(GPIO_Pin_5,GPIO_ModeOut_PP_5mA);UART3_DefInit();R16_UART3_DL=BASE_DL;
  R8_UART3_FCR=RB_FCR_TX_FIFO_CLR|RB_FCR_RX_FIFO_CLR|RB_FCR_FIFO_EN|(1<<6);R8_UART3_IER=IER_RX;R8_UART3_MCR=RB_MCR_INT_OE;PFIC_EnableIRQ(UART3_IRQn);
  pHOST_RX_RAM_Addr=m1r;pHOST_TX_RAM_Addr=m1t;USB_HostInit();pU2HOST_RX_RAM_Addr=m2r;pU2HOST_TX_RAM_Addr=m2t;USB2_HostInit();
  pf("\n\nHKE120 passthrough rx 12\n"); uint32_t tp=now(),tb=tp,lastbad=0; int up=0,hk=0,sync=0; uint8_t txbad=0; ta=tp;
  for(;;){
    if(!up){ if((up=train())){changed();sync=0;lastbad=0;hseen=0;} else {uint32_t t=now();while(now()-t<300*MS)lpump();} }
    else service();
    if(hasnext){hasnext=0;cn=0;if(shown)control(next[0],next+1);}      /* the request that interrupted the previous one */
    if(now()-tp>MS){tp=now(); rootport(0);rootport(1);
      static uint32_t th; if(now()-th>30*MS){th=now(); for(int k=0;k<NDEV*8;k++){hk=(hk+1)%(NDEV*8);dev_t*d=&D[hk/8];if(d->used&&d->hub>hk%8){hubport(hk/8,hk%8+1);break;}}} }
    if(up)check_configuration();
    if(up&&dirty&&now()-tchg>(config_retries?2000:400)*MS)compose();
    if(up&&now()-ht>1200*MS){up=0;pf("[link] the transmitter is silent\n");}
    if(up&&now()-tb>1000*MS){tb=now(); if(hseen&&!sync){sync=1;txbad=hs[4];} uint32_t b=lk.bad-lastbad+(hseen?(uint8_t)(hs[4]-txbad):0); lastbad=lk.bad;if(hseen)txbad=hs[4];       /* too many damaged frames: slow down */
      if(b>5&&cur&&!inject){pf("[link] %d damaged frames in a second, slowing down\n",b);cap=cur-1;if(!shift(cur-1))up=0;} }
    if(now()-st.t>2000*MS){if(stats&&st.n)pf("stat n %d gaps <=8:%d <=14:%d <=20:%d <=30:%d more:%d max %d ms, %d bytes, waited for the link %d ms, usb errors %d, resent %d, bad frames %d\n",st.n,st.h[0],st.h[1],st.h[2],st.h[3],st.h[4],st.max,st.bytes,st.wait/MS,st.err,st.again,lk.bad);
      uint32_t l=st.last;memset(&st,0,sizeof st);st.last=l;st.t=now();}
    while(R8_UART1_RFC){char c=R8_UART1_RBR; switch(c){
      case 'v': verbose=(verbose+1)%3;pf("printing %s\n",verbose==2?"everything":verbose?"data to the devices":"off");break; case 's': stats^=1;pf("statistics %d\n",stats);break;
      case 'E': inject=inject?0:50;pf("damaging frames: %d\n",inject);break; case 'L': up=0;cap=sizeof rates-1;break;
      case 'd': pf("link ");baud(cur);pf(" baud\n");for(int i=0;i<NDEV;i++)if(D[i].used)pf("device %d %x%x:%x%x %s%s\n",i,D[i].dd[9],D[i].dd[8],D[i].dd[11],D[i].dd[10],P[D[i].port].name,D[i].hub?" hub":"");break;
      case 'R':
        if(up&&shown&&!dirty){reconnects=0;pf("[usb] manual reconnect\n");reconnect();}
        else if(up&&!dirty){pf("[usb] manual rescan\n");changed();}
        else pf("[usb] no stable device to reconnect\n");
        break;
      case 'B': LS('B',0);kick();pf("transmitter told to enter its bootloader\n");break;
      case 'U': update();break;
    } } } }
