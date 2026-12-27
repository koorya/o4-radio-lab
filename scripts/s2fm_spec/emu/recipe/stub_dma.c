// Стаб отладочного хука L1C (вызов b 0x18b88 -> s 0x73018028, r0=дескриптор, r1=порт, до doorbell).
// Переводит ВСЮ посылку AMT (первый/средний/последний/хвост) из «константы» в стоковый DMA-вид.
// НА ЖЕЛЕЗЕ НЕ ПРОВЕРЕНО. Слова сверены с выводом стокового сборщика в QEMU (emu/h4.c).
#include <stdint.h>
struct ctl {            // лежит в SHARERAM, пишет AP
    volatile uint32_t cnt;     // +0  дескрипторов переведено (без хвостов)
    volatile uint32_t mode;    // +4  0 = не трогать, 2 = DMA
    volatile uint32_t base;    // +8  начало буфера в qword: (адрес-0x73100000)>>3
    volatile uint32_t period;  // +c  период сигнала в отсчётах, чётный, >= 7680
    volatile uint32_t pos;     // +10 текущая позиция в отсчётах
    volatile uint32_t active;  // +14 посылка начата в DMA (источник внутри посылки не меняем)
    volatile uint32_t tails;   // +18 переведено хвостов
};
#ifndef CTL
#define CTL ((struct ctl *)0x73180000u)
#endif
void slot_stub(uint32_t *d, uint32_t port)
{
    struct ctl *c = CTL;
    if (port != 0u || !(d[8] >> 31)) return;           // только порт 0 и только константа
    uint32_t start = (d[7] >> 24) & 1u, last = (d[7] >> 23) & 1u;
    uint32_t tail = !(d[9] >> 31);                     // у хвоста w9 b31 = 0
    if (start && !tail) c->active = (c->mode == 2u);   // режим фиксируется на старте посылки
    if (!c->active) return;
    d[7]  = (d[7] & 0x01800000u) | 0x00040000u;        // константные b27..25 сняты, delay=4
    d[8]  = 0u;
    d[11] = (d[11] & 0xc0ffffffu) | 0x0d000000u;       // rate+1
    d[0] &= 0xc0000000u;                               // CP = 0
    if (tail) { d[9] = 0x00000305u; c->tails++; c->active = 0u; return; }
    d[1]  = 0x5403c000u;                               // 15 x 512
    d[9]  = 0x80008305u;                               // DMA, rate 12
    d[16] &= ~(1u << 13);                              // как у стокового DMA
    uint32_t q = c->base + (c->pos >> 1);
    d[33] = (d[33] & 0xfffc0000u) | (q & 0x3ffffu);    // старшие биты w33 — чужое поле
    d[34] = q & 0x3ffffu;
    uint32_t p = c->pos + 7680u;
    c->pos = p >= c->period ? p - c->period : p;
    c->cnt++;
}
