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

// mode: 0 обычный, 1 DMA, 2 константа
static void run(const char*name,int first,int last,int mode,int bw,int nsym,int cp0,int cp1){
  for(unsigned i=0;i<sizeof p;i++)p[i]=0; for(unsigned i=0;i<sizeof cfg;i++)cfg[i]=0;
  *(u32*)(p+4)=1; p[9]=bw; p[0xd]=first; p[0xe]=last;
  *(u16*)(p+0x14)=nsym;*(u16*)(p+0x16)=cp0;*(u16*)(p+0x18)=cp1;
  p[0x27]=mode==2; p[0x28]=mode==1; *(u16*)(p+0x56)=0x10e; *(u16*)(p+0x58)=0x10e;
  COLL(0,0,0,p,cfg); cfg[0x82]=0;cfg[0x83]=0;cfg[0x84]=1;cfg[0x85]=1;
  u32 d=ALLOC(0); PACK(0,cfg,d); dump(name,d);
  if(cfg[0x41]==1){ p[0x32]=1; COLL(0,0,0,p,cfg); d=ALLOC(0); PACK(0,cfg,d); dump("  tail",d);}
}
void _start(void){
  R(0xe000ed88)|=0xf<<20; asm volatile("dsb\nisb");
  R(0x20005078)=0x20310000; for(int i=0;i<0x200;i+=4)R(0x20310000+i)=0; *(volatile u8*)0x20310012=TBL12; *(volatile u8*)0x20310028=TBL12; *(volatile u16*)0x20310024=0x3e8;
  for(int i=0;i<0x480;i+=4)R(0x2000b700+i)=0;
  R(0x2000b680)=0xe28; R(0x2030005c)=0;
  run("const middle bw3 14sym",0,0,2,3,14,0x28,0x24);
  run("NORMAL first bw3 14sym",1,0,0,3,14,0x28,0x24);
  run("NORMAL middle bw3 14sym",0,0,0,3,14,0x28,0x24);
  run("DMA first bw3 15x512",1,0,1,3,15,0,0);
  run("DMA middle bw3 15x512",0,0,1,3,15,0,0);
  run("DMA last bw3 15x512",0,1,1,3,15,0,0);
  run("DMA whole bw5 8sym CP0",1,1,1,5,8,0,0);
  *(volatile u8*)(0x20037638+0x1aac)=1;
  run("DMA middle bw3 idx1",0,0,1,3,15,0,0);
  puts_("widx ");hex(R(0x2000b680));puts_("\n"); sh(0x18,(void*)0x20026);for(;;);
}
