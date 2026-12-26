//--------------------------------------------------------------------------------------------------
// File		: optable.cpp
// Desc		: V810 の命令とレジスタの名前の表
//--------------------------------------------------------------------------------------------------
#include "optable.h"

namespace c62dev {
namespace as {

static const ASOPCODE Opcodes[] = {
	{ "mov",		ASFORM_MOV,			0x0000, 0x4000, AS_NO_FLOAT },
	{ "add",		ASFORM_ADD,			0x0400, 0x4400, 0x1000 },
	{ "sub",		ASFORM_SUB,			0x0800, 0x0000, 0x1400 },
	{ "cmp",		ASFORM_CMP,			0x0C00, 0x4C00, 0x0000 },
	{ "or",			ASFORM_LOGIC,		0x3000, 0xB000, AS_NO_FLOAT },
	{ "and",		ASFORM_LOGIC,		0x3400, 0xB400, AS_NO_FLOAT },
	{ "xor",		ASFORM_LOGIC,		0x3800, 0xB800, AS_NO_FLOAT },
	{ "mul",		ASFORM_MUL,			0x2000, 0x0000, 0x1800 },
	{ "div",		ASFORM_MUL,			0x2400, 0x0000, 0x1C00 },
	{ "mulu",		ASFORM_MUL,			0x2800, 0x0000, AS_NO_FLOAT },
	{ "divu",		ASFORM_MUL,			0x2C00, 0x0000, AS_NO_FLOAT },
	{ "not",		ASFORM_MUL,			0x3C00, 0x0000, AS_NO_FLOAT },
	{ "shl",		ASFORM_SHIFT,		0x1000, 0x5000, AS_NO_FLOAT },
	{ "shr",		ASFORM_SHIFT,		0x1400, 0x5400, AS_NO_FLOAT },
	{ "sar",		ASFORM_SHIFT,		0x1C00, 0x5C00, AS_NO_FLOAT },
	{ "lea",		ASFORM_LEA,			0x0000, 0x0000, AS_NO_FLOAT },
	{ "inc",		ASFORM_STEP,		0x0001, 0x0000, AS_NO_FLOAT },
	{ "dec",		ASFORM_STEP,		0xFFFF, 0x0000, AS_NO_FLOAT },
	{ "neg",		ASFORM_NEG,			0x0000, 0x0000, AS_NO_FLOAT },
	{ "setf",		ASFORM_SETF,		0x4800, 0x0000, AS_NO_FLOAT },
	{ "movea",		ASFORM_IMM16,		0xA000, 0x0000, AS_NO_FLOAT },
	{ "addi",		ASFORM_IMM16S,		0xA400, 0x0000, AS_NO_FLOAT },
	{ "ori",		ASFORM_IMM16,		0xB000, 0x0000, AS_NO_FLOAT },
	{ "andi",		ASFORM_IMM16,		0xB400, 0x0000, AS_NO_FLOAT },
	{ "xori",		ASFORM_IMM16,		0xB800, 0x0000, AS_NO_FLOAT },
	{ "movhi",		ASFORM_IMM16,		0xBC00, 0x0000, AS_NO_FLOAT },
	{ "ld",			ASFORM_LOAD,		0xC000, 0x0000, AS_NO_FLOAT },
	{ "in",			ASFORM_LOAD,		0xE000, 0x0000, AS_NO_FLOAT },
	{ "caxi",		ASFORM_CAXI,		0xE800, 0x0000, AS_NO_FLOAT },
	{ "st",			ASFORM_STORE,		0xD000, 0x0000, AS_NO_FLOAT },
	{ "out",		ASFORM_STORE,		0xF000, 0x0000, AS_NO_FLOAT },
	{ "jmp",		ASFORM_JMP,			0x1800, 0x0000, AS_NO_FLOAT },
	{ "jr",			ASFORM_JUMP,		0xA800, 0x0000, AS_NO_FLOAT },
	{ "jal",		ASFORM_JUMP,		0xAC00, 0x0000, AS_NO_FLOAT },
	{ "call",		ASFORM_JUMP,		0xAC00, 0x0000, AS_NO_FLOAT },
	{ "bra",		ASFORM_BRANCH,		0x0005, 0x0000, AS_NO_FLOAT },
	{ "br",			ASFORM_BRANCH,		0x0005, 0x0000, AS_NO_FLOAT },
	{ "nop",		ASFORM_NONE,		0x9A00, 0x0000, AS_NO_FLOAT },
	{ "rts",		ASFORM_NONE,		0x181F, 0x0000, AS_NO_FLOAT },
	{ "trap",		ASFORM_TRAP,		0x6000, 0x0000, AS_NO_FLOAT },
	{ "reti",		ASFORM_NONE,		0x6400, 0x0000, AS_NO_FLOAT },
	{ "halt",		ASFORM_NONE,		0x6800, 0x0000, AS_NO_FLOAT },
	{ "ldsr",		ASFORM_LDSR,		0x7000, 0x0000, AS_NO_FLOAT },
	{ "stsr",		ASFORM_STSR,		0x7400, 0x0000, AS_NO_FLOAT },
	{ "sch0bsu",	ASFORM_NONE,		0x7C00, 0x0000, AS_NO_FLOAT },
	{ "sch0bsd",	ASFORM_NONE,		0x7C01, 0x0000, AS_NO_FLOAT },
	{ "sch1bsu",	ASFORM_NONE,		0x7C02, 0x0000, AS_NO_FLOAT },
	{ "sch1bsd",	ASFORM_NONE,		0x7C03, 0x0000, AS_NO_FLOAT },
	{ "orbsu",		ASFORM_NONE,		0x7C08, 0x0000, AS_NO_FLOAT },
	{ "andbsu",		ASFORM_NONE,		0x7C09, 0x0000, AS_NO_FLOAT },
	{ "xorbsu",		ASFORM_NONE,		0x7C0A, 0x0000, AS_NO_FLOAT },
	{ "movbsu",		ASFORM_NONE,		0x7C0B, 0x0000, AS_NO_FLOAT },
	{ "ornbsu",		ASFORM_NONE,		0x7C0C, 0x0000, AS_NO_FLOAT },
	{ "andnbsu",	ASFORM_NONE,		0x7C0D, 0x0000, AS_NO_FLOAT },
	{ "xornbsu",	ASFORM_NONE,		0x7C0E, 0x0000, AS_NO_FLOAT },
	{ "notbsu",		ASFORM_NONE,		0x7C0F, 0x0000, AS_NO_FLOAT },
	{ "cmpf.s",		ASFORM_FLOAT,		0x0000, 0x0000, AS_NO_FLOAT },
	{ "cvt.ws",		ASFORM_FLOAT,		0x0800, 0x0000, AS_NO_FLOAT },
	{ "cvt.sw",		ASFORM_FLOAT,		0x0C00, 0x0000, AS_NO_FLOAT },
	{ "addf.s",		ASFORM_FLOAT,		0x1000, 0x0000, AS_NO_FLOAT },
	{ "subf.s",		ASFORM_FLOAT,		0x1400, 0x0000, AS_NO_FLOAT },
	{ "mulf.s",		ASFORM_FLOAT,		0x1800, 0x0000, AS_NO_FLOAT },
	{ "divf.s",		ASFORM_FLOAT,		0x1C00, 0x0000, AS_NO_FLOAT },
	{ "trnc.sw",	ASFORM_FLOAT,		0x2C00, 0x0000, AS_NO_FLOAT },
};

// 番号の付いた名前（条件、レジスタ） 
struct ASNUMBERNAME {
	const char	*name;
	int			no;
};

// 条件。b、j、setf の後ろに付く（NEC の表記も含む） 
static const ASNUMBERNAME Conditions[] = {
	{ "vs",	0 },
	{ "v",	0 },
	{ "cs",	1 },
	{ "c",	1 },
	{ "lo",	1 },
	{ "l",	1 },
	{ "eq",	2 },
	{ "e",	2 },
	{ "z",	2 },
	{ "ls",	3 },
	{ "nh",	3 },
	{ "mi",	4 },
	{ "n",	4 },
	{ "lt",	6 },
	{ "le",	7 },
	{ "vc",	8 },
	{ "nv",	8 },
	{ "cc",	9 },
	{ "nc",	9 },
	{ "hs",	9 },
	{ "nl",	9 },
	{ "ne",	10 },
	{ "nz",	10 },
	{ "hi",	11 },
	{ "h",	11 },
	{ "pl",	12 },
	{ "p",	12 },
	{ "ge",	14 },
	{ "gt",	15 },
};

// 条件の付く命令 
static const struct {
	const char	*prefix;
	AsForm		form;
} ConditionOps[] = {
	{ "b",		ASFORM_BRANCH },
	{ "j",		ASFORM_JCC },
	{ "setf",	ASFORM_SETCC },
};

static const struct {
	const char	*name;
	AsSize		size;
} Sizes[] = {
	{ "b",		ASSIZE_B },
	{ "h",		ASSIZE_H },
	{ "w",		ASSIZE_W },
	{ "s",		ASSIZE_S },
	{ "ub",		ASSIZE_UB },
	{ "uh",		ASSIZE_UH },
	{ "uw",		ASSIZE_UW },
};

// 別名。r0〜r31、ra0〜ra3、rg0〜rg9、rs0〜rs9 は、数字で計算する 
static const ASNUMBERNAME RegNames[] = {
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
static const ASNUMBERNAME SystemRegNames[] = {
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
// CanUseSize
// Desc		: その命令に、サイズを付けられるか（付けないで使えるかも調べる）
// Param	: オペランドの形
//			: サイズ
// Return	: 使えるなら true
//--------------------------------------------------------------------------------------------------
static bool CanUseSize(AsForm form, AsSize size)
{
	if (form == ASFORM_LOAD) {
		return ((size != ASSIZE_NONE) && (size != ASSIZE_S));
	}
	if (form == ASFORM_STORE) {
		return ((size == ASSIZE_B) || (size == ASSIZE_H) || (size == ASSIZE_W));
	}
	return ((size == ASSIZE_NONE) || ((form >= ASFORM_MOV) && (form <= ASFORM_SHIFT)));
}
//--------------------------------------------------------------------------------------------------
// findOpcode
// Desc		: 命令を探す
// Param	: 名前（小文字）
//			: 命令の格納先
//			: サイズの格納先
// Return	: 見つかれば true
//--------------------------------------------------------------------------------------------------
bool findOpcode(const std::string *name, ASOPCODE *op, AsSize *size)
{
	// サイズを分ける。addf.s などは、全体で1つの名前なので、そのままでも探す 
	std::string base = *name;
	AsSize s = ASSIZE_NONE;
	size_t dot = name->find('.');
	if (dot != std::string::npos) {
		std::string ext = name->substr(dot + 1);
		for (size_t i = 0; i < sizeof(Sizes) / sizeof(Sizes[0]); i++) {
			if (ext == Sizes[i].name) {
				base = name->substr(0, dot);
				s = Sizes[i].size;
			}
		}
	}
	for (size_t i = 0; i < sizeof(Opcodes) / sizeof(Opcodes[0]); i++) {
		bool whole = (*name == Opcodes[i].name);
		if (whole || (base == Opcodes[i].name)) {
			*op = Opcodes[i];
			*size = whole ? ASSIZE_NONE : s;
			return (CanUseSize(op->form, *size));
		}
	}

	// 条件の付く命令 
	for (size_t i = 0; i < sizeof(ConditionOps) / sizeof(ConditionOps[0]); i++) {
		std::string prefix = ConditionOps[i].prefix;
		if (name->compare(0, prefix.size(), prefix) != 0) {
			continue;
		}
		for (size_t k = 0; k < sizeof(Conditions) / sizeof(Conditions[0]); k++) {
			if (name->substr(prefix.size()) == Conditions[k].name) {
				op->name = Conditions[k].name;
				op->form = ConditionOps[i].form;
				op->code = (u16)Conditions[k].no;
				op->immCode = 0;
				op->floatCode = AS_NO_FLOAT;
				*size = ASSIZE_NONE;
				return (true);
			}
		}
	}
	return (false);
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
