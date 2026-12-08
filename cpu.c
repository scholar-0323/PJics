#include "cpu_common.h"

static int is_reg(int reg)
{
    return reg >= RAX && reg < RNONE;
}

/* 顺序执行：一条指令依次经过六个阶段，暂存值统一放在 CPU 结构中。 */
void fetch(CPU *cpu)
{
    uint64_t byte0 = read_mem(cpu, cpu->pc, 1);
    if (cpu->stat != AOK) return;
    cpu->icode = (int)(byte0 >> 4);
    cpu->ifun = (int)(byte0 & 15);
    cpu->rA = cpu->rB = RNONE;
    cpu->valC = 0;
    cpu->valP = cpu->pc + 1;

    switch (cpu->icode) {
    case I_HALT:
        cpu->stat = cpu->ifun == 0 ? HLT : INS;
        return;
    case I_NOP:
        if (cpu->ifun != 0) cpu->stat = INS;
        return;
    case I_CALL:
        if (cpu->ifun != 0) {
            cpu->stat = INS;
        } else {
            cpu->valC = read_mem(cpu, cpu->pc + 1, 8);
            cpu->valP = cpu->pc + 9;
        }
        return;
    case I_RET:
        if (cpu->ifun != 0) cpu->stat = INS;
        return;
    case I_JMP:
        if (cpu->ifun < 0 || cpu->ifun > 6) {
            cpu->stat = INS;
        } else {
            cpu->valC = read_mem(cpu, cpu->pc + 1, 8);
            cpu->valP = cpu->pc + 9;
        }
        return;
    case I_RRMOVQ:
    case I_IRMOVQ:
    case I_RMMOVQ:
    case I_MRMOVQ:
    case I_PUSHQ:
    case I_POPQ:
    case I_ALU:
        break;
    default:
        cpu->stat = INS;
        return;
    }

    uint64_t byte1 = read_mem(cpu, cpu->pc + 1, 1);
    if (cpu->stat != AOK) return;
    cpu->rA = (int)(byte1 >> 4);
    cpu->rB = (int)(byte1 & 15);

    switch (cpu->icode) {
    case I_RRMOVQ:
        if (cpu->ifun < 0 || cpu->ifun > 6 ||
            !is_reg(cpu->rA) || !is_reg(cpu->rB))
            cpu->stat = INS;
        cpu->valP = cpu->pc + 2;
        break;
    case I_IRMOVQ:
        if (cpu->ifun != 0 || cpu->rA != RNONE || !is_reg(cpu->rB)) {
            cpu->stat = INS;
            break;
        }
        cpu->valC = read_mem(cpu, cpu->pc + 2, 8);
        cpu->valP = cpu->pc + 10;
        break;
    case I_RMMOVQ:
    case I_MRMOVQ:
        if (cpu->ifun != 0 || !is_reg(cpu->rA) || !is_reg(cpu->rB))
            cpu->stat = INS;
        cpu->valC = read_mem(cpu, cpu->pc + 2, 8);
        cpu->valP = cpu->pc + 10;
        break;
    case I_ALU:
        if (cpu->ifun < 0 || cpu->ifun > 3 ||
            !is_reg(cpu->rA) || !is_reg(cpu->rB))
            cpu->stat = INS;
        cpu->valP = cpu->pc + 2;
        break;
    case I_PUSHQ:
    case I_POPQ:
        if (cpu->ifun != 0 || !is_reg(cpu->rA) || cpu->rB != RNONE)
            cpu->stat = INS;
        cpu->valP = cpu->pc + 2;
        break;
    default:
        break;
    }
}

void decode(CPU *cpu)
{
    cpu->valA = 0;
    cpu->valB = 0;

    switch (cpu->icode) {
    case I_RRMOVQ:
    case I_RMMOVQ:
    case I_ALU:
        cpu->valA = cpu->reg[cpu->rA];
        cpu->valB = cpu->reg[cpu->rB];
        break;
    case I_MRMOVQ:
        cpu->valB = cpu->reg[cpu->rB];
        break;
    case I_PUSHQ:
        cpu->valA = cpu->reg[cpu->rA];
        cpu->valB = cpu->reg[RSP];
        break;
    case I_POPQ:
    case I_CALL:
    case I_RET:
        cpu->valB = cpu->reg[RSP];
        break;
    default:
        break;
    }
}

void execute(CPU *cpu)
{
    cpu->valE = 0;
    cpu->cnd = 0;

    switch (cpu->icode) {
    case I_RRMOVQ:
        cpu->valE = cpu->valA;
        cpu->cnd = check_cond(cpu, cpu->ifun);
        break;
    case I_IRMOVQ:
        cpu->valE = cpu->valC;
        break;
    case I_RMMOVQ:
    case I_MRMOVQ:
        cpu->valE = cpu->valB + cpu->valC;
        break;
    case I_ALU: {
        uint64_t result;

        switch (cpu->ifun) {
        case 0:
            result = cpu->valB + cpu->valA;
            cpu->of = (((cpu->valB ^ result) & (cpu->valA ^ result)) >> 63) & 1;
            break;
        case 1:
            result = cpu->valB - cpu->valA;
            cpu->of = (((cpu->valB ^ cpu->valA) &
                        (cpu->valB ^ result)) >> 63) & 1;
            break;
        case 2:
            result = cpu->valB & cpu->valA;
            cpu->of = 0;
            break;
        default:
            result = cpu->valB ^ cpu->valA;
            cpu->of = 0;
            break;
        }

        cpu->valE = result;
        cpu->zf = result == 0;
        cpu->sf = (int)(result >> 63);
        break;
    }
    case I_JMP:
        cpu->cnd = check_cond(cpu, cpu->ifun);
        break;
    case I_CALL:
    case I_PUSHQ:
        cpu->valE = cpu->valB - 8;
        break;
    case I_RET:
    case I_POPQ:
        cpu->valE = cpu->valB + 8;
        break;
    default:
        break;
    }
}

void memory_stage(CPU *cpu)
{
    /* 只有访存类指令会在这里读写内存。 */
    cpu->valM = 0;

    switch (cpu->icode) {
    case I_RMMOVQ:
        write_mem(cpu, cpu->valE, 8, cpu->valA);
        break;
    case I_PUSHQ:
        write_mem(cpu, cpu->valE, 8, cpu->valA);
        break;
    case I_CALL:
        write_mem(cpu, cpu->valE, 8, cpu->valP);
        break;
    case I_MRMOVQ:
        cpu->valM = read_mem(cpu, cpu->valE, 8);
        break;
    case I_POPQ:
    case I_RET:
        cpu->valM = read_mem(cpu, cpu->valB, 8);
        break;
    default:
        break;
    }
}

void write_back(CPU *cpu)
{
    int dstE = RNONE;
    int dstM = RNONE;

    switch (cpu->icode) {
    case I_RRMOVQ:
        if (cpu->cnd) dstE = cpu->rB;
        break;
    case I_IRMOVQ:
    case I_ALU:
        dstE = cpu->rB;
        break;
    case I_MRMOVQ:
        dstM = cpu->rA;
        break;
    case I_PUSHQ:
    case I_CALL:
    case I_RET:
        dstE = RSP;
        break;
    case I_POPQ:
        dstE = RSP;
        dstM = cpu->rA;
        break;
    default:
        break;
    }

    /* popq %rsp 时，后写的 valM 必须覆盖 rsp+8。 */
    if (dstE != RNONE) cpu->reg[dstE] = cpu->valE;
    if (dstM != RNONE) cpu->reg[dstM] = cpu->valM;
}

void update_pc(CPU *cpu)
{
    if (cpu->icode == I_CALL) {
        cpu->pc = cpu->valC;
    } else if (cpu->icode == I_RET) {
        cpu->pc = cpu->valM;
    } else if (cpu->icode == I_JMP && cpu->cnd) {
        cpu->pc = cpu->valC;
    } else {
        cpu->pc = cpu->valP;
    }
}
