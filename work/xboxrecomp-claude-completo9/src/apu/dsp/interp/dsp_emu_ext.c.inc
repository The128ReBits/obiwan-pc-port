/*
 * DSP56300 instructions the xemu interpreter leaves undefined
 * (Obi-Wan PC port addition, same licence as dsp_emu.c.inc: GPL-2.0-or-later)
 *
 * An undefined instruction does not advance the PC (emu_undefined sets
 * cur_inst_len to 0), so a core that reaches one spins on it for good and
 * never idles at the end of its frame. Star Wars: Obi-Wan's DSP images use
 * the bit-field instructions (extractu #CO at P:0x04DA), which left the
 * core wedged. Semantics per the DSP56300 Family Manual: the control word
 * holds the field width in bits 17..12 and the offset in bits 5..0; the
 * 56-bit result sets N, Z, E, U, and C and V are cleared.
 */

#define DSP_ACC56_MASK ((UINT64_C(1) << 56) - 1)

/* qqq / SSS register field of the bit-field instructions */
static const int ext_reg_map[8] = {
    DSP_REG_A0, DSP_REG_B0, DSP_REG_A1, DSP_REG_B1,
    DSP_REG_X0, DSP_REG_Y0, DSP_REG_X1, DSP_REG_Y1
};

static uint64_t ext_acc_get(dsp_core_t *dsp, int b)
{
    uint64_t r2 = dsp->registers[b ? DSP_REG_B2 : DSP_REG_A2] & BITMASK(8);
    uint64_t r1 = dsp->registers[b ? DSP_REG_B1 : DSP_REG_A1] & BITMASK(24);
    uint64_t r0 = dsp->registers[b ? DSP_REG_B0 : DSP_REG_A0] & BITMASK(24);
    return (r2 << 48) | (r1 << 24) | r0;
}

static void ext_acc_set(dsp_core_t *dsp, int b, uint64_t v)
{
    uint32_t r2, r1, r0;

    v &= DSP_ACC56_MASK;
    r2 = (uint32_t)(v >> 48) & BITMASK(8);
    r1 = (uint32_t)(v >> 24) & BITMASK(24);
    r0 = (uint32_t)v & BITMASK(24);
    dsp->registers[b ? DSP_REG_B2 : DSP_REG_A2] = r2;
    dsp->registers[b ? DSP_REG_B1 : DSP_REG_A1] = r1;
    dsp->registers[b ? DSP_REG_B0 : DSP_REG_A0] = r0;

    dsp->registers[DSP_REG_SR] &= BITMASK(16) - ((1 << DSP_SR_C) | (1 << DSP_SR_V));
    emu_ccr_update_e_u_n_z(dsp, r2, r1, r0);
}

static uint64_t ext_field_mask(uint32_t width)
{
    return width >= 56 ? DSP_ACC56_MASK : ((UINT64_C(1) << width) - 1);
}

/* extract / extractu: the field of the source accumulator, right-aligned */
static void ext_do_extract(dsp_core_t *dsp, uint32_t control, int is_signed)
{
    uint32_t s = (dsp->cur_inst >> 4) & 1;
    uint32_t d = dsp->cur_inst & 1;
    uint32_t width = (control >> 12) & BITMASK(6);
    uint32_t offset = control & BITMASK(6);
    uint64_t src = ext_acc_get(dsp, s);
    uint64_t field;

    if (width > 56)
        width = 56;
    field = offset >= 56 ? 0 : (src >> offset) & ext_field_mask(width);
    if (is_signed && width > 0 && width < 56 && ((field >> (width - 1)) & 1))
        field |= DSP_ACC56_MASK & ~ext_field_mask(width);
    ext_acc_set(dsp, d, field);
}

static void emu_extract_reg(dsp_core_t *dsp)
{
    uint32_t control = dsp->registers[ext_reg_map[(dsp->cur_inst >> 1) & 7]];
    ext_do_extract(dsp, control, !((dsp->cur_inst >> 7) & 1));
}

static void emu_extract_imm(dsp_core_t *dsp)
{
    uint32_t control = read_memory_p(dsp, dsp->pc + 1);
    dsp->cur_inst_len++;
    ext_do_extract(dsp, control, !((dsp->cur_inst >> 7) & 1));
}

/* insert: the low field of a register into the destination accumulator */
static void ext_do_insert(dsp_core_t *dsp, uint32_t control)
{
    uint32_t d = dsp->cur_inst & 1;
    uint32_t width = (control >> 12) & BITMASK(6);
    uint32_t offset = control & BITMASK(6);
    uint64_t src = dsp->registers[ext_reg_map[(dsp->cur_inst >> 4) & 7]] & BITMASK(24);
    uint64_t dst = ext_acc_get(dsp, d);
    uint64_t mask;

    if (width > 56)
        width = 56;
    if (offset < 56) {
        mask = (ext_field_mask(width) << offset) & DSP_ACC56_MASK;
        dst = (dst & ~mask) | ((src << offset) & mask);
    }
    ext_acc_set(dsp, d, dst);
}

static void emu_insert_reg(dsp_core_t *dsp)
{
    ext_do_insert(dsp, dsp->registers[ext_reg_map[(dsp->cur_inst >> 1) & 7]]);
}

static void emu_insert_imm(dsp_core_t *dsp)
{
    uint32_t control = read_memory_p(dsp, dsp->pc + 1);
    dsp->cur_inst_len++;
    ext_do_insert(dsp, control);
}

/* merge S, D: D1 = S[11:0] : D1[11:0] */
static void emu_merge(dsp_core_t *dsp)
{
    int dreg = (dsp->cur_inst & 1) ? DSP_REG_B1 : DSP_REG_A1;
    uint32_t s = dsp->registers[ext_reg_map[(dsp->cur_inst >> 1) & 7]];

    dsp->registers[dreg] = ((s & BITMASK(12)) << 12) |
                           (dsp->registers[dreg] & BITMASK(12));
    dsp->registers[DSP_REG_SR] &= BITMASK(16) - ((1 << DSP_SR_N) | (1 << DSP_SR_Z) | (1 << DSP_SR_V));
    dsp->registers[DSP_REG_SR] |= ((dsp->registers[dreg] >> 23) & 1) << DSP_SR_N;
    dsp->registers[DSP_REG_SR] |= (dsp->registers[dreg] == 0) << DSP_SR_Z;
}

static void emu_lsr_imm(dsp_core_t *dsp)
{
    uint32_t D = dsp->cur_inst & 1;
    uint32_t ii = (dsp->cur_inst >> 1) & BITMASK(5);
    void (*func)(dsp_core_t *dsp) = D ? emu_lsr_b : emu_lsr_a;
    while (ii--)
        func(dsp);
}

/* lsl S, D / lsr S, D: count in the low 5 bits of S (sss: A1 B1 X0 Y0 X1 Y1) */
static void emu_lsl_reg(dsp_core_t *dsp)
{
    uint32_t D = dsp->cur_inst & 1;
    uint32_t ii = dsp->registers[ext_reg_map[(dsp->cur_inst >> 1) & 7]] & BITMASK(5);
    void (*func)(dsp_core_t *dsp) = D ? emu_lsl_b : emu_lsl_a;
    while (ii--)
        func(dsp);
}

static void emu_lsr_reg(dsp_core_t *dsp)
{
    uint32_t D = dsp->cur_inst & 1;
    uint32_t ii = dsp->registers[ext_reg_map[(dsp->cur_inst >> 1) & 7]] & BITMASK(5);
    void (*func)(dsp_core_t *dsp) = D ? emu_lsr_b : emu_lsr_a;
    while (ii--)
        func(dsp);
}

/* eor / or with an immediate, on D1 */
static void ext_logic_d1(dsp_core_t *dsp, uint32_t x, int is_or)
{
    int dreg = ((dsp->cur_inst >> 3) & 1) ? DSP_REG_B1 : DSP_REG_A1;

    if (is_or)
        dsp->registers[dreg] |= x;
    else
        dsp->registers[dreg] ^= x;
    dsp->registers[dreg] &= BITMASK(24);
    dsp->registers[DSP_REG_SR] &= BITMASK(16) - ((1 << DSP_SR_N) | (1 << DSP_SR_Z) | (1 << DSP_SR_V));
    dsp->registers[DSP_REG_SR] |= ((dsp->registers[dreg] >> 23) & 1) << DSP_SR_N;
    dsp->registers[DSP_REG_SR] |= (dsp->registers[dreg] == 0) << DSP_SR_Z;
}

static void emu_eor_imm(dsp_core_t *dsp)
{
    ext_logic_d1(dsp, (dsp->cur_inst >> 8) & BITMASK(6), 0);
}

static void emu_eor_long(dsp_core_t *dsp)
{
    uint32_t xxxx = read_memory_p(dsp, dsp->pc + 1);
    dsp->cur_inst_len++;
    ext_logic_d1(dsp, xxxx, 0);
}

static void emu_or_imm(dsp_core_t *dsp)
{
    ext_logic_d1(dsp, (dsp->cur_inst >> 8) & BITMASK(6), 1);
}

/* Branches xemu leaves undefined: bscc (long, short, Rn) and the
 * PC + Rn forms of bcc, bra and bsr. Modelled on emu_bcc_long and
 * emu_bsr_long (bscc at EP P:0x0305 wedged the EP). */
static void ext_branch_sub(dsp_core_t *dsp, uint32_t disp)
{
    if (dsp->interrupt_state != DSP_INTERRUPT_LONG) {
        dsp_stack_push(dsp, dsp->pc + dsp->cur_inst_len,
                       dsp->registers[DSP_REG_SR], 0);
    } else {
        dsp->interrupt_state = DSP_INTERRUPT_DISABLED;
    }
    dsp->pc += disp;
    dsp->pc &= BITMASK(24);
    dsp->cur_inst_len = 0;
}

static void emu_bscc_long(dsp_core_t *dsp)
{
    uint32_t xxxx = read_memory_p(dsp, dsp->pc + 1);
    dsp->cur_inst_len++;
    if (emu_calc_cc(dsp, dsp->cur_inst & BITMASK(4))) {
        ext_branch_sub(dsp, xxxx);
        dsp->instr_cycle += 4;
    }
}

static void emu_bscc_imm(dsp_core_t *dsp)
{
    uint32_t xxx = (dsp->cur_inst & BITMASK(5))
                 + ((dsp->cur_inst & (BITMASK(4) << 6)) >> 1);
    if (emu_calc_cc(dsp, (dsp->cur_inst >> 12) & BITMASK(4))) {
        ext_branch_sub(dsp, dsp_signextend(9, xxx));
        dsp->instr_cycle += 2;
    }
}

static uint32_t ext_rn(dsp_core_t *dsp)
{
    return dsp->registers[DSP_REG_R0 + ((dsp->cur_inst >> 8) & BITMASK(3))];
}

static void emu_bscc_rn(dsp_core_t *dsp)
{
    if (emu_calc_cc(dsp, dsp->cur_inst & BITMASK(4))) {
        ext_branch_sub(dsp, ext_rn(dsp));
        dsp->instr_cycle += 2;
    }
}

static void emu_bsr_rn(dsp_core_t *dsp)
{
    ext_branch_sub(dsp, ext_rn(dsp));
    dsp->instr_cycle += 2;
}

static void emu_bcc_rn(dsp_core_t *dsp)
{
    if (emu_calc_cc(dsp, dsp->cur_inst & BITMASK(4))) {
        dsp->pc += ext_rn(dsp);
        dsp->pc &= BITMASK(24);
        dsp->cur_inst_len = 0;
    }
}

static void emu_bra_rn(dsp_core_t *dsp)
{
    dsp->pc += ext_rn(dsp);
    dsp->pc &= BITMASK(24);
    dsp->cur_inst_len = 0;
    dsp->instr_cycle += 2;
}
