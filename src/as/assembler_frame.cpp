//--------------------------------------------------------------------------------------------------
// File		: assembler_frame.cpp
// Desc		: アセンブラの、.struct（オフセット表）、.defs（文字の置き換え）、push と pop
//
// 出典: FXAS.TXT（4.4 シンボル値の定義、6.5 特殊マクロ）、実物の fxas の出力
//
// 【.struct】 名前 .struct[reg] 開始値 … .ends。中のラベルは、開始値からの差になる。名前は、最後の位置（開始値も含む）になる
//   [reg] を付けると、中のラベルを、ld などのオペランドに書いたとき、値(reg) の形になる。#ラベル は、ただの数
//   中には .ds と .align を書く。.db なども、大きさの分だけ進む。中身は捨てる
// 【.defs】 名前 .defs 文字。名前をオペランドに書くと、文字に置き換わる。何度でも定義し直せる
// 【push、pop】 push 項目[,項目]...。書いた順に、低い番地から並べる
//   項目 := reg | reg-reg | システムレジスタ | 大きさ（場所を取るだけ） | "(" 項目[,項目]... ")"
//   ( ) の中は大きさだけ。もう積んであるもの（C から渡された5つ目からの引数など）に、名前を付けるのに使う
//   項目の前に「名前:」を付けると、その場所を 値(sp) として使える。#名前 は、アドレスになる
//   pop は、同じ並びを書くと、逆の順に戻す
// 【CAUTION】（資料にないか、資料と違うので、実物の fxas の出力に合わせたもの）
//   - .struct の名前と、push で付けた名前は、定義し直せる。push で付けた名前の値は、もう一度 push しても変わらない
//   - .struct の .align は、値そのものを揃える（開始値からの差ではない）
//   - .struct の中のラベルも、「. で始まる名前」の、直前のラベルに数える
//   - .defs の置き換えは、マクロの実引数、ファイル名、ラベル、命令の名前では、しない
//   - push の大きさは、レジスタの前と、最後で、4の倍数に切り上げる。レジスタの範囲は、大きいほうから書いてもよい（rg7-rg5）
//   - システムレジスタの出し入れと、32767 を超える大きさには、at を使う
// 【fxas と違えたもの】
//   - push で付けた名前を、fxas（1.02）は、外部シンボルの番号と区別の付かないリロケーションにしてしまう。ここでは、資料の例のとおり、
//     その場で 値(sp) にする
//   - .struct の中のラベルと、外のラベルが同じ名前なら、いつも二重定義にする（fxas は、.struct が先なら気づかない）
//   - .struct の中で、セグメントは変えられない。.struct[reg] の名前は、定義より前では使えない（fxas は、間違った番地にする）
//   - .ifdef と .ifndef では、.defs の名前を置き換えずに、定義があるとみなす（fxas は、置き換えた文字を調べるので、ないことになる）
//   - 名前のない .defs は、エラーにする。push の大きさが負の数なら、エラーにする
//   - at を使う push と pop で、at そのものの値が壊れる並びは、エラーにする（push psw,at など）
//--------------------------------------------------------------------------------------------------
#include "assembler.h"
#include <algorithm>

using namespace c62dev::hufile;

#define	AS_TEXT_MAX			(65536)		// 置き換えたあとの1行の長さの上限

#define	AS_REG_AT			(1)
#define	AS_REG_SP			(3)
#define	ASCODE_ADD			(0x0400)
#define	ASCODE_SUB			(0x0800)
#define	ASCODE_ADD_IMM5		(0x4400)
#define	ASCODE_LDSR			(0x7000)
#define	ASCODE_STSR			(0x7400)
#define	ASCODE_MOVEA		(0xA000)
#define	ASCODE_ADDI			(0xA400)
#define	ASCODE_MOVHI		(0xBC00)
#define	ASCODE_LD_W			(0xCC00)
#define	ASCODE_ST_W			(0xDC00)

namespace c62dev {
namespace as {

//--------------------------------------------------------------------------------------------------
// .struct 
//--------------------------------------------------------------------------------------------------
// DefineStruct
// Desc		: 名前 .struct[reg] [開始値]
// Param	: 位置（.struct の後ろ）
//			: 名前
//			: 外部からも見えるなら true
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::DefineStruct(ASCURSOR *cur, const std::string *name, bool isPublic)
{
	mFixed = true;
	if (mInStruct) {
		return (Fail("misplaced struct"));
	}
	std::string lower = toLower(*name);
	if ((findRegister(&lower) >= 0) || (findSystemRegister(&lower) >= 0) || isOperatorName(name)) {
		return (Fail("multi definition"));
	}
	if (!ReplaceTexts(cur)) {
		return (false);
	}
	const ASSYMBOL *s = FindSymbol(name);
	bool usable = (s->kind == ASSYM_NONE) || (s->kind == ASSYM_SET);

	// 間違っていても、.ends までは .struct の中として読む 
	u32 reg = 0;
	u32 start = 0;
	bool hasReg = acceptChar(cur, '[');
	bool ok = !hasReg || (ReadRegister(cur, &reg) && (acceptChar(cur, ']') || Fail("illegal operand")));
	ok = ok && (atEnd(cur) || ReadNumber(cur, &start));
	ok = ok && (atEnd(cur) || Fail("illegal operand"));
	mInStruct = true;
	mStructArea.name.clear();
	mStructArea.flags = HUSEG_FLAG_BSS;		// 中身を持たない 
	mStructArea.hasOrigin = false;
	mStructArea.origin = 0;
	mStructArea.used = false;
	mStructArea.size = start;
	mStructArea.data.clear();
	mStructArea.relocs.clear();
	mStructName = *name;
	mStructReg = hasReg ? (int)reg : -1;
	mStructPublic = isPublic;
	mStructStatement = mStatement;
	return (ok ? (usable || Fail("multi definition")) : false);
}
//--------------------------------------------------------------------------------------------------
// DirEnds
// Desc		: .ends。.struct の名前に、最後の位置を入れる
// Param	: 位置
//			: （使わない）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::DirEnds(ASCURSOR *cur, u32 arg)
{
	(void)cur;
	(void)arg;
	mFixed = true;
	if (!mInStruct) {
		return (Fail("misplaced ends"));
	}
	mInStruct = false;
	ASSYMBOL *s = FindSymbol(&mStructName);
	if ((s->kind != ASSYM_NONE) && (s->kind != ASSYM_SET)) {
		return (true);
	}
	s->kind = ASSYM_SET;
	s->type = ASTYPE_ABS;
	s->seg = 0;
	s->value = mStructArea.size;
	s->frameReg = -1;
	s->isAddress = false;
	s->ready = true;
	s->isPublic = s->isPublic || mStructPublic;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirNoName
// Desc		: 名前のない .struct と .defs（名前があれば、DefineStruct と DefineText で処理している）
// Param	: 位置
//			: （使わない）
// Return	: false
//--------------------------------------------------------------------------------------------------
bool Assembler::DirNoName(ASCURSOR *cur, u32 arg)
{
	(void)cur;
	(void)arg;
	mFixed = true;
	return (Fail("no symbol"));
}

//--------------------------------------------------------------------------------------------------
// .defs 
//--------------------------------------------------------------------------------------------------
// DefineText
// Desc		: 名前 .defs 文字。パス1で置き換えた行を、パス2で使うので、パス1だけで処理する
// Param	: 位置（.defs の後ろ）
//			: 名前
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::DefineText(ASCURSOR *cur, const std::string *name)
{
	mFixed = true;
	mLines[mStatement].kind = ASLINE_DONE;
	std::string text;
	std::string lower = toLower(*name);
	if ((findRegister(&lower) >= 0) || (findSystemRegister(&lower) >= 0) || isOperatorName(name) || ((*name)[0] == '.')) {
		return (Fail("multi definition"));
	}
	if (!readArgument(cur, false, &text, &mError)) {
		return (false);
	}
	ASSYMBOL *s = FindSymbol(name);
	if ((s->kind != ASSYM_NONE) && (s->kind != ASSYM_TEXT)) {
		return (Fail("symbol type not match"));
	}
	s->kind = ASSYM_TEXT;
	mTexts[*name] = text;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// IsRawText
// Desc		: オペランドを、.defs で置き換えない疑似命令か
// Param	: 名前（小文字）
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool Assembler::IsRawText(const std::string *directive)
{
	static const char *const Names[] = {
		"ifdef", "ifndef", "include", "binclude", "binload", "file", "macro", "local"
	};
	for (size_t i = 0; i < sizeof(Names) / sizeof(Names[0]); i++) {
		if (*directive == Names[i]) {
			return (true);
		}
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// ReplaceTexts
// Desc		: 今の行の、位置から後ろを、.defs で置き換える（パス1だけ。行そのものを書き換えるので、パス2では要らない）
// Param	: 位置（今の行の中。変わらない）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReplaceTexts(ASCURSOR *cur)
{
	if ((mPass != 1) || mTexts.empty()) {
		return (true);
	}
	std::vector<std::string> active;
	std::string text = cur->text->substr(0, cur->pos);
	if (!AppendReplaced(cur->text, cur->pos, &active, &text)) {
		mFixed = true;
		return (Fail("not enough memory"));
	}
	mLines[mStatement].text = text;
	cur->text = &mLines[mStatement].text;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// AppendReplaced
// Desc		: 置き換えながら足す。置き換えた文字の中も置き換える（自分自身は、置き換えない）
// Param	: 元の文字
//			: 始める位置
//			: 今、置き換えている途中の名前
//			: 足す先
// Return	: 成功なら true。長くなりすぎたら false
//--------------------------------------------------------------------------------------------------
bool Assembler::AppendReplaced(const std::string *text, size_t top, std::vector<std::string> *active, std::string *out)
{
	char quote = 0;
	size_t i = top;
	while (i < text->size()) {
		char c = (*text)[i];
		if (out->size() > AS_TEXT_MAX) {
			return (false);
		}
		if (quote != 0) {
			if ((c == '\\') && !mNoEscape && ((i + 1) < text->size())) {
				out->push_back(c);
				i++;
				c = (*text)[i];
			}
			else if (c == quote) {
				quote = 0;
			}
		}
		else if (c == ';') {
			out->append(*text, i, std::string::npos);
			break;
		}
		else if ((c == '"') || (c == '\'')) {
			quote = c;
		}
		else if (isNameChar(c) || (c == '.') || (c == '$')) {
			// 名前か、数値。.name と $ff は、まとめて写す 
			size_t end = i + 1;
			while ((end < text->size()) && isNameChar((*text)[end])) {
				end++;
			}
			std::string word = text->substr(i, end - i);
			std::map<std::string, std::string>::const_iterator it = mTexts.find(word);
			i = end;
			if ((it == mTexts.end()) || (std::find(active->begin(), active->end(), word) != active->end())) {
				*out += word;
				continue;
			}
			active->push_back(word);
			bool ok = AppendReplaced(&it->second, 0, active, out);
			active->pop_back();
			if (!ok) {
				return (false);
			}
			continue;
		}
		out->push_back(c);
		i++;
	}
	return (true);
}

//--------------------------------------------------------------------------------------------------
// push、pop 
//--------------------------------------------------------------------------------------------------
// ReadPushItem
// Desc		: 項目を1つ読む。レジスタの範囲なら、いくつも足す
// Param	: 位置
//			: ( ) の中なら true
//			: 格納先（後ろに足す）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadPushItem(ASCURSOR *cur, bool outside, std::vector<PUSHITEM> *items)
{
	PUSHITEM item;
	item.kind = ASOPERAND_IMMEDIATE;
	item.reg = 0;
	item.size = 4;
	item.outside = outside;
	item.offset = 0;

	// 名前: 
	size_t start = cur->pos;
	if (!readSymbol(cur, &item.name) || !acceptChar(cur, ':')) {
		item.name.clear();
		cur->pos = start;
	}
	else {
		std::string lower = toLower(item.name);
		if ((findRegister(&lower) >= 0) || (findSystemRegister(&lower) >= 0) || isOperatorName(&item.name)) {
			return (Fail("illegal operand"));
		}
	}

	if (!outside && TryRegister(cur, &item.reg)) {
		item.kind = ASOPERAND_REGISTER;
		u32 last = item.reg;
		if (acceptChar(cur, '-') && (!ReadRegister(cur, &last) || !item.name.empty())) {
			return (Fail("illegal operand"));
		}
		items->push_back(item);
		while (item.reg != last) {
			item.reg = (item.reg < last) ? (item.reg + 1) : (item.reg - 1);
			items->push_back(item);
		}
		return (true);
	}
	start = cur->pos;
	std::string word;
	if (!outside && readName(cur, &word)) {
		word = toLower(word);
		int no = findSystemRegister(&word);
		if (no >= 0) {
			item.kind = ASOPERAND_SYSTEM;
			item.reg = (u32)no;
			items->push_back(item);
			return (true);
		}
	}
	cur->pos = start;
	if (!ReadNumber(cur, &item.size)) {
		return (false);
	}
	if (item.size > 0x3FFFFFFF) {
		return (Fail("illegal range value"));
	}
	items->push_back(item);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ReadPushList
// Desc		: 項目を全部読んで、位置を決める
// Param	: 位置
//			: 格納先
//			: sp を動かす大きさの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadPushList(ASCURSOR *cur, std::vector<PUSHITEM> *items, u32 *size)
{
	do {
		if (!acceptChar(cur, '(')) {
			if (!ReadPushItem(cur, false, items)) {
				return (false);
			}
			continue;
		}
		do {
			if (!ReadPushItem(cur, true, items)) {
				return (false);
			}
		} while (acceptChar(cur, ','));
		if (!acceptChar(cur, ')')) {
			return (Fail("illegal operand"));
		}
	} while (acceptChar(cur, ','));

	// ( ) の中のものは、今回積むものの、すぐ上にある 
	u32 pos = 0;
	for (int i = 0; i < 2; i++) {
		for (size_t k = 0; k < items->size(); k++) {
			PUSHITEM *p = &(*items)[k];
			if (p->outside != (i == 1)) {
				continue;
			}
			if (p->kind != ASOPERAND_IMMEDIATE) {
				pos = (pos + 3) & ~3u;
			}
			p->offset = pos;
			pos += p->size;
			if (pos > 0x7FFFFFFF) {
				return (Fail("illegal range value"));
			}
		}
		if (i == 0) {
			pos = (pos + 3) & ~3u;
			*size = pos;
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirPush
// Desc		: push 項目[,項目]...、pop 項目[,項目]...
// Param	: 位置
//			: 1 なら pop
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::DirPush(ASCURSOR *cur, u32 arg)
{
	bool pop = (arg == 1);
	std::vector<PUSHITEM> items;
	u32 size;
	if (!ReadPushList(cur, &items, &size)) {
		return (false);
	}

	// at を使うのは、大きい sp の移動（push は最初、pop は最後）と、システムレジスタの出し入れ 
	bool wide = (size > (pop ? 32767u : 32768u));
	bool broken = wide;
	for (size_t i = 0; i < items.size(); i++) {
		const PUSHITEM *p = &items[i];
		if ((p->kind == ASOPERAND_REGISTER) && (p->reg == AS_REG_AT) && broken) {
			return (CheckAt(p->reg));
		}
		broken = broken || (p->kind == ASOPERAND_SYSTEM);
	}

	// 名前。値は、書いた順に変わる 
	for (size_t i = 0; i < items.size(); i++) {
		if (items[i].name.empty()) {
			continue;
		}
		ASSYMBOL *s = FindSymbol(&items[i].name);
		if ((s->kind != ASSYM_NONE) && (s->kind != ASSYM_SET)) {
			mFixed = true;
			return (Fail("multi definition"));
		}
		s->kind = ASSYM_SET;
		s->type = ASTYPE_ABS;
		s->seg = 0;
		s->value = items[i].offset;
		s->frameReg = AS_REG_SP;
		s->isAddress = true;
		s->ready = true;
	}

	bool ok = true;
	for (int step = 0; step < 2; step++) {
		if ((step == 0) == pop) {
			// レジスタの出し入れ。pop は逆の順 
			for (size_t i = 0; i < items.size(); i++) {
				const PUSHITEM *p = &items[pop ? (items.size() - 1 - i) : i];
				if (p->kind == ASOPERAND_IMMEDIATE) {
					continue;
				}
				ASVALUE offset;
				setNumber(&offset, p->offset);
				bool system = (p->kind == ASOPERAND_SYSTEM);
				u32 reg = system ? AS_REG_AT : p->reg;
				if (pop) {
					ok = PutImm16(ASCODE_LD_W, &offset, HUREL_KIND_DISP16, AS_REG_SP, reg) && ok;
					ok = (!system || PutReg(ASCODE_LDSR, p->reg, AS_REG_AT)) && ok;
				}
				else {
					ok = (!system || PutReg(ASCODE_STSR, p->reg, AS_REG_AT)) && ok;
					ok = PutImm16(ASCODE_ST_W, &offset, HUREL_KIND_DISP16, AS_REG_SP, reg) && ok;
				}
			}
			continue;
		}

		// sp の移動 
		ASVALUE v;
		if (wide) {
			setNumber(&v, size);
			ok = PutImm16(ASCODE_MOVHI, &v, HUREL_KIND_HI1, 0, AS_REG_AT) && ok;
			ok = PutImm16(ASCODE_MOVEA, &v, HUREL_KIND_LO16, AS_REG_AT, AS_REG_AT) && ok;
			ok = PutReg(pop ? ASCODE_ADD : ASCODE_SUB, AS_REG_AT, AS_REG_SP) && ok;
			continue;
		}
		s32 move = pop ? (s32)size : -(s32)size;
		setNumber(&v, (u32)move);
		if ((move >= -16) && (move <= 15)) {
			ok = PutReg(ASCODE_ADD_IMM5, (u32)move, AS_REG_SP) && ok;
		}
		else {
			ok = PutImm16(ASCODE_ADDI, &v, HUREL_KIND_DISP16, AS_REG_SP, AS_REG_SP) && ok;
		}
	}
	return (ok);
}

}	// as
}	// c62dev
