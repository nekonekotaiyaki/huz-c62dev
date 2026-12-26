//--------------------------------------------------------------------------------------------------
// File		: optable.cpp
// Desc		: V810 の命令とレジスタの名前の表
//--------------------------------------------------------------------------------------------------
#include "optable.h"

namespace c62dev {
namespace as {

static const ASOPCODE Opcodes[] = {
	{ "mov",		ASFORM_REGIMM,		0x0000, 0x4000 },
	{ "add",		ASFORM_REGIMM,		0x0400, 0x4400 },
	{ "cmp",		ASFORM_REGIMM,		0x0C00, 0x4C00 },
	{ "shl",		ASFORM_REGSHIFT,	0x1000, 0x5000 },
	{ "shr",		ASFORM_REGSHIFT,	0x1400, 0x5400 },
	{ "sar",		ASFORM_REGSHIFT,	0x1C00, 0x5C00 },
	{ "sub",		ASFORM_REG,			0x0800, 0x0000 },
	{ "mul",		ASFORM_REG,			0x2000, 0x0000 },
	{ "div",		ASFORM_REG,			0x2400, 0x0000 },
	{ "mulu",		ASFORM_REG,			0x2800, 0x0000 },
	{ "divu",		ASFORM_REG,			0x2C00, 0x0000 },
	{ "or",			ASFORM_REG,			0x3000, 0x0000 },
	{ "and",		ASFORM_REG,			0x3400, 0x0000 },
	{ "xor",		ASFORM_REG,			0x3800, 0x0000 },
	{ "not",		ASFORM_REG,			0x3C00, 0x0000 },
	{ "setf",		ASFORM_SETF,		0x4800, 0x0000 },
	{ "movea",		ASFORM_IMM16,		0xA000, 0x0000 },
	{ "addi",		ASFORM_IMM16S,		0xA400, 0x0000 },
	{ "ori",		ASFORM_IMM16,		0xB000, 0x0000 },
	{ "andi",		ASFORM_IMM16,		0xB400, 0x0000 },
	{ "xori",		ASFORM_IMM16,		0xB800, 0x0000 },
	{ "movhi",		ASFORM_IMM16,		0xBC00, 0x0000 },
	{ "ld.b",		ASFORM_LOAD,		0xC000, 0x0000 },
	{ "ld.h",		ASFORM_LOAD,		0xC400, 0x0000 },
	{ "ld.w",		ASFORM_LOAD,		0xCC00, 0x0000 },
	{ "in.b",		ASFORM_LOAD,		0xE000, 0x0000 },
	{ "in.h",		ASFORM_LOAD,		0xE400, 0x0000 },
	{ "in.w",		ASFORM_LOAD,		0xEC00, 0x0000 },
	{ "caxi",		ASFORM_LOAD,		0xE800, 0x0000 },
	{ "st.b",		ASFORM_STORE,		0xD000, 0x0000 },
	{ "st.h",		ASFORM_STORE,		0xD400, 0x0000 },
	{ "st.w",		ASFORM_STORE,		0xDC00, 0x0000 },
	{ "out.b",		ASFORM_STORE,		0xF000, 0x0000 },
	{ "out.h",		ASFORM_STORE,		0xF400, 0x0000 },
	{ "out.w",		ASFORM_STORE,		0xFC00, 0x0000 },
	{ "jmp",		ASFORM_JMP,			0x1800, 0x0000 },
	{ "jr",			ASFORM_JUMP,		0xA800, 0x0000 },
	{ "jal",		ASFORM_JUMP,		0xAC00, 0x0000 },
	{ "bvs",		ASFORM_BRANCH,		0x8000, 0x0000 },
	{ "bv",			ASFORM_BRANCH,		0x8000, 0x0000 },
	{ "bcs",		ASFORM_BRANCH,		0x8200, 0x0000 },
	{ "bc",			ASFORM_BRANCH,		0x8200, 0x0000 },
	{ "blo",		ASFORM_BRANCH,		0x8200, 0x0000 },
	{ "bl",			ASFORM_BRANCH,		0x8200, 0x0000 },
	{ "beq",		ASFORM_BRANCH,		0x8400, 0x0000 },
	{ "be",			ASFORM_BRANCH,		0x8400, 0x0000 },
	{ "bz",			ASFORM_BRANCH,		0x8400, 0x0000 },
	{ "bls",		ASFORM_BRANCH,		0x8600, 0x0000 },
	{ "bnh",		ASFORM_BRANCH,		0x8600, 0x0000 },
	{ "bmi",		ASFORM_BRANCH,		0x8800, 0x0000 },
	{ "bn",			ASFORM_BRANCH,		0x8800, 0x0000 },
	{ "bra",		ASFORM_BRANCH,		0x8A00, 0x0000 },
	{ "br",			ASFORM_BRANCH,		0x8A00, 0x0000 },
	{ "blt",		ASFORM_BRANCH,		0x8C00, 0x0000 },
	{ "ble",		ASFORM_BRANCH,		0x8E00, 0x0000 },
	{ "bvc",		ASFORM_BRANCH,		0x9000, 0x0000 },
	{ "bnv",		ASFORM_BRANCH,		0x9000, 0x0000 },
	{ "bcc",		ASFORM_BRANCH,		0x9200, 0x0000 },
	{ "bnc",		ASFORM_BRANCH,		0x9200, 0x0000 },
	{ "bhs",		ASFORM_BRANCH,		0x9200, 0x0000 },
	{ "bnl",		ASFORM_BRANCH,		0x9200, 0x0000 },
	{ "bne",		ASFORM_BRANCH,		0x9400, 0x0000 },
	{ "bnz",		ASFORM_BRANCH,		0x9400, 0x0000 },
	{ "bhi",		ASFORM_BRANCH,		0x9600, 0x0000 },
	{ "bh",			ASFORM_BRANCH,		0x9600, 0x0000 },
	{ "bpl",		ASFORM_BRANCH,		0x9800, 0x0000 },
	{ "bp",			ASFORM_BRANCH,		0x9800, 0x0000 },
	{ "bge",		ASFORM_BRANCH,		0x9C00, 0x0000 },
	{ "bgt",		ASFORM_BRANCH,		0x9E00, 0x0000 },
	{ "nop",		ASFORM_NONE,		0x9A00, 0x0000 },
	{ "rts",		ASFORM_NONE,		0x181F, 0x0000 },
	{ "trap",		ASFORM_TRAP,		0x6000, 0x0000 },
	{ "reti",		ASFORM_NONE,		0x6400, 0x0000 },
	{ "halt",		ASFORM_NONE,		0x6800, 0x0000 },
	{ "ldsr",		ASFORM_LDSR,		0x7000, 0x0000 },
	{ "stsr",		ASFORM_STSR,		0x7400, 0x0000 },
	{ "sch0bsu",	ASFORM_NONE,		0x7C00, 0x0000 },
	{ "sch0bsd",	ASFORM_NONE,		0x7C01, 0x0000 },
	{ "sch1bsu",	ASFORM_NONE,		0x7C02, 0x0000 },
	{ "sch1bsd",	ASFORM_NONE,		0x7C03, 0x0000 },
	{ "orbsu",		ASFORM_NONE,		0x7C08, 0x0000 },
	{ "andbsu",		ASFORM_NONE,		0x7C09, 0x0000 },
	{ "xorbsu",		ASFORM_NONE,		0x7C0A, 0x0000 },
	{ "movbsu",		ASFORM_NONE,		0x7C0B, 0x0000 },
	{ "ornbsu",		ASFORM_NONE,		0x7C0C, 0x0000 },
	{ "andnbsu",	ASFORM_NONE,		0x7C0D, 0x0000 },
	{ "xornbsu",	ASFORM_NONE,		0x7C0E, 0x0000 },
	{ "notbsu",		ASFORM_NONE,		0x7C0F, 0x0000 },
	{ "cmpf.s",		ASFORM_FLOAT,		0x0000, 0x0000 },
	{ "cvt.ws",		ASFORM_FLOAT,		0x0800, 0x0000 },
	{ "cvt.sw",		ASFORM_FLOAT,		0x0C00, 0x0000 },
	{ "addf.s",		ASFORM_FLOAT,		0x1000, 0x0000 },
	{ "subf.s",		ASFORM_FLOAT,		0x1400, 0x0000 },
	{ "mulf.s",		ASFORM_FLOAT,		0x1800, 0x0000 },
	{ "divf.s",		ASFORM_FLOAT,		0x1C00, 0x0000 },
	{ "trnc.sw",	ASFORM_FLOAT,		0x2C00, 0x0000 },
};

struct ASREGNAME {
	const char	*name;
	int			no;
};

// 別名。r0〜r31、ra0〜ra3、rg0〜rg9、rs0〜rs9 は、数字で計算する 
static const ASREGNAME RegNames[] = {
	{ "zero",	0 },
	{ "at",		1 },
	{ "hsp",	2 },
	{ "sp",		3 },
	{ "gp",		4 },
	{ "tp",		5 },
	{ "bsdof",	26 },
	{ "bssof",	27 },
	{ "bslen",	28 },
	{ "bsdst",	29 },
	{ "bssrc",	30 },
	{ "ut",		30 },
	{ "link",	31 },
};
static const ASREGNAME SystemRegNames[] = {
	{ "eipc",	0 },
	{ "eipsw",	1 },
	{ "fepc",	2 },
	{ "fepsw",	3 },
	{ "ecr",	4 },
	{ "psw",	5 },
	{ "pir",	6 },
	{ "tkcw",	7 },
	{ "chcw",	24 },
	{ "adtre",	25 },
};

//--------------------------------------------------------------------------------------------------
// findOpcode
// Desc		: 命令を探す
// Param	: 名前（小文字）
// Return	: 命令。なければ nullptr
//--------------------------------------------------------------------------------------------------
const ASOPCODE *findOpcode(const std::string *name)
{
	for (size_t i = 0; i < sizeof(Opcodes) / sizeof(Opcodes[0]); i++) {
		if (*name == Opcodes[i].name) {
			return (&Opcodes[i]);
		}
	}
	return (nullptr);
}
//--------------------------------------------------------------------------------------------------
// opcodeSize
// Desc		: 命令のバイト数
// Param	: 命令
// Return	: 2 か 4
//--------------------------------------------------------------------------------------------------
u32 opcodeSize(const ASOPCODE *op)
{
	switch (op->form) {
	case ASFORM_IMM16:
	case ASFORM_IMM16S:
	case ASFORM_LOAD:
	case ASFORM_STORE:
	case ASFORM_JUMP:
	case ASFORM_FLOAT:
		return (4);
	default:
		return (2);
	}
}
//--------------------------------------------------------------------------------------------------
// ReadIndex
// Desc		: 名前の、数字の部分を読む（余分な 0 は認めない）
// Param	: 名前
//			: 数字の始まる位置
//			: 最大の番号
// Return	: 番号。数字でなければ -1
//--------------------------------------------------------------------------------------------------
static int ReadIndex(const std::string *name, size_t top, int maxNo)
{
	size_t n = name->size() - top;
	if ((n < 1) || (n > 2) || ((n == 2) && ((*name)[top] == '0'))) {
		return (-1);
	}
	int no = 0;
	for (size_t i = top; i < name->size(); i++) {
		char c = (*name)[i];
		if ((c < '0') || (c > '9')) {
			return (-1);
		}
		no = no * 10 + (c - '0');
	}
	return ((no <= maxNo) ? no : -1);
}
//--------------------------------------------------------------------------------------------------
// findRegister
// Desc		: レジスタの番号を調べる
// Param	: 名前（小文字）
// Return	: 番号。なければ -1
//--------------------------------------------------------------------------------------------------
int findRegister(const std::string *name)
{
	if ((name->size() >= 2) && ((*name)[0] == 'r')) {
		int no = -1;
		switch ((*name)[1]) {
		case 'a':	no = ReadIndex(name, 2, 3);	return ((no < 0) ? -1 : (no + 6));
		case 'g':	no = ReadIndex(name, 2, 9);	return ((no < 0) ? -1 : (no + 10));
		case 's':	no = ReadIndex(name, 2, 9);	return ((no < 0) ? -1 : (no + 20));
		default:	return (ReadIndex(name, 1, 31));
		}
	}
	for (size_t i = 0; i < sizeof(RegNames) / sizeof(RegNames[0]); i++) {
		if (*name == RegNames[i].name) {
			return (RegNames[i].no);
		}
	}
	return (-1);
}
//--------------------------------------------------------------------------------------------------
// findSystemRegister
// Desc		: システムレジスタの番号を調べる
// Param	: 名前（小文字）
// Return	: 番号。なければ -1
//--------------------------------------------------------------------------------------------------
int findSystemRegister(const std::string *name)
{
	for (size_t i = 0; i < sizeof(SystemRegNames) / sizeof(SystemRegNames[0]); i++) {
		if (*name == SystemRegNames[i].name) {
			return (SystemRegNames[i].no);
		}
	}
	return (-1);
}

}	// as
}	// c62dev
