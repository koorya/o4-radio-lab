/* prof.h : cycle profile (-DPROF builds only). Two kinds of measurement:
 *  1) microbenchmark pf_bench(): parts of the computation one by one, interrupts masked, minimum of 5 runs = pure cost without preemption;
 *  2) live counters PB()/PE(): sum, minimum, maximum and number of calls while on air, preemption included. */
#ifdef PROF
#define PCYC (*(volatile uint32_t *)0xE0001004u)
enum { P_SLOT, P_RUN, P_LINE, P_C6, P_ROW, P_FNV, P_COPY, P_PKT, P_READ, P_RXON, P_N };
static struct { uint32_t sum, n, min, max; } pf[P_N];
static volatile uint32_t pf_in;              /* tx_task is inside fill_slot_fm */
static void pf_add(uint32_t i, uint32_t c) { pf[i].sum += c; pf[i].n++; if (c < pf[i].min) pf[i].min = c; if (c > pf[i].max) pf[i].max = c; }
#define PB(v)    uint32_t v = PCYC
#define PE(i, v) pf_add((i), PCYC - (v))
#else
#define PB(v)    ((void)0)
#define PE(i, v) ((void)0)
#endif
