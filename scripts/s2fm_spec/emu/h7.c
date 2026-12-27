#include <stdint.h>
typedef uint32_t u32; typedef uint8_t u8; typedef uint16_t u16;
#define R(a) (*(volatile u32*)(a))
static void sh(int op,const void*a){register int r0 asm("r0")=op;register const void*r1 asm("r1")=a;asm volatile("bkpt 0xab":"+r"(r0):"r"(r1):"memory","r2","r3","r12","lr");}
static void puts_(const char*s){sh(4,s);}
static void hex(u32 v){char b[10];for(int i=0;i<8;i++)b[i]="0123456789abcdef"[(v>>(28-4*i))&15];b[8]=' ';b[9]=0;puts_(b);}
typedef void(*coll_t)(u32,u32,u32,void*,void*);
typedef u32(*alloc_t)(u32); typedef void(*pack_t)(u32,void*,u32); typedef void(*tail_t)(u32,void*);
#define COLL ((coll_t)0x3fca9)
#define ALLOC ((alloc_t)0x18bb9)
#define PACK ((pack_t)0x18509)
static u8 p[0x100] __attribute__((aligned(8))), cfg[0x140] __attribute__((aligned(8)));
static void dump(const char*n,u32 d){puts_(n);puts_("\n");for(int i=0;i<36;i++){hex(R(d+4*i));if(i%8==7)puts_("\n");}puts_("\n");}


#define CTL ((struct ctl*)0x20330000)
struct ctl { volatile u32 cnt, mode, base, period, pos, active, tails; };
#include "stub_fm.h"
static u8 blob[sizeof g_stub_fm] __attribute__((aligned(4)));
static void slot_stub(u32*d,u32 port){ for(unsigned i=0;i<sizeof blob;i++)blob[i]=g_stub_fm[i]; for(unsigned i=0;i+4<=sizeof blob;i+=4) if(*(u32*)(blob+i)==0x732f0000u)*(u32*)(blob+i)=0x20330000u;
  asm volatile("dsb\nisb"); ((void(*)(u32*,u32))((u32)blob|1))(d,port); }
static int bad;
static void build(int first,int last,int dma,int tail,u32*out){
  for(unsigned i=0;i<sizeof p;i++)p[i]=0; for(unsigned i=0;i<sizeof cfg;i++)cfg[i]=0;
  *(u32*)(p+4)=1; p[9]=dma?4:3; p[0xd]=first; p[0xe]=last;
  *(u16*)(p+0x14)=dma?15:14;*(u16*)(p+0x16)=dma?0:0x28;*(u16*)(p+0x18)=dma?0:0x24;
  p[0x27]=!dma; p[0x28]=dma; *(u16*)(p+0x56)=0x10e; *(u16*)(p+0x58)=0x10e;
  COLL(0,0,0,p,cfg); cfg[0x84]=1;cfg[0x85]=1;
  if(tail){p[0x32]=1; COLL(0,0,0,p,cfg);}
  u32 d=ALLOC(0); PACK(0,cfg,d); for(int i=0;i<36;i++)out[i]=R(d+4*i);
}
static void chk(const char*n,int f,int l,int t){
  static u32 a[36],b[36]; build(f,l,0,t,a); build(f,l,1,t,b); if(!t) CTL->pos=0; slot_stub(a,0);
  puts_(n);puts_(": "); int k=0;
  for(int i=0;i<36;i++){ u32 x=a[i],y=b[i]; if(i==35){x&=0xffffff;y&=0xffffff;} if(x!=y){puts_("w");hex(i);hex(a[i]);puts_("stock ");hex(b[i]);k++;} }
  puts_(k?" DIFF\n":"OK\n"); bad+=k;
}
void _start(void){
  R(0xe000ed88)|=0xf<<20; asm volatile("dsb\nisb"); bad=0;
  R(0x20005078)=0x20310000; for(int i=0;i<0x200;i+=4)R(0x20310000+i)=0; *(volatile u16*)0x20310024=0x3e8;
  for(int i=0;i<0x480;i+=4)R(0x2000b700+i)=0;
  R(0x2000b680)=0xe28; R(0x2030005c)=0;
  struct ctl*c=CTL; c->cnt=c->pos=c->active=c->tails=0; c->mode=2; c->base=0; c->period=61440;
  chk("first",1,0,0);chk("middle",0,0,0);chk("last",0,1,0);chk("tail",0,1,1);
  chk("whole",1,1,0);chk("whole tail",1,1,1);
  puts_("cnt/tails/active ");hex(c->cnt);hex(c->tails);hex(c->active);puts_("\n");
  // enabling in the middle of a burst must have no effect
  static u32 a[36]; c->mode=0; build(1,0,0,0,a); slot_stub(a,0); c->mode=2; build(0,0,0,0,a); slot_stub(a,0);
  puts_("armed mid-burst, w8/w9: ");hex(a[8]);hex(a[9]);puts_("\n");
  c->mode=2; c->base=0; c->period=61440; c->pos=0; build(1,0,0,0,a); slot_stub(a,0);
  for(int i=0;i<6;i++){ hex(a[33]);hex(a[34]);hex(a[35]);puts_("\n"); build(0,0,0,0,a); slot_stub(a,0);}
  puts_("total diffs ");hex(bad);puts_("\n"); sh(0x18,(void*)0x20026);for(;;);
}
