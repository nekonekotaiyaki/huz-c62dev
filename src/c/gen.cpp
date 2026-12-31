//--------------------------------------------------------------------------------------------------
// File		: gen.cpp
// Desc		: huzc のコード生成のうち、関数と文
//--------------------------------------------------------------------------------------------------
#include "gen.h"
#include <algorithm>

namespace c62dev {
namespace c {

#define	CGEN_UNROLL_MAX		(8)			// 構造体のコピーを、繰り返しにしないで並べる回数の上限
#define	CGEN_IMAGE_MIN		(24)		// これより大きい、定数だけの初期値は、置いておいたものをコピーする
#define	CGEN_CHAIN_MAX		(4)			// switch の case を、1つずつ比べる数の上限

//--------------------------------------------------------------------------------------------------
// Generator
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
Generator::Generator(UNIT *unit)
	: mUnit(unit)
	, mCode(nullptr)
	, mFunction(nullptr)
	, mNextLabel(1)
	, mSave(-1)
	, mReturnLabel(0)
	, mLine(0)
	, mResult(nullptr)
{
}
//--------------------------------------------------------------------------------------------------
// ~Generator
// Desc		: デストラクタ
//--------------------------------------------------------------------------------------------------
Generator::~Generator()
{
}
//--------------------------------------------------------------------------------------------------
// symbolLabel
// Desc		: 名前のない変数の、ラベルの番号
// Param	: 変数
// Return	: 番号
//--------------------------------------------------------------------------------------------------
int Generator::symbolLabel(const SYMBOL *symbol)
{
	std::map<const SYMBOL *, int>::const_iterator it = mSymbolLabels.find(symbol);
	if (it != mSymbolLabels.end()) {
		return (it->second);
	}
	int label = newLabel();
	mSymbolLabels[symbol] = label;
	return (label);
}

//--------------------------------------------------------------------------------------------------
// Add
// Desc		: 命令を1つ足す
// Param	: 種類
// Return	: 足した命令。次に足すまで使える
//--------------------------------------------------------------------------------------------------
INST *Generator::Add(CIrOp op)
{
	mCode->insts.push_back(emptyInst(op));
	return (&mCode->insts.back());
}
//--------------------------------------------------------------------------------------------------
// RegOperand
// Desc		: レジスタのオペランド
// Param	: 番号
// Return	: オペランド
//--------------------------------------------------------------------------------------------------
OPERAND Generator::RegOperand(int reg) const
{
	OPERAND x = { true, reg, 0 };
	return (x);
}
//--------------------------------------------------------------------------------------------------
// Constant
// Desc		: 定数のオペランド
// Param	: 値
// Return	: オペランド
//--------------------------------------------------------------------------------------------------
OPERAND Generator::Constant(s32 value) const
{
	OPERAND x = { false, 0, value };
	return (x);
}
//--------------------------------------------------------------------------------------------------
// ToReg
// Desc		: レジスタにする。0 なら zero
// Param	: 値
// Return	: レジスタ。変数のレジスタのこともあるので、書き換えてはいけない
//--------------------------------------------------------------------------------------------------
int Generator::ToReg(OPERAND x)
{
	if (x.isReg) {
		return (x.reg);
	}
	if (x.value == 0) {
		return (CREG_ZERO);
	}
	int reg = NewReg();
	Move(reg, x);
	return (reg);
}
//--------------------------------------------------------------------------------------------------
// ToTemp
// Desc		: 書き換えてよいレジスタにする
// Param	: 値
// Return	: レジスタ
//--------------------------------------------------------------------------------------------------
int Generator::ToTemp(OPERAND x)
{
	if (x.isReg && (x.reg >= CIR_VIRTUAL) && (mVariableRegs.count(x.reg) == 0)) {
		return (x.reg);
	}
	int reg = NewReg();
	Move(reg, x);
	return (reg);
}
//--------------------------------------------------------------------------------------------------
// Move
// Desc		: レジスタに入れる
// Param	: 入れるレジスタ
//			: 値
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::Move(int dst, OPERAND x)
{
	INST *i = Add(CIR_MOVE);
	i->dst = dst;
	i->a = x;
}
//--------------------------------------------------------------------------------------------------
// Label
// Desc		: ラベルを置く
// Param	: 番号
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::Label(int label)
{
	Add(CIR_LABEL)->label = label;
}
//--------------------------------------------------------------------------------------------------
// Jump
// Desc		: ラベルへ飛ぶ
// Param	: 番号
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::Jump(int label)
{
	Add(CIR_JUMP)->label = label;
}
//--------------------------------------------------------------------------------------------------
// BranchIf
// Desc		: a cond b なら飛ぶ
// Param	: 条件
//			: 実数なら true
//			: 左
//			: 右
//			: ラベル
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::BranchIf(CCond cond, bool isFloat, OPERAND a, OPERAND b, int label)
{
	OPERAND left = RegOperand(ToReg(a));
	if (isFloat || (!b.isReg && ((b.value < -16) || (b.value > 15)))) {
		b = RegOperand(ToReg(b));
	}
	INST *i = Add(CIR_BRANCH);
	i->cond = cond;
	i->isFloat = isFloat;
	i->a = left;
	i->b = b;
	i->label = label;
}
//--------------------------------------------------------------------------------------------------
// Load
// Desc		: 読む
// Param	: 型
//			: 場所
// Return	: 読んだレジスタ
//--------------------------------------------------------------------------------------------------
int Generator::Load(const CTYPE *type, const PLACE *place)
{
	PLACE p = Reach(place);
	int reg = NewReg();
	INST *i = Add(CIR_LOAD);
	i->dst = reg;
	i->place = p;
	i->size = sizeOf(type);
	i->isSigned = !isUnsigned(type);
	i->isVolatile = ((type->qual & CQUAL_VOLATILE) != 0);
	return (reg);
}
//--------------------------------------------------------------------------------------------------
// Store
// Desc		: 書く
// Param	: 型
//			: 場所
//			: 値
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::Store(const CTYPE *type, const PLACE *place, OPERAND x)
{
	int reg = ToReg(x);
	PLACE p = Reach(place);
	INST *i = Add(CIR_STORE);
	i->a = RegOperand(reg);
	i->place = p;
	i->size = sizeOf(type);
	i->isVolatile = ((type->qual & CQUAL_VOLATILE) != 0);
}
//--------------------------------------------------------------------------------------------------
// RegPlace
// Desc		: レジスタの指す場所
// Param	: レジスタ
//			: 足すバイト数
// Return	: 場所
//--------------------------------------------------------------------------------------------------
PLACE Generator::RegPlace(int reg, s32 offset) const
{
	PLACE p = { CPLACE_REG, reg, nullptr, 0, offset };
	return (p);
}
//--------------------------------------------------------------------------------------------------
// SymbolPlace
// Desc		: 関数の外の変数などの場所
// Param	: 変数
//			: 足すバイト数
// Return	: 場所
//--------------------------------------------------------------------------------------------------
PLACE Generator::SymbolPlace(SYMBOL *symbol, s32 offset)
{
	PLACE p = { CPLACE_SYMBOL, 0, symbol, 0, offset };
	if (symbol->area == CAREA_NEAR) {
		p.kind = CPLACE_NEAR;
	}
	else if (symbol->area == CAREA_ZERO) {
		p.kind = CPLACE_ZERO;
	}
	return (p);
}
//--------------------------------------------------------------------------------------------------
// ConstantPlace
// Desc		: 番地が定数の場所
// Param	: 番地
// Return	: 場所
//--------------------------------------------------------------------------------------------------
PLACE Generator::ConstantPlace(u32 address)
{
	s32 low = (s16)(address & 0xFFFF);
	return (RegPlace(ToReg(Constant((s32)(address - (u32)low))), low));
}
//--------------------------------------------------------------------------------------------------
// FramePlace
// Desc		: スタックに、場所を取る
// Param	: 大きさ
//			: 境界
// Return	: 場所
//--------------------------------------------------------------------------------------------------
PLACE Generator::FramePlace(u32 size, u32 align)
{
	SLOT s = { size, (align < 4) ? 4 : align, 0 };
	PLACE p = { CPLACE_FRAME, 0, nullptr, (int)mCode->slots.size(), 0 };
	mCode->slots.push_back(s);
	return (p);
}
//--------------------------------------------------------------------------------------------------
// Reach
// Desc		: 1つの命令で読み書きできる場所にする。ふつうの変数は、番地の上の16ビットをレジスタに入れる
// Param	: 場所
// Return	: 場所
//--------------------------------------------------------------------------------------------------
PLACE Generator::Reach(const PLACE *place)
{
	PLACE p = *place;
	if (p.kind == CPLACE_SYMBOL) {
		int high = NewReg();
		INST *h = Add(CIR_HIGH);
		h->dst = high;
		h->place = p;
		p.kind = CPLACE_LOW;
		p.reg = high;
	}
	return (p);
}
//--------------------------------------------------------------------------------------------------
// AddressOf
// Desc		: 場所の番地を、レジスタに入れる
// Param	: 場所
// Return	: レジスタ
//--------------------------------------------------------------------------------------------------
int Generator::AddressOf(const PLACE *place)
{
	if ((place->kind == CPLACE_REG) && (place->offset == 0)) {
		return (place->reg);
	}
	PLACE p = Reach(place);
	int reg = NewReg();
	INST *i = Add(CIR_ADDRESS);
	i->dst = reg;
	i->place = p;
	return (reg);
}
//--------------------------------------------------------------------------------------------------
// CalcImmediate
// Desc		: レジスタと定数の計算。元のレジスタは、変えない
// Param	: 計算（ADD、AND、OR、XOR）
//			: レジスタ
//			: 定数
// Return	: 結果のレジスタ
//--------------------------------------------------------------------------------------------------
int Generator::CalcImmediate(CCalc calc, int reg, s32 value)
{
	bool fits = (calc == CCALC_ADD) ? ((value >= -32768) && (value <= 32767)) : ((value >= 0) && (value <= 0xFFFF));
	int dst = NewReg();
	if (fits) {
		INST *i = Add(CIR_CALC3);
		i->calc = calc;
		i->dst = dst;
		i->a = RegOperand(reg);
		i->b = Constant(value);
		return (dst);
	}
	int right = ToReg(Constant(value));
	Move(dst, RegOperand(reg));
	INST *i = Add(CIR_CALC);
	i->calc = calc;
	i->dst = dst;
	i->b = RegOperand(right);
	return (dst);
}
//--------------------------------------------------------------------------------------------------
// NewHidden
// Desc		: 名前のない変数を作る
// Param	: 型
//			: 足すところ
// Return	: 変数
//--------------------------------------------------------------------------------------------------
SYMBOL *Generator::NewHidden(const CTYPE *type, std::vector<SYMBOL *> *list)
{
	SYMBOL s = *mFunction->symbol;
	s.name.clear();
	s.kind = CSYM_VARIABLE;
	s.storage = CSTORE_STATIC;
	s.type = type;
	s.area = CAREA_NORMAL;
	s.global = false;
	s.serial = 1;
	s.inits.clear();
	mUnit->symbols.push_back(s);
	list->push_back(&mUnit->symbols.back());
	return (&mUnit->symbols.back());
}

//--------------------------------------------------------------------------------------------------
// IsPromoted
// Desc		: レジスタに置く変数か
// Param	: 変数
// Return	: 置くなら true
//--------------------------------------------------------------------------------------------------
bool Generator::IsPromoted(const SYMBOL *s) const
{
	if (!isScalar(s->type) || s->addressTaken || ((s->type->qual & CQUAL_VOLATILE) != 0) || (s->storage == CSTORE_STATIC)) {
		return (false);
	}
	return ((s->storage == CSTORE_REGISTER) || ((mFunction->body->optimize & COPT_REGISTER) != 0));
}
//--------------------------------------------------------------------------------------------------
// ReserveNamed
// Desc		: 式の中で、名前で使っているレジスタを、割り当てに使わないようにする
// Param	: 式
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::ReserveNamed(const NODE *x)
{
	if (x == nullptr) {
		return;
	}
	if ((x->op == CNODE_SYMBOL) && (x->symbol->reg >= 0) && (x->symbol->reg < 32)) {
		mCode->reserved |= 1u << x->symbol->reg;
	}
	ReserveNamed(x->left);
	ReserveNamed(x->right);
	ReserveNamed(x->third);
	for (size_t i = 0; i < x->args.size(); i++) {
		ReserveNamed(x->args[i]);
	}
}
//--------------------------------------------------------------------------------------------------
// ReserveRegs
// Desc		: 文の中の regmsk と、名前で使っているレジスタを、割り当てに使わないようにする
// Param	: 文
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::ReserveRegs(const STMT *s)
{
	if (s == nullptr) {
		return;
	}
	mCode->reserved |= s->maskRegs;
	ReserveNamed(s->expr);
	ReserveNamed(s->init);
	ReserveNamed(s->step);
	if (s->kind == CSTMT_INIT) {
		for (size_t i = 0; i < s->symbol->inits.size(); i++) {
			ReserveNamed(s->symbol->inits[i].value);
		}
	}
	for (size_t i = 0; i < s->children.size(); i++) {
		ReserveRegs(s->children[i]);
	}
	ReserveRegs(s->body);
	ReserveRegs(s->elseBody);
}
//--------------------------------------------------------------------------------------------------
// FindLabels
// Desc		: ラベルと regsave を、先に全部調べる
// Param	: 文
//			: 外側の SAVE の番号
//			: ブロックごとの SAVE の番号の格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::FindLabels(const STMT *s, int save, std::map<const STMT *, int> *blocks)
{
	if (s == nullptr) {
		return;
	}
	if ((s->kind == CSTMT_BLOCK) && (s->saveRegs != 0)) {
		SAVE v = { s->saveRegs, 0, save };
		u32 count = 0;
		for (int i = 0; i < 32; i++) {
			count += (s->saveRegs >> i) & 1;
		}
		v.slot = FramePlace(count * 4, 4).slot;
		save = (int)mSaves.size();
		mSaves.push_back(v);
		(*blocks)[s] = save;
	}
	if (s->kind == CSTMT_LABEL) {
		mLabels[s->text] = newLabel();
		mLabelSaves[s->text] = save;
	}
	for (size_t i = 0; i < s->children.size(); i++) {
		FindLabels(s->children[i], save, blocks);
	}
	FindLabels(s->body, save, blocks);
	FindLabels(s->elseBody, save, blocks);
}
//--------------------------------------------------------------------------------------------------
// SetParams
// Desc		: 引数の場所を決めて、必要なら、ra からメモリーか変数のレジスタに移す
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::SetParams()
{
	const std::vector<SYMBOL *> *params = &mFunction->params;
	std::vector<int> places;	// ra の番号（0 から）か、スタックの場所 + 4
	int count = 0;
	s32 stack = 0;
	bool onStack = false;
	for (size_t i = 0; i < params->size(); i++) {
		const CTYPE *type = (*params)[i]->type;
		onStack = onStack || (type->kind == CTYPE_RECORD) || (count == 4);
		if (onStack) {
			places.push_back(stack + 4);
			stack += (s32)((sizeOf(type) + 3) & ~3u);
		}
		else {
			places.push_back(count++);
		}
	}
	mCode->homeSize = (u32)count * 4;
	for (size_t i = 0; i < params->size(); i++) {
		SYMBOL *s = (*params)[i];
		bool inRa = ((int)i < count);
		HOME h;
		h.inReg = IsPromoted(s) && !mFunction->symbol->type->variadic;
		h.reg = 0;
		h.place = { CPLACE_IN, 0, nullptr, 0, inRa ? (((s32)i - count) * 4) : (places[i] - 4) };
		if (h.inReg) {
			h.reg = NewReg();
			mVariableRegs[h.reg] = true;
			if (!inRa) {
				INST *l = Add(CIR_LOAD);
				l->dst = h.reg;
				l->place = h.place;
				l->size = sizeOf(s->type);
				l->isSigned = !isUnsigned(s->type);
			}
			else if (sizeOf(s->type) < 4) {
				INST *e = Add(CIR_EXTEND);
				e->dst = h.reg;
				e->a = RegOperand(CREG_RA0 + (int)i);
				e->size = sizeOf(s->type);
				e->isSigned = !isUnsigned(s->type);
			}
			else {
				Move(h.reg, RegOperand(CREG_RA0 + (int)i));
			}
		}
		else if (inRa) {
			Store(mUnit->types.basic(CTYPE_INT), &h.place, RegOperand(CREG_RA0 + (int)i));
		}
		mHomes[s] = h;
	}
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: 1つの関数を、中間の命令にする
// Param	: 関数
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::run(const FUNCTION *function, CODE *code)
{
	mCode = code;
	mFunction = function;
	code->function = function;
	code->insts.clear();
	code->slots.clear();
	code->nextReg = CIR_VIRTUAL;
	code->outSize = 0;
	code->homeSize = 0;
	code->hasCall = false;
	code->reserved = 0;
	code->savedRegs = 0;
	mHomes.clear();
	mLabels.clear();
	mLabelSaves.clear();
	mCaseLabels.clear();
	mBlockSaves.clear();
	mSaves.clear();
	mBreaks.clear();
	mContinues.clear();
	mVariableRegs.clear();
	mSave = -1;
	mLine = 0;
	mResult = nullptr;
	mReturnLabel = newLabel();
	ReserveRegs(function->body);
	for (size_t i = 0; i < function->locals.size(); i++) {
		if (function->locals[i]->reg >= 0) {
			code->reserved |= 1u << function->locals[i]->reg;
		}
	}
	SetParams();
	for (size_t i = 0; i < function->locals.size(); i++) {
		const SYMBOL *s = function->locals[i];
		HOME h;
		h.inReg = (s->reg != CREG_NONE) || IsPromoted(s);
		h.reg = 0;
		h.place = { CPLACE_NONE, 0, nullptr, 0, 0 };
		if (s->reg != CREG_NONE) {
			h.reg = s->reg;
		}
		else if (h.inReg) {
			h.reg = NewReg();
			mVariableRegs[h.reg] = true;
		}
		else {
			h.place = FramePlace(sizeOf(s->type), alignOf(s->type));
		}
		mHomes[s] = h;
	}
	FindLabels(function->body, -1, &mBlockSaves);
	Statement(function->body);
	Label(mReturnLabel);
	mCode = nullptr;
	mFunction = nullptr;
}
//--------------------------------------------------------------------------------------------------
// Restore
// Desc		: regsave したレジスタを元に戻す。内側から順に
// Param	: 今の SAVE の番号
//			: 行き先の SAVE の番号
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::Restore(int from, int to)
{
	// 行き先が、今のブロックの内側か、別のブロックなら、共通の外側まで戻す 
	std::vector<int> outers;
	for (int i = to; i >= 0; i = mSaves[i].outer) {
		outers.push_back(i);
	}
	for (int i = from; (i >= 0) && (std::find(outers.begin(), outers.end(), i) == outers.end()); i = mSaves[i].outer) {
		PLACE p = { CPLACE_FRAME, 0, nullptr, mSaves[i].slot, 0 };
		for (int r = 0; r < 32; r++) {
			if (((mSaves[i].mask >> r) & 1) != 0) {
				INST *l = Add(CIR_LOAD);
				l->dst = r;
				l->place = p;
				p.offset += 4;
			}
		}
	}
}
//--------------------------------------------------------------------------------------------------
// CopyBlock
// Desc		: メモリーの中身をコピーする
// Param	: 先
//			: 元
//			: 大きさ
//			: 境界
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::CopyBlock(PLACE to, PLACE from, u32 size, u32 align)
{
	const CTYPE *types[] = { mUnit->types.basic(CTYPE_CHAR), mUnit->types.basic(CTYPE_SHORT), mUnit->types.basic(CTYPE_INT) };
	int kind = (align >= 4) ? 2 : ((align == 2) ? 1 : 0);
	u32 step = 1u << kind;
	u32 count = size / step;
	if (to.kind == CPLACE_SYMBOL) {
		to = RegPlace(AddressOf(&to), 0);
	}
	if (from.kind == CPLACE_SYMBOL) {
		from = RegPlace(AddressOf(&from), 0);
	}
	if (count <= CGEN_UNROLL_MAX) {
		for (u32 i = 0; i < count; i++) {
			int reg = Load(types[kind], &from);
			Store(types[kind], &to, RegOperand(reg));
			from.offset += (s32)step;
			to.offset += (s32)step;
		}
		return;
	}
	int source = NewReg();
	int target = NewReg();
	int left = NewReg();
	int label = newLabel();
	Move(source, RegOperand(AddressOf(&from)));
	Move(target, RegOperand(AddressOf(&to)));
	Move(left, Constant((s32)count));
	Label(label);
	PLACE f = RegPlace(source, 0);
	PLACE t = RegPlace(target, 0);
	Store(types[kind], &t, RegOperand(Load(types[kind], &f)));
	const int regs[] = { source, target, left };
	for (int i = 0; i < 3; i++) {
		INST *a = Add(CIR_CALC);
		a->calc = CCALC_ADD;
		a->dst = regs[i];
		a->b = Constant((i == 2) ? -1 : (s32)step);
	}
	BranchIf(CCOND_NE, false, RegOperand(left), Constant(0), label);
}
//--------------------------------------------------------------------------------------------------
// ClearBlock
// Desc		: メモリーを 0 にする
// Param	: 先
//			: 大きさ
//			: 境界
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::ClearBlock(PLACE to, u32 size, u32 align)
{
	const CTYPE *types[] = { mUnit->types.basic(CTYPE_CHAR), mUnit->types.basic(CTYPE_SHORT), mUnit->types.basic(CTYPE_INT) };
	int kind = (align >= 4) ? 2 : ((align == 2) ? 1 : 0);
	u32 step = 1u << kind;
	u32 count = size / step;
	if (count <= CGEN_UNROLL_MAX * 2) {
		for (u32 i = 0; i < count; i++) {
			Store(types[kind], &to, Constant(0));
			to.offset += (s32)step;
		}
		return;
	}
	int target = NewReg();
	int left = NewReg();
	int label = newLabel();
	Move(target, RegOperand(AddressOf(&to)));
	Move(left, Constant((s32)count));
	Label(label);
	PLACE t = RegPlace(target, 0);
	Store(types[kind], &t, Constant(0));
	const int regs[] = { target, left };
	for (int i = 0; i < 2; i++) {
		INST *a = Add(CIR_CALC);
		a->calc = CCALC_ADD;
		a->dst = regs[i];
		a->b = Constant((i == 1) ? -1 : (s32)step);
	}
	BranchIf(CCOND_NE, false, RegOperand(left), Constant(0), label);
}
//--------------------------------------------------------------------------------------------------
// InitVariable
// Desc		: ブロックの中の変数に、初期値を入れる
// Param	: 変数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::InitVariable(const SYMBOL *s)
{
	const HOME *h = &mHomes[s];
	if (isScalar(s->type)) {
		if (s->inits.empty()) {
			return;
		}
		OPERAND x = Value(s->inits[0].value);
		if (h->inReg) {
			Move(h->reg, x);
		}
		else {
			Store(s->type, &h->place, x);
		}
		return;
	}
	u32 size = sizeOf(s->type);
	u32 align = alignOf(s->type);
	// 場所は、4バイトの境界に取ってある。大きさが4の倍数なら、4バイトずつ書ける 
	align = ((size & 3) == 0) ? 4 : align;
	bool constant = true;
	u32 filled = 0;
	for (size_t i = 0; i < s->inits.size(); i++) {
		const INITITEM *item = &s->inits[i];
		constant = constant && ((item->value == nullptr) || (item->value->op == CNODE_INT) || (item->value->op == CNODE_FLOAT));
		filled += (item->bitWidth == 0) ? sizeOf(item->type) : 0;
	}
	if ((s->inits.size() == 1) && (s->inits[0].value != nullptr) && (s->inits[0].type->kind == CTYPE_RECORD) && (sizeOf(s->inits[0].type) == size)) {
		CopyBlock(h->place, RecordOf(s->inits[0].value), size, alignOf(s->type));
		return;
	}
	if (constant && (size >= CGEN_IMAGE_MIN)) {
		SYMBOL *image = NewHidden(s->type, &mConstants);
		image->inits = s->inits;
		CopyBlock(h->place, SymbolPlace(image, 0), size, align);
		return;
	}
	if (filled != size) {
		ClearBlock(h->place, size, align);
	}
	for (size_t i = 0; i < s->inits.size(); i++) {
		const INITITEM *item = &s->inits[i];
		PLACE p = h->place;
		p.offset += (s32)item->offset;
		if (item->value == nullptr) {
			for (size_t k = 0; k < item->bytes.size(); k++) {
				Store(item->type->base, &p, Constant((signed char)item->bytes[k]));
				p.offset++;
			}
		}
		else if (item->type->kind == CTYPE_RECORD) {
			CopyBlock(p, RecordOf(item->value), sizeOf(item->type), alignOf(item->type));
		}
		else {
			NODE left = *item->value;
			left.op = CNODE_MEMBER;
			left.type = item->type;
			left.bitPos = item->bitPos;
			left.bitWidth = item->bitWidth;
			WriteLeft(&left, &p, Value(item->value), false);
		}
	}
}

//--------------------------------------------------------------------------------------------------
// Statement
// Desc		: 文
// Param	: 文
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::Statement(const STMT *s)
{
	if ((s->line != mLine) && (s->kind != CSTMT_BLOCK) && (s->kind != CSTMT_EMPTY)) {
		mLine = s->line;
		Add(CIR_LINE)->value = s->line;
	}
	switch (s->kind) {
	case CSTMT_EMPTY:
		break;
	case CSTMT_EXPR:
		Effect(s->expr);
		break;
	case CSTMT_BLOCK:
		Block(s);
		break;
	case CSTMT_INIT:
		InitVariable(s->symbol);
		break;
	case CSTMT_IF: {
		int other = newLabel();
		Branch(s->expr, other, false);
		Statement(s->body);
		if (s->elseBody != nullptr) {
			int end = newLabel();
			Jump(end);
			Label(other);
			Statement(s->elseBody);
			Label(end);
		}
		else {
			Label(other);
		}
		break;
	}
	case CSTMT_WHILE:
	case CSTMT_DO:
	case CSTMT_FOR:
		Loop(s);
		break;
	case CSTMT_SWITCH:
		Switch(s);
		break;
	case CSTMT_CASE:
	case CSTMT_DEFAULT:
		Label(mCaseLabels[s]);
		Statement(s->body);
		break;
	case CSTMT_BREAK:
	case CSTMT_CONTINUE: {
		const TARGET *t = (s->kind == CSTMT_BREAK) ? &mBreaks.back() : &mContinues.back();
		Restore(mSave, t->save);
		Jump(t->label);
		break;
	}
	case CSTMT_RETURN:
		Return(s);
		break;
	case CSTMT_LABEL:
		Label(mLabels[s->text]);
		Statement(s->body);
		break;
	case CSTMT_GOTO:
		Restore(mSave, mLabelSaves[s->text]);
		Jump(mLabels[s->text]);
		break;
	case CSTMT_ASM:
		Add(CIR_ASM)->text = &s->text;
		break;
	}
}
//--------------------------------------------------------------------------------------------------
// Block
// Desc		: { }
// Param	: 文
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::Block(const STMT *s)
{
	int old = mSave;
	if (s->saveRegs != 0) {
		mSave = mBlockSaves[s];
		PLACE p = { CPLACE_FRAME, 0, nullptr, mSaves[mSave].slot, 0 };
		for (int r = 0; r < 32; r++) {
			if (((s->saveRegs >> r) & 1) != 0) {
				Store(mUnit->types.basic(CTYPE_INT), &p, RegOperand(r));
				p.offset += 4;
			}
		}
	}
	for (size_t i = 0; i < s->children.size(); i++) {
		Statement(s->children[i]);
	}
	Restore(mSave, old);
	mSave = old;
}
//--------------------------------------------------------------------------------------------------
// Loop
// Desc		: while、do、for
// Param	: 文
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::Loop(const STMT *s)
{
	int top = newLabel();
	int test = newLabel();
	int next = (s->kind == CSTMT_FOR) ? newLabel() : test;
	int end = newLabel();
	TARGET breakTo = { end, mSave };
	TARGET continueTo = { next, mSave };
	if (s->init != nullptr) {
		Effect(s->init);
	}
	bool always = (s->expr == nullptr) || ((s->expr->op == CNODE_INT) && (s->expr->value != 0));
	if ((s->kind != CSTMT_DO) && !always) {
		// 条件は、繰り返しの最後に置く。最初の1回は、そこに飛ぶ 
		Jump(test);
	}
	Label(top);
	mBreaks.push_back(breakTo);
	mContinues.push_back(continueTo);
	Statement(s->body);
	mBreaks.pop_back();
	mContinues.pop_back();
	if (s->kind == CSTMT_FOR) {
		Label(next);
		if (s->step != nullptr) {
			Effect(s->step);
		}
	}
	Label(test);
	if (always) {
		Jump(top);
	}
	else {
		Branch(s->expr, top, true);
	}
	Label(end);
}
//--------------------------------------------------------------------------------------------------
// SwitchTree
// Desc		: case の値を比べる。多ければ、半分ずつに分ける
// Param	: 比べる値
//			: 値の順に並べた case
//			: 最初
//			: 最後の次
//			: どれでもないときの行き先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::SwitchTree(int reg, const std::vector<const STMT *> *cases, size_t first, size_t last, int other)
{
	if ((last - first) > CGEN_CHAIN_MAX) {
		size_t middle = (first + last) / 2;
		int right = newLabel();
		BranchIf(CCOND_GE, false, RegOperand(reg), Constant((s32)(*cases)[middle]->value), right);
		SwitchTree(reg, cases, first, middle, other);
		Label(right);
		first = middle;
	}
	if ((last - first) > CGEN_CHAIN_MAX) {
		SwitchTree(reg, cases, first, last, other);
		return;
	}
	for (size_t i = first; i < last; i++) {
		BranchIf(CCOND_EQ, false, RegOperand(reg), Constant((s32)(*cases)[i]->value), mCaseLabels[(*cases)[i]]);
	}
	Jump(other);
}
//--------------------------------------------------------------------------------------------------
// Switch
// Desc		: switch
// Param	: 文
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::Switch(const STMT *s)
{
	std::vector<const STMT *> cases;
	int end = newLabel();
	int other = end;
	for (size_t i = 0; i < s->cases.size(); i++) {
		int label = newLabel();
		mCaseLabels[s->cases[i]] = label;
		if (s->cases[i]->kind == CSTMT_DEFAULT) {
			other = label;
		}
		else {
			cases.push_back(s->cases[i]);
		}
	}
	std::sort(cases.begin(), cases.end(), [](const STMT *a, const STMT *b) {
		return ((s32)a->value < (s32)b->value);
	});
	if (cases.empty()) {
		Effect(s->expr);
		Jump(other);
	}
	else {
		int reg = ToReg(Value(s->expr));
		SwitchTree(reg, &cases, 0, cases.size(), other);
	}
	TARGET breakTo = { end, mSave };
	mBreaks.push_back(breakTo);
	Statement(s->body);
	mBreaks.pop_back();
	Label(end);
}
//--------------------------------------------------------------------------------------------------
// Return
// Desc		: return
// Param	: 文
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::Return(const STMT *s)
{
	if (s->expr != nullptr) {
		const CTYPE *type = mFunction->symbol->type->base;
		if (type->kind == CTYPE_RECORD) {
			PLACE from = RecordOf(s->expr);
			if (mResult == nullptr) {
				mResult = NewHidden(type, &mBuffers);
			}
			PLACE place = SymbolPlace(mResult, 0);
			PLACE to = RegPlace(AddressOf(&place), 0);
			CopyBlock(to, from, sizeOf(type), alignOf(type));
			Move(CREG_RG0, RegOperand(to.reg));
		}
		else {
			Move(CREG_RG0, Value(SkipNarrow(s->expr)));
		}
	}
	Restore(mSave, -1);
	Jump(mReturnLabel);
}

}	// c
}	// c62dev
