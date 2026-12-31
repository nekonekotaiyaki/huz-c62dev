//--------------------------------------------------------------------------------------------------
// File		: flow.cpp
// Desc		: huzc の中間の命令の、流れを調べる
//--------------------------------------------------------------------------------------------------
#include "flow.h"
#include <map>

namespace c62dev {
namespace c {

//--------------------------------------------------------------------------------------------------
// isClobber
// Desc		: rg0-rg9 を壊す命令か
// Param	: 命令
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool isClobber(const INST *inst)
{
	return ((inst->op == CIR_CALL) || (inst->op == CIR_ASM));
}
//--------------------------------------------------------------------------------------------------
// makeBlocks
// Desc		: 命令の並びを、途中に分岐も合流もない、ひと続きのかたまりに分ける
// Param	: 関数
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void makeBlocks(const CODE *code, std::vector<BLOCK> *blocks)
{
	const std::vector<INST> *insts = &code->insts;
	std::map<int, int> labels;
	BLOCK b;
	b.next[0] = -1;
	b.next[1] = -1;
	size_t top = 0;
	for (size_t i = 0; i < insts->size(); i++) {
		const INST *inst = &(*insts)[i];
		bool isEnd = (inst->op == CIR_JUMP) || (inst->op == CIR_BRANCH) || ((i + 1) == insts->size()) || ((*insts)[i + 1].op == CIR_LABEL);
		if (inst->op == CIR_LABEL) {
			labels[inst->label] = (int)blocks->size();
		}
		if (isEnd) {
			b.first = top;
			b.last = i;
			blocks->push_back(b);
			top = i + 1;
		}
	}
	for (size_t i = 0; i < blocks->size(); i++) {
		const INST *last = &(*insts)[(*blocks)[i].last];
		if ((last->op != CIR_JUMP) && ((i + 1) < blocks->size())) {
			(*blocks)[i].next[0] = (int)i + 1;
		}
		if ((last->op == CIR_JUMP) || (last->op == CIR_BRANCH)) {
			std::map<int, int>::const_iterator it = labels.find(last->label);
			(*blocks)[i].next[1] = (it == labels.end()) ? -1 : it->second;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// findLive
// Desc		: かたまりの始まりと終わりで、まだ使われる値を調べる
// Param	: 関数
//			: かたまり
// Return	: なし
//--------------------------------------------------------------------------------------------------
void findLive(const CODE *code, std::vector<BLOCK> *blocks)
{
	size_t words = (size_t)(code->nextReg - CIR_VIRTUAL + 63) / 64;
	std::vector<BITS> uses(blocks->size(), BITS(words, 0));
	std::vector<BITS> defs(blocks->size(), BITS(words, 0));
	std::vector<int> regs;
	for (size_t k = 0; k < blocks->size(); k++) {
		BLOCK *b = &(*blocks)[k];
		b->liveIn.assign(words, 0);
		b->liveOut.assign(words, 0);
		for (size_t i = b->first; i <= b->last; i++) {
			regs.clear();
			usedRegs(&code->insts[i], &regs);
			for (size_t n = 0; n < regs.size(); n++) {
				int v = regs[n] - CIR_VIRTUAL;
				if ((v >= 0) && ((defs[k][v / 64] >> (v % 64)) & 1) == 0) {
					uses[k][v / 64] |= 1ull << (v % 64);
				}
			}
			int d = definedReg(&code->insts[i]) - CIR_VIRTUAL;
			if (d >= 0) {
				defs[k][d / 64] |= 1ull << (d % 64);
			}
		}
	}
	bool changed = true;
	while (changed) {
		changed = false;
		for (size_t k = blocks->size(); k > 0; k--) {
			BLOCK *b = &(*blocks)[k - 1];
			for (size_t w = 0; w < words; w++) {
				u64 out = 0;
				for (int n = 0; n < 2; n++) {
					out |= (b->next[n] >= 0) ? (*blocks)[b->next[n]].liveIn[w] : 0;
				}
				u64 in = uses[k - 1][w] | (out & ~defs[k - 1][w]);
				changed = changed || (in != b->liveIn[w]) || (out != b->liveOut[w]);
				b->liveIn[w] = in;
				b->liveOut[w] = out;
			}
		}
	}
}
//--------------------------------------------------------------------------------------------------
// isLive
// Desc		: そのレジスタのビットが立っているか
// Param	: ビットの並び
//			: レジスタ
// Return	: 立っていれば true。本物のレジスタなら false
//--------------------------------------------------------------------------------------------------
bool isLive(const BITS *bits, int reg)
{
	int v = reg - CIR_VIRTUAL;
	return ((v >= 0) && ((((*bits)[v / 64] >> (v % 64)) & 1) != 0));
}

}	// c
}	// c62dev
