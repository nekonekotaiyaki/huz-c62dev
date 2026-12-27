//--------------------------------------------------------------------------------------------------
// File		: assembler_flow.cpp
// Desc		: アセンブラの、構造化マクロ（_if、_while、_do、_loop など）
//
// 出典: FXAS.TXT（3.3 構造化マクロ）、実物の fxas の出力
//
// 【書き方】
//   _if 条件 … _elseif 条件 … _else … _endif
//   _if 条件,ラベル                  条件が成り立ったら、ラベルに飛ぶ（_endif はない）
//   _while 条件 … _endwhile          条件が成り立つ間、繰り返す
//   _do … _until 条件                条件が成り立つまで、繰り返す
//   _loop[サイズ] 値,reg … _endloop  reg に値を入れて、1 ずつ減らしながら、0 になるまで繰り返す
//   _loop reg1,reg2 … _endloop       reg2 に reg1 を入れる。1 ずつ減らすのは、reg1 のほう（資料のとおり）
//   _loop … _endloop                 ずっと繰り返す
//   _break [条件]、_continue [条件]  一番内側の繰り返しを抜ける、先頭に戻る
// 【条件の文法】
//   条件 := 積 { "||" 積 }
//   積   := 素 { "&&" 素 }
//   素   := "(" 条件 ")" | "!" "(" 条件 ")" | 比較
//   比較 := 片側 演算子 片側 | 演算子      （演算子だけなら、今のフラグを見る。== は「0 だった」など）
//   片側 := reg | 数 | #式 | メモリ [サイズ]
//   演算子は == != < <= > >=（符号なし）と slt sle sgt sge（符号付き）。eq ne lt le gt ge も使える
// 【展開】 cmp と条件分岐にする。at を壊すことがある。遠い分岐は -z で広げる
//   _while は、条件を最後に置いて、最初にそこへ飛ぶ
// 【CAUTION】（資料にないか、あいまいなので、実物の fxas の出力に合わせたもの）
//   - # のない片側は、数を1つ書いたときだけ、その数になる。式（3+4、-5）と名前は、その番地のメモリになる
//   - メモリと比べられる数は -16〜15。at がメモリの値に使われていて、大きい数を置く場所がないため
//   - _continue は、資料のとおり、先頭に戻る。_while なら条件を調べる。_do は条件を調べない。
//     _loop はカウンタを減らさないので、そのままでは終わらない（減らしてから使う）
//   - _while の条件は、_endwhile の行で調べる。間で値の変わる .set は、変わった後の値になる
// 【fxas と違えたもの】
//   - fxas は、レジスタどうしと、値(reg) の形のメモリとの大小の比較で、大小が逆のコードを作る（== と != は正しい）。ここでは、正しい向きにする
//   - fxas の _loop 値(reg1),reg2 は、メモリに書いてしまう。ここでは、資料のとおり、メモリから読む
//   - サイズは、演算子との間に空白がなくてもよい（fxas は、4(rg0).b==5 がエラーになる）
//   - 文字定数は、数として扱う（fxas は、その番地のメモリになる）
//   - _else の後の _elseif と _else、繰り返しの外の _break と _continue、閉じ忘れは、エラーにする
//   - .s（浮動小数点）の比較に、(reg+) と (reg-) は使えない（後の足し算で、フラグが変わってしまうため）
//--------------------------------------------------------------------------------------------------
#include "assembler.h"

using namespace c62dev::hufile;

#define	AS_TEST_DEPTH_MAX	(256)		// 条件のかっこの深さの上限

// 条件分岐の番号
#define	ASCOND_C			(1)			// <（符号なし）
#define	ASCOND_Z			(2)			// ==
#define	ASCOND_NH			(3)			// <=（符号なし）
#define	ASCOND_ALWAYS		(5)
#define	ASCOND_LT			(6)			// <（符号付き）
#define	ASCOND_LE			(7)			// <=（符号付き）
#define	ASCOND_INVERT		(8)			// 足すか引くと、逆の条件になる

#define	ASCODE_ADD_IMM5		(0x4400)	// add #imm5,reg

namespace c62dev {
namespace as {

//--------------------------------------------------------------------------------------------------
// 条件を読む 
//--------------------------------------------------------------------------------------------------
// ConditionOf
// Desc		: 比較の演算子を、条件分岐の番号にする
// Param	: 演算子
// Return	: 番号
//--------------------------------------------------------------------------------------------------
static u32 ConditionOf(HuOperator op)
{
	switch (op) {
	case HUOP_NE:
		return (ASCOND_Z ^ ASCOND_INVERT);
	case HUOP_LT:
		return (ASCOND_C);
	case HUOP_GE:
		return (ASCOND_C ^ ASCOND_INVERT);
	case HUOP_LE:
		return (ASCOND_NH);
	case HUOP_GT:
		return (ASCOND_NH ^ ASCOND_INVERT);
	case HUOP_SLT:
		return (ASCOND_LT);
	case HUOP_SGE:
		return (ASCOND_LT ^ ASCOND_INVERT);
	case HUOP_SLE:
		return (ASCOND_LE);
	case HUOP_SGT:
		return (ASCOND_LE ^ ASCOND_INVERT);
	default:
		return (ASCOND_Z);
	}
}
//--------------------------------------------------------------------------------------------------
// SwapCondition
// Desc		: 左右を入れ替えて比べたときの、条件分岐の番号（a < b は b > a）
// Param	: 番号
// Return	: 入れ替えた番号
//--------------------------------------------------------------------------------------------------
static u32 SwapCondition(u32 condition)
{
	switch (condition) {
	case ASCOND_C:
		return (ASCOND_NH ^ ASCOND_INVERT);
	case ASCOND_NH ^ ASCOND_INVERT:
		return (ASCOND_C);
	case ASCOND_NH:
		return (ASCOND_C ^ ASCOND_INVERT);
	case ASCOND_C ^ ASCOND_INVERT:
		return (ASCOND_NH);
	case ASCOND_LT:
		return (ASCOND_LE ^ ASCOND_INVERT);
	case ASCOND_LE ^ ASCOND_INVERT:
		return (ASCOND_LT);
	case ASCOND_LE:
		return (ASCOND_LT ^ ASCOND_INVERT);
	case ASCOND_LT ^ ASCOND_INVERT:
		return (ASCOND_LE);
	default:
		return (condition);
	}
}
//--------------------------------------------------------------------------------------------------
// IsNested
// Desc		: ( から始まるものが、かっこで囲んだ条件か（中に、比較の演算子がある）。(reg) と (式) なら false
// Param	: 位置（( の上。値で受け取るので、呼び出し側の位置は変わらない）
// Return	: 条件なら true
//--------------------------------------------------------------------------------------------------
static bool IsNested(ASCURSOR cur)
{
	const std::string *s = cur.text;
	int depth = 0;
	while (!atEnd(&cur)) {
		char c = (*s)[cur.pos];
		HuOperator op;
		std::string name;
		if ((c == '"') || (c == '\'')) {
			std::string err;
			if (!readString(&cur, true, &name, &err)) {
				return (false);
			}
			continue;
		}
		if (readCompare(&cur, &op)) {
			return (true);
		}
		if ((c == '(') || (c == ')')) {
			depth += (c == '(') ? 1 : -1;
			if (depth == 0) {
				return (false);
			}
		}
		// << と >> の2文字目を、< と > に間違えない 
		if (((c == '<') || (c == '>')) && ((cur.pos + 1) < s->size())) {
			cur.pos++;
		}
		if (!readName(&cur, &name)) {
			cur.pos++;
		}
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// IsLiteral
// Desc		: 数か文字定数を1つだけ書いたものか（# がなくても、数として扱う）
// Param	: 位置（値で受け取る）
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool IsLiteral(ASCURSOR cur)
{
	while (acceptChar(&cur, '(')) {
	}
	if (atEnd(&cur)) {
		return (false);
	}
	char c = (*cur.text)[cur.pos];
	char next = ((cur.pos + 1) < cur.text->size()) ? (*cur.text)[cur.pos + 1] : 0;
	return (((c >= '0') && (c <= '9')) || (c == '$') || (c == '%') || (c == '\\') || (c == '\'') || (c == '"')
		|| ((c == '.') && (next >= '0') && (next <= '9')));
}
//--------------------------------------------------------------------------------------------------
// AddTest
// Desc		: 条件の節を足す
// Param	: 種類
//			: 1つ目の節（mTests の添字）
//			: 2つ目の節
// Return	: 足した節の添字
//--------------------------------------------------------------------------------------------------
int Assembler::AddTest(AsTestKind kind, int a, int b)
{
	TEST t = {};
	t.kind = kind;
	t.a = a;
	t.b = b;
	t.condition = 0;
	t.leftSize = ASSIZE_NONE;
	t.rightSize = ASSIZE_NONE;
	mTests.push_back(t);
	return ((int)mTests.size() - 1);
}
//--------------------------------------------------------------------------------------------------
// ReadTest
// Desc		: 条件を読む
// Param	: 位置
//			: 0 なら
//			: 
//			: の段、1 なら && の段、2 なら素
//			: かっこの深さ
// Return	: 節の添字。失敗なら -1
//--------------------------------------------------------------------------------------------------
int Assembler::ReadTest(ASCURSOR *cur, int level, u32 depth)
{
	if (level < 2) {
		char mark = (level == 0) ? '|' : '&';
		int a = ReadTest(cur, level + 1, depth);
		while ((a >= 0) && !atEnd(cur) && ((*cur->text).compare(cur->pos, 2, std::string(2, mark)) == 0)) {
			cur->pos += 2;
			int b = ReadTest(cur, level + 1, depth);
			a = (b >= 0) ? AddTest((level == 0) ? ASTEST_OR : ASTEST_AND, a, b) : -1;
		}
		return (a);
	}

	size_t start = cur->pos;
	bool invert = acceptChar(cur, '!');
	if (invert && ((cur->pos < cur->text->size()) && ((*cur->text)[cur->pos] == '='))) {
		// != だけの条件 
		invert = false;
		cur->pos = start;
	}
	if (atEnd(cur) || ((*cur->text)[cur->pos] != '(') || (!invert && !IsNested(*cur))) {
		if (invert) {
			Fail("illegal operand");
			return (-1);
		}
		return (ReadCompareTest(cur));
	}
	cur->pos++;
	if (depth >= AS_TEST_DEPTH_MAX) {
		Fail("expression too long");
		return (-1);
	}
	int a = ReadTest(cur, 0, depth + 1);
	if ((a >= 0) && !acceptChar(cur, ')')) {
		Fail("illegal operand");
		return (-1);
	}
	return ((invert && (a >= 0)) ? AddTest(ASTEST_NOT, a, -1) : a);
}
//--------------------------------------------------------------------------------------------------
// ReadSize
// Desc		: 片側の後ろの、サイズ（.b など）を読む。なければ ASSIZE_NONE
// Param	: 位置
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadSize(ASCURSOR *cur, AsSize *size)
{
	static const struct {
		const char	*name;
		AsSize		size;
	} Sizes[] = {
		{ "b",	ASSIZE_B },
		{ "h",	ASSIZE_H },
		{ "w",	ASSIZE_W },
		{ "s",	ASSIZE_S },
		{ "ub",	ASSIZE_UB },
		{ "uh",	ASSIZE_UH },
	};
	*size = ASSIZE_NONE;
	if (!acceptChar(cur, '.')) {
		return (true);
	}
	std::string name;
	readName(cur, &name);
	name = toLower(name);
	for (size_t i = 0; i < sizeof(Sizes) / sizeof(Sizes[0]); i++) {
		if (name == Sizes[i].name) {
			*size = Sizes[i].size;
			return (true);
		}
	}
	return (Fail("illegal operand"));
}
//--------------------------------------------------------------------------------------------------
// ReadCompareTest
// Desc		: 比較を1つ読む
// Param	: 位置
// Return	: 節の添字。失敗なら -1
//--------------------------------------------------------------------------------------------------
int Assembler::ReadCompareTest(ASCURSOR *cur)
{
	HuOperator op;
	if (readCompare(cur, &op)) {
		int no = AddTest(ASTEST_FLAG, -1, -1);
		mTests[(size_t)no].condition = ConditionOf(op);
		return (no);
	}
	TEST t = {};
	t.kind = ASTEST_COMPARE;
	t.a = -1;
	t.b = -1;
	for (int i = 0; i < 2; i++) {
		OPERAND *o = (i == 0) ? &t.left : &t.right;
		bool literal = IsLiteral(*cur);
		if (!ReadOperand(cur, o, true) || !ReadSize(cur, (i == 0) ? &t.leftSize : &t.rightSize)) {
			return (-1);
		}
		if (literal && (o->kind == ASOPERAND_DIRECT) && (o->value.terms.size() == 1)) {
			o->kind = ASOPERAND_IMMEDIATE;
		}
		if ((i == 0) && !readCompare(cur, &op)) {
			Fail("illegal operand");
			return (-1);
		}
	}
	t.condition = ConditionOf(op);
	mTests.push_back(t);
	return ((int)mTests.size() - 1);
}
//--------------------------------------------------------------------------------------------------
// ReadCondition
// Desc		: 条件を全部読む
// Param	: 位置
//			: 一番上の節の添字の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadCondition(ASCURSOR *cur, int *root)
{
	mTests.clear();
	*root = ReadTest(cur, 0, 0);
	return (*root >= 0);
}

//--------------------------------------------------------------------------------------------------
// 条件を命令にする 
//--------------------------------------------------------------------------------------------------
// PutCompare
// Desc		: 比較の命令を置く
// Param	: 節
//			: 成り立つときの、条件分岐の番号の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutCompare(const TEST *test, u32 *condition)
{
	*condition = test->condition;
	if (test->kind == ASTEST_FLAG) {
		return (true);
	}
	ASOPCODE op;
	AsSize none;
	std::string name = "cmp";
	findOpcode(&name, &op, &none);

	// left - right のフラグになるのが、そのままの向き 
	OPERAND left = test->left;
	OPERAND right = test->right;
	AsSize leftSize = test->leftSize;
	AsSize rightSize = test->rightSize;
	if ((left.kind == ASOPERAND_SYSTEM) || (right.kind == ASOPERAND_SYSTEM)) {
		return (Fail("illegal addressing mode"));
	}
	bool leftMemory = (left.kind != ASOPERAND_REGISTER) && (left.kind != ASOPERAND_IMMEDIATE);
	bool rightMemory = (right.kind != ASOPERAND_REGISTER) && (right.kind != ASOPERAND_IMMEDIATE);
	if ((!leftMemory && (leftSize != ASSIZE_NONE)) || (!rightMemory && (rightSize != ASSIZE_NONE))) {
		return (Fail("illegal operand"));
	}
	AsSize size = leftMemory ? leftSize : rightSize;
	const OPERAND *memory = leftMemory ? &left : &right;
	if ((size == ASSIZE_S) && ((memory->step == ASSTEP_POST_INC) || (memory->step == ASSTEP_POST_DEC))) {
		return (Fail("illegal addressing mode"));
	}

	// 計算の相手（引かれるほう）は、レジスタか、値(reg) の形のメモリか、数と比べるメモリ。
	// レジスタどうしは、右を相手にする（どちらでもよいので、fxas の == と同じ命令になるほう） 
	bool swap = (left.kind == ASOPERAND_IMMEDIATE)
		|| (leftMemory && (left.kind != ASOPERAND_MEMORY) && (right.kind == ASOPERAND_REGISTER))
		|| ((left.kind == ASOPERAND_REGISTER) && ((right.kind == ASOPERAND_REGISTER) || (right.kind == ASOPERAND_MEMORY)));
	OPERAND *dst = swap ? &right : &left;
	OPERAND *src = swap ? &left : &right;
	bool dstMemory = swap ? rightMemory : leftMemory;
	bool srcMemory = swap ? leftMemory : rightMemory;
	if ((dst->kind == ASOPERAND_IMMEDIATE) || (dstMemory && (srcMemory || ((src->kind == ASOPERAND_IMMEDIATE) && swap)))) {
		return (Fail("illegal operand"));
	}
	*condition = swap ? SwapCondition(test->condition) : test->condition;
	return (Calc(&op, size, src, dst));
}
//--------------------------------------------------------------------------------------------------
// PutTest
// Desc		: 条件が sense のとおりなら target に飛ぶ命令を置く。そうでなければ、次の命令に進む
// Param	: 節の添字
//			: true なら成り立つとき、false なら成り立たないとき
//			: 飛び先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutTest(int no, bool sense, const ASVALUE *target)
{
	const TEST t = mTests[(size_t)no];
	if (t.kind == ASTEST_NOT) {
		return (PutTest(t.a, !sense, target));
	}
	if ((t.kind == ASTEST_AND) || (t.kind == ASTEST_OR)) {
		// || で成り立つとき、&& で成り立たないときは、どちらか1つでよい 
		if ((t.kind == ASTEST_OR) == sense) {
			return (PutTest(t.a, sense, target) && PutTest(t.b, sense, target));
		}
		u32 skip = NewInner();
		if (!PutTestTo(t.a, !sense, skip) || !PutTest(t.b, sense, target)) {
			return (false);
		}
		PlaceInner(skip);
		return (true);
	}
	u32 condition;
	return (PutCompare(&t, &condition) && PutCondition(sense ? condition : (condition ^ ASCOND_INVERT), target));
}
//--------------------------------------------------------------------------------------------------
// PutTestTo
// Desc		: 飛び先が、中で使うラベルの PutTest
// Param	: 節の添字
//			: 向き
//			: ラベルの番号
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutTestTo(int no, bool sense, u32 label)
{
	ASVALUE v;
	InnerValue(label, &v);
	return (PutTest(no, sense, &v));
}

//--------------------------------------------------------------------------------------------------
// 中で使うラベル 
//--------------------------------------------------------------------------------------------------
// NewInner
// Desc		: ラベルを作る。番号は、パス1とパス2で同じになる
// Param	: なし
// Return	: 番号
//--------------------------------------------------------------------------------------------------
u32 Assembler::NewInner()
{
	// パス1で決めた位置を、パス2で使う。mInnerNo は、パスごとに 0 から 
	if (mInnerNo >= mInner.size()) {
		INNER n = { 0, 0 };
		mInner.push_back(n);
	}
	mInnerNo++;
	return (mInnerNo - 1);
}
//--------------------------------------------------------------------------------------------------
// PlaceInner
// Desc		: ラベルを、今の位置に置く
// Param	: 番号
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Assembler::PlaceInner(u32 label)
{
	if (mPass == 1) {
		mInner[label].seg = SegmentNumber();
		mInner[label].offset = Current()->size;
	}
}
//--------------------------------------------------------------------------------------------------
// InnerValue
// Desc		: ラベルを、分岐先の値にする
// Param	: 番号
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Assembler::InnerValue(u32 label, ASVALUE *value) const
{
	setNumber(value, mInner[label].offset);
	value->type = (mPass == 1) ? ASTYPE_EXT : ASTYPE_REL;
	value->seg = (u8)mInner[label].seg;
	value->terms[0].type = value->type;
	value->terms[0].seg = value->seg;
}
//--------------------------------------------------------------------------------------------------
// JumpInner
// Desc		: ラベルに飛ぶ命令を置く
// Param	: 条件分岐の番号
//			: ラベルの番号
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::JumpInner(u32 condition, u32 label)
{
	ASVALUE v;
	InnerValue(label, &v);
	return (PutCondition(condition, &v));
}

//--------------------------------------------------------------------------------------------------
// 構造化マクロ 
//--------------------------------------------------------------------------------------------------
// OpenBlock
// Desc		: _if などを始める
// Param	: 種類
// Return	: 始めたもの（次に OpenBlock を呼ぶまで有効）
//--------------------------------------------------------------------------------------------------
Assembler::BLOCK *Assembler::OpenBlock(AsBlockKind kind)
{
	BLOCK b;
	b.kind = kind;
	b.statement = mStatement;
	b.top = NewInner();
	b.next = NewInner();
	b.end = NewInner();
	b.closed = false;
	b.counted = false;
	b.reg = 0;
	b.pos = 0;
	mBlocks.push_back(b);
	return (&mBlocks.back());
}
//--------------------------------------------------------------------------------------------------
// FlowIf
// Desc		: _if 条件[,ラベル]
// Param	: 位置
//			: （使わない）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::FlowIf(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	int root;
	bool ok = ReadCondition(cur, &root);
	if (ok && acceptChar(cur, ',')) {
		ASVALUE target;
		return (readExpr(cur, &target, &mError) && PutTest(root, true, &target));
	}
	// 条件が読めなくても、_endif のエラーが出ないように、始めておく 
	u32 next = OpenBlock(ASBLOCK_IF)->next;
	return (ok && PutTestTo(root, false, next));
}
//--------------------------------------------------------------------------------------------------
// FlowElse
// Desc		: _elseif 条件、_else
// Param	: 位置
//			: 1 なら _elseif
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::FlowElse(ASCURSOR *cur, u32 arg)
{
	if (mBlocks.empty() || (mBlocks.back().kind != ASBLOCK_IF) || mBlocks.back().closed) {
		return (Fail((arg != 0) ? "misplaced elseif directive" : "misplaced else directive"));
	}
	BLOCK *b = &mBlocks.back();
	bool ok = JumpInner(ASCOND_ALWAYS, b->end);
	PlaceInner(b->next);
	b->closed = (arg == 0);
	if (arg == 0) {
		return (ok);
	}
	b->next = NewInner();
	int root;
	return (ReadCondition(cur, &root) && PutTestTo(root, false, b->next) && ok);
}
//--------------------------------------------------------------------------------------------------
// FlowEndif
// Desc		: _endif
// Param	: 位置
//			: （使わない）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::FlowEndif(ASCURSOR *cur, u32 arg)
{
	(void)cur;
	(void)arg;
	if (mBlocks.empty() || (mBlocks.back().kind != ASBLOCK_IF)) {
		return (Fail("misplaced endif directive"));
	}
	if (!mBlocks.back().closed) {
		PlaceInner(mBlocks.back().next);
	}
	PlaceInner(mBlocks.back().end);
	mBlocks.pop_back();
	return (true);
}
//--------------------------------------------------------------------------------------------------
// FlowWhile
// Desc		: _while 条件。条件の命令は、_endwhile で置く
// Param	: 位置
//			: （使わない）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::FlowWhile(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	BLOCK *b = OpenBlock(ASBLOCK_WHILE);
	b->text = *cur->text;
	b->pos = cur->pos;
	int root;
	if (!ReadCondition(cur, &root)) {
		// エラーは、この行だけにする 
		b->text.clear();
		return (false);
	}
	bool ok = JumpInner(ASCOND_ALWAYS, b->next);
	PlaceInner(b->top);
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// FlowEndwhile
// Desc		: _endwhile
// Param	: 位置
//			: （使わない）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::FlowEndwhile(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	if (mBlocks.empty() || (mBlocks.back().kind != ASBLOCK_WHILE)) {
		return (Fail("misplaced endwhile"));
	}
	BLOCK b = mBlocks.back();
	mBlocks.pop_back();
	PlaceInner(b.next);
	bool ok = true;
	if (!b.text.empty()) {
		ASCURSOR c = *cur;
		c.text = &b.text;
		c.pos = b.pos;
		int root;
		ok = ReadCondition(&c, &root) && PutTestTo(root, true, b.top);
	}
	PlaceInner(b.end);
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// FlowDo
// Desc		: _do
// Param	: 位置
//			: （使わない）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::FlowDo(ASCURSOR *cur, u32 arg)
{
	(void)cur;
	(void)arg;
	BLOCK *b = OpenBlock(ASBLOCK_DO);
	PlaceInner(b->top);
	PlaceInner(b->next);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// FlowUntil
// Desc		: _until 条件
// Param	: 位置
//			: （使わない）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::FlowUntil(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	if (mBlocks.empty() || (mBlocks.back().kind != ASBLOCK_DO)) {
		return (Fail("misplaced until"));
	}
	BLOCK b = mBlocks.back();
	mBlocks.pop_back();
	int root;
	bool ok = ReadCondition(cur, &root) && PutTestTo(root, false, b.top);
	PlaceInner(b.end);
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// FlowLoop
// Desc		: _loop [値,reg]
// Param	: 位置
//			: 値のサイズ（AsSize）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::FlowLoop(ASCURSOR *cur, u32 arg)
{
	BLOCK *b = OpenBlock(ASBLOCK_LOOP);
	if (atEnd(cur)) {
		PlaceInner(b->top);
		PlaceInner(b->next);
		return (true);
	}
	OPERAND src;
	OPERAND dst;
	bool literal = IsLiteral(*cur);
	if (!ReadOperand(cur, &src, true) || !ReadComma(cur) || !ReadOperand(cur, &dst, true)) {
		return (false);
	}
	if (literal && (src.kind == ASOPERAND_DIRECT) && (src.value.terms.size() == 1)) {
		src.kind = ASOPERAND_IMMEDIATE;
	}
	if ((dst.kind != ASOPERAND_REGISTER) || (src.kind == ASOPERAND_SYSTEM)) {
		return (Fail("illegal operand"));
	}
	b->counted = true;
	b->reg = (src.kind == ASOPERAND_REGISTER) ? src.reg : dst.reg;
	bool ok = Move(&src, &dst, (AsSize)arg);
	PlaceInner(b->top);
	PlaceInner(b->next);
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// FlowEndloop
// Desc		: _endloop
// Param	: 位置
//			: （使わない）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::FlowEndloop(ASCURSOR *cur, u32 arg)
{
	(void)cur;
	(void)arg;
	if (mBlocks.empty() || (mBlocks.back().kind != ASBLOCK_LOOP)) {
		return (Fail("misplaced endloop"));
	}
	BLOCK b = mBlocks.back();
	mBlocks.pop_back();
	bool ok = true;
	if (b.counted) {
		ok = PutReg(ASCODE_ADD_IMM5, (u32)-1, b.reg);
	}
	ok = JumpInner(b.counted ? (ASCOND_Z ^ ASCOND_INVERT) : ASCOND_ALWAYS, b.top) && ok;
	PlaceInner(b.end);
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// FlowJump
// Desc		: _break [条件]、_continue [条件]
// Param	: 位置
//			: 1 なら _continue
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::FlowJump(ASCURSOR *cur, u32 arg)
{
	size_t i = mBlocks.size();
	while ((i > 0) && (mBlocks[i - 1].kind == ASBLOCK_IF)) {
		i--;
	}
	if (i == 0) {
		return (Fail((arg != 0) ? "misplaced continue" : "misplaced break"));
	}
	u32 label = (arg != 0) ? mBlocks[i - 1].next : mBlocks[i - 1].end;
	if (atEnd(cur)) {
		return (JumpInner(ASCOND_ALWAYS, label));
	}
	int root;
	return (ReadCondition(cur, &root) && PutTestTo(root, true, label));
}

}	// as
}	// c62dev
