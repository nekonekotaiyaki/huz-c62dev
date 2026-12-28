//--------------------------------------------------------------------------------------------------
// File		: regalloc.cpp
// Desc		: huzc のレジスタの割り当て
//--------------------------------------------------------------------------------------------------
#include "regalloc.h"
#include <algorithm>
#include <map>

namespace c62dev {
namespace c {

#define	CALLOC_ROUND_MAX	(40)		// スタックに置いて、やり直す回数の上限

typedef std::vector<u64>	BITS;

// 値が使われている範囲。命令 i は、2i で読んで、2i+1 で書く
struct RANGE {
	int		reg;
	int		start;		// 使われていなければ -1
	int		end;
	bool	cross;		// 呼び出しをまたぐ
	bool	fixed;		// スタックに置くために作ったもの。もうスタックには置けない
	u32		weight;		// 使った回数
	int		hint;		// 同じにしたいレジスタ。なければ -1
	int		color;		// 割り当てたレジスタ
};

struct BLOCK {
	size_t	first;
	size_t	last;		// この番号も入る
	int		next[2];	// 次のブロック。なければ -1
	BITS	liveIn;
	BITS	liveOut;
};

//--------------------------------------------------------------------------------------------------
// IsClobber
// Desc		: rg0-rg9 を壊す命令か
// Param	: 命令
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool IsClobber(const INST *inst)
{
	return ((inst->op == CIR_CALL) || (inst->op == CIR_ASM));
}
//--------------------------------------------------------------------------------------------------
// MakeBlocks
// Desc		: 命令の並びを、途中に分岐も合流もない、ひと続きのかたまりに分ける
// Param	: 関数
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void MakeBlocks(const CODE *code, std::vector<BLOCK> *blocks)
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
// FindLive
// Desc		: かたまりの始まりと終わりで、まだ使われる値を調べる
// Param	: 関数
//			: かたまり
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void FindLive(const CODE *code, std::vector<BLOCK> *blocks)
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
// Extend
// Desc		: 範囲を、その場所まで広げる
// Param	: 範囲
//			: 場所
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void Extend(RANGE *r, int pos)
{
	r->start = ((r->start < 0) || (pos < r->start)) ? pos : r->start;
	r->end = (pos > r->end) ? pos : r->end;
}
//--------------------------------------------------------------------------------------------------
// MakeRanges
// Desc		: 仮のレジスタごとの、使われている範囲を作る
// Param	: 関数
//			: 格納先。番号は、仮のレジスタの番号 - CIR_VIRTUAL
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void MakeRanges(const CODE *code, std::vector<RANGE> *ranges)
{
	std::vector<BLOCK> blocks;
	std::vector<int> regs;
	std::vector<int> clobbers;
	MakeBlocks(code, &blocks);
	FindLive(code, &blocks);
	for (size_t k = 0; k < blocks.size(); k++) {
		const BLOCK *b = &blocks[k];
		for (size_t v = 0; v < ranges->size(); v++) {
			if (((b->liveIn[v / 64] >> (v % 64)) & 1) != 0) {
				Extend(&(*ranges)[v], (int)b->first * 2);
			}
			if (((b->liveOut[v / 64] >> (v % 64)) & 1) != 0) {
				Extend(&(*ranges)[v], (int)b->last * 2 + 2);
			}
		}
	}
	for (size_t i = 0; i < code->insts.size(); i++) {
		const INST *inst = &code->insts[i];
		if (IsClobber(inst)) {
			clobbers.push_back((int)i * 2);
		}
		regs.clear();
		usedRegs(inst, &regs);
		for (size_t n = 0; n < regs.size(); n++) {
			if (regs[n] >= CIR_VIRTUAL) {
				RANGE *r = &(*ranges)[regs[n] - CIR_VIRTUAL];
				Extend(r, (int)i * 2);
				r->weight++;
			}
		}
		int d = definedReg(inst);
		if (d >= CIR_VIRTUAL) {
			RANGE *r = &(*ranges)[d - CIR_VIRTUAL];
			Extend(r, (int)i * 2 + 1);
			r->weight++;
		}
		if ((inst->op == CIR_MOVE) && inst->a.isReg) {
			if (d >= CIR_VIRTUAL) {
				(*ranges)[d - CIR_VIRTUAL].hint = inst->a.reg;
			}
			if ((inst->a.reg >= CIR_VIRTUAL) && ((*ranges)[inst->a.reg - CIR_VIRTUAL].hint < 0)) {
				(*ranges)[inst->a.reg - CIR_VIRTUAL].hint = d;
			}
		}
	}
	for (size_t v = 0; v < ranges->size(); v++) {
		RANGE *r = &(*ranges)[v];
		std::vector<int>::const_iterator it = std::lower_bound(clobbers.begin(), clobbers.end(), r->start);
		r->cross = (r->start >= 0) && (it != clobbers.end()) && (*it < r->end);
	}
}
//--------------------------------------------------------------------------------------------------
// PickColor
// Desc		: 空いているレジスタを選ぶ
// Param	: 範囲
//			: 全部の範囲
//			: 空いているレジスタ
// Return	: 番号。なければ -1
//--------------------------------------------------------------------------------------------------
static int PickColor(const RANGE *r, const std::vector<RANGE> *ranges, u32 free)
{
	static const int Scratch[] = { 11, 12, 13, 14, 15, 16, 17, 18, 19, 10 };
	static const int Saved[] = { 29, 28, 27, 26, 25, 24, 23, 22, 21, 20 };
	int hint = r->hint;
	if (hint >= CIR_VIRTUAL) {
		hint = (*ranges)[hint - CIR_VIRTUAL].color;
	}
	if ((hint >= 0) && (((free >> hint) & 1) != 0) && (!r->cross || (hint >= CREG_RS0))) {
		return (hint);
	}
	for (size_t i = 0; !r->cross && (i < 10); i++) {
		if (((free >> Scratch[i]) & 1) != 0) {
			return (Scratch[i]);
		}
	}
	for (size_t i = 0; i < 10; i++) {
		if (((free >> Saved[i]) & 1) != 0) {
			return (Saved[i]);
		}
	}
	return (-1);
}
//--------------------------------------------------------------------------------------------------
// Scan
// Desc		: 始まる順に、割り当てる
// Param	: 範囲
//			: 使えるレジスタ
//			: スタックに置くものの格納先
// Return	: できたら true。false なら、スタックに置くものがある
//--------------------------------------------------------------------------------------------------
static bool Scan(std::vector<RANGE> *ranges, u32 usable, std::vector<int> *spills)
{
	std::vector<RANGE *> order;
	std::vector<RANGE *> active;
	for (size_t i = 0; i < ranges->size(); i++) {
		if ((*ranges)[i].start >= 0) {
			order.push_back(&(*ranges)[i]);
		}
	}
	std::sort(order.begin(), order.end(), [](const RANGE *a, const RANGE *b) {
		return ((a->start != b->start) ? (a->start < b->start) : (a->reg < b->reg));
	});
	u32 free = usable;
	for (size_t i = 0; i < order.size(); i++) {
		RANGE *r = order[i];
		for (size_t k = 0; k < active.size(); ) {
			if (active[k]->end < r->start) {
				free |= 1u << active[k]->color;
				active.erase(active.begin() + (long)k);
			}
			else {
				k++;
			}
		}
		r->color = PickColor(r, ranges, free);
		if (r->color < 0) {
			// 一番あとまで使うものを、スタックに置く。使う回数が少ないほうを先に 
			RANGE *victim = r->fixed ? nullptr : r;
			for (size_t k = 0; k < active.size(); k++) {
				RANGE *a = active[k];
				if (a->fixed || (r->cross && (a->color < CREG_RS0))) {
					continue;
				}
				if ((victim == nullptr) || ((u64)(a->end - a->start) * victim->weight > (u64)(victim->end - victim->start) * a->weight)) {
					victim = a;
				}
			}
			if (victim == nullptr) {
				spills->clear();
				return (false);
			}
			spills->push_back(victim->reg);
			if (victim == r) {
				continue;
			}
			r->color = victim->color;
			active.erase(std::find(active.begin(), active.end(), victim));
		}
		free &= ~(1u << r->color);
		active.push_back(r);
	}
	return (spills->empty());
}
//--------------------------------------------------------------------------------------------------
// Spill
// Desc		: 仮のレジスタを、スタックに置く。読む前と、書いたあとに、命令を足す
// Param	: 関数
//			: スタックに置くもの
//			: 足した仮のレジスタの格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void Spill(CODE *code, const std::vector<int> *spills, std::vector<int> *added)
{
	std::map<int, int> slots;
	for (size_t i = 0; i < spills->size(); i++) {
		SLOT s = { 4, 4, 0 };
		slots[(*spills)[i]] = (int)code->slots.size();
		code->slots.push_back(s);
	}
	std::vector<INST> out;
	std::vector<int> regs;
	for (size_t i = 0; i < code->insts.size(); i++) {
		INST inst = code->insts[i];
		regs.clear();
		usedRegs(&inst, &regs);
		std::sort(regs.begin(), regs.end());
		regs.erase(std::unique(regs.begin(), regs.end()), regs.end());
		int d = definedReg(&inst);
		INST store = emptyInst(CIR_STORE);
		bool isStore = false;
		for (size_t n = 0; n < regs.size(); n++) {
			std::map<int, int>::const_iterator it = slots.find(regs[n]);
			if (it == slots.end()) {
				continue;
			}
			INST load = emptyInst(CIR_LOAD);
			load.dst = code->nextReg++;
			load.place.kind = CPLACE_FRAME;
			load.place.slot = it->second;
			added->push_back(load.dst);
			out.push_back(load);
			replaceReg(&inst, regs[n], load.dst, true, regs[n] == d);
			if (regs[n] == d) {
				store.a.isReg = true;
				store.a.reg = load.dst;
				store.place = load.place;
				isStore = true;
			}
		}
		if (!isStore && (d >= 0) && (slots.count(d) != 0)) {
			store.a.isReg = true;
			store.a.reg = code->nextReg++;
			store.place.kind = CPLACE_FRAME;
			store.place.slot = slots[d];
			added->push_back(store.a.reg);
			replaceReg(&inst, d, store.a.reg, false, true);
			isStore = true;
		}
		out.push_back(inst);
		if (isStore) {
			out.push_back(store);
		}
	}
	code->insts.swap(out);
}
//--------------------------------------------------------------------------------------------------
// allocateRegs
// Desc		: 割り当てる
// Param	: 関数
// Return	: できたら true
//--------------------------------------------------------------------------------------------------
bool allocateRegs(CODE *code)
{
	u32 usable = 0x3FFFFC00 & ~code->reserved;
	std::vector<int> added;
	for (int round = 0; round < CALLOC_ROUND_MAX; round++) {
		std::vector<RANGE> ranges;
		for (int v = CIR_VIRTUAL; v < code->nextReg; v++) {
			RANGE r = { v, -1, -1, false, false, 0, -1, -1 };
			ranges.push_back(r);
		}
		for (size_t i = 0; i < added.size(); i++) {
			ranges[added[i] - CIR_VIRTUAL].fixed = true;
		}
		MakeRanges(code, &ranges);
		std::vector<int> spills;
		if (Scan(&ranges, usable, &spills)) {
			for (size_t i = 0; i < code->insts.size(); i++) {
				INST *inst = &code->insts[i];
				int *const regs[] = { &inst->dst, &inst->a.reg, &inst->b.reg, &inst->place.reg };
				for (size_t n = 0; n < 4; n++) {
					if (*regs[n] >= CIR_VIRTUAL) {
						*regs[n] = ranges[*regs[n] - CIR_VIRTUAL].color;
					}
				}
				if ((inst->dst >= CREG_RS0) && (inst->dst < (CREG_RS0 + 10)) && (((usable >> inst->dst) & 1) != 0)) {
					code->savedRegs |= 1u << inst->dst;
				}
			}
			return (true);
		}
		if (spills.empty()) {
			return (false);
		}
		Spill(code, &spills, &added);
	}
	return (false);
}

}	// c
}	// c62dev
