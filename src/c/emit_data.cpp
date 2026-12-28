//--------------------------------------------------------------------------------------------------
// File		: emit_data.cpp
// Desc		: huzc の出力のうち、変数とセグメント
//--------------------------------------------------------------------------------------------------
#include "emit.h"
#include "parser.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace c62dev {
namespace c {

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
// IsReserved
// Desc		: アセンブラが、別の意味に取る名前か。アセンブラは、大文字と小文字を区別しない
// Param	: 名前
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool IsReserved(const std::string *name)
{
	static const char *const Words[] = {
		"gt", "lt", "ge", "le", "eq", "ne", "mod", "hi", "lo", "hi1", "high", "low",
		"eipc", "eipsw", "fepc", "fepsw", "ecr", "psw", "pir", "tkcw", "chcw", "adtre",
	};
	std::string word = *name;
	for (size_t i = 0; i < word.size(); i++) {
		word[i] = (char)tolower((u8)word[i]);
	}
	for (size_t i = 0; i < sizeof(Words) / sizeof(Words[0]); i++) {
		if (word == Words[i]) {
			return (true);
		}
	}
	return (findRegister(&word) != CREG_NONE);
}
//--------------------------------------------------------------------------------------------------
// Segment
// Desc		: セグメントを切り替える。同じなら、何もしない
// Param	: 名前
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Segment(const std::string *name)
{
	if (mSegment != *name) {
		mSegment = *name;
		*mOut += "\tseg\t" + mSegment + "\n";
	}
}
//--------------------------------------------------------------------------------------------------
// NameOf
// Desc		: アセンブラの中での名前
// Param	: 名前
// Return	: 文字
//--------------------------------------------------------------------------------------------------
std::string Emitter::NameOf(const SYMBOL *s)
{
	std::map<const SYMBOL *, const SYMBOL *>::const_iterator it = mSameStrings.find(s);
	if (it != mSameStrings.end()) {
		s = it->second;
	}
	bool isLocal = (s->kind == CSYM_STRING) || (s->serial != 0);
	if (!isLocal && IsReserved(&s->name)) {
		if (s->storage != CSTORE_STATIC) {
			mMessages->setPlace(&mUnit->files[s->file], s->line);
			mMessages->error(CERR_RESERVED, &s->name);
		}
		isLocal = true;
	}
	return (isLocal ? ("@L" + std::to_string(mGenerator.symbolLabel(s))) : s->name);
}
//--------------------------------------------------------------------------------------------------
// PlaceName
// Desc		: 名前に、バイト数を足した文字
// Param	: 名前
//			: バイト数
// Return	: 文字
//--------------------------------------------------------------------------------------------------
std::string Emitter::PlaceName(const SYMBOL *s, s32 offset)
{
	std::string name = NameOf(s);
	if (offset == 0) {
		return (name);
	}
	return (name + ((offset > 0) ? "+" : "-") + Hex((offset > 0) ? (u32)offset : (0 - (u32)offset)));
}
//--------------------------------------------------------------------------------------------------
// DataSegment
// Desc		: 変数を置くセグメント
// Param	: 変数
// Return	: 名前
//--------------------------------------------------------------------------------------------------
const std::string *Emitter::DataSegment(const SYMBOL *s) const
{
	if (s->area == CAREA_ZERO) {
		return (&s->segments->zero);
	}
	if (s->area == CAREA_NEAR) {
		return (s->defined ? &s->segments->nearData : &s->segments->nearBss);
	}
	return (s->defined ? &s->segments->data : &s->segments->bss);
}
//--------------------------------------------------------------------------------------------------
// Header
// Desc		: 先頭の、セグメントの定義と、外の変数の宣言
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Header()
{
	static const char Kinds[] = "CDBdbZ";
	static const char *const Classes[] = { "text", "data", "bss", "data,offset", "bss,offset", "bss,zero" };
	*mOut += "#\n";
	for (size_t i = 0; i < mUnit->segdefs.size(); i++) {
		const CSEGDEF *d = &mUnit->segdefs[i];
		*mOut += "\tdefseg\t" + d->name + ",\"" + Classes[strchr(Kinds, d->kind) - Kinds] + "\"\n";
	}
	// 0 は、huzc に渡したファイル。1 は、その最初の # 行番号 にある、元のソース 
	std::string file = mUnit->files.empty() ? std::string() : mUnit->files[(mUnit->files.size() > 1) ? 1 : 0];
	for (size_t i = 0; i < file.size(); i++) {
		file[i] = (file[i] == '\\') ? '/' : file[i];
	}
	*mOut += "\tfile\t\"" + file + "\"\n";
	for (size_t i = 0; i < mUnit->items.size(); i++) {
		const SYMBOL *s = mUnit->items[i].symbol;
		if ((mUnit->items[i].kind != CITEM_VARIABLE) || s->defined || s->tentative || !s->used) {
			continue;
		}
		if (s->area == CAREA_ZERO) {
			*mOut += "\tzglobl\t" + s->name + "\n";
		}
		else if (s->area == CAREA_NEAR) {
			*mOut += "\tzglobl[gp]\t" + s->name + "\n";
		}
	}
}
//--------------------------------------------------------------------------------------------------
// MergeStrings
// Desc		: 同じ中身の文字列を探す
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::MergeStrings()
{
	std::map<std::string, const SYMBOL *> seen;
	for (size_t i = 0; i < mUnit->strings.size(); i++) {
		const SYMBOL *s = mUnit->strings[i];
		if (!s->addressTaken) {
			continue;
		}
		const std::string *bytes = &s->inits[0].bytes;
		if (seen.count(*bytes) != 0) {
			mSameStrings[s] = seen[*bytes];
		}
		else {
			seen[*bytes] = s;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// Variables
// Desc		: 変数を全部書く。初期値のあるものが先
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Variables()
{
	std::vector<const SYMBOL *> all;
	for (size_t i = 0; i < mUnit->items.size(); i++) {
		if (mUnit->items[i].kind == CITEM_VARIABLE) {
			all.push_back(mUnit->items[i].symbol);
		}
	}
	all.insert(all.end(), mUnit->statics.begin(), mUnit->statics.end());
	for (int k = 0; k < 2; k++) {
		for (size_t i = 0; i < all.size(); i++) {
			const SYMBOL *s = all[i];
			if ((s->defined || s->tentative) && (s->defined == (k == 0))) {
				// 4バイト以上のものは、4バイトの境界に置く 
				u32 align = alignOf(s->type);
				align = ((sizeOf(s->type) >= 4) && (align < 4)) ? 4 : align;
				Variable(s, DataSegment(s), align);
			}
		}
	}
}
//--------------------------------------------------------------------------------------------------
// Variable
// Desc		: 変数を1つ書く
// Param	: 変数
//			: セグメント
//			: 境界
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Variable(const SYMBOL *s, const std::string *segment, u32 align)
{
	Segment(segment);
	if (align > 1) {
		*mOut += "\talign\t" + Hex(align) + "\n";
	}
	if (s->global && (s->storage != CSTORE_STATIC)) {
		*mOut += "\tglobl\t" + s->name + "\n";
	}
	*mOut += NameOf(s) + ":\n";
	Data(s);
}
//--------------------------------------------------------------------------------------------------
// Bytes
// Desc		: バイトの並びを書く。文字は ascii、ほかは db
// Param	: バイト
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Bytes(const std::string *bytes)
{
	size_t i = 0;
	while (i < bytes->size()) {
		size_t end = i;
		while ((end < bytes->size()) && ((end - i) < 64)) {
			u8 c = (u8)(*bytes)[end];
			if ((c < 0x20) || (c >= 0x7F) || (c == '"') || (c == '\\')) {
				break;
			}
			end++;
		}
		if ((end - i) >= 2) {
			*mOut += "\tascii\t\"" + bytes->substr(i, end - i) + "\"\n";
			i = end;
			continue;
		}
		// 0 が続くところは、まとめる 
		end = i;
		while ((end < bytes->size()) && ((*bytes)[end] == 0)) {
			end++;
		}
		if ((end - i) >= 8) {
			*mOut += "\tds\t" + Hex((u32)(end - i)) + "\n";
			i = end;
			continue;
		}
		*mOut += "\tdb\t" + Hex((u8)(*bytes)[i]) + "\n";
		i++;
	}
}
//--------------------------------------------------------------------------------------------------
// Data
// Desc		: 変数の中身を書く
// Param	: 変数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Emitter::Data(const SYMBOL *s)
{
	u32 size = sizeOf(s->type);
	u32 pos = 0;
	size_t i = 0;
	while (i < s->inits.size()) {
		const INITITEM *item = &s->inits[i];
		if (item->offset > pos) {
			*mOut += "\tds\t" + Hex(item->offset - pos) + "\n";
			pos = item->offset;
		}
		if (item->bitWidth != 0) {
			// 同じ箱に入るビットフィールドを、まとめて1つにする 
			u32 bits = 0;
			u32 box = item->offset;
			for (; (i < s->inits.size()) && (s->inits[i].bitWidth != 0) && (s->inits[i].offset == box); i++) {
				const INITITEM *b = &s->inits[i];
				u32 mask = (b->bitWidth == 32) ? 0xFFFFFFFF : ((1u << b->bitWidth) - 1);
				bits |= (b->value->value & mask) << b->bitPos;
			}
			*mOut += "\tdw\t" + Hex(bits) + "\n";
			pos += 4;
			continue;
		}
		i++;
		if (item->value == nullptr) {
			Bytes(&item->bytes);
			pos += (u32)item->bytes.size();
			continue;
		}
		CONSTANT c;
		mExpr.evaluate(item->value, &c);
		u32 itemSize = sizeOf(item->type);
		pos += itemSize;
		if (c.symbol != nullptr) {
			*mOut += "\tdw\t" + PlaceName(c.symbol, (s32)c.value) + "\n";
			continue;
		}
		if (c.isFloat) {
			memcpy(&c.value, &c.number, 4);
		}
		*mOut += std::string((itemSize == 1) ? "\tdb\t" : ((itemSize == 2) ? "\tdh\t" : "\tdw\t")) + Hex((itemSize == 1) ? (c.value & 0xFF) : ((itemSize == 2) ? (c.value & 0xFFFF) : c.value)) + "\n";
	}
	if (size > pos) {
		*mOut += "\tds\t" + Hex(size - pos) + "\n";
	}
}

}	// c
}	// c62dev
