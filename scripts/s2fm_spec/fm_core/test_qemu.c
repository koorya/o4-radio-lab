/* cross-check of fm_core.c against gen_fm.py --hook and instruction count (QEMU -icount shift=0: 1 instruction = 1 ns) */
#include "fm_core.c"
#define R(a) (*(volatile uint32_t*)(a))
static void sh(int op,const void*a){register int r0 asm("r0")=op;register const void*r1 asm("r1")=a;asm volatile("bkpt 0xab":"+r"(r0):"r"(r1):"memory","r2","r3","r12","lr");}
static void hex(uint32_t v){char b[10];for(int i=0;i<8;i++)b[i]="0123456789abcdef"[(v>>(28-4*i))&15];b[8]='\n';b[9]=0;sh(4,b);}
static uint32_t buf[SLOT_S];
void _start(void) __attribute__((section(".text._start")));
void _start(void){
  extern uint32_t __bss_start,__bss_end; for(uint32_t*p=&__bss_start;p<&__bss_end;p++)*p=0;
  uint32_t lb[LINE_S]; fm_init(lb); uint32_t mx=0,sum=0;
  for(int s=0;s<66;s++){
    R(0xE000E014)=0xffffff; R(0xE000E018)=0; R(0xE000E010)=5; uint32_t t0=R(0xE000E018);
    fill_slot_fm(buf);
    uint32_t t=(t0-R(0xE000E018))&0xffffff; if(t>mx)mx=t; sum+=t;
    uint32_t h=2166136261u; for(uint32_t i=0;i<SLOT_S;i++) h=(h^buf[i])*16777619u;
    hex(h);
  }
  sh(4,"ticks max/mean\n"); hex(mx); hex(sum/66); sh(0x18,(void*)0x20026); for(;;);
}
