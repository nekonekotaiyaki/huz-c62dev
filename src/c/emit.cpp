//--------------------------------------------------------------------------------------------------
// File		: emit.cpp
// Desc		: huzc の出力のうち、関数
//--------------------------------------------------------------------------------------------------
#include "emit.h"
#include <stdio.h>
#include <map>
#include "opt.h"
#include "parser.h"
#include "regalloc.h"

namespace c62dev {
namespace c {

static const char *const CondNames[] = { "eq", "ne", "lt", "ge", "gt", "le", "lo", "hs", "hi", "ls" };

//--------------------------------------------------------------------------------------------------
// Hex
// Desc		: 16進の定数の文字
// Param	: 値
// Return	: 文字
//--------------------------------------------------------------------------------------------------
static std::string Hex(u32 value)
{
	char buf[16];
	snprintf(buf, sizeof(buf), "$%x", value);
	return (buf);
}
//--------------------------------------------------------------------------------------------------
// IsShort
// Desc		: 命令の16ビットの定数に入るか
// Param	: 値
// Return	: 入るなら true
//--------------------------------------------------------------------------------------------------
static bool IsShort(s32 value)
{
	return ((value >= -32768) && (value <= 32767));
}
//--------------------------------------------------------------------------------------------------
// SystemName
// Desc		: システムレジスタの名前
// Param	: 番号
// Return	: 名前
//--------------------------------------------------------------------------------------------------
static std::string SystemName(u32 number)
{
	static const char *const Names[] = { "eipc", "eipsw", "fepc", "fepsw", "ecr", "psw", "pir", "tkcw" };
	return ((number < 8) ? Names[number] : ((number == 24) ? "chcw" : "adtre"));
}

//--------------------------------------------------------------------------------------------------
// Emitter
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
Emitter::Emitter(UNIT *unit, MessageList *messages)
	: mUnit(unit)
	, mMessages(messages)
	, mGenerator(unit)
	, mExpr(unit, messages)
	, mOut(nullptr)
	, mCode(nullptr)
	, mFrameSize(0)
	, mSaveOffset(0)
{
}
//--------------------------------------------------------------------------------------------------
// ~Emitter
// Desc		: デストラクタ
//--------------------------------------------------------------------------------------------------
Emitter::~Emitter()
{
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: ソースを作る
// Param	: 格納先
//			: 同じ文字列をまとめるなら true
// Return	: エラーがなければ true
//--------------------------------------------------------------------------------------------------
bool Emitter::run(std::string *out, bool mergeStrings)
{
	mOut = out;
	out->clear();
	if (mergeStrings) {
		MergeStrings();
	}
	Header();
	Variables();
	for (size_t i = 0; i < mUnit->items.size(); i++) {
		const CITEM *item = &mUnit->items[i];
		if (item->kind == CITEM_FUNCTION) {
			Function(item->function);
		}
		else if (item->kind == CITEM_ASM) {
			std::string code = "cseg";
			Segment(&code);
			*mOut += item->text;
			// #asm の中で、セグメントを変えているかもしれない 
			mSegment.clear();
		}
	}
	const std::vector<SYMBOL *> *lists[] = { &mUnit->strings, mGenerator.constants(), mGenerator.buffers() };
	for (int k = 0; k < 3; k++) {
		for (size_t i = 0; i < lists[k]->size(); i++) {
			const SYMBOL *s = (*lists[k])[i];
			if ((k == 0) && (!s->addressTaken || (mSameStrings.count(s) != 0))) {
				continue;
			}
			Variable(s, (k == 2) ? &s->segments->bss : &s->segments->code, (k == 0) ? 1 : 4);
		}
	}
	std::string code = "cseg";
	Segment(&code);
	mOut = nullptr;
	return (mMessages->errorCount() == 0);
}

//--------------------------------------------------------------------------------------------------
// Op
// Desc		: 命令を1つ書く
// Param	: バイト数
//			: 命令（名前と、タブと、オペランド）
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Op(u32 size, const std::string &text)
{
	TEXTLINE l = { text, size, -1, false, -1, false };
	mLines.push_back(l);
}
//--------------------------------------------------------------------------------------------------
// OperandText
// Desc		: レジスタか、短い定数の文字
// Param	: オペランド
// Return	: 文字
//--------------------------------------------------------------------------------------------------
std::string Emitter::OperandText(const OPERAND *x) const
{
	return (x->isReg ? std::string(Registers[x->reg]) : ("#" + Hex((u32)x->value)));
}
//--------------------------------------------------------------------------------------------------
// Constant
// Desc		: レジスタに、定数を入れる
// Param	: レジスタ
//			: 値
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Constant(int reg, s32 value)
{
	std::string name = Registers[reg];
	if (value == 0) {
		Op(2, "mov\tzero," + name);
	}
	else if ((value >= -16) && (value <= 15)) {
		Op(2, "mov\t#" + Hex((u32)value) + "," + name);
	}
	else if (IsShort(value)) {
		Op(4, "movea\t#" + Hex((u32)value) + ",zero," + name);
	}
	else if ((value & 0xFFFF) == 0) {
		Op(4, "movhi\t#hi(" + Hex((u32)value) + "),zero," + name);
	}
	else {
		Op(4, "movhi\t#hi1(" + Hex((u32)value) + "),zero," + name);
		Op(4, "movea\t#lo(" + Hex((u32)value) + ")," + name + "," + name);
	}
}
//--------------------------------------------------------------------------------------------------
// AddTo
// Desc		: レジスタに定数を足して、別のレジスタに入れる
// Param	: 入れるレジスタ
//			: 元のレジスタ
//			: 足す値
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::AddTo(int dst, int reg, s32 value)
{
	std::string to = Registers[dst];
	std::string from = Registers[reg];
	if (value == 0) {
		if (dst != reg) {
			Op(2, "mov\t" + from + "," + to);
		}
	}
	else if ((dst == reg) && (value >= -16) && (value <= 15)) {
		Op(2, "add\t#" + Hex((u32)value) + "," + to);
	}
	else if (IsShort(value)) {
		Op(4, "addi\t#" + Hex((u32)value) + "," + from + "," + to);
	}
	else {
		// 途中で sp を変えると、割り込みに壊されるので、at で作ってから入れる 
		Op(4, "movhi\t#hi1(" + Hex((u32)value) + ")," + from + ",at");
		Op(4, "movea\t#lo(" + Hex((u32)value) + "),at," + to);
	}
}
//--------------------------------------------------------------------------------------------------
// MemoryText
// Desc		: メモリーのオペランドの文字。遠い場所なら、at に番地を作る命令を書く
// Param	: 場所
// Return	: 文字
//--------------------------------------------------------------------------------------------------
std::string Emitter::MemoryText(const PLACE *place)
{
	int reg = CREG_SP;
	s32 offset = place->offset;
	switch (place->kind) {
	case CPLACE_LOW:
		return ("lo(" + PlaceName(place->symbol, offset) + ")(" + Registers[place->reg] + ")");
	case CPLACE_NEAR:
		return (PlaceName(place->symbol, offset) + "(gp)");
	case CPLACE_ZERO:
		return (PlaceName(place->symbol, offset) + "(zero)");
	case CPLACE_FRAME:
		offset += mCode->slots[place->slot].offset;
		break;
	case CPLACE_IN:
		offset += mFrameSize;
		break;
	case CPLACE_REG:
		reg = place->reg;
		break;
	default:
		break;
	}
	if (!IsShort(offset)) {
		s32 low = (s16)(offset & 0xFFFF);
		Op(4, "movhi\t#hi1(" + Hex((u32)offset) + ")," + Registers[reg] + ",at");
		reg = CREG_AT;
		offset = low;
	}
	return (Hex((u32)offset) + "(" + Registers[reg] + ")");
}
//--------------------------------------------------------------------------------------------------
// AddressInst
// Desc		: 番地をレジスタに入れる命令
// Param	: 命令
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::AddressInst(const INST *i)
{
	const PLACE *p = &i->place;
	std::string dst = Registers[i->dst];
	switch (p->kind) {
	case CPLACE_LOW:
		Op(4, "movea\t#lo(" + PlaceName(p->symbol, p->offset) + ")," + Registers[p->reg] + "," + dst);
		break;
	case CPLACE_NEAR:
		Op(4, "movea\t#" + PlaceName(p->symbol, p->offset) + ",gp," + dst);
		break;
	case CPLACE_ZERO:
		Op(4, "movea\t#" + PlaceName(p->symbol, p->offset) + ",zero," + dst);
		break;
	case CPLACE_FRAME:
		AddTo(i->dst, CREG_SP, p->offset + mCode->slots[p->slot].offset);
		break;
	case CPLACE_IN:
		AddTo(i->dst, CREG_SP, p->offset + mFrameSize);
		break;
	case CPLACE_REG:
		AddTo(i->dst, p->reg, p->offset);
		break;
	default:
		AddTo(i->dst, CREG_SP, p->offset);
		break;
	}
}
//--------------------------------------------------------------------------------------------------
// CalcInst
// Desc		: 計算の命令
// Param	: 命令
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::CalcInst(const INST *i)
{
	static const char *const Names[] = {
		"add", "sub", "mul", "div", "divu", "div", "divu", "and", "or", "xor", "shl", "shr", "sar", "not", "mul", "mulu", "addf.s", "subf.s", "mulf.s", "divf.s",
	};
	std::string dst = Registers[i->dst];
	Op((i->calc >= CCALC_FADD) ? 4 : 2, std::string(Names[i->calc]) + "\t" + OperandText(&i->b) + "," + dst);
	if ((i->calc == CCALC_MOD) || (i->calc == CCALC_MODU) || (i->calc == CCALC_MULH) || (i->calc == CCALC_MULHU)) {
		// 余りと、掛け算の上の32ビットは、ut（r30）に入る
		Op(2, "mov\tut," + dst);
	}
}
//--------------------------------------------------------------------------------------------------
// Compare
// Desc		: 比べる命令
// Param	: 命令
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Compare(const INST *i)
{
	Op(i->isFloat ? 4 : 2, std::string(i->isFloat ? "cmpf.s\t" : "cmp\t") + OperandText(&i->b) + "," + OperandText(&i->a));
}
//--------------------------------------------------------------------------------------------------
// CallInst
// Desc		: 関数を呼ぶ命令
// Param	: 命令
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::CallInst(const INST *i)
{
	if (i->symbol != nullptr) {
		Op(4, "jal\t" + NameOf(i->symbol));
		return;
	}
	// jmp には、戻り先を入れる働きがない。すぐ次に jal して、link を jmp の次に直す（fxcc と同じ） 
	int next = mGenerator.newLabel();
	Op(4, "jal\t@L" + std::to_string(next));
	TEXTLINE l = { std::string(), 0, next, false, -1, false };
	mLines.push_back(l);
	Op(2, "add\t#$4,link");
	Op(2, std::string("jmp\t") + Registers[i->a.reg]);
}
//--------------------------------------------------------------------------------------------------
// Inst
// Desc		: 中間の命令を、V810 の命令にする
// Param	: 命令
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Inst(const INST *i)
{
	std::string dst = (i->dst >= 0) ? Registers[i->dst] : "";
	std::string a = i->a.isReg ? Registers[i->a.reg] : "";
	const char *suffix = (i->size == 1) ? "b" : ((i->size == 2) ? "h" : "w");
	switch (i->op) {
	case CIR_LABEL:
	case CIR_JUMP: {
		TEXTLINE l = { std::string(), (i->op == CIR_JUMP) ? 2u : 0u, i->label, (i->op == CIR_JUMP), -1, false };
		mLines.push_back(l);
		break;
	}
	case CIR_BRANCH: {
		Compare(i);
		TEXTLINE l = { std::string(), 2, i->label, true, i->cond, false };
		mLines.push_back(l);
		break;
	}
	case CIR_SET:
		Compare(i);
		Op(2, std::string("setf") + CondNames[i->cond] + "\t" + dst);
		break;
	case CIR_MOVE:
		if (!i->a.isReg) {
			Constant(i->dst, i->a.value);
		}
		else if (i->a.reg != i->dst) {
			Op(2, "mov\t" + a + "," + dst);
		}
		break;
	case CIR_ADDRESS:
		AddressInst(i);
		break;
	case CIR_HIGH:
		Op(4, "movhi\t#hi1(" + PlaceName(i->place.symbol, i->place.offset) + "),zero," + dst);
		break;
	case CIR_LOAD:
		Op(4, std::string("ld.") + suffix + "\t" + MemoryText(&i->place) + "," + dst);
		if (!i->isSigned && (i->size < 4)) {
			Op(4, std::string("andi\t#") + ((i->size == 1) ? "$ff," : "$ffff,") + dst + "," + dst);
		}
		break;
	case CIR_STORE: {
		std::string memory = MemoryText(&i->place);
		Op(4, std::string("st.") + suffix + "\t" + a + "," + memory);
		break;
	}
	case CIR_CALC:
		CalcInst(i);
		break;
	case CIR_CALC3: {
		if ((i->calc == CCALC_ADD) && (i->a.reg == i->dst)) {
			AddTo(i->dst, i->dst, i->b.value);		// 小さい数なら、2バイトの add になる
			break;
		}
		static const char *const Names[] = { "addi", "", "", "", "", "", "", "andi", "ori", "xori" };
		Op(4, std::string(Names[i->calc]) + "\t#" + Hex((u32)i->b.value) + "," + a + "," + dst);
		break;
	}
	case CIR_EXTEND: {
		std::string count = (i->size == 1) ? "#$18," : "#$10,";
		if (!i->isSigned) {
			Op(4, std::string("andi\t#") + ((i->size == 1) ? "$ff," : "$ffff,") + a + "," + dst);
			break;
		}
		if (i->a.reg != i->dst) {
			Op(2, "mov\t" + a + "," + dst);
		}
		Op(2, "shl\t" + count + dst);
		Op(2, "sar\t" + count + dst);
		break;
	}
	case CIR_TO_FLOAT:
		Op(4, "cvt.ws\t" + a + "," + dst);
		break;
	case CIR_TO_INT:
		Op(4, "trnc.sw\t" + a + "," + dst);
		break;
	case CIR_CALL:
		CallInst(i);
		break;
	case CIR_IN:
		Op(4, std::string("in.") + suffix + "\t" + MemoryText(&i->place) + "," + dst);
		break;
	case CIR_OUT: {
		std::string memory = MemoryText(&i->place);
		Op(4, std::string("out.") + suffix + "\t" + a + "," + memory);
		break;
	}
	case CIR_READ_SYSTEM:
		Op(2, "stsr\t" + SystemName(i->value) + "," + dst);
		break;
	case CIR_WRITE_SYSTEM:
		Op(2, "ldsr\t" + a + "," + SystemName(i->value));
		break;
	case CIR_ASM: {
		// 大きさが分からないので、分岐が必ず届く形になるように、大きく見る 
		TEXTLINE l = { *i->text, 0x10000, -2, false, -1, false };
		mLines.push_back(l);
		break;
	}
	case CIR_LINE: {
		TEXTLINE l = { "# line " + std::to_string(i->value) + "\n", 0, -2, false, -1, false };
		mLines.push_back(l);
		break;
	}
	}
}
//--------------------------------------------------------------------------------------------------
// Cleanup
// Desc		: 決して来ない命令と、次に行くだけの分岐を取り除く
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Cleanup(CODE *code) const
{
	std::vector<INST> out;
	bool dead = false;
	for (size_t i = 0; i < code->insts.size(); i++) {
		const INST *inst = &code->insts[i];
		if (inst->op == CIR_LABEL) {
			dead = false;
		}
		else if (inst->op == CIR_ASM) {
			// #asm の中のラベルに、別の #asm から飛んでくることもある 
			dead = false;
		}
		if (dead) {
			continue;
		}
		if ((inst->op == CIR_JUMP) || (inst->op == CIR_BRANCH)) {
			size_t k = i + 1;
			bool next = false;
			while ((k < code->insts.size()) && ((code->insts[k].op == CIR_LABEL) || (code->insts[k].op == CIR_LINE))) {
				next = next || ((code->insts[k].op == CIR_LABEL) && (code->insts[k].label == inst->label));
				k++;
			}
			if (next && (inst->op == CIR_JUMP)) {
				continue;
			}
		}
		out.push_back(*inst);
		dead = (inst->op == CIR_JUMP);
	}
	code->insts.swap(out);
}
//--------------------------------------------------------------------------------------------------
// Layout
// Desc		: スタックの場所を決める
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Layout(CODE *code)
{
	bool useHome = code->function->symbol->type->variadic;
	std::vector<bool> used(code->slots.size(), false);
	for (size_t i = 0; i < code->insts.size(); i++) {
		const PLACE *p = &code->insts[i].place;
		useHome = useHome || ((p->kind == CPLACE_IN) && (p->offset < 0));
		if (p->kind == CPLACE_FRAME) {
			used[p->slot] = true;
		}
	}
	s32 offset = (s32)code->outSize;
	for (size_t i = 0; i < code->slots.size(); i++) {
		SLOT *s = &code->slots[i];
		if (!used[i]) {
			continue;
		}
		s->offset = offset;
		offset += (s32)((s->size + 3) & ~3u);
	}
	mSaveOffset = offset;
	for (int r = 0; r < 32; r++) {
		offset += (((code->savedRegs >> r) & 1) != 0) ? 4 : 0;
	}
	offset += code->hasCall ? 4 : 0;
	mFrameSize = offset + (useHome ? (s32)code->homeSize : 0);
}
//--------------------------------------------------------------------------------------------------
// Prologue
// Desc		: 関数の入り口。スタックを取って、レジスタを退避する
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Prologue(const CODE *code)
{
	AddTo(CREG_SP, CREG_SP, -mFrameSize);
	PLACE p = { CPLACE_OUT, 0, nullptr, 0, mSaveOffset };
	u32 saves = code->savedRegs | (code->hasCall ? (1u << CREG_LINK) : 0);
	for (int r = 0; r < 32; r++) {
		if (((saves >> r) & 1) != 0) {
			std::string memory = MemoryText(&p);
			Op(4, std::string("st.w\t") + Registers[r] + "," + memory);
			p.offset += 4;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// Epilogue
// Desc		: 関数の出口
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Epilogue(const CODE *code)
{
	PLACE p = { CPLACE_OUT, 0, nullptr, 0, mSaveOffset };
	u32 saves = code->savedRegs | (code->hasCall ? (1u << CREG_LINK) : 0);
	for (int r = 0; r < 32; r++) {
		if (((saves >> r) & 1) != 0) {
			std::string memory = MemoryText(&p);
			Op(4, "ld.w\t" + memory + "," + Registers[r]);
			p.offset += 4;
		}
	}
	AddTo(CREG_SP, CREG_SP, mFrameSize);
	Op(2, code->function->symbol->interrupt ? "reti\t" : "rts\t");
}
//--------------------------------------------------------------------------------------------------
// Flush
// Desc		: 分岐が届くかを調べてから、たまった命令を書き出す
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Flush()
{
	bool changed = true;
	std::map<int, u32> labels;
	std::map<int, bool> targets;
	while (changed) {
		u32 pos = 0;
		changed = false;
		for (size_t i = 0; i < mLines.size(); i++) {
			const TEXTLINE *l = &mLines[i];
			if (l->isBranch) {
				targets[l->label] = true;
			}
			else if (l->label >= 0) {
				labels[l->label] = pos;
			}
			pos += l->size;
		}
		pos = 0;
		for (size_t i = 0; i < mLines.size(); i++) {
			TEXTLINE *l = &mLines[i];
			if (l->isBranch && !l->isLong) {
				s64 distance = (s64)labels[l->label] - (s64)pos;
				if ((distance < -256) || (distance > 254)) {
					l->isLong = true;
					l->size = (l->cond < 0) ? 4 : 6;
					changed = true;
				}
			}
			pos += l->size;
		}
	}
	for (size_t i = 0; i < mLines.size(); i++) {
		const TEXTLINE *l = &mLines[i];
		std::string label = "@L" + std::to_string(l->label);
		if (l->label == -2) {
			*mOut += l->text;
		}
		else if (l->isBranch) {
			if (l->isLong && (l->cond >= 0)) {
				std::string skip = "@L" + std::to_string(mGenerator.newLabel());
				*mOut += std::string("\tb") + CondNames[l->cond ^ 1] + "\t" + skip + "\n\tjr\t" + label + "\n" + skip + ":\n";
			}
			else {
				*mOut += "\t" + std::string(l->isLong ? "jr" : ((l->cond < 0) ? "bra" : (std::string("b") + CondNames[l->cond]))) + "\t" + label + "\n";
			}
		}
		else if (l->label >= 0) {
			// 使っていないラベルは、書かない。jal の次のラベルは、文字の中で使っている 
			if ((targets.count(l->label) != 0) || ((i > 0) && (mLines[i - 1].text == ("jal\t" + label)))) {
				*mOut += label + ":\n";
			}
		}
		else {
			*mOut += "\t" + l->text + "\n";
		}
	}
	mLines.clear();
}
//--------------------------------------------------------------------------------------------------
// Function
// Desc		: 関数を1つ書く
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Function(const FUNCTION *f)
{
	const SYMBOL *s = f->symbol;
	CODE code;
	mGenerator.run(f, &code);
	Cleanup(&code);
	optimize(&code);
	if (!allocateRegs(&code)) {
		mMessages->setPlace(&mUnit->files[s->file], s->line);
		mMessages->error(CERR_REGISTERS, &s->name);
		return;
	}
	mCode = &code;
	Layout(&code);
	Prologue(&code);
	for (size_t i = 0; i < code.insts.size(); i++) {
		Inst(&code.insts[i]);
	}
	Epilogue(&code);
	*mOut += "#\n";
	if (s->storage != CSTORE_STATIC) {
		*mOut += "\tglobl\t" + s->name + "\n";
	}
	Segment(&s->segments->code);
	if (f->align != 0) {
		*mOut += "\talign\t" + Hex(f->align) + "\n";
	}
	*mOut += NameOf(s) + ":\n";
	Flush();
	mCode = nullptr;
}

}	// c
}	// c62dev
