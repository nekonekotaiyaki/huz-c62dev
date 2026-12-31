//--------------------------------------------------------------------------------------------------
// File		: ir.cpp
// Desc		: huzc の中間の命令
//--------------------------------------------------------------------------------------------------
#include "ir.h"

namespace c62dev {
namespace c {

//--------------------------------------------------------------------------------------------------
// emptyInst
// Desc		: 何も入っていない命令を作る
// Param	: 種類
// Return	: 命令
//--------------------------------------------------------------------------------------------------
INST emptyInst(CIrOp op)
{
	INST i;
	OPERAND none = { false, 0, 0 };
	i.op = op;
	i.calc = CCALC_ADD;
	i.cond = CCOND_EQ;
	i.isFloat = false;
	i.isSigned = false;
	i.isVolatile = false;
	i.size = 4;
	i.dst = -1;
	i.a = none;
	i.b = none;
	i.place = { CPLACE_NONE, 0, nullptr, 0, 0 };
	i.symbol = nullptr;
	i.label = -1;
	i.value = 0;
	i.text = nullptr;
	return (i);
}
//--------------------------------------------------------------------------------------------------
// usedRegs
// Desc		: 命令が読むレジスタを足す
// Param	: 命令
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void usedRegs(const INST *inst, std::vector<int> *out)
{
	if (inst->a.isReg) {
		out->push_back(inst->a.reg);
	}
	if (inst->b.isReg) {
		out->push_back(inst->b.reg);
	}
	if ((inst->place.kind == CPLACE_REG) || (inst->place.kind == CPLACE_LOW)) {
		out->push_back(inst->place.reg);
	}
	if ((inst->op == CIR_CALC) && (inst->calc != CCALC_NOT)) {
		out->push_back(inst->dst);
	}
}
//--------------------------------------------------------------------------------------------------
// definedReg
// Desc		: 命令が書くレジスタ
// Param	: 命令
// Return	: 番号。なければ -1
//--------------------------------------------------------------------------------------------------
int definedReg(const INST *inst)
{
	return (inst->dst);
}
//--------------------------------------------------------------------------------------------------
// replaceReg
// Desc		: 命令のレジスタの番号を、置き換える
// Param	: 命令
//			: 元の番号
//			: 新しい番号
//			: 読むところを置き換えるなら true
//			: 書くところを置き換えるなら true
// Return	: なし
//--------------------------------------------------------------------------------------------------
void replaceReg(INST *inst, int from, int to, bool use, bool define)
{
	if (use) {
		if (inst->a.isReg && (inst->a.reg == from)) {
			inst->a.reg = to;
		}
		if (inst->b.isReg && (inst->b.reg == from)) {
			inst->b.reg = to;
		}
		if (((inst->place.kind == CPLACE_REG) || (inst->place.kind == CPLACE_LOW)) && (inst->place.reg == from)) {
			inst->place.reg = to;
		}
	}
	if (define && (inst->dst == from)) {
		inst->dst = to;
	}
}

}	// c
}	// c62dev
