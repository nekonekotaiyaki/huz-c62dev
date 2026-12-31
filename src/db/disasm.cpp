//--------------------------------------------------------------------------------------------------
// File		: disasm.cpp
// Desc		: V810 の命令を読む。逆アセンブルの文字列と、次に実行する番地
//--------------------------------------------------------------------------------------------------
#include "disasm.h"
#include <stdio.h>

// 命令の番号（上位6ビット）
#define	OP_JMP				(0x06)
#define	OP_SETF				(0x12)
#define	OP_TRAP				(0x18)
#define	OP_RETI				(0x19)
#define	OP_HALT				(0x1A)
#define	OP_LDSR				(0x1C)
#define	OP_STSR				(0x1D)
#define	OP_BITSTRING		(0x1F)
#define	OP_BRANCH_FIRST		(0x20)		// 条件分岐。下の3ビットは、条件の一部
#define	OP_BRANCH_LAST		(0x27)
#define	OP_LONG_FIRST		(0x28)		// ここから後ろは、4バイトの命令
#define	OP_JR				(0x2A)
#define	OP_JAL				(0x2B)
#define	OP_FLOAT			(0x3E)

#define	COND_NOP			(13)
#define	CODE_RTS			(0x181F)	// jmp link

// PSW のフラグ
#define	PSW_Z				(0x01)
#define	PSW_S				(0x02)
#define	PSW_OV				(0x04)
#define	PSW_CY				(0x08)
#define	PSW_NP				(0x8000)

namespace c62dev {
namespace db {

// オペランドの形
enum InstForm {
	FORM_NONE = 0,		// 命令ではない
	FORM_REG_REG,		// reg1,reg2
	FORM_IMM5S,			// #imm5,reg2（符号付き）
	FORM_IMM5,			// #imm5,reg2
	FORM_IMM16,			// #imm16,reg1,reg2
	FORM_IMM16S,		// #imm16,reg1,reg2（符号付き）
	FORM_JUMP,			// 番地（disp26）
	FORM_LOAD,			// disp16(reg1),reg2
	FORM_STORE,			// reg2,disp16(reg1)
	FORM_SPECIAL		// 1つずつ作る
};

static const struct {
	const char	*name;
	InstForm	form;
} Insts[64] = {
	{ "mov",	FORM_REG_REG },		// 00
	{ "add",	FORM_REG_REG },
	{ "sub",	FORM_REG_REG },
	{ "cmp",	FORM_REG_REG },
	{ "shl",	FORM_REG_REG },
	{ "shr",	FORM_REG_REG },
	{ "jmp",	FORM_SPECIAL },
	{ "sar",	FORM_REG_REG },
	{ "mul",	FORM_REG_REG },		// 08
	{ "div",	FORM_REG_REG },
	{ "mulu",	FORM_REG_REG },
	{ "divu",	FORM_REG_REG },
	{ "or",		FORM_REG_REG },
	{ "and",	FORM_REG_REG },
	{ "xor",	FORM_REG_REG },
	{ "not",	FORM_REG_REG },
	{ "mov",	FORM_IMM5S },		// 10
	{ "add",	FORM_IMM5S },
	{ "setf",	FORM_SPECIAL },
	{ "cmp",	FORM_IMM5S },
	{ "shl",	FORM_IMM5 },
	{ "shr",	FORM_IMM5 },
	{ "",		FORM_NONE },
	{ "sar",	FORM_IMM5 },
	{ "trap",	FORM_SPECIAL },		// 18
	{ "reti",	FORM_SPECIAL },
	{ "halt",	FORM_SPECIAL },
	{ "",		FORM_NONE },
	{ "ldsr",	FORM_SPECIAL },
	{ "stsr",	FORM_SPECIAL },
	{ "",		FORM_NONE },
	{ "",		FORM_SPECIAL },		// ビットストリング
	{ "",		FORM_SPECIAL },		// 20 条件分岐
	{ "",		FORM_SPECIAL },
	{ "",		FORM_SPECIAL },
	{ "",		FORM_SPECIAL },
	{ "",		FORM_SPECIAL },
	{ "",		FORM_SPECIAL },
	{ "",		FORM_SPECIAL },
	{ "",		FORM_SPECIAL },
	{ "movea",	FORM_IMM16 },		// 28
	{ "addi",	FORM_IMM16S },
	{ "jr",		FORM_JUMP },
	{ "jal",	FORM_JUMP },
	{ "ori",	FORM_IMM16 },
	{ "andi",	FORM_IMM16 },
	{ "xori",	FORM_IMM16 },
	{ "movhi",	FORM_IMM16 },
	{ "ld.b",	FORM_LOAD },		// 30
	{ "ld.h",	FORM_LOAD },
	{ "",		FORM_NONE },
	{ "ld.w",	FORM_LOAD },
	{ "st.b",	FORM_STORE },
	{ "st.h",	FORM_STORE },
	{ "",		FORM_NONE },
	{ "st.w",	FORM_STORE },
	{ "in.b",	FORM_LOAD },		// 38
	{ "in.h",	FORM_LOAD },
	{ "caxi",	FORM_LOAD },
	{ "in.w",	FORM_LOAD },
	{ "out.b",	FORM_STORE },
	{ "out.h",	FORM_STORE },
	{ "",		FORM_SPECIAL },		// 浮動小数点
	{ "out.w",	FORM_STORE },
};

// 条件。番号の順。b と setf の後ろに付ける
static const char *const Conditions[16] = {
	"vs", "lo", "eq", "ls", "mi", "ra", "lt", "le", "vc", "hs", "ne", "hi", "pl", "", "ge", "gt",
};

static const char *const Registers[TARGET_REG_COUNT] = {
	"zero", "at", "hsp", "sp", "gp", "tp", "ra0", "ra1", "ra2", "ra3",
	"rg0", "rg1", "rg2", "rg3", "rg4", "rg5", "rg6", "rg7", "rg8", "rg9",
	"rs0", "rs1", "rs2", "rs3", "rs4", "rs5", "rs6", "rs7", "rs8", "rs9", "ut", "link",
};

static const char *const BitStrings[16] = {
	"sch0bsu", "sch0bsd", "sch1bsu", "sch1bsd", nullptr, nullptr, nullptr, nullptr,
	"orbsu", "andbsu", "xorbsu", "movbsu", "ornbsu", "andnbsu", "xornbsu", "notbsu",
};

static const char *const Floats[12] = {
	"cmpf.s", nullptr, "cvt.ws", "cvt.sw", "addf.s", "subf.s", "mulf.s", "divf.s", nullptr, nullptr, nullptr, "trnc.sw",
};

static const struct {
	const char	*name;
	u32			no;
} SystemRegisters[] = {
	{ "eipc", 0 }, { "eipsw", 1 }, { "fepc", 2 }, { "fepsw", 3 }, { "ecr", 4 }, { "psw", 5 }, { "pir", 6 }, { "tkcw", 7 },
	{ "chcw", 24 }, { "adtre", 25 },
};

//--------------------------------------------------------------------------------------------------
// Opcode
// Desc		: 命令の番号を取り出す
// Param	: 命令
// Return	: 番号（0〜63）
//--------------------------------------------------------------------------------------------------
static u32 Opcode(const INST *inst)
{
	return ((u32)inst->code[0] >> 10);
}
//--------------------------------------------------------------------------------------------------
// IsBranch
// Desc		: 条件分岐の命令か
// Param	: 命令
// Return	: 条件分岐なら true
//--------------------------------------------------------------------------------------------------
static bool IsBranch(const INST *inst)
{
	return ((Opcode(inst) >= OP_BRANCH_FIRST) && (Opcode(inst) <= OP_BRANCH_LAST));
}
//--------------------------------------------------------------------------------------------------
// BranchTarget
// Desc		: 条件分岐の飛び先。ディスプレースメントは、符号付きの9ビット
// Param	: 命令
// Return	: 番地
//--------------------------------------------------------------------------------------------------
static u32 BranchTarget(const INST *inst)
{
	return (inst->address + (((u32)inst->code[0] & 0x1FE) ^ 0x100) - 0x100);
}
//--------------------------------------------------------------------------------------------------
// JumpTarget
// Desc		: jr と jal の飛び先。ディスプレースメントは、符号付きの26ビット
// Param	: 命令
// Return	: 番地
//--------------------------------------------------------------------------------------------------
static u32 JumpTarget(const INST *inst)
{
	u32 disp = (((u32)inst->code[0] & 0x3FF) << 16) | (inst->code[1] & 0xFFFE);
	return (inst->address + (disp ^ 0x2000000) - 0x2000000);
}
//--------------------------------------------------------------------------------------------------
// IsTaken
// Desc		: 条件が成り立つか
// Param	: 条件の番号
//			: PSW
// Return	: 成り立てば true
//--------------------------------------------------------------------------------------------------
static bool IsTaken(u32 cond, u32 psw)
{
	bool z = ((psw & PSW_Z) != 0);
	bool s = ((psw & PSW_S) != 0);
	bool ov = ((psw & PSW_OV) != 0);
	bool cy = ((psw & PSW_CY) != 0);
	bool r = false;
	switch (cond & 7) {
	case 0:	r = ov;					break;
	case 1:	r = cy;					break;
	case 2:	r = z;					break;
	case 3:	r = cy || z;			break;
	case 4:	r = s;					break;
	case 5:	r = true;				break;
	case 6:	r = (s != ov);			break;
	case 7:	r = (s != ov) || z;		break;
	}
	return ((cond < 8) ? r : !r);
}
//--------------------------------------------------------------------------------------------------
// Hex
// Desc		: 即値を、16進の文字列にする
// Param	: 値
// Return	: 文字列（#$1F、#-$8）
//--------------------------------------------------------------------------------------------------
static std::string Hex(s32 value)
{
	char buf[16];
	snprintf(buf, sizeof(buf), (value < 0) ? "#-$%X" : "#$%X", (unsigned int)((value < 0) ? -value : value));
	return (buf);
}
//--------------------------------------------------------------------------------------------------
// Line
// Desc		: 命令の名前とオペランドを、並べる
// Param	: 名前
//			: オペランド
// Return	: 文字列
//--------------------------------------------------------------------------------------------------
static std::string Line(const std::string &name, const std::string &operand)
{
	char buf[16];
	snprintf(buf, sizeof(buf), "%-10s", name.c_str());
	return (buf + operand);
}
//--------------------------------------------------------------------------------------------------
// Address
// Desc		: 飛び先を、文字列にする。シンボルがあれば、名前と番地
// Param	: 番地
//			: シンボル
// Return	: 文字列
//--------------------------------------------------------------------------------------------------
static std::string Address(u32 address, const SymbolTable *symbols)
{
	char buf[32];
	std::string name;
	if (symbols->findName(address, &name)) {
		snprintf(buf, sizeof(buf), " ; $%08X", address);
		if (name.size() < 16) {
			name.resize(16, ' ');
		}
		return (name + buf);
	}
	snprintf(buf, sizeof(buf), "$%08X", address);
	return (buf);
}
//--------------------------------------------------------------------------------------------------
// SystemRegister
// Desc		: システムレジスタの名前
// Param	: 番号
// Return	: 名前。なければ空
//--------------------------------------------------------------------------------------------------
static std::string SystemRegister(u32 no)
{
	for (const auto &r : SystemRegisters) {
		if (r.no == no) {
			return (r.name);
		}
	}
	return ("");
}
//--------------------------------------------------------------------------------------------------
// Special
// Desc		: オペランドの形が、ほかと違う命令を逆アセンブルする
// Param	: 命令
//			: シンボル
// Return	: 文字列。命令でなければ空
//--------------------------------------------------------------------------------------------------
static std::string Special(const INST *inst, const SymbolTable *symbols)
{
	u32 code = inst->code[0];
	u32 low = code & 0x1F;
	std::string reg1 = Registers[low];
	std::string reg2 = Registers[(code >> 5) & 0x1F];
	if (IsBranch(inst)) {
		u32 cond = (code >> 9) & 0xF;
		// nop は、成り立たない条件分岐。飛び先があっても、意味はない
		return ((cond == COND_NOP) ? "nop" : Line(std::string("b") + Conditions[cond], Address(BranchTarget(inst), symbols)));
	}
	char buf[16];
	std::string name;
	switch (Opcode(inst)) {
	case OP_JMP:
		return ((code == CODE_RTS) ? "rts" : Line("jmp", reg1));
	case OP_SETF:
		if ((low == 5) || (low == COND_NOP) || (low > 15)) {
			// いつも成り立つ条件と、成り立たない条件には、huzas の名前がない
			return (Line("setf", Hex((s32)low) + "," + reg2));
		}
		return (Line(std::string("setf") + Conditions[low], reg2));
	case OP_TRAP:
		snprintf(buf, sizeof(buf), "$%X", low);
		return (Line("trap", buf));
	case OP_RETI:
		return ("reti");
	case OP_HALT:
		return ("halt");
	case OP_LDSR:
		name = SystemRegister(low);
		return (name.empty() ? "" : Line("ldsr", reg2 + "," + name));
	case OP_STSR:
		name = SystemRegister(low);
		return (name.empty() ? "" : Line("stsr", name + "," + reg2));
	case OP_BITSTRING:
		return (((low < 16) && (BitStrings[low] != nullptr)) ? BitStrings[low] : "");
	case OP_FLOAT:
		low = inst->code[1] >> 10;
		if ((low < 12) && (Floats[low] != nullptr)) {
			return (Line(Floats[low], reg1 + "," + reg2));
		}
		break;
	default:
		break;
	}
	return ("");
}
//--------------------------------------------------------------------------------------------------
// fetchInst
// Desc		: 命令を取り出す
// Param	: 番地
//			: その番地からのデータ（INST_SIZE_MAX バイト）
// Return	: 命令
//--------------------------------------------------------------------------------------------------
INST fetchInst(u32 address, const u8 *data)
{
	INST inst;
	inst.address = address;
	inst.code[0] = (u16)(data[0] | (data[1] << 8));
	inst.code[1] = (u16)(data[2] | (data[3] << 8));
	inst.size = (Opcode(&inst) >= OP_LONG_FIRST) ? INST_SIZE_MAX : INST_SIZE_MIN;
	return (inst);
}
//--------------------------------------------------------------------------------------------------
// disassemble
// Desc		: 逆アセンブルする
// Param	: 命令
//			: シンボル
// Return	: 文字列
//--------------------------------------------------------------------------------------------------
std::string disassemble(const INST *inst, const SymbolTable *symbols)
{
	u32 code = inst->code[0];
	s32 imm5 = (s32)(code & 0x1F);
	s32 disp = (s16)inst->code[1];
	std::string reg1 = Registers[code & 0x1F];
	std::string reg2 = Registers[(code >> 5) & 0x1F];
	std::string name = Insts[Opcode(inst)].name;
	std::string text;
	switch (Insts[Opcode(inst)].form) {
	case FORM_REG_REG:
		return (Line(name, reg1 + "," + reg2));
	case FORM_IMM5S:
		return (Line(name, Hex((imm5 ^ 0x10) - 0x10) + "," + reg2));
	case FORM_IMM5:
		return (Line(name, Hex(imm5) + "," + reg2));
	case FORM_IMM16:
		return (Line(name, Hex(inst->code[1]) + "," + reg1 + "," + reg2));
	case FORM_IMM16S:
		return (Line(name, Hex(disp) + "," + reg1 + "," + reg2));
	case FORM_JUMP:
		return (Line(name, Address(JumpTarget(inst), symbols)));
	case FORM_LOAD:
		return (Line(name, std::to_string(disp) + "(" + reg1 + ")," + reg2));
	case FORM_STORE:
		return (Line(name, reg2 + "," + std::to_string(disp) + "(" + reg1 + ")"));
	case FORM_SPECIAL:
		text = Special(inst, symbols);
		break;
	default:
		break;
	}
	if (text.empty()) {
		char buf[24];
		snprintf(buf, sizeof(buf), (inst->size == INST_SIZE_MAX) ? "$%04X,$%04X" : "$%04X", code, (unsigned int)inst->code[1]);
		text = Line(".dh", buf);
	}
	return (text);
}
//--------------------------------------------------------------------------------------------------
// isCall
// Desc		: サブルーチンを呼ぶ命令か
// Param	: 命令
// Return	: jal なら true
//--------------------------------------------------------------------------------------------------
bool isCall(const INST *inst)
{
	return (Opcode(inst) == OP_JAL);
}
//--------------------------------------------------------------------------------------------------
// nextAddress
// Desc		: 次に実行する番地を求める。割り込みは考えない
// Param	: 命令
//			: この命令を実行する前のレジスタ
// Return	: 番地
//--------------------------------------------------------------------------------------------------
u32 nextAddress(const INST *inst, const TARGETREGS *regs)
{
	if (IsBranch(inst)) {
		return (IsTaken(((u32)inst->code[0] >> 9) & 0xF, regs->psw) ? BranchTarget(inst) : (inst->address + inst->size));
	}
	switch (Opcode(inst)) {
	case OP_JMP:
		return (regs->r[inst->code[0] & 0x1F] & ~1u);
	case OP_JR:
	case OP_JAL:
		return (JumpTarget(inst));
	case OP_RETI:
		return ((((regs->psw & PSW_NP) != 0) ? regs->fepc : regs->eipc) & ~1u);
	default:
		break;
	}
	return (inst->address + inst->size);
}

}	// db
}	// c62dev
