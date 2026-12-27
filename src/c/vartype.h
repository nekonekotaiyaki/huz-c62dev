//--------------------------------------------------------------------------------------------------
// File		: vartype.h
// Desc		: huzc の型。C の型を表すものと、その大きさ、同じかどうかの判断
//
// 出典: FXCC.TXT の6章。大きさと並びは、実物の fxcc の出力で確かめた
//
// 【大きさ】 char 1、short 2、int、long、float、ポインタ、enum 4。どれも、同じ数の境界にそろえる
//   - long は int と、同じ型として扱う（fxcc は、int * と long * の代入に、警告を出さない）
//   - signed char は char と、enum は int と、同じ型として扱う
// 【ビットフィールド】（実物の並び）
//   - 書いた型に関係なく、いつも4バイトの箱に、下のビットから詰める。残りに入らなければ、次の箱に移る
//   - ビットフィールドの前後のふつうのメンバーは、箱の外に置く
//   - 構造体の境界は4バイトになる
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_C_VARTYPE_H__
#define	__C62DEV_C_VARTYPE_H__

#include <deque>
#include <string>
#include <vector>
#include "common/types.h"

namespace c62dev {
namespace c {

enum CTypeKind {
	CTYPE_VOID = 0,
	CTYPE_CHAR,
	CTYPE_UCHAR,
	CTYPE_SHORT,
	CTYPE_USHORT,
	CTYPE_INT,
	CTYPE_UINT,
	CTYPE_FLOAT,
	CTYPE_POINTER,
	CTYPE_ARRAY,
	CTYPE_FUNCTION,
	CTYPE_RECORD		// struct と union
};

#define	CQUAL_CONST		(1)
#define	CQUAL_VOLATILE	(2)

struct CTYPE;

struct CMEMBER {
	std::string	name;		// 名前のないビットフィールドなら空
	const CTYPE	*type;
	u32			offset;
	u32			bitPos;		// 箱の中の、下から何ビット目か
	u32			bitWidth;	// 0 なら、ビットフィールドではない
};

struct CRECORD {
	std::string	tag;		// なければ空
	bool		isUnion;
	bool		complete;	// { } の中を読み終えた
	u32			size;
	u32			align;
	std::vector<CMEMBER>	members;
};

struct CTYPE {
	CTypeKind		kind;
	u32				qual;		// CQUAL_xxx
	const CTYPE		*base;		// ポインタの先、配列の要素、関数の戻り値
	u32				count;		// 配列の要素の数
	bool			unknown;	// 配列の要素の数が、書いてない
	CRECORD			*record;
	std::vector<const CTYPE *>	params;
	bool			variadic;	// ... がある
	bool			oldStyle;	// 引数の型が書いてない関数
};

// 型を作って、持っておくところ。作った型は、このオブジェクトがなくなるまで使える
class TypeTable {
public:
	TypeTable();
	virtual ~TypeTable();

	const CTYPE *basic(CTypeKind kind) const;
	const CTYPE *pointer(const CTYPE *base);
	const CTYPE *array(const CTYPE *base, u32 count, bool unknown);
	const CTYPE *function(const CTYPE *result, const std::vector<const CTYPE *> *params, bool variadic, bool oldStyle);
	const CTYPE *record(CRECORD *record);
	// 修飾（const、volatile）を足した型。配列なら、要素に付ける
	const CTYPE *qualified(const CTYPE *type, u32 qual);
	// 一番外側の修飾を取った型
	const CTYPE *unqualified(const CTYPE *type);

	CRECORD *newRecord(const std::string *tag, bool isUnion);

private:
	CTYPE *Add(CTypeKind kind);

	std::deque<CTYPE>	mTypes;
	std::deque<CRECORD>	mRecords;
	const CTYPE			*mBasic[CTYPE_FLOAT + 1];
};

u32 sizeOf(const CTYPE *type);
u32 alignOf(const CTYPE *type);

// 大きさが決まっているか（void、関数、中身のない構造体、要素の数のない配列でなければ true）
bool isComplete(const CTYPE *type);

bool isInteger(const CTYPE *type);
bool isUnsigned(const CTYPE *type);
bool isArithmetic(const CTYPE *type);
bool isPointer(const CTYPE *type);
bool isScalar(const CTYPE *type);

// 同じ型とみなせるか。一番外側の修飾は見ない。引数の型が書いてない関数は、どの引数とも合う
bool isCompatible(const CTYPE *a, const CTYPE *b);

// 型を文字にする（エラーの表示と、構文木の表示）
std::string typeName(const CTYPE *type);

}	// c
}	// c62dev

#endif	// __C62DEV_C_VARTYPE_H__
