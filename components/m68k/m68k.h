// 68000 CPU, our own. State only: the code is in m68k_core.h, a template for a machine's .c file.
#pragma once
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t r[16];         // D0-D7, A0-A7 (A7: the stack in use)
    uint32_t pc;
    uint32_t other_sp;      // the stack not in use: USP in supervisor mode, SSP in user mode
    int32_t t;              // clock cycles, counted up; the machine takes frames off it
    // Flags, as the instructions leave them
    uint32_t n;             // bit 31: N
    uint32_t nz;            // 0: Z
    uint32_t v;             // bit 31: V
    uint32_t c, x;          // 0 or 1
    uint8_t s, trace, imask;
    uint8_t irq;            // the level asked for by the machine, 0: none
    uint8_t irq_late;       // the machine: this instruction caused an irq of this level. One more goes before it is taken
    uint8_t irq_seen;       // that one is going
    bool stopped;
    uint32_t start;         // address of this instruction
    uint16_t ir;
    jmp_buf bus;            // out of the middle of an instruction, on an address error
} m68k_t;

static inline uint32_t m68k_ccr(const m68k_t *c)
{
    return c->x << 4 | (c->n >> 31) << 3 | (c->nz ? 0 : 4) | (c->v >> 31) << 1 | c->c;
}

static inline void m68k_set_ccr(m68k_t *c, uint32_t v)
{
    c->x = v >> 4 & 1;
    c->n = v << 28;
    c->nz = ~v & 4;
    c->v = v << 30;
    c->c = v & 1;
}

static inline uint32_t m68k_sr(const m68k_t *c)
{
    return c->trace << 15 | c->s << 13 | c->imask << 8 | m68k_ccr(c);
}

static inline void m68k_set_s(m68k_t *c, int s)
{
    if (s == c->s) return;
    uint32_t sp = c->r[15];
    c->r[15] = c->other_sp;
    c->other_sp = sp;
    c->s = s;
}

static inline void m68k_set_sr(m68k_t *c, uint32_t v)
{
    m68k_set_ccr(c, v);
    c->trace = v >> 15 & 1;
    c->imask = v >> 8 & 7;
    m68k_set_s(c, v >> 13 & 1);
}
