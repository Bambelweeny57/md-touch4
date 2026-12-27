// 68000 CPU: the code. A template: a machine's .c file defines these and then includes this.
//
//   M68K_READ16(c, a)  M68K_READ8(c, a)          a is 24 bits, and even for words
//   M68K_WRITE16(c, a, v)  M68K_WRITE8(c, a, v)
//   M68K_FETCH(c, a)       optional: a word of the program
//   M68K_TAS_WRITE(c, a, v) optional: the write of TAS (the Mega Drive loses it)
//   M68K_RESET(c)          optional: the RESET instruction
//   M68K_IACK(c, level)    optional: an interrupt is taken
//   M68K_FN                optional: attributes for the functions
//
// It gives the machine m68k_init_tables() (once), m68k_reset(c), m68k_step(c), m68k_run(c, until).
// c->t holds whole instructions: a memory access sees the time at which its instruction began,
// with what its addressing took. Not done: trace mode, the prefetch queue as games could see it.
#pragma once
#include "m68k.h"

#ifndef M68K_FETCH
#define M68K_FETCH(c, a) M68K_READ16(c, a)
#endif
#ifndef M68K_TAS_WRITE
#define M68K_TAS_WRITE(c, a, v) M68K_WRITE8(c, a, v)
#endif
#ifndef M68K_RESET
#define M68K_RESET(c) ((void)0)
#endif
#ifndef M68K_IACK
#define M68K_IACK(c, level) ((void)0)
#endif
#ifndef M68K_FN
#define M68K_FN
#endif
#ifndef M68K_TRACE
#define M68K_TRACE(c) ((void)0)     // before each instruction, for tests
#endif
#define M68K_IN static inline __attribute__((always_inline))
#define M68K_RARE(x) __builtin_expect(!!(x), 0)

typedef void (*m68k_fn)(m68k_t *c, uint32_t op);

#define rD(n) c->r[n]
#define rA(n) c->r[8 + (n)]
#define SP c->r[15]
#define OPR (op & 7)            // the register of the effective address
#define OPX (op >> 9 & 7)       // the other one

// ---- Memory

__attribute__((noreturn, noinline)) static void m68k_address_error(m68k_t *c, uint32_t a, int read, int program);

M68K_IN uint32_t rd8(m68k_t *c, uint32_t a) { return ((void)c, M68K_READ8(c, a & 0xffffff)); }
M68K_IN uint32_t rd16(m68k_t *c, uint32_t a)
{
    if (M68K_RARE(a & 1)) m68k_address_error(c, a, 1, 0);
    return M68K_READ16(c, a & 0xffffff);
}
M68K_IN uint32_t rd32(m68k_t *c, uint32_t a)
{
    uint32_t hi = rd16(c, a);
    return hi << 16 | M68K_READ16(c, (a + 2) & 0xffffff);
}
M68K_IN void wr8(m68k_t *c, uint32_t a, uint32_t v) { (void)c; M68K_WRITE8(c, a & 0xffffff, v & 0xff); }
M68K_IN void wr16(m68k_t *c, uint32_t a, uint32_t v)
{
    if (M68K_RARE(a & 1)) m68k_address_error(c, a, 0, 0);
    M68K_WRITE16(c, a & 0xffffff, v & 0xffff);
}
M68K_IN void wr32(m68k_t *c, uint32_t a, uint32_t v)
{
    wr16(c, a, v >> 16);
    M68K_WRITE16(c, (a + 2) & 0xffffff, v & 0xffff);
}
M68K_IN uint32_t rd(m68k_t *c, uint32_t a, int sz) { return sz == 1 ? rd8(c, a) : sz == 2 ? rd16(c, a) : rd32(c, a); }
M68K_IN void wr(m68k_t *c, uint32_t a, uint32_t v, int sz)
{
    if (sz == 1) wr8(c, a, v); else if (sz == 2) wr16(c, a, v); else wr32(c, a, v);
}
M68K_IN uint32_t imm16(m68k_t *c)
{
    uint32_t v = M68K_FETCH(c, c->pc & 0xffffff);
    c->pc += 2;
    return v;
}
M68K_IN uint32_t imm32(m68k_t *c) { uint32_t hi = imm16(c); return hi << 16 | imm16(c); }
M68K_IN uint32_t imm(m68k_t *c, int sz) { return sz == 4 ? imm32(c) : sz == 2 ? imm16(c) : imm16(c) & 0xff; }
M68K_IN void push16(m68k_t *c, uint32_t v) { wr16(c, SP - 2, v); SP -= 2; }
M68K_IN void push32(m68k_t *c, uint32_t v) { wr32(c, SP - 4, v); SP -= 4; }
M68K_IN void jump(m68k_t *c, uint32_t a)
{
    if (M68K_RARE(a & 1)) m68k_address_error(c, a, 1, 1);
    c->pc = a;
}

// ---- Exceptions

M68K_FN static void m68k_exception(m68k_t *c, int vector, uint32_t pc, int cycles)
{
    uint32_t sr = m68k_sr(c);
    m68k_set_s(c, 1);
    c->trace = 0;
    push32(c, pc);
    push16(c, sr);
    c->t += cycles;
    jump(c, rd32(c, vector * 4));
}

static void m68k_address_error(m68k_t *c, uint32_t a, int read, int program)
{
    uint32_t sr = m68k_sr(c);
    uint32_t status = (c->ir & 0xffe0) | read << 4 | (c->s ? 4 : 0) | (program ? 2 : 1);
    m68k_set_s(c, 1);
    c->trace = 0;
    if (!(SP & 1)) {            // otherwise a real one stops for good
        push32(c, c->pc);
        push16(c, sr);
        push16(c, c->ir);
        push32(c, a);
        push16(c, status);
    }
    c->t += 50;
    c->pc = rd32(c, 3 * 4) & ~1u;
    longjmp(c->bus, 1);
}

M68K_FN static void op_illegal(m68k_t *c, uint32_t op)
{
    m68k_exception(c, op >> 12 == 10 ? 10 : op >> 12 == 15 ? 11 : 4, c->start, 34);
}
M68K_IN bool privileged(m68k_t *c)
{
    if (c->s) return true;
    m68k_exception(c, 8, c->start, 34);
    return false;
}

// ---- Values and flags

M68K_IN uint32_t trim(uint32_t v, int sz) { return sz == 1 ? v & 0xff : sz == 2 ? v & 0xffff : v; }
M68K_IN uint32_t top(uint32_t v, int sz) { return sz == 1 ? v << 24 : sz == 2 ? v << 16 : v; }   // its sign in bit 31
M68K_IN uint32_t sext(uint32_t v, int sz) { return sz == 1 ? (uint32_t)(int8_t)v : sz == 2 ? (uint32_t)(int16_t)v : v; }
M68K_IN void set_d(m68k_t *c, int n, uint32_t v, int sz)
{
    if (sz == 1) *(uint8_t *)&rD(n) = v;            // little-endian hosts only (ESP32, PC)
    else if (sz == 2) rD(n) = (rD(n) & 0xffff0000) | (v & 0xffff);
    else rD(n) = v;
}
M68K_IN void logic(m68k_t *c, uint32_t v, int sz)
{
    c->n = top(v, sz);
    c->nz = c->n;
    c->v = c->c = 0;
}
M68K_IN uint32_t add(m68k_t *c, uint32_t d, uint32_t s, int sz)
{
    uint32_t D = top(d, sz), S = top(s, sz), R = D + S;
    c->n = c->nz = R;
    c->v = (D ^ R) & (S ^ R);
    c->c = c->x = R < D;
    return d + s;
}
M68K_IN uint32_t cmp(m68k_t *c, uint32_t d, uint32_t s, int sz)
{
    uint32_t D = top(d, sz), S = top(s, sz), R = D - S;
    c->n = c->nz = R;
    c->v = (D ^ S) & (D ^ R);
    c->c = D < S;
    return d - s;
}
M68K_IN uint32_t sub(m68k_t *c, uint32_t d, uint32_t s, int sz)
{
    uint32_t r = cmp(c, d, s, sz);
    c->x = c->c;
    return r;
}
M68K_IN uint32_t addx(m68k_t *c, uint32_t d, uint32_t s, int sz)      // Z can only be cleared
{
    uint32_t r = d + s + c->x;
    uint32_t D = top(d, sz), S = top(s, sz), R = top(r, sz);
    c->n = R;
    c->nz |= R;
    c->v = (D ^ R) & (S ^ R);
    c->c = c->x = ((S & D) | (~R & (S | D))) >> 31;
    return r;
}
M68K_IN uint32_t subx(m68k_t *c, uint32_t d, uint32_t s, int sz)
{
    uint32_t r = d - s - c->x;
    uint32_t D = top(d, sz), S = top(s, sz), R = top(r, sz);
    c->n = R;
    c->nz |= R;
    c->v = (D ^ S) & (D ^ R);
    c->c = c->x = ((S & ~D) | (R & (S | ~D))) >> 31;
    return r;
}
M68K_IN bool cond(m68k_t *c, int cc)
{
    const uint32_t n = c->n >> 31, v = c->v >> 31, z = !c->nz;
    switch (cc) {
    case 0: return true;
    case 1: return false;
    case 2: return !(c->c | z);
    case 3: return c->c | z;
    case 4: return !c->c;
    case 5: return c->c;
    case 6: return !z;
    case 7: return z;
    case 8: return !v;
    case 9: return v;
    case 10: return !n;
    case 11: return n;
    case 12: return n == v;
    case 13: return n != v;
    case 14: return !z && n == v;
    default: return z || n != v;
    }
}

// ---- Effective addresses. mode is a constant in each instance; 7 looks at the register

M68K_IN uint32_t indexed(m68k_t *c, uint32_t base)
{
    uint32_t e = imm16(c), x = c->r[e >> 12];
    return base + (int8_t)e + (e & 0x800 ? x : (uint32_t)(int16_t)x);
}

// Modes 2 to 7 but not #: the address, and its time with that of a read or write of sz
M68K_IN uint32_t ea(m68k_t *c, uint32_t op, int mode, int sz)
{
    const int more = sz == 4 ? 4 : 0;
    const int n = OPR;
    uint32_t a;
    switch (mode) {
    case 2: c->t += 4 + more; return rA(n);
    case 3:
        c->t += 4 + more;
        a = rA(n);
        rA(n) = a + (sz == 1 && n == 7 ? 2 : sz);
        return a;
    case 4:
        c->t += 6 + more;
        return rA(n) -= sz == 1 && n == 7 ? 2 : sz;
    case 5: c->t += 8 + more; a = rA(n); return a + (int16_t)imm16(c);
    case 6: c->t += 10 + more; return indexed(c, rA(n));
    default:
        switch (n) {
        case 0: c->t += 8 + more; return (int16_t)imm16(c);
        case 1: c->t += 12 + more; return imm32(c);
        case 2: c->t += 8 + more; a = c->pc; return a + (int16_t)imm16(c);
        default: c->t += 10 + more; return indexed(c, c->pc);
        }
    }
}
// Any mode, to read
M68K_IN uint32_t ea_read(m68k_t *c, uint32_t op, int mode, int sz)
{
    if (mode == 0) return trim(rD(OPR), sz);
    if (mode == 1) return trim(rA(OPR), sz);
    if (mode == 7 && OPR == 4) { c->t += sz == 4 ? 8 : 4; return imm(c, sz); }
    uint32_t a = ea(c, op, mode, sz);
    return rd(c, a, sz);
}
#define IS_REG_IMM (mode < 2 || (mode == 7 && OPR == 4))

// Instances of g_<name>(c, op, sz, mode) for every size and mode, and a table of them
#define H1(n, s, m) M68K_FN static void n##_##s##_##m(m68k_t *c, uint32_t op) { g_##n(c, op, s, m); }
#define H8(n, s) H1(n, s, 0) H1(n, s, 1) H1(n, s, 2) H1(n, s, 3) H1(n, s, 4) H1(n, s, 5) H1(n, s, 6) H1(n, s, 7)
#define T8(n, s) { n##_##s##_0, n##_##s##_1, n##_##s##_2, n##_##s##_3, n##_##s##_4, n##_##s##_5, n##_##s##_6, n##_##s##_7 }
#define INSTANCES(n) H8(n, 1) H8(n, 2) H8(n, 4) static const m68k_fn t_##n[3][8] = { T8(n, 1), T8(n, 2), T8(n, 4) };
#define GENERIC(n) M68K_IN void g_##n(m68k_t *c, uint32_t op, const int sz, const int mode)

// ---- MOVE

M68K_IN void move(m68k_t *c, uint32_t op, int sz, int mode, int dst)
{
    uint32_t v = ea_read(c, op, mode, sz);
    c->t += 4;
    if (dst == 1) { rA(OPX) = sext(v, sz); return; }
    if (dst == 0) { logic(c, v, sz); set_d(c, OPX, v, sz); return; }
    uint32_t a = ea(c, OPX, dst, sz);
    if (dst == 4) c->t -= 2;
    logic(c, v, sz);
    wr(c, a, v, sz);
}
GENERIC(move0) { move(c, op, sz, mode, 0); }
GENERIC(move1) { move(c, op, sz, mode, 1); }
GENERIC(move2) { move(c, op, sz, mode, 2); }
GENERIC(move3) { move(c, op, sz, mode, 3); }
GENERIC(move4) { move(c, op, sz, mode, 4); }
GENERIC(move5) { move(c, op, sz, mode, 5); }
GENERIC(move6) { move(c, op, sz, mode, 6); }
GENERIC(move7) { move(c, op, sz, mode, 7); }
INSTANCES(move0) INSTANCES(move1) INSTANCES(move2) INSTANCES(move3)
INSTANCES(move4) INSTANCES(move5) INSTANCES(move6) INSTANCES(move7)

// ---- Arithmetic and logic: <ea> with Dn

enum { ADD, SUB, AND, OR, EOR, CMP };
M68K_IN uint32_t alu(m68k_t *c, int what, uint32_t d, uint32_t s, int sz)
{
    switch (what) {
    case ADD: return add(c, d, s, sz);
    case SUB: return sub(c, d, s, sz);
    case CMP: return cmp(c, d, s, sz);
    case AND: d &= s; break;
    case OR: d |= s; break;
    default: d ^= s; break;
    }
    logic(c, d, sz);
    return d;
}
M68K_IN void to_reg(m68k_t *c, uint32_t op, int sz, int mode, int what)
{
    uint32_t s = ea_read(c, op, mode, sz);
    c->t += sz < 4 ? 4 : what != CMP && IS_REG_IMM ? 8 : 6;
    uint32_t r = alu(c, what, rD(OPX), s, sz);
    if (what != CMP) set_d(c, OPX, r, sz);
}
// d op= s, d at the effective address
M68K_IN void to_ea(m68k_t *c, uint32_t op, int sz, int mode, int what, uint32_t s, int reg_time, int mem_time)
{
    if (mode == 0) {
        c->t += reg_time;
        set_d(c, OPR, alu(c, what, rD(OPR), s, sz), sz);
        return;
    }
    uint32_t a = ea(c, op, mode, sz);
    c->t += mem_time;
    uint32_t d = rd(c, a, sz);
    wr(c, a, alu(c, what, d, s, sz), sz);
}
#define ALU(name, what) \
    GENERIC(name) { to_reg(c, op, sz, mode, what); } INSTANCES(name) \
    GENERIC(name##_m) { to_ea(c, op, sz, mode, what, rD(OPX), sz == 4 ? 8 : 4, sz == 4 ? 12 : 8); } INSTANCES(name##_m) \
    GENERIC(name##_i) { uint32_t s = imm(c, sz); to_ea(c, op, sz, mode, what, s, sz == 4 ? 16 : 8, sz == 4 ? 20 : 12); } INSTANCES(name##_i)
ALU(add, ADD)
ALU(sub, SUB)
ALU(and, AND)
ALU(or, OR)
ALU(eor, EOR)
GENERIC(cmp) { to_reg(c, op, sz, mode, CMP); }
INSTANCES(cmp)
GENERIC(cmp_i)
{
    uint32_t s = imm(c, sz);
    c->t += sz < 4 ? 8 : mode == 0 ? 14 : 12;
    cmp(c, ea_read(c, op, mode, sz), s, sz);
}
INSTANCES(cmp_i)

M68K_IN void to_addr(m68k_t *c, uint32_t op, int sz, int mode, int what)
{
    uint32_t s = sext(ea_read(c, op, mode, sz), sz);
    c->t += what == CMP ? 6 : sz == 2 || IS_REG_IMM ? 8 : 6;
    if (what == ADD) rA(OPX) += s;
    else if (what == SUB) rA(OPX) -= s;
    else cmp(c, rA(OPX), s, 4);
}
GENERIC(adda) { to_addr(c, op, sz, mode, ADD); }
GENERIC(suba) { to_addr(c, op, sz, mode, SUB); }
GENERIC(cmpa) { to_addr(c, op, sz, mode, CMP); }
INSTANCES(adda) INSTANCES(suba) INSTANCES(cmpa)

GENERIC(addq)
{
    uint32_t q = OPX ? OPX : 8;
    if (mode == 1) { c->t += 8; rA(OPR) += q; return; }
    to_ea(c, op, sz, mode, ADD, q, sz == 4 ? 8 : 4, sz == 4 ? 12 : 8);
}
GENERIC(subq)
{
    uint32_t q = OPX ? OPX : 8;
    if (mode == 1) { c->t += 8; rA(OPR) -= q; return; }
    to_ea(c, op, sz, mode, SUB, q, sz == 4 ? 8 : 4, sz == 4 ? 12 : 8);
}
INSTANCES(addq) INSTANCES(subq)

M68K_IN void extended(m68k_t *c, uint32_t op, int sz, bool mem, bool plus)
{
    if (!mem) {
        c->t += sz == 4 ? 8 : 4;
        uint32_t s = rD(OPR), d = rD(OPX);
        set_d(c, OPX, plus ? addx(c, d, s, sz) : subx(c, d, s, sz), sz);
        return;
    }
    c->t += sz == 4 ? 30 : 18;
    uint32_t s = rd(c, rA(OPR) -= sz == 1 && OPR == 7 ? 2 : sz, sz);
    uint32_t a = rA(OPX) -= sz == 1 && OPX == 7 ? 2 : sz;
    uint32_t d = rd(c, a, sz);
    wr(c, a, plus ? addx(c, d, s, sz) : subx(c, d, s, sz), sz);
}
GENERIC(addx) { extended(c, op, sz, mode == 1, true); }
GENERIC(subx) { extended(c, op, sz, mode == 1, false); }
INSTANCES(addx) INSTANCES(subx)
GENERIC(cmpm)
{
    (void)mode;
    c->t += sz == 4 ? 20 : 12;
    uint32_t s = rd(c, rA(OPR), sz);
    rA(OPR) += sz == 1 && OPR == 7 ? 2 : sz;
    uint32_t d = rd(c, rA(OPX), sz);
    rA(OPX) += sz == 1 && OPX == 7 ? 2 : sz;
    cmp(c, d, s, sz);
}
INSTANCES(cmpm)

// ---- One operand

enum { NEGX, CLR, NEG, NOT };
M68K_IN void unary(m68k_t *c, uint32_t op, int sz, int mode, int what)
{
    uint32_t a = 0, d;
    if (mode == 0) { c->t += sz == 4 ? 6 : 4; d = rD(OPR); }
    else {
        a = ea(c, op, mode, sz);
        c->t += sz == 4 ? 12 : 8;
        d = rd(c, a, sz);               // CLR too, on a 68000
    }
    switch (what) {
    case NEGX: d = subx(c, 0, d, sz); break;
    case NEG: d = sub(c, 0, d, sz); break;
    case CLR: d = 0; logic(c, 0, sz); break;
    default: d = ~d; logic(c, d, sz); break;
    }
    if (mode == 0) set_d(c, OPR, d, sz); else wr(c, a, d, sz);
}
GENERIC(negx) { unary(c, op, sz, mode, NEGX); }
GENERIC(clr) { unary(c, op, sz, mode, CLR); }
GENERIC(neg) { unary(c, op, sz, mode, NEG); }
GENERIC(not) { unary(c, op, sz, mode, NOT); }
GENERIC(tst) { logic(c, ea_read(c, op, mode, sz), sz); c->t += 4; }
INSTANCES(negx) INSTANCES(clr) INSTANCES(neg) INSTANCES(not) INSTANCES(tst)

// ---- Bits. sz 1: the number is in Dn, 2: it follows. (There is no size: these are named to fit)

enum { BTST, BCHG, BCLR, BSET };
M68K_IN void bit(m68k_t *c, uint32_t op, bool fixed, int mode, int what)
{
    uint32_t n = fixed ? imm16(c) : rD(OPX);
    if (fixed) c->t += 4;
    if (mode == 0) {
        n &= 31;
        uint32_t m = 1u << n, d = rD(OPR);
        c->nz = d & m;
        const int far = n > 15 ? 2 : 0;
        switch (what) {
        case BTST: c->t += 6; return;
        case BCHG: c->t += 6 + far; d ^= m; break;
        case BCLR: c->t += 8 + far; d &= ~m; break;
        default: c->t += 6 + far; d |= m; break;
        }
        rD(OPR) = d;
        return;
    }
    uint32_t m = 1u << (n & 7);
    if (what == BTST) {
        c->nz = ea_read(c, op, mode, 1) & m;
        c->t += mode == 7 && OPR == 4 ? 6 : 4;
        return;
    }
    uint32_t a = ea(c, op, mode, 1);
    c->t += 8;
    uint32_t d = rd8(c, a);
    c->nz = d & m;
    wr8(c, a, what == BCHG ? d ^ m : what == BCLR ? d & ~m : d | m);
}
GENERIC(btst) { bit(c, op, sz == 2, mode, BTST); }
GENERIC(bchg) { bit(c, op, sz == 2, mode, BCHG); }
GENERIC(bclr) { bit(c, op, sz == 2, mode, BCLR); }
GENERIC(bset) { bit(c, op, sz == 2, mode, BSET); }
INSTANCES(btst) INSTANCES(bchg) INSTANCES(bclr) INSTANCES(bset)

GENERIC(movep)          // sz 1: into Dn, 2: out of it
{
    (void)mode;
    uint32_t a = rA(OPR) + (int16_t)imm16(c);
    const bool wide = op & 0x40;
    c->t += wide ? 24 : 16;
    if (sz == 1) {
        uint32_t v = rd8(c, a) << 8;
        v |= rd8(c, a + 2);
        if (wide) { v = v << 8 | rd8(c, a + 4); v = v << 8 | rd8(c, a + 6); rD(OPX) = v; }
        else set_d(c, OPX, v, 2);
    } else {
        uint32_t v = rD(OPX);
        if (wide) { wr8(c, a, v >> 24); wr8(c, a + 2, v >> 16); a += 4; }
        wr8(c, a, v >> 8);
        wr8(c, a + 2, v);
    }
}
INSTANCES(movep)

// ---- Shifts

enum { AS, LS, ROX, RO };
M68K_IN uint32_t shift(m68k_t *c, uint32_t v, uint32_t n, int sz, int what, bool left)
{
    const uint32_t bits = sz * 8;
    v = trim(v, sz);
    uint32_t r = v;
    c->v = 0;
    if (what == RO) {
        const uint32_t k = n & (bits - 1);
        if (k) r = trim(left ? v << k | v >> (bits - k) : v >> k | v << (bits - k), sz);
        c->c = !n ? 0 : left ? r & 1 : r >> (bits - 1) & 1;
    } else if (what == ROX) {
        for (uint32_t k = n % (bits + 1); k; k--) {
            uint32_t out = left ? r >> (bits - 1) & 1 : r & 1;
            r = trim(left ? r << 1 | c->x : r >> 1 | c->x << (bits - 1), sz);
            c->x = out;
        }
        c->c = c->x;
    } else if (!n) {
        c->c = 0;
    } else if (left) {
        c->c = c->x = n <= bits ? (n == bits ? v & 1 : v >> (bits - n) & 1) : 0;
        r = n < bits ? trim(v << n, sz) : 0;
        if (what == AS) {               // V: the sign was ever different
            uint32_t V = top(v, sz);
            if (n >= bits) c->v = V ? 1u << 31 : 0;
            else { int32_t m = (int32_t)0x80000000 >> n; V &= m; c->v = V && V != (uint32_t)m ? 1u << 31 : 0; }
        }
    } else if (what == LS) {
        c->c = c->x = n <= bits ? v >> (n - 1) & 1 : 0;
        r = n < bits ? v >> n : 0;
    } else {
        int32_t s = sext(v, sz);
        c->c = c->x = s >> (n > 31 ? 31 : n - 1) & 1;
        r = trim(s >> (n > 31 ? 31 : n), sz);
    }
    c->n = c->nz = top(r, sz);
    return r;
}
#define SHIFT(name, what) \
    GENERIC(name) {         /* mode: bit 2 the number is in a register; bit 0 left */ \
        uint32_t n = mode & 4 ? rD(OPX) & 63 : OPX ? OPX : 8; \
        c->t += (sz == 4 ? 8 : 6) + 2 * n; \
        set_d(c, OPR, shift(c, rD(OPR), n, sz, what, mode & 1), sz); \
    } INSTANCES(name) \
    GENERIC(name##_m) {     /* sz 1: right, 2: left. Always a word, by one */ \
        uint32_t a = ea(c, op, mode, 2); \
        c->t += 8; \
        uint32_t v = rd16(c, a); \
        wr16(c, a, shift(c, v, 1, 2, what, sz == 2)); \
    } INSTANCES(name##_m)
SHIFT(as, AS)
SHIFT(ls, LS)
SHIFT(rox, ROX)
SHIFT(ro, RO)

// ---- Multiply, divide, BCD

GENERIC(mulu)
{
    (void)sz;
    uint32_t s = ea_read(c, op, mode, 2);
    c->t += 38 + 2 * __builtin_popcount(s);
    uint32_t r = (rD(OPX) & 0xffff) * s;
    logic(c, r, 4);
    rD(OPX) = r;
}
GENERIC(muls)
{
    (void)sz;
    uint32_t s = ea_read(c, op, mode, 2);
    c->t += 38 + 2 * __builtin_popcount((s ^ s << 1) & 0xffff);
    uint32_t r = (int32_t)(int16_t)rD(OPX) * (int16_t)s;
    logic(c, r, 4);
    rD(OPX) = r;
}
GENERIC(divu)
{
    (void)sz;
    uint32_t s = ea_read(c, op, mode, 2), d = rD(OPX);
    if (!s) { c->n = c->v = c->c = 0; c->nz = 1; m68k_exception(c, 5, c->pc, 38); return; }
    if (d >> 16 >= s) { c->t += 10; c->v = c->n = 1u << 31; c->nz = 1; c->c = 0; return; }
    const uint32_t q = d / s, r = d % s;
    // The chip subtracts bit by bit, and each step takes 3, 4 or 2 (x 2) clocks
    int steps = 38;
    for (uint32_t i = 0, w = d, h = s << 16; i < 15; i++) {
        const bool out = w >> 31;
        w <<= 1;
        if (out) w -= h;
        else if (w >= h) { w -= h; steps++; }
        else steps += 2;
    }
    c->t += 2 * steps;
    c->n = c->nz = q << 16;
    c->v = c->c = 0;
    rD(OPX) = r << 16 | q;
}
GENERIC(divs)
{
    (void)sz;
    int32_t s = (int16_t)ea_read(c, op, mode, 2), d = rD(OPX);
    if (!s) { c->n = c->v = c->c = 0; c->nz = 1; m68k_exception(c, 5, c->pc, 38); return; }
    const uint32_t us = s < 0 ? -s : s, ud = d < 0 ? -(uint32_t)d : (uint32_t)d;
    int steps = 6 + (d < 0);
    if (ud >> 16 >= us) { c->t += 2 * (steps + 2); c->v = c->n = 1u << 31; c->nz = 1; c->c = 0; return; }
    const uint32_t uq = ud / us, ur = ud % us;
    steps += 55;
    if (s >= 0) steps += d >= 0 ? -1 : 1;
    steps += 15 - __builtin_popcount(uq & 0xfffe);
    c->t += 2 * steps;
    const int32_t q = (s < 0) != (d < 0) ? -(int32_t)uq : (int32_t)uq;
    c->c = 0;
    if (q != (int16_t)q) { c->v = c->n = 1u << 31; c->nz = 1; return; }
    c->v = 0;
    c->n = c->nz = (uint32_t)q << 16;
    rD(OPX) = (d < 0 ? -ur : ur) << 16 | (q & 0xffff);
}
INSTANCES(mulu) INSTANCES(muls) INSTANCES(divu) INSTANCES(divs)

M68K_IN uint32_t abcd(m68k_t *c, uint32_t d, uint32_t s)
{
    uint32_t ss = d + s + c->x;
    uint32_t bc = ((s & d) | (~ss & (s | d))) & 0x88;
    uint32_t dc = (((ss + 0x66) ^ ss) & 0x110) >> 1;
    uint32_t r = ss + (bc | dc) - ((bc | dc) >> 2);
    c->c = c->x = (bc | (ss & ~r)) >> 7 & 1;
    c->v = (~ss & r) << 24;
    c->n = r << 24;
    c->nz |= r & 0xff;
    return r;
}
M68K_IN uint32_t sbcd(m68k_t *c, uint32_t d, uint32_t s)
{
    uint32_t dd = d - s - c->x;
    uint32_t bc = ((~d & s) | (dd & (~d | s))) & 0x88;
    uint32_t r = dd - (bc - (bc >> 2));
    c->c = c->x = (bc | (~dd & r)) >> 7 & 1;
    c->v = (dd & ~r) << 24;
    c->n = r << 24;
    c->nz |= r & 0xff;
    return r;
}
M68K_IN void bcd(m68k_t *c, uint32_t op, bool plus)
{
    if (!(op & 8)) {
        c->t += 6;
        uint32_t d = rD(OPX) & 0xff, s = rD(OPR) & 0xff;
        set_d(c, OPX, plus ? abcd(c, d, s) : sbcd(c, d, s), 1);
        return;
    }
    c->t += 18;
    uint32_t s = rd8(c, rA(OPR) -= OPR == 7 ? 2 : 1);
    uint32_t a = rA(OPX) -= OPX == 7 ? 2 : 1;
    uint32_t d = rd8(c, a);
    wr8(c, a, plus ? abcd(c, d, s) : sbcd(c, d, s));
}
M68K_FN static void op_abcd(m68k_t *c, uint32_t op) { bcd(c, op, true); }
M68K_FN static void op_sbcd(m68k_t *c, uint32_t op) { bcd(c, op, false); }
GENERIC(nbcd)
{
    (void)sz;
    if (mode == 0) { c->t += 6; set_d(c, OPR, sbcd(c, 0, rD(OPR) & 0xff), 1); return; }
    uint32_t a = ea(c, op, mode, 1);
    c->t += 8;
    wr8(c, a, sbcd(c, 0, rd8(c, a)));
}
INSTANCES(nbcd)

// ---- Moves of all kinds

GENERIC(lea)            // 7 has a time of its own: indexed takes 2 more
{
    (void)sz;
    int32_t t = c->t;
    uint32_t a = ea(c, op, mode, 2);
    c->t = t + (c->t - t == 10 ? 12 : c->t - t);
    rA(OPX) = a;
}
GENERIC(pea)
{
    (void)sz;
    int32_t t = c->t;
    uint32_t a = ea(c, op, mode, 2);
    c->t = t + (c->t - t == 10 ? 12 : c->t - t) + 8;
    push32(c, a);
}
M68K_IN int jump_time(int t) { return t == 4 ? 8 : t == 8 ? 10 : t == 10 ? 14 : 12; }
GENERIC(jmp)
{
    (void)sz;
    int32_t t = c->t;
    uint32_t a = ea(c, op, mode, 2);
    c->t = t + jump_time(c->t - t);
    jump(c, a);
}
GENERIC(jsr)
{
    (void)sz;
    int32_t t = c->t;
    uint32_t a = ea(c, op, mode, 2);
    c->t = t + jump_time(c->t - t) + 8;
    uint32_t back = c->pc;
    jump(c, a);
    push32(c, back);
}
INSTANCES(lea) INSTANCES(pea) INSTANCES(jmp) INSTANCES(jsr)

GENERIC(movem_out)      // registers to memory
{
    uint32_t list = imm16(c);
    if (mode == 4) {    // the list is the other way round, and the registers go down
        uint32_t a = rA(OPR);
        c->t += 8;
        for (int i = 15; list; i--, list >>= 1)
            if (list & 1) {
                wr(c, a - sz, c->r[i], sz);
                a -= sz;
                c->t += sz * 2;
            }
        rA(OPR) = a;
        return;
    }
    uint32_t a = ea(c, op, mode, 2);
    c->t += 4;
    for (int i = 0; list; i++, list >>= 1)
        if (list & 1) { wr(c, a, c->r[i], sz); a += sz; c->t += sz * 2; }
}
GENERIC(movem_in)
{
    uint32_t list = imm16(c), a;
    if (mode == 3) { a = rA(OPR); c->t += 4; } else a = ea(c, op, mode, 2);
    c->t += 8;
    for (int i = 0; list; i++, list >>= 1)
        if (list & 1) { c->r[i] = sext(rd(c, a, sz), sz); a += sz; c->t += sz * 2; }
    if (mode == 3) rA(OPR) = a;
}
INSTANCES(movem_out) INSTANCES(movem_in)

GENERIC(from_sr)
{
    (void)sz;
    if (mode == 0) { c->t += 6; set_d(c, OPR, m68k_sr(c), 2); return; }
    uint32_t a = ea(c, op, mode, 2);
    c->t += 8;
    rd16(c, a);
    wr16(c, a, m68k_sr(c));
}
GENERIC(to_ccr) { (void)sz; uint32_t v = ea_read(c, op, mode, 2); c->t += 12; m68k_set_ccr(c, v); }
GENERIC(to_sr)
{
    (void)sz;
    if (!privileged(c)) return;
    uint32_t v = ea_read(c, op, mode, 2);
    c->t += 12;
    m68k_set_sr(c, v);
}
GENERIC(scc)
{
    (void)sz;
    bool yes = cond(c, op >> 8 & 15);
    if (mode == 0) { c->t += yes ? 6 : 4; set_d(c, OPR, yes ? 0xff : 0, 1); return; }
    uint32_t a = ea(c, op, mode, 1);
    c->t += 8;
    rd8(c, a);
    wr8(c, a, yes ? 0xff : 0);
}
GENERIC(tas)
{
    (void)sz;
    if (mode == 0) { c->t += 4; logic(c, rD(OPR), 1); rD(OPR) |= 0x80; return; }
    uint32_t a = ea(c, op, mode, 1);
    c->t += 10;
    uint32_t v = rd8(c, a);
    logic(c, v, 1);
    M68K_TAS_WRITE(c, a & 0xffffff, v | 0x80);
}
GENERIC(chk)
{
    (void)sz;
    int32_t s = (int16_t)ea_read(c, op, mode, 2), d = (int16_t)rD(OPX);
    c->nz = d;
    c->v = c->c = 0;
    c->n = d;
    if (d < 0 || d > s) {
        c->n = d < 0 ? 1u << 31 : 0;
        m68k_exception(c, 6, c->pc, d > s || (s >= 0 && (int16_t)(d - s) >= 0) ? 38 : 40);
        return;
    }
    c->t += 10;
}
INSTANCES(from_sr) INSTANCES(to_ccr) INSTANCES(to_sr) INSTANCES(scc) INSTANCES(tas) INSTANCES(chk)

M68K_FN static void op_moveq(m68k_t *c, uint32_t op)
{
    c->t += 4;
    rD(OPX) = (int8_t)op;
    logic(c, rD(OPX), 4);
}
M68K_FN static void op_ext_w(m68k_t *c, uint32_t op) { c->t += 4; set_d(c, OPR, (int8_t)rD(OPR), 2); logic(c, rD(OPR), 2); }
M68K_FN static void op_ext_l(m68k_t *c, uint32_t op) { c->t += 4; rD(OPR) = (int16_t)rD(OPR); logic(c, rD(OPR), 4); }
M68K_FN static void op_swap(m68k_t *c, uint32_t op) { c->t += 4; rD(OPR) = rD(OPR) << 16 | rD(OPR) >> 16; logic(c, rD(OPR), 4); }
M68K_IN void exchange(m68k_t *c, int a, int b) { c->t += 6; uint32_t v = c->r[a]; c->r[a] = c->r[b]; c->r[b] = v; }
M68K_FN static void op_exg_dd(m68k_t *c, uint32_t op) { exchange(c, OPX, OPR); }
M68K_FN static void op_exg_aa(m68k_t *c, uint32_t op) { exchange(c, 8 + OPX, 8 + OPR); }
M68K_FN static void op_exg_da(m68k_t *c, uint32_t op) { exchange(c, OPX, 8 + OPR); }

// ---- Program flow

M68K_FN static void op_bcc(m68k_t *c, uint32_t op)
{
    const uint32_t from = c->pc;
    const int8_t near = op;
    const int cc = op >> 8 & 15;
    if (cc == 1) {                      // BSR
        c->t += 18;
        uint32_t to = from + (near ? near : (int16_t)imm16(c));
        push32(c, c->pc);
        jump(c, to);
        return;
    }
    if (cond(c, cc)) { c->t += 10; jump(c, from + (near ? near : (int16_t)M68K_FETCH(c, from & 0xffffff))); return; }
    c->t += near ? 8 : 12;
    if (!near) c->pc += 2;
}
M68K_FN static void op_dbcc(m68k_t *c, uint32_t op)
{
    const uint32_t from = c->pc;
    const int16_t d = imm16(c);
    if (cond(c, op >> 8 & 15)) { c->t += 12; return; }
    const uint16_t n = rD(OPR) - 1;
    set_d(c, OPR, n, 2);
    if (n == 0xffff) { c->t += 14; return; }
    c->t += 10;
    jump(c, from + d);
}
M68K_FN static void op_trap(m68k_t *c, uint32_t op) { m68k_exception(c, 32 + (op & 15), c->pc, 34); }
M68K_FN static void op_link(m68k_t *c, uint32_t op)
{
    c->t += 16;
    push32(c, rA(OPR));
    rA(OPR) = SP;
    SP += (int16_t)imm16(c);
}
M68K_FN static void op_unlk(m68k_t *c, uint32_t op)
{
    c->t += 12;
    uint32_t a = rA(OPR);
    uint32_t v = rd32(c, a);
    SP = a + 4;
    rA(OPR) = v;
}
M68K_FN static void op_to_usp(m68k_t *c, uint32_t op) { if (privileged(c)) { c->t += 4; c->other_sp = rA(OPR); } }
M68K_FN static void op_from_usp(m68k_t *c, uint32_t op) { if (privileged(c)) { c->t += 4; rA(OPR) = c->other_sp; } }
M68K_FN static void op_4e70(m68k_t *c, uint32_t op)
{
    switch (OPR) {
    case 0: if (privileged(c)) { c->t += 132; M68K_RESET(c); } break;
    case 1: c->t += 4; break;
    case 2:
        if (!privileged(c)) return;
        c->t += 4;
        m68k_set_sr(c, imm16(c));
        c->stopped = true;
        break;
    case 3: {
        if (!privileged(c)) return;
        c->t += 20;
        uint32_t sr = rd16(c, SP), pc = rd32(c, SP + 2);
        SP += 6;
        m68k_set_sr(c, sr);
        jump(c, pc);
        break;
    }
    case 5: { c->t += 16; uint32_t pc = rd32(c, SP); SP += 4; jump(c, pc); break; }
    case 6: if (c->v >> 31) m68k_exception(c, 7, c->pc, 34); else c->t += 4; break;
    case 7: {
        c->t += 20;
        uint32_t ccr = rd16(c, SP), pc = rd32(c, SP + 2);
        SP += 6;
        m68k_set_ccr(c, ccr);
        jump(c, pc);
        break;
    }
    default: op_illegal(c, op); break;
    }
}
// ORI, ANDI, EORI to CCR (byte) and SR (word): <ea> would be #
M68K_FN static void op_imm_sr(m68k_t *c, uint32_t op)
{
    if (op >> 9 == 4) { op_illegal(c, op); return; }     // BTST #,# looks the same to m68k_one
    const bool word = op & 0x40;
    if (word && !privileged(c)) return;
    c->t += 20;
    uint32_t v = imm16(c), sr = m68k_sr(c);
    if (!word) v = (v & 0xff) | (op >> 9 == 1 ? 0xff00 : 0);        // leave the upper half as it is
    sr = op >> 9 == 0 ? sr | v : op >> 9 == 1 ? sr & v : sr ^ v;
    if (word) m68k_set_sr(c, sr); else m68k_set_ccr(c, sr);
}

// ---- Decoding: by the upper 13 bits, so that mode is known. In mode 7 the register decides what is
// legal: guards for those

static m68k_fn m68k_table[8192];
static m68k_fn m68k_mode7[8192 / 8];    // behind a guard, for mode 7: by op >> 6
static uint8_t m68k_legal7[8192 / 8];   // a bit for each register

M68K_FN static void op_guard7(m68k_t *c, uint32_t op)
{
    if (m68k_legal7[op >> 6] >> OPR & 1) m68k_mode7[op >> 6](c, op); else op_illegal(c, op);
}

// Modes allowed: bits 0 to 6, and the registers of mode 7 in bits 8 to 12
enum {
    EA_MEM = 0x037c,            // alterable, in memory
    EA_DATA = 0x037d,           // and Dn
    EA_ALTER = 0x037f,          // and An
    EA_CONTROL = 0x0f64,        // LEA, JMP, JSR, PEA
    EA_READ = 0x1f7d,           // everything but An
    EA_ALL = 0x1f7f,
};
static void m68k_set(uint32_t op, uint32_t modes, const m68k_fn *fns)     // op with 0 for the <ea>
{
    for (int m = 0; m < 7; m++)
        if (modes >> m & 1) m68k_table[op >> 3 | m] = fns[m];
    if (modes >> 8) {
        const uint32_t legal = modes >> 8;
        m68k_mode7[op >> 6] = fns[7];
        m68k_legal7[op >> 6] = legal;
        m68k_table[op >> 3 | 7] = op_guard7;
    }
}

static void m68k_init_tables(void)
{
    static const int move_size[4] = { -1, 0, 2, 1 };
    static const m68k_fn (*const moves[8])[8] = { t_move0, t_move1, t_move2, t_move3, t_move4, t_move5, t_move6, t_move7 };
    for (int i = 0; i < 8192; i++) m68k_table[i] = op_illegal;

    for (int s = 1; s < 4; s++)
        for (int dst = 0; dst < 8; dst++)
            for (int x = 0; x < 8; x++) {
                const int z = move_size[s];
                if ((dst == 7 && x > 1) || (dst == 1 && z == 0)) continue;
                m68k_set(s << 12 | x << 9 | dst << 6, z == 0 ? EA_READ : EA_ALL, moves[dst][z]);
            }
    for (int z = 0; z < 3; z++) {
        const int s = z << 6, all = z ? EA_ALL : EA_READ;
        m68k_set(0x0000 | s, EA_DATA, t_or_i[z]);
        m68k_set(0x0200 | s, EA_DATA, t_and_i[z]);
        m68k_set(0x0400 | s, EA_DATA, t_sub_i[z]);
        m68k_set(0x0600 | s, EA_DATA, t_add_i[z]);
        m68k_set(0x0a00 | s, EA_DATA, t_eor_i[z]);
        m68k_set(0x0c00 | s, EA_DATA, t_cmp_i[z]);
        m68k_set(0x4000 | s, EA_DATA, t_negx[z]);
        m68k_set(0x4200 | s, EA_DATA, t_clr[z]);
        m68k_set(0x4400 | s, EA_DATA, t_neg[z]);
        m68k_set(0x4600 | s, EA_DATA, t_not[z]);
        m68k_set(0x4a00 | s, EA_DATA, t_tst[z]);
        for (int x = 0; x < 8; x++) {
            const int r = x << 9 | s;
            m68k_set(0x5000 | r, z ? EA_ALTER : EA_DATA, t_addq[z]);
            m68k_set(0x5100 | r, z ? EA_ALTER : EA_DATA, t_subq[z]);
            m68k_set(0x8000 | r, EA_READ, t_or[z]);
            m68k_set(0x8100 | r, EA_MEM, t_or_m[z]);
            m68k_set(0x9000 | r, all, t_sub[z]);
            m68k_set(0x9100 | r, EA_MEM, t_sub_m[z]);
            m68k_set(0xb000 | r, all, t_cmp[z]);
            m68k_set(0xb100 | r, EA_DATA, t_eor_m[z]);
            m68k_set(0xc000 | r, EA_READ, t_and[z]);
            m68k_set(0xc100 | r, EA_MEM, t_and_m[z]);
            m68k_set(0xd000 | r, all, t_add[z]);
            m68k_set(0xd100 | r, EA_MEM, t_add_m[z]);
            for (int m = 0; m < 2; m++) {
                m68k_table[(0x9100 | r) >> 3 | m] = t_subx[z][m];
                m68k_table[(0xd100 | r) >> 3 | m] = t_addx[z][m];
            }
            m68k_table[(0xb108 | r) >> 3] = t_cmpm[z][0];
            for (int left = 0; left < 2; left++)
                for (int reg = 0; reg < 2; reg++) {
                    const int k = (0xe000 | r | left << 8 | reg << 5) >> 3, how = reg << 2 | left;
                    m68k_table[k] = t_as[z][how];
                    m68k_table[k | 1] = t_ls[z][how];
                    m68k_table[k | 2] = t_rox[z][how];
                    m68k_table[k | 3] = t_ro[z][how];
                }
        }
    }
    for (int left = 0; left < 2; left++) {
        m68k_set(0xe0c0 | left << 8, EA_MEM, t_as_m[left]);
        m68k_set(0xe2c0 | left << 8, EA_MEM, t_ls_m[left]);
        m68k_set(0xe4c0 | left << 8, EA_MEM, t_rox_m[left]);
        m68k_set(0xe6c0 | left << 8, EA_MEM, t_ro_m[left]);
    }
    for (int x = 0; x < 8; x++) {
        const int r = x << 9;
        for (int l = 0; l < 2; l++) {
            m68k_set(0x90c0 | r | l << 8, EA_ALL, t_suba[1 + l]);
            m68k_set(0xb0c0 | r | l << 8, EA_ALL, t_cmpa[1 + l]);
            m68k_set(0xd0c0 | r | l << 8, EA_ALL, t_adda[1 + l]);
        }
        m68k_set(0x80c0 | r, EA_READ, t_divu[1]);
        m68k_set(0x81c0 | r, EA_READ, t_divs[1]);
        m68k_set(0xc0c0 | r, EA_READ, t_mulu[1]);
        m68k_set(0xc1c0 | r, EA_READ, t_muls[1]);
        m68k_set(0x41c0 | r, EA_CONTROL, t_lea[1]);
        m68k_set(0x4180 | r, EA_READ, t_chk[1]);
        m68k_set(0x0100 | r, EA_READ, t_btst[0]);
        m68k_set(0x0140 | r, EA_DATA, t_bchg[0]);
        m68k_set(0x0180 | r, EA_DATA, t_bclr[0]);
        m68k_set(0x01c0 | r, EA_DATA, t_bset[0]);
        for (int l = 0; l < 2; l++) {
            m68k_table[(0x0108 | r | l << 6) >> 3] = t_movep[0][0];
            m68k_table[(0x0188 | r | l << 6) >> 3] = t_movep[1][0];
        }
        for (int m = 0; m < 2; m++) {
            m68k_table[(0x8100 | r) >> 3 | m] = op_sbcd;
            m68k_table[(0xc100 | r) >> 3 | m] = op_abcd;
        }
        m68k_table[(0xc140 | r) >> 3] = op_exg_dd;
        m68k_table[(0xc148 | r) >> 3] = op_exg_aa;
        m68k_table[(0xc188 | r) >> 3] = op_exg_da;
        for (int k = 0; k < 32; k++) m68k_table[(0x7000 | r) >> 3 | k] = op_moveq;
    }
    m68k_set(0x0800, EA_READ & ~0x1000, t_btst[1]);
    m68k_set(0x0840, EA_DATA, t_bchg[1]);
    m68k_set(0x0880, EA_DATA, t_bclr[1]);
    m68k_set(0x08c0, EA_DATA, t_bset[1]);
    for (int cc = 0; cc < 16; cc++) {
        m68k_set(0x50c0 | cc << 8, EA_DATA, t_scc[0]);
        m68k_table[(0x50c8 | cc << 8) >> 3] = op_dbcc;
        for (int k = 0; k < 32; k++) m68k_table[(0x6000 | cc << 8) >> 3 | k] = op_bcc;
    }
    m68k_set(0x40c0, EA_DATA, t_from_sr[1]);
    m68k_set(0x44c0, EA_READ, t_to_ccr[1]);
    m68k_set(0x46c0, EA_READ, t_to_sr[1]);
    m68k_set(0x4800, EA_DATA, t_nbcd[0]);
    m68k_set(0x4840, EA_CONTROL, t_pea[1]);
    m68k_set(0x4ac0, EA_DATA, t_tas[0]);
    m68k_set(0x4e80, EA_CONTROL, t_jsr[1]);
    m68k_set(0x4ec0, EA_CONTROL, t_jmp[1]);
    for (int l = 0; l < 2; l++) {
        m68k_set(0x4880 | l << 6, (EA_MEM & ~0x08), t_movem_out[1 + l]);
        m68k_set(0x4c80 | l << 6, (EA_CONTROL | 0x08), t_movem_in[1 + l]);
    }
    m68k_table[0x4840 >> 3] = op_swap;
    m68k_table[0x4880 >> 3] = op_ext_w;
    m68k_table[0x48c0 >> 3] = op_ext_l;
    m68k_table[0x4e40 >> 3] = m68k_table[0x4e48 >> 3] = op_trap;
    m68k_table[0x4e50 >> 3] = op_link;
    m68k_table[0x4e58 >> 3] = op_unlk;
    m68k_table[0x4e60 >> 3] = op_to_usp;
    m68k_table[0x4e68 >> 3] = op_from_usp;
    m68k_table[0x4e70 >> 3] = op_4e70;
    // To CCR and SR: these take the place of mode 7, register 4
    for (int k = 0; k < 3; k++) {
        const int base = k == 0 ? 0x003c : k == 1 ? 0x023c : 0x0a3c;
        for (int w = 0; w < 2; w++) m68k_table[(base | w << 6) >> 3] = op_guard7;
    }
}

M68K_FN static void m68k_interrupt(m68k_t *c)
{
    int level = c->irq;
    if (c->irq_seen) { level = c->irq_seen; c->irq_seen = c->irq_late = 0; }     // decided, even if a higher one came
    else if (c->irq_late) { c->irq_seen = c->irq_late; c->irq_late = 0; return; }
    if (level <= c->imask) return;
    c->stopped = false;
    M68K_IACK(c, level);
    const uint32_t sr = m68k_sr(c);
    m68k_set_s(c, 1);
    c->trace = 0;
    push32(c, c->pc);
    push16(c, sr);
    c->imask = level;
    c->t += 44;
    jump(c, rd32(c, (24 + level) * 4));
}

M68K_IN void m68k_one(m68k_t *c)
{
    M68K_TRACE(c);
    c->start = c->pc;
    const uint32_t op = imm16(c);
    c->ir = op;
    if (M68K_RARE((op & 0xf5bf) == 0x003c)) { op_imm_sr(c, op); return; }
    m68k_table[op >> 3](c, op);
}

__attribute__((unused)) M68K_FN static void m68k_step(m68k_t *c)
{
    if (setjmp(c->bus)) return;
    m68k_one(c);
}

__attribute__((unused)) M68K_FN static void m68k_run(m68k_t *c, int32_t until)
{
    if (setjmp(c->bus)) { /* go on after an address error */ }
    while (c->t < until) {
        if (M68K_RARE(c->irq > c->imask)) m68k_interrupt(c);
        if (M68K_RARE(c->stopped)) { c->t = until; return; }
        m68k_one(c);
    }
}

__attribute__((unused)) static void m68k_reset(m68k_t *c)
{
    c->s = 1;
    c->trace = 0;
    c->imask = 7;
    c->irq = c->irq_late = c->irq_seen = 0;
    c->stopped = false;
    if (setjmp(c->bus)) return;
    SP = rd32(c, 0);
    c->pc = rd32(c, 4);
}
