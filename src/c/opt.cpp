//--------------------------------------------------------------------------------------------------
// File		: opt.cpp
// Desc		: huzc の最適化。opt.h の説明の順に、呼ぶところと、4 から 8
//--------------------------------------------------------------------------------------------------
#include "opt.h"
#include "flow.h"

namespace c62dev {
namespace c {

#define	COPT_HOIST_MAX		(5)			// 1つのループから、外に出す数の上限。レジスタが足りなくならないように
#define	COPT_LIVE_MAX		(12)		// ループの入り口で使っているレジスタが、これより多ければ、外に出さない
#define	COPT_JOIN_MAX		(200)		// 写す命令から、さかのぼって調べる数の上限
#define	COPT_LOOP_MAX		(200)		// ループを調べる回数の上限

// 仮のレジスタを、使っているところと、書いているところ
struct REGUSE {
	int		uses;
	int		defs;
	size_t	lastUse;		// 命令の番号。uses が 1 なら、使っているところ
	size_t	lastDef;
};

// ループ。命令の番号
struct LOOP {
	size_t	top;			// ラベル
	size_t	bottom;			// 戻る分岐
	size_t	entry;			// 外に出した命令を置くところ
	int		live;			// 入り口で使っているレジスタの数
};

//--------------------------------------------------------------------------------------------------
// CountUses
// Desc		: 仮のレジスタを、使っているところを数える
// Param	: 関数
//			: 格納先。番号は、仮のレジスタの番号 - CIR_VIRTUAL
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void CountUses(const CODE *code, std::vector<REGUSE> *uses)
{
	REGUSE none = { 0, 0, 0, 0 };
	std::vector<int> regs;
	uses->assign((size_t)(code->nextReg - CIR_VIRTUAL), none);
	for (size_t i = 0; i < code->insts.size(); i++) {
		regs.clear();
		usedRegs(&code->insts[i], &regs);
		for (size_t n = 0; n < regs.size(); n++) {
			if (regs[n] >= CIR_VIRTUAL) {
				REGUSE *u = &(*uses)[regs[n] - CIR_VIRTUAL];
				u->uses++;
				u->lastUse = i;
			}
		}
		int d = definedReg(&code->insts[i]);
		if (d >= CIR_VIRTUAL) {
			(*uses)[d - CIR_VIRTUAL].defs++;
			(*uses)[d - CIR_VIRTUAL].lastDef = i;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// HasEffect
// Desc		: 結果を使わなくても、消してはいけない命令か
// Param	: 命令
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool HasEffect(const INST *inst)
{
	switch (inst->op) {
	case CIR_SET:
	case CIR_MOVE:
	case CIR_ADDRESS:
	case CIR_HIGH:
	case CIR_CALC:
	case CIR_CALC3:
	case CIR_EXTEND:
	case CIR_TO_FLOAT:
	case CIR_TO_INT:
		return (inst->dst < CIR_VIRTUAL);
	case CIR_LOAD:
		return ((inst->dst < CIR_VIRTUAL) || inst->isVolatile);
	default:
		return (true);
	}
}
//--------------------------------------------------------------------------------------------------
// RemoveDead
// Desc		: 結果を使わない命令を消す
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void RemoveDead(CODE *code)
{
	std::vector<BLOCK> blocks;
	std::vector<int> regs;
	bool changed = true;
	while (changed) {
		changed = false;
		blocks.clear();
		makeBlocks(code, &blocks);
		findLive(code, &blocks);
		std::vector<bool> dead(code->insts.size(), false);
		for (size_t k = 0; k < blocks.size(); k++) {
			BITS live = blocks[k].liveOut;
			for (size_t i = blocks[k].last + 1; i > blocks[k].first; i--) {
				const INST *inst = &code->insts[i - 1];
				int d = definedReg(inst);
				if (!HasEffect(inst) && !isLive(&live, d)) {
					dead[i - 1] = true;
					changed = true;
					continue;
				}
				if (d >= CIR_VIRTUAL) {
					live[(d - CIR_VIRTUAL) / 64] &= ~(1ull << ((d - CIR_VIRTUAL) % 64));
				}
				regs.clear();
				usedRegs(inst, &regs);
				for (size_t n = 0; n < regs.size(); n++) {
					if (regs[n] >= CIR_VIRTUAL) {
						live[(regs[n] - CIR_VIRTUAL) / 64] |= 1ull << ((regs[n] - CIR_VIRTUAL) % 64);
					}
				}
			}
		}
		size_t n = 0;
		for (size_t i = 0; i < code->insts.size(); i++) {
			if (!dead[i]) {
				code->insts[n++] = code->insts[i];
			}
		}
		code->insts.resize(n, emptyInst(CIR_LINE));
	}
}
//--------------------------------------------------------------------------------------------------
// FoldAddress
// Desc		: 変数の番地を作ってから読み書きするところを、番地の下の16ビットを、読み書きの命令に入れた形にする
//			: 番地を、全部「足す数が 0 の場所」として使っているときだけ
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void FoldAddress(CODE *code)
{
	std::vector<REGUSE> uses;
	CountUses(code, &uses);
	std::vector<int> count(uses.size(), 0);
	for (size_t i = 0; i < code->insts.size(); i++) {
		const PLACE *p = &code->insts[i].place;
		if ((p->kind == CPLACE_REG) && (p->reg >= CIR_VIRTUAL) && (p->offset == 0) && (code->insts[i].op != CIR_ADDRESS)) {
			count[p->reg - CIR_VIRTUAL]++;
		}
	}
	for (size_t i = 0; i < code->insts.size(); i++) {
		PLACE *p = &code->insts[i].place;
		if ((p->kind != CPLACE_REG) || (p->reg < CIR_VIRTUAL) || (code->insts[i].op == CIR_ADDRESS)) {
			continue;
		}
		const REGUSE *u = &uses[p->reg - CIR_VIRTUAL];
		if ((u->defs != 1) || (u->uses != count[p->reg - CIR_VIRTUAL])) {
			continue;
		}
		const INST *def = &code->insts[u->lastDef];
		if ((def->op != CIR_ADDRESS) || (def->place.kind == CPLACE_REG) || (def->place.kind == CPLACE_OUT)) {
			continue;
		}
		if ((def->place.kind == CPLACE_LOW) && ((def->place.reg < CIR_VIRTUAL) || (uses[def->place.reg - CIR_VIRTUAL].defs != 1))) {
			continue;
		}
		*p = def->place;
	}
}
//--------------------------------------------------------------------------------------------------
// SkipExtend
// Desc		: 符号なしで読んだあと、すぐに下のほうだけを使うなら、読むときに切り詰めない（ld のあとの andi が要らなくなる）
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void SkipExtend(CODE *code)
{
	std::vector<REGUSE> uses;
	CountUses(code, &uses);
	for (size_t i = 0; i < code->insts.size(); i++) {
		INST *load = &code->insts[i];
		if ((load->op != CIR_LOAD) || load->isSigned || (load->size == 4) || (load->dst < CIR_VIRTUAL)) {
			continue;
		}
		const REGUSE *u = &uses[load->dst - CIR_VIRTUAL];
		if ((u->uses != 1) || (u->defs != 1)) {
			continue;
		}
		const INST *use = &code->insts[u->lastUse];
		u32 mask = (load->size == 1) ? 0xFF : 0xFFFF;
		bool isValue = use->a.isReg && (use->a.reg == load->dst);
		if ((isValue && ((use->op == CIR_STORE) || (use->op == CIR_OUT) || (use->op == CIR_EXTEND)) && (use->size <= load->size)) ||
			(isValue && (use->op == CIR_CALC3) && (use->calc == CCALC_AND) && (((u32)use->b.value & ~mask) == 0))) {
			load->isSigned = true;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// FindLoops
// Desc		: 命令を外に出せるループを探す。中に関数の呼び出しがなく、入り口が1つのもの
// Param	: 関数
//			: 格納先。小さいものから
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void FindLoops(const CODE *code, std::vector<LOOP> *loops)
{
	std::vector<BLOCK> blocks;
	makeBlocks(code, &blocks);
	findLive(code, &blocks);
	loops->clear();
	for (size_t k = 0; k < blocks.size(); k++) {
		int h = blocks[k].next[1];
		if ((h < 1) || ((size_t)h > k)) {
			continue;
		}
		// h から k までが、ループの中
		bool ok = true;
		int entries = 0;
		for (size_t n = 0; ok && (n < blocks.size()); n++) {
			bool inside = (n >= (size_t)h) && (n <= k);
			for (int e = 0; !inside && (e < 2); e++) {
				if ((blocks[n].next[e] >= h) && ((size_t)blocks[n].next[e] <= k)) {
					// 入り口は、すぐ前のかたまりからだけ
					entries++;
					ok = ((int)n == h - 1);
				}
			}
		}
		for (size_t i = blocks[h].first; ok && (i <= blocks[k].last); i++) {
			ok = !isClobber(&code->insts[i]);
		}
		if (!ok || (entries == 0)) {
			continue;
		}
		LOOP l;
		l.top = blocks[h].first;
		l.bottom = blocks[k].last;
		const BLOCK *before = &blocks[h - 1];
		bool isJump = (code->insts[before->last].op == CIR_JUMP) || (code->insts[before->last].op == CIR_BRANCH);
		l.entry = isJump ? before->last : l.top;
		l.live = 0;
		for (int r = CIR_VIRTUAL; r < code->nextReg; r++) {
			l.live += isLive(&before->liveOut, r) ? 1 : 0;
		}
		size_t at = loops->size();
		while ((at > 0) && ((l.bottom - l.top) < ((*loops)[at - 1].bottom - (*loops)[at - 1].top))) {
			at--;
		}
		loops->insert(loops->begin() + (long)at, l);
	}
}
//--------------------------------------------------------------------------------------------------
// CanHoist
// Desc		: ループの外に出してよく、出すと得をする命令か
// Param	: 命令
//			: 使っているところ
//			: ループ
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool CanHoist(const INST *inst, const std::vector<REGUSE> *uses, const LOOP *l)
{
	if ((inst->dst < CIR_VIRTUAL) || ((*uses)[inst->dst - CIR_VIRTUAL].defs != 1)) {
		return (false);
	}
	if (inst->op == CIR_MOVE) {
		return (!inst->a.isReg && ((inst->a.value < -16) || (inst->a.value > 15)));
	}
	if (inst->op == CIR_HIGH) {
		return (true);
	}
	if (inst->op != CIR_ADDRESS) {
		return (false);
	}
	if (inst->place.kind == CPLACE_LOW) {
		if (inst->place.reg < CIR_VIRTUAL) {
			return (false);
		}
		const REGUSE *u = &(*uses)[inst->place.reg - CIR_VIRTUAL];
		return ((u->defs == 1) && ((u->lastDef < l->top) || (u->lastDef > l->bottom)));
	}
	return (inst->place.kind != CPLACE_REG);
}
//--------------------------------------------------------------------------------------------------
// Hoist
// Desc		: 番地と定数を作る命令を、ループの外に出す
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void Hoist(CODE *code)
{
	std::vector<LOOP> loops;
	std::vector<REGUSE> uses;
	FindLoops(code, &loops);
	std::vector<int> moved(loops.size(), 0);
	size_t n = 0;
	for (int round = 0; (n < loops.size()) && (round < COPT_LOOP_MAX); round++) {
		const LOOP l = loops[n];
		CountUses(code, &uses);
		size_t found = l.bottom + 1;
		for (size_t i = l.top; (i <= l.bottom) && (found > l.bottom); i++) {
			if (CanHoist(&code->insts[i], &uses, &l)) {
				found = i;
			}
		}
		if ((found > l.bottom) || (moved[n] >= COPT_HOIST_MAX) || ((l.live + moved[n]) >= COPT_LIVE_MAX)) {
			n++;
			continue;
		}
		INST inst = code->insts[found];
		code->insts.erase(code->insts.begin() + (long)found);
		code->insts.insert(code->insts.begin() + (long)l.entry, inst);
		moved[n]++;
		// 後ろへずれた分を直す。命令の数は変わらないので、ずれるのは、入り口から、元の場所まで
		for (size_t i = 0; i < loops.size(); i++) {
			size_t *const places[] = { &loops[i].top, &loops[i].bottom, &loops[i].entry };
			for (int k = 0; k < 3; k++) {
				if ((*places[k] >= l.entry) && (*places[k] < found)) {
					(*places[k])++;
				}
			}
		}
	}
}

//--------------------------------------------------------------------------------------------------
// UseThree
// Desc		: 写してから定数を足すところを、1つの命令（addi）にする
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void UseThree(CODE *code)
{
	std::vector<INST> out;
	for (size_t i = 0; i < code->insts.size(); i++) {
		INST inst = code->insts[i];
		size_t last = out.size();
		while ((last > 0) && (out[last - 1].op == CIR_LINE)) {
			last--;
		}
		const INST *move = (last > 0) ? &out[last - 1] : nullptr;
		if ((inst.op == CIR_CALC) && (inst.calc == CCALC_ADD) && !inst.b.isReg && (move != nullptr) && (move->op == CIR_MOVE) && move->a.isReg && (move->dst == inst.dst)) {
			inst.op = CIR_CALC3;
			inst.a = move->a;
			out.erase(out.begin() + (long)last - 1);
		}
		out.push_back(inst);
	}
	code->insts.swap(out);
}
//--------------------------------------------------------------------------------------------------
// IsTouched
// Desc		: 命令が、そのレジスタを読むか、書くか
// Param	: 命令
//			: レジスタ
//			: 読むだけなら、数えない
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool IsTouched(const INST *inst, int reg, bool ignoreUse)
{
	std::vector<int> regs;
	if (definedReg(inst) == reg) {
		return (true);
	}
	usedRegs(inst, &regs);
	for (size_t i = 0; !ignoreUse && (i < regs.size()); i++) {
		if (regs[i] == reg) {
			return (true);
		}
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// JoinMoves
// Desc		: 計算してから、別のレジスタに写すところを、初めから写す先で計算する
//			: 写す先が、その間に使われていないときだけ
//			: 割り当てに使う本物のレジスタ（rg、rs）には、ほかの値が入るかもしれないので、しない
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void JoinMoves(CODE *code)
{
	std::vector<REGUSE> uses;
	CountUses(code, &uses);
	std::vector<bool> dead(code->insts.size(), false);
	for (size_t i = 0; i < code->insts.size(); i++) {
		const INST *move = &code->insts[i];
		int to = move->dst;
		int from = move->a.reg;
		if ((move->op != CIR_MOVE) || !move->a.isReg || (from < CIR_VIRTUAL) || (to == from) || ((to < CIR_VIRTUAL) && ((to < CREG_RA0) || (to >= CREG_RG0)))) {
			continue;
		}
		// from を使うところと書くところが、全部、ここまでのひと続きの中にあること
		int rest = uses[from - CIR_VIRTUAL].uses + uses[from - CIR_VIRTUAL].defs - 1;
		size_t first = i;
		bool ok = true;
		for (size_t k = i; ok && (rest > 0) && (k > 0) && ((i - k) < COPT_JOIN_MAX); k--) {
			const INST *inst = &code->insts[k - 1];
			if (dead[k - 1]) {
				continue;
			}
			std::vector<int> regs;
			usedRegs(inst, &regs);
			for (size_t n = 0; n < regs.size(); n++) {
				rest -= (regs[n] == from) ? 1 : 0;
			}
			rest -= (definedReg(inst) == from) ? 1 : 0;
			ok = (inst->op != CIR_LABEL) && (inst->op != CIR_JUMP) && (inst->op != CIR_BRANCH) && !isClobber(inst) && !IsTouched(inst, to, rest == 0);
			first = k - 1;
		}
		if (!ok || (rest != 0) || (first == i) || (definedReg(&code->insts[first]) != from)) {
			continue;
		}
		if ((code->insts[first].op == CIR_CALC) && (code->insts[first].calc != CCALC_NOT)) {
			continue;			// 初めて書くところが、前の値を読む（値のない変数）
		}
		for (size_t k = first; k <= i; k++) {
			INST *inst = &code->insts[k];
			if (dead[k]) {
				continue;
			}
			replaceReg(inst, from, to, true, true);
			if ((inst->op == CIR_MOVE) && inst->a.isReg && (inst->a.reg == inst->dst)) {
				*inst = emptyInst(CIR_LINE);
				dead[k] = true;
			}
		}
		CountUses(code, &uses);			// to を使う数が変わる
	}
	size_t n = 0;
	for (size_t i = 0; i < code->insts.size(); i++) {
		if (!dead[i]) {
			code->insts[n++] = code->insts[i];
		}
	}
	code->insts.resize(n, emptyInst(CIR_LINE));
}
//--------------------------------------------------------------------------------------------------
// KeepParams
// Desc		: 関数を呼ばない関数では、引数を、来たときのレジスタ（ra0-ra3）に置いたままにする
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void KeepParams(CODE *code)
{
	int count[CREG_RG0] = { 0 };
	for (size_t i = 0; i < code->insts.size(); i++) {
		const INST *inst = &code->insts[i];
		if (isClobber(inst)) {
			return;
		}
		for (int r = CREG_RA0; r < CREG_RG0; r++) {
			count[r] += IsTouched(inst, r, false) ? 1 : 0;
		}
	}
	size_t n = 0;
	for (size_t i = 0; i < code->insts.size(); i++) {
		const INST inst = code->insts[i];
		int from = inst.a.reg;
		if ((inst.op == CIR_MOVE) && inst.a.isReg && (from >= CREG_RA0) && (from < CREG_RG0) && (count[from] == 1) && (inst.dst >= CIR_VIRTUAL) && ((code->reserved >> from & 1) == 0)) {
			// 入り口の、引数を写す命令。ループの中にはない
			for (size_t k = 0; k < code->insts.size(); k++) {
				replaceReg(&code->insts[k], inst.dst, from, true, true);
			}
			count[from]++;			// 次からの写す命令は、入り口のものではない
			continue;
		}
		code->insts[n++] = code->insts[i];
	}
	code->insts.resize(n, emptyInst(CIR_LINE));
}

//--------------------------------------------------------------------------------------------------
// optimize
// Desc		: 最適化する
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void optimize(CODE *code)
{
	u32 flags = code->function->body->optimize;
	if (((flags & COPT_COPY) == 0) || ((flags & COPT_DEAD) == 0)) {
		return;
	}
	combineValues(code);
	reduceCalc(code);
	RemoveDead(code);
	combineValues(code);
	reduceCalc(code);
	RemoveDead(code);
	FoldAddress(code);
	SkipExtend(code);
	RemoveDead(code);
	UseThree(code);
	JoinMoves(code);
	Hoist(code);
	KeepParams(code);
}

}	// c
}	// c62dev
