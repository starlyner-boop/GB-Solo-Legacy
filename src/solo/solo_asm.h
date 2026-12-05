/* GB Solo Legacy — mini-assembleur LR35902 pour les routines écrites en WRAM. */
#pragma once

#include <stdint.h>
#include <vector>

#include "solo_gen1.h"

namespace solo {

struct Asm {
    std::vector<uint8_t> b;
    void w(uint16_t v) { b.push_back((uint8_t)(v & 0xFF)); b.push_back((uint8_t)(v >> 8)); }
    void ld_hl(uint16_t v) { b.push_back(0x21); w(v); }
    void ld_de(uint16_t v) { b.push_back(0x11); w(v); }
    void ld_bc(uint16_t v) { b.push_back(0x01); w(v); }
    void ld_b(uint8_t v) { b.push_back(0x06); b.push_back(v); }
    void ld_c(uint8_t v) { b.push_back(0x0E); b.push_back(v); }
    void ld_a(uint8_t v) { b.push_back(0x3E); b.push_back(v); }
    void xor_a() { b.push_back(0xAF); }
    void sbc_a() { b.push_back(0x9F); }                           /* a = carry ? $FF : 0 */
    void st_a(uint16_t addr) { b.push_back(0xEA); w(addr); }     /* ld [addr], a */
    void ld_a_mem(uint16_t addr) { b.push_back(0xFA); w(addr); } /* ld a, [addr] */
    void call(uint16_t addr) { b.push_back(0xCD); w(addr); }
    void jp(uint16_t addr) { b.push_back(0xC3); w(addr); }
    void ret() { b.push_back(0xC9); }
    void push_af() { b.push_back(0xF5); }
    void pop_af() { b.push_back(0xF1); }
    void jr_c(int8_t rel) { b.push_back(0x38); b.push_back((uint8_t)rel); }
    void jr(int8_t rel) { b.push_back(0x18); b.push_back((uint8_t)rel); }
    /* Gen 1 : callfar = ld hl, addr ; ld b, bank ; call Bankswitch */
    void callfar(SoloFar f, uint16_t bankswitch) { ld_hl(f.addr); ld_b(f.bank); call(bankswitch); }
    /* Gen 2 : farcall = ld a, bank ; ld hl, addr ; rst FarCall ($08) */
    void farcall2(SoloFar f) { ld_a(f.bank); ld_hl(f.addr); b.push_back(0xCF); }
};

}  // namespace solo
