#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>

//模拟结束标志
uint8_t emuend =0;


// ===================== 原有定义（保留） =====================
#define BNER0  0x01
#define OUT    0x02
#define BNE    0x03  // 原BNZ，统一为BNE
#define ADDI   0x04
#define SW     0x05
#define LW     0x06
#define ADD    0x07  // 操作码低7位
#define SBREAK 0x08

// RISC-V 32个通用寄存器定义
#define X0  0   // zero - 硬件0
#define X1  1   // ra - 返回地址
#define X2  2   // sp - 栈指针
#define X3  3   // gp - 全局指针
#define X4  4   // tp - 线程指针
#define X5  5   // t0 - 临时寄存器
#define X6  6   // t1
#define X7  7   // t2
#define X8  8   // s0/fp - 保存寄存器/帧指针
#define X9  9   // s1
#define X10 10  // a0 - 函数参数/返回值
#define X11 11  // a1 - 函数参数/返回值
#define X12 12  // a2 - 函数参数
#define X13 13  // a3
#define X14 14  // a4
#define X15 15  // a5
#define X16 16  // a6
#define X17 17  // a7
#define X18 18  // s2 - 保存寄存器
#define X19 19  // s3
#define X20 20  // s4
#define X21 21  // s5
#define X22 22  // s6
#define X23 23  // s7
#define X24 24  // s8
#define X25 25  // s9
#define X26 26  // s10
#define X27 27  // s11
#define X28 28  // t3 - 临时寄存器
#define X29 29  // t4
#define X30 30  // t5
#define X31 31  // t6

// ABI名称别名（向后兼容）
#define ZERO X0
#define RA   X1
#define SP   X2
#define GP   X3
#define TP   X4
#define T0   X5
#define T1   X6
#define T2   X7
#define S0   X8
#define FP   X8
#define S1   X9
#define A0   X10
#define A1   X11
#define A2   X12
#define A3   X13
#define A4   X14
#define A5   X15
#define A6   X16
#define A7   X17
#define S2   X18
#define S3   X19
#define S4   X20
#define S5   X21
#define S6   X22
#define S7   X23
#define S8   X24
#define S9   X25
#define S10  X26
#define S11  X27
#define T3   X28
#define T4   X29
#define T5   X30
#define T6   X31

// 寄存器/内存访问宏（保留）
#define REG(reg, rd) *(reg + (uintptr_t)rd)
#define MEM(mem, offset) *(mem + (uintptr_t)offset)
#define PC_ADD(pc) *pc += 1;

// ===================== 新增：简易宏编程器（核心） =====================
// 说明：宏的位段拼接严格匹配Itrans/Rtrans/Strans/Btrans/Jtrans的解析逻辑
// 通用位段掩码（确保操作数不越界）
#define MASK_5  0x1F   // 5位寄存器掩码
#define MASK_7  0x7F   // 7位掩码
#define MASK_12 0xFFF  // 12位立即数掩码

// 1. I型指令宏（ADDI/OUT/LW）：rd[11:7] | funct3[14:12] | rs1[19:15] | imm[31:20] | opcode[6:0]
// funct3默认设为0（现有代码未使用funct3区分I型子指令）
#define I_TYPE(op, rd, rs1, imm12) \
    ((uint32_t)( \
        ((imm12 & MASK_12) << 20) |  /* 立即数[31:20] */ \
        ((rs1 & MASK_5) << 15) |     /* rs1[19:15] */ \
        ((0x0 & 0x7) << 12) |        /* funct3[14:12]，固定0 */ \
        ((rd & MASK_5) << 7) |       /* rd[11:7] */ \
        (op & 0x7F)                  /* opcode[6:0] */ \
    ))

// 快捷宏：ADDI指令
#define B_ADDI(rd, rs1, imm) I_TYPE(ADDI, rd, rs1, imm)
// 快捷宏：OUT指令（复用I型，rd/rs1可传任意，实际只用imm）
#define B_OUT(rs1) I_TYPE(OUT, A0, rs1, 0)
// 快捷宏：LW指令（I型，加载指令标准格式）
#define B_LW(rd, rs1, imm) I_TYPE(LW, rd, rs1, imm)
// 快捷宏: SBREAK
#define B_SBREAK() I_TYPE(SBREAK,A0,A0,0);
// 2. R型指令宏（ADD）：func7[31:25] | rs2[24:20] | rs1[19:15] | funct3[14:12] | rd[11:7] | opcode[6:0]
#define R_TYPE(op, rd, rs1, rs2) \
    ((uint32_t)( \
        ((0x0 & MASK_7) << 25) |     /* func7[31:25]，固定0 */ \
        ((rs2 & MASK_5) << 20) |     /* rs2[24:20] */ \
        ((rs1 & MASK_5) << 15) |     /* rs1[19:15] */ \
        ((0x0 & 0x7) << 12) |        /* funct3[14:12]，固定0 */ \
        ((rd & MASK_5) << 7) |       /* rd[11:7] */ \
        (op & 0x7F)                  /* opcode[6:0] */ \
    ))

// 快捷宏：ADD指令
#define B_ADD(rd, rs1, rs2) R_TYPE(ADD, rd, rs1, rs2)

// 3. J型指令宏（BNER0）：imm[31:12] | rd[11:7] | opcode[6:0]
// 简化：现有代码Jtrans的imm解析为21位，这里仅传12位立即数（适配简易模拟器）
#define J_TYPE(op, rd, imm20) \
    ((uint32_t)( \
        ((imm20 & 0xFFFFF) << 12) |  /* imm[31:12]，20位立即数 */ \
        ((rd & MASK_5) << 7) |       /* rd[11:7] */ \
        (op & 0x7F)                  /* opcode[6:0] */ \
    ))

// 快捷宏：BNER0指令（判断寄存器非0则跳转）
#define B_BNER0(rd, imm) J_TYPE(BNER0, rd, imm)

// 4. B型指令宏（BNE）：imm[31:12] | rs2[24:20] | rs1[19:15] | funct3[14:12] | imm[11:7] | opcode[6:0]
// 注意：B型立即数bit[0]隐式为0（半字对齐），传入的imm13已包含LSB=0。
// 若要跳转到PC=N，传入 imm = N*2（字节偏移）或直接传入目标PC值（由bne_op解释）
#define B_TYPE(op, rs1, rs2, imm13) \
    ((uint32_t)( \
        (((imm13 >> 12) & 0x1) << 31) |     /* imm[12] */ \
        (((imm13 >> 5) & 0x3F) << 25) |     /* imm[10:5] */ \
        ((rs2 & 0x1F) << 20) |              /* rs2[24:20] */ \
        ((rs1 & 0x1F) << 15) |              /* rs1[19:15] */ \
        ((0x0 & 0x7) << 12) |               /* funct3[14:12] */ \
        (((imm13 >> 1) & 0xF) << 8) |       /* imm[4:1]在[11:8] */ \
        (((imm13 >> 11) & 0x1) << 7) |      /* imm[11]在[7] */ \
        (op & 0x7F)                         /* opcode[6:0] */ \
    ))

// 快捷宏：BNE指令（寄存器不等则跳转）
// 传入目标PC地址，宏会自动转换为字节偏移（*2）以匹配B型编码
#define B_BNE(rs1, rs2, imm) B_TYPE(BNE, rs1, rs2, (imm) << 1)

// 5. S型指令宏（SW）：imm[31:25] | rs2[24:20] | rs1[19:15] | funct3[14:12] | imm[11:7] | opcode[6:0]
#define S_TYPE(op, rs2, rs1, imm12) \
    ((uint32_t)( \
        (((imm12 >> 5) & MASK_7) << 25) |  /* imm[11:5][31:25] */ \
        ((rs2 & MASK_5) << 20) |           /* rs2[24:20] */ \
        ((rs1 & MASK_5) << 15) |           /* rs1[19:15] */ \
        ((0x0 & 0x7) << 12) |              /* funct3[14:12]，固定0 */ \
        ((imm12 & MASK_5) << 7) |          /* imm[4:0][11:7] */ \
        (op & 0x7F)                        /* opcode[6:0] */ \
    ))

// 快捷宏：SW指令（存储寄存器到内存）
#define B_SW(rs2, rs1, imm) S_TYPE(SW, rs2, rs1, imm)

// ===================== 原有解析函数（修复Bug） =====================
void Rtrans(uint32_t code, uint8_t* rd, uint8_t* funct3, uint8_t* rs1, uint8_t* rs2, uint8_t* func7) {
    *rd = (code >> 7) & 0x1F;       // 修复：增加右移
    *funct3 = (code >> 12) & 0x7;
    *rs1 = (code >> 15) & 0x1F;
    *rs2 = (code >> 20) & 0x1F;
    *func7 = (code >> 25) & 0x7F;
}

void Itrans(uint32_t code, uint8_t* rd, uint8_t* funct3, uint8_t* rs1, int32_t* imm) {
    *rd = (code >> 7) & 0x1F;
    *funct3 = (code >> 12) & 0x7;
    *rs1 = (code >> 15) & 0x1F;

    uint16_t imm2 = (code >> 20) & 0xfff;
    if (imm2 & 0x800) {
        imm2 |= 0xfffff000;
        *imm = imm2;
    } else {
        *imm = imm2;
    }
}

void Utrans(uint32_t code, uint8_t* rd, int32_t* imm) {
    *rd = (code >> 7) & 0x1F;
    *imm = (code & 0xFFFFF000);
}

void Strans(uint32_t code, uint8_t* funct3, uint8_t* rs1, uint8_t* rs2, int32_t* imm) {
    uint32_t imm_low = (code >> 7) & 0x1F;
    uint32_t imm_high = (code >> 25) & 0x7F;
    int32_t imm12 = (imm_high << 5) | imm_low;
    if (imm12 & 0x800) {
        *imm = imm12 | 0xFFFFF000;
    } else {
        *imm = imm12;
    }
    *funct3 = (code >> 12) & 0x7;
    *rs1 = (code >> 15) & 0x1F;
    *rs2 = (code >> 20) & 0x1F;
}

void Btrans(uint32_t code, uint8_t* funct3, uint8_t* rs1, uint8_t* rs2, int32_t* imm) {
    *funct3 = (code >> 12) & 0x7;
    *rs1 = (code >> 15) & 0x1F;
    *rs2 = (code >> 20) & 0x1F;

    uint32_t imm12 = (code >> 31) & 0x1;
    uint32_t imm10_5 = (code >> 25) & 0x3F;
    uint32_t imm4_1 = (code >> 8) & 0xF;
    uint32_t imm11 = (code >> 7) & 0x1;
    int32_t imm13 = (imm12 << 12) | (imm11 << 11) | (imm10_5 << 5) | (imm4_1 << 1);

    if (imm13 & 0x1000) {
        *imm = imm13 | 0xFFFFE000;
    } else {
        *imm = imm13;
    }
}

void Jtrans(uint32_t code, uint8_t* rd, int32_t* imm) {
    *rd = (code >> 7) & 0x1F;

    uint32_t imm20 = (code >> 31) & 0x1;
    uint32_t imm10_1 = (code >> 21) & 0x3FF;
    uint32_t imm11 = (code >> 20) & 0x1;
    uint32_t imm19_12 = (code >> 12) & 0xFF;
    int32_t imm21 = (imm20 << 20) | (imm19_12 << 12) | (imm11 << 11) | (imm10_1 << 1);

    if (imm21 & 0x100000) {
        *imm = imm21 | 0xFFE00000;
    } else {
        *imm = imm21;
    }
}

// ===================== 原有执行函数（修复Bug） =====================
void add_op(uint8_t rd, uint8_t rs1, uint8_t rs2, uint8_t* pc, uint32_t* regs, uint32_t* mem) {
    REG(regs, rd) = REG(regs, rs1) + REG(regs, rs2);
    PC_ADD(pc);
}

void addi_op(uint8_t rd, uint8_t rs1, int32_t imm, uint8_t* pc, uint32_t* regs, uint32_t* mem) {
    REG(regs, rd) = REG(regs, rs1) + imm;  // 修复：imm解引用
    PC_ADD(pc);
}

void bne_op(uint8_t rs1, uint8_t rs2, int32_t imm, uint8_t* pc, uint32_t* regs, uint32_t* mem) {
    if (REG(regs, rs1) != REG(regs, rs2)) {
        // Btrans输出的是字节偏移（LSB=0），需要转换为字地址
        *pc = (imm >> 1);
    } else {
        PC_ADD(pc);
    }
}

void bner0_op(uint8_t rd, int32_t imm, uint8_t* pc, uint32_t* regs, uint32_t* mem) {
    if (0 != REG(regs, rd)) {
        *pc = imm;
    } else {
        PC_ADD(pc);
    }
}

void sw_op(uint8_t rs2, uint8_t rs1, int32_t imm, uint8_t* pc, uint32_t* regs, uint32_t* mem) {
    uint32_t reg1 = REG(regs, rs1);
    uint32_t mm = reg1 + imm;  // 修复：imm解引用
    MEM(mem, mm) = REG(regs, rs2);
    PC_ADD(pc);
}

void lw_op(uint8_t rd, uint8_t rs1, int32_t imm, uint8_t* pc, uint32_t* regs, uint32_t* mem) {
    uint32_t reg1 = REG(regs, rs1);
    uint32_t mm = reg1 + imm;  // 修复：imm解引用
    REG(regs, rd) = MEM(mem, mm);
    PC_ADD(pc);
}

void out_op(int32_t rs1, uint8_t* pc, uint32_t* regs, uint32_t* mem) {
    printf("OUT: %d\n", REG(regs, rs1));  // 修复：打印寄存器的值
    PC_ADD(pc);
}


#include <sbreak.h>
//a0判断
void sbreak_op(uint8_t* pc ,uint32_t* regs){
    uint32_t reg_value = REG(regs,A0);
    switch (reg_value)
    {
    case QUIT:
        //退出程序
        emuend=1;
        break;
    case GETINPUT:
        //Get user's interger input from stdin
        uint32_t tmp=0;
        scanf("%d",&tmp);
        REG(regs,A0) = tmp;
        break;
    default:
        break;
    }

    PC_ADD(pc);
}

// ===================== 原有辅助函数（保留） =====================
// RISC-V 32个寄存器的ABI名称
const char* reg_names[32] = {
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0", "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6", "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6"
};

const char* get_opname(uint8_t opcode, uint8_t funct3, uint8_t func7) {
    switch (opcode) {
        case ADD: return "ADD";
        case BNER0: return "BNER0";
        case OUT: return "OUT";
        case BNE: return "BNE";
        case ADDI: return "ADDI";
        case SW: return "SW";
        case LW: return "LW";
        case SBREAK: return "SBREAK";
        default: return "UNKNOWN";
    }
}

void sisa_output(uint32_t code, uint8_t opcode, uint8_t rd, uint8_t funct3, uint8_t rs1, uint8_t rs2, uint8_t func7, int32_t imm, uint8_t original_pc, uint8_t* pc, uint32_t* regs, uint32_t* mem) {
    printf("\n=== SISA 执行状态 ===\n");
    printf("PC: 0x%02X | 指令: 0x%08X\n", original_pc, code);
    printf("解码: opcode=0x%02X", opcode);
    if (funct3) printf(" funct3=0x%X", funct3);
    if (func7) printf(" func7=0x%02X", func7);
    // B型指令的imm是字节偏移，显示时转换为PC地址
    if (opcode == BNE) {
        printf(" imm=0x%X(%d) [PC地址]", imm >> 1, imm >> 1);
    } else {
        printf(" imm=0x%X(%d)", imm, imm);
    }
    printf("\n");

    printf("汇编: ");
    const char* opname = get_opname(opcode, funct3, func7);
    switch (opcode) {
        case OUT: printf("%s %s", opname, reg_names[rs1]); break;
        case ADD: printf("%s %s, %s, %s", opname, reg_names[rd], reg_names[rs1], reg_names[rs2]); break;
        case ADDI: printf("%s %s, %s, %d", opname, reg_names[rd], reg_names[rs1], imm); break;
        case BNER0: printf("%s %s, 0x%X", opname, reg_names[rd], imm); break;
        case BNE: printf("%s %s, %s, 0x%X", opname, reg_names[rs1], reg_names[rs2], (imm >> 1)); break;  // imm>>1显示真实PC地址
        case SW: printf("%s %s, %d(%s)", opname, reg_names[rs2], imm, reg_names[rs1]); break;
        case LW: printf("%s %s, %d(%s)", opname, reg_names[rd], imm, reg_names[rs1]); break;
        default: printf("%s", opname); break;
    }
    printf("\n");

    printf("寄存器状态 (非零寄存器):\n");
    int count = 0;
    for (int i = 0; i < 32; i++) {
        if (regs[i] != 0 || i == 0) {  // 显示非零寄存器或x0
            printf("  %4s(x%-2d): 0x%08X", reg_names[i], i, regs[i]);
            count++;
            if (count % 3 == 0) printf("\n");
            else printf(" | ");
        }
    }
    if (count % 3 != 0) printf("\n");

    printf("内存状态 (前8字):\n");
    for (int i = 0; i < 8; i++) {
        if (i % 4 == 0) printf("  [0x%02X-0x%02X]: ", i, i+3);
        printf("0x%08X", mem[i]);
        if (i % 4 == 3) printf("\n");
        else printf(" ");
    }

    if (*pc < 16) {
        printf("下条指令: PC=0x%02X -> 0x%08X\n", *pc, mem[*pc]);
    }
    printf("=== 执行结束 ===\n\n");
}

// ===================== 原有指令分发函数（修复Bug） =====================
void instruct_trans(uint32_t code, uint8_t opcode, uint8_t* rd, uint8_t* funct3, uint8_t* rs1, uint8_t* rs2, uint8_t* func7, int32_t* imm, uint8_t* pc, uint32_t* regs, uint32_t* mem) {
    switch (opcode) {
        case ADD:
            Rtrans(code, rd, funct3, rs1, rs2, func7);
            add_op(*rd, *rs1, *rs2, pc, regs, mem);
            break;
        case ADDI:
            Itrans(code, rd, funct3, rs1, imm);
            addi_op(*rd, *rs1, *imm, pc, regs, mem);
            break;
        case BNER0:
            Jtrans(code, rd, imm);
            bner0_op(*rd, *imm, pc, regs, mem);
            break;
        case BNE:
            Btrans(code, funct3, rs1, rs2, imm);
            bne_op(*rs1, *rs2, *imm, pc, regs, mem);
            break;
        case OUT:
            Itrans(code, rd, funct3, rs1, imm);
            out_op(*rs1, pc, regs, mem);
            break;
        case SW:
            Strans(code, funct3, rs1, rs2, imm);
            sw_op(*rs2, *rs1, *imm, pc, regs, mem);
            break;
        case LW:
            Itrans(code, rd, funct3, rs1, imm);
            lw_op(*rd, *rs1, *imm, pc, regs, mem);
            break;
        case SBREAK:
            sbreak_op(pc,regs);
            break;
        default:
            PC_ADD(pc);
            break;
    }
}

void trans(uint8_t* pc, uint32_t* registe, uint32_t* memory) {  // 修复：PC改为uint8_t

    uint8_t original_pc = *pc;  // 保存原始PC用于显示
    uint32_t code = MEM(memory, *pc);
    uint8_t opcode = code & 0x7F;  // 修复：提取低7位opcode
    uint8_t rd = 0, funct3 = 0, rs1 = 0, rs2 = 0, func7 = 0;
    int32_t imm = 0;

    instruct_trans(code, opcode, &rd, &funct3, &rs1, &rs2, &func7, &imm, pc, registe, memory);
    sisa_output(code, opcode, rd, funct3, rs1, rs2, func7, imm, original_pc, pc, registe, memory);
}

// ===================== 主函数（用宏编写示例程序） =====================
int main(int argc,char *argv[]) {
    uint8_t PC = 0;          // 程序计数器
    uint32_t* R = (uint32_t*)malloc(sizeof(uint32_t)*(32));     // 32个通用寄存器初始化为0
    uint32_t* M = (uint32_t*)malloc(sizeof(uint32_t)*(1<<10));    // 2^10条指令内存
    if (!M || !R)
    {
        printf("宿主机内存不足!\n");
        return -1;
    }else
    {
        for (size_t i = 0; i < (1<<10); i++)
        {
            M[i]=0;
        }
        for (size_t i = 0; i < 32; i++)
        {
            R[i]=0;
        }
        
    }
    
    //参数解析
    if (argc>=2)
    {
        for (size_t i = 0; i < argc-1; i++)
        {
            R[A0+i]=(uint32_t)atoi(argv[i+1]);
        }    
    }

    // 数列求和和识别退出
    M[0] = B_ADDI(A1,A1,666);
    M[1] = B_ADDI(A2, A2, 1);
    M[2] = B_BNE(A2,A1,1);
    M[3] = B_OUT(A1);
    M[4] = B_ADDI(A0,A0,GETINPUT);
    M[5] = B_SBREAK();
    M[6] = B_SBREAK();



     
    // 运行模拟器
    while (!emuend)
    {
       trans(&PC,R,M);
    }



    
    printf("模拟结束!\n");
    free(M);
    free(R);

    return 0;
}