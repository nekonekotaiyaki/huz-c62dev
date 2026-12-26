//--------------------------------------------------------------------------------------------------
// File		: reloc.cpp
// Desc		: リロケーション（.o のコマンドデータ）を作る
//--------------------------------------------------------------------------------------------------
#include "reloc.h"
#include "lib/hufile/hufile.h"

using namespace c62dev::hufile;

namespace c62dev {
namespace as {

//--------------------------------------------------------------------------------------------------
// RelocWriter
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
RelocWriter::RelocWriter()
{
	mPos = 0;
}
//--------------------------------------------------------------------------------------------------
// ~RelocWriter
// Desc		: デストラクタ
//--------------------------------------------------------------------------------------------------
RelocWriter::~RelocWriter()
{
}
//--------------------------------------------------------------------------------------------------
// clear
// Desc		: 空にする
//--------------------------------------------------------------------------------------------------
void RelocWriter::clear()
{
	mData.clear();
	mPos = 0;
}
//--------------------------------------------------------------------------------------------------
// add
// Desc		: 1件足す
// Param	: 書き換える場所
//			: 書き込み方（HUREL_KIND_*）
//			: 値
//--------------------------------------------------------------------------------------------------
void RelocWriter::add(u32 pos, u32 kind, const ASVALUE *value)
{
	Advance(pos);

	// 数の番地への分岐は、セグメント番号 0 で表す 
	if (value->type == ASTYPE_ABS) {
		PutReference(kind, 0, value->value);
		return;
	}

	// 16ビットの場所に書く lo( )、hi( )、hi1( ) は、書き込み方の方で表す。
	// 「シンボル & $FFFF」は lo( )、「シンボル >> 16」は hi( ) と同じ（fxas もこうする） 
	size_t count = value->terms.size();
	const ASTERM *last = &value->terms[count - 1];
	ASVALUE rest;
	if (((kind == HUREL_KIND_HALF) || (kind == HUREL_KIND_DISP16)) && last->isOp) {
		u32 merged = 0;
		size_t left = count - 1;
		if (last->op == ASOP_LO) {
			merged = HUREL_KIND_LO16;
		}
		else if (last->op == ASOP_HI) {
			merged = HUREL_KIND_HI16;
		}
		else if (last->op == ASOP_HI1) {
			merged = HUREL_KIND_HI1;
		}
		else if (((last->op == ASOP_AND) || (last->op == ASOP_SHR)) &&
				calcTerms(&value->terms[1], count - 2, &rest) &&
				(rest.type == ASTYPE_ABS)) {
			if (rest.value == ((last->op == ASOP_AND) ? 0xFFFFu : 16u)) {
				merged = (last->op == ASOP_AND) ? HUREL_KIND_LO16 : HUREL_KIND_HI16;
				left = 1;
			}
		}
		if (merged != 0) {
			kind = merged;
			count = left;
		}
	}

	// 残りが「ラベルに数を足し引きしたもの」なら、位置にまとまる。lo( ) などを外した残りは、計算し直して調べる 
	const std::vector<ASTERM> *terms = &value->terms;
	if (calcTerms(terms->data(), count, &rest) && (rest.type == ASTYPE_REL)) {
		PutReference(kind, rest.seg, rest.value);
		return;
	}

	// 外部シンボルだけ、または「外部シンボル + 数」「外部シンボル - 数」 
	if (((*terms)[0].type == ASTYPE_EXT) && !(*terms)[0].isOp) {
		if (count == 1) {
			PutReference(kind, HUREL_SEG_EXTERN, (*terms)[0].value);
			return;
		}
		last = &(*terms)[count - 1];
		if ((count >= 3) && last->isOp && ((last->op == ASOP_ADD) || (last->op == ASOP_SUB))) {
			if (calcTerms(terms->data() + 1, count - 2, &rest) && (rest.type == ASTYPE_ABS) && !rest.isFloat) {
				u32 v = (last->op == ASOP_ADD) ? rest.value : (0u - rest.value);
				bool wide = ((s32)v < -32768) || ((s32)v > 32767);
				Put8(wide ? HUREL_FLAG_ADD32 : HUREL_FLAG_ADD16);
				Put8(kind);
				Put16((*terms)[0].value);
				if (wide) {
					Put32(v);
				}
				else {
					Put16(v);
				}
				return;
			}
		}
	}

	// ほかの式は、計算の手順をそのまま書く 
	for (size_t i = 0; i < count; i++) {
		const ASTERM *t = &(*terms)[i];
		if (t->isOp) {
			Put8(HUREL_FLAG_OP);
			Put8(t->op);
			continue;
		}
		bool wide = (t->type != ASTYPE_EXT) && (t->value > 0xFFFF);
		Put8(wide ? HUREL_FLAG_PUSH32 : HUREL_FLAG_PUSH16);
		Put8((t->type == ASTYPE_EXT) ? HUREL_SEG_EXTERN : ((t->type == ASTYPE_REL) ? t->seg : 0));
		if (wide) {
			Put32(t->value);
		}
		else {
			Put16(t->value);
		}
	}
	Put8(HUREL_FLAG_STORE);
	Put8(kind);
}
//--------------------------------------------------------------------------------------------------
// finish
// Desc		: 終端を付けたコマンドデータを返す
// Return	: コマンドデータ
//--------------------------------------------------------------------------------------------------
std::vector<u8> RelocWriter::finish() const
{
	std::vector<u8> out = mData;
	out.push_back(0);
	out.push_back(0);
	return (out);
}
//--------------------------------------------------------------------------------------------------
// Advance
// Desc		: 位置を進める記録を置く
// Param	: 次の記録の位置
//--------------------------------------------------------------------------------------------------
void RelocWriter::Advance(u32 pos)
{
	u32 delta = pos - mPos;
	mPos = pos;
	while (delta != 0) {
		u32 step = (delta > HUREL_ADVANCE_MAX) ? HUREL_ADVANCE_MAX : delta;
		Put16(step);
		delta -= step;
	}
}
//--------------------------------------------------------------------------------------------------
// Put8
// Desc		: ビッグエンディアンで置く（8bit）
// Param	: 値
//--------------------------------------------------------------------------------------------------
void RelocWriter::Put8(u32 v)
{
	mData.push_back((u8)v);
}
//--------------------------------------------------------------------------------------------------
// Put16
// Desc		: ビッグエンディアンで置く（16bit）
// Param	: 値
//--------------------------------------------------------------------------------------------------
void RelocWriter::Put16(u32 v)
{
	Put8(v >> 8);
	Put8(v);
}
//--------------------------------------------------------------------------------------------------
// Put32
// Desc		: ビッグエンディアンで置く（32bit）
// Param	: 値
//--------------------------------------------------------------------------------------------------
void RelocWriter::Put32(u32 v)
{
	Put16(v >> 16);
	Put16(v);
}
//--------------------------------------------------------------------------------------------------
// PutReference
// Desc		: 1か所を指す記録を置く
// Param	: 書き込み方
//			: セグメント番号（外部シンボルなら HUREL_SEG_EXTERN、絶対番地なら 0）
//			: オフセット、外部シンボルの番号、または絶対番地
//--------------------------------------------------------------------------------------------------
void RelocWriter::PutReference(u32 kind, u8 seg, u32 value)
{
	bool wide = (value > 0xFFFF);
	Put8(wide ? HUREL_FLAG_ABS : HUREL_FLAG_REF);
	Put16(kind);
	Put8(seg);
	if (wide) {
		Put32(value);
	}
	else {
		Put16(value);
	}
}

}	// as
}	// c62dev
