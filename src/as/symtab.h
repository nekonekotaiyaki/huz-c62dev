//--------------------------------------------------------------------------------------------------
// File		: symtab.h
// Desc		: シンボルの表
//
// 【CAUTION】（資料にないので、実物の fxas の出力から決めたもの）
//   - 公開シンボルを .o に書く順番は、名前から計算した番号の順。同じ番号なら、後から表に入った方が先。番号の計算は
//       h = 2 から始めて、1文字ごとに h = (h * 8164 + 文字) の下16ビット。最後に 2000 で割った余り
//     （約3600個の名前の並びから求めて、すべて一致した。並びはリンクの結果に影響しないが、fxas の .o と
//     1バイト単位で比べられるように、同じにしている）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_AS_SYMTAB_H__
#define	__C62DEV_AS_SYMTAB_H__

#include <map>
#include <string>
#include <vector>
#include "common/types.h"
#include "expr.h"

namespace c62dev {
namespace as {

// シンボルの種類
enum AsSymbolKind {
	ASSYM_NONE = 0,		// まだ定義がない
	ASSYM_LABEL,		// ラベル
	ASSYM_EQU,			// .equ（再定義できない）
	ASSYM_SET,			// .set と =（再定義できる）。.struct の名前と、push で付けた名前も
	ASSYM_TEXT			// .defs（値はない。書き換える文字は、アセンブラの本体が持つ）
};

struct ASSYMBOL {
	std::string		name;
	AsSymbolKind	kind;
	AsType			type;		// ASTYPE_ABS か ASTYPE_REL
	u8				seg;
	u32				value;
	bool			isPublic;	// 外部から見える（.globl、.public、::）
	bool			isExtern;	// なければ、外部のシンボルとして扱う（.globl、.extrn、-u）
	int				baseReg;	// .zextern のシンボルの、もとになるレジスタ。ほかは -1
	int				frameReg;	// .struct[reg] と push の名前の、もとになるレジスタ。ほかは -1
	bool			isAddress;	// push の名前（#名前 は、アドレスになる）
	bool			ready;		// .set の値が、このパスでもう決まっているか
	u32				externNo;	// 外部シンボルの番号（1から）。まだなら 0
};

class SymbolTable {
public:
	SymbolTable();
	virtual ~SymbolTable();

	void clear();

	// 名前で探す。なければ作る
	ASSYMBOL *get(const std::string *name);

	// パスの始め。.set の値を、まだ決まっていないことにする
	void beginPass();

	// 全部（表に入った順）
	std::vector<ASSYMBOL> *symbols() {
		return (&mSymbols);
	}

	// 公開シンボルを、.o に書く順に並べる。locals が true なら、公開していないラベルも入れる（-x）
	std::vector<const ASSYMBOL *> publics(bool locals) const;

private:
	std::vector<ASSYMBOL>			mSymbols;
	std::map<std::string, size_t>	mIndex;
};

// 公開シンボルの並びを決める番号
u32 symbolHash(const std::string *name);

}	// as
}	// c62dev

#endif	// __C62DEV_AS_SYMTAB_H__
