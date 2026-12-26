//--------------------------------------------------------------------------------------------------
// File		: hufile.h
// Desc		: PC-FXGA の SDK（fxas、fxlk）が使う、オブジェクトファイル（.o、HuOBJ）と実行形式ファイル
//			: （.ex、HuEXE）の読み書き。2つは同じ構造（ヘッダ、セグメントヘッダ、生データ、コマンドデータ、
//			: 公開シンボル表、文字列、デバッグ情報）で、識別子と、値の意味が違うだけ。
//			: 値はすべてビッグエンディアン。
//
// 出典: FXLK.TXT の「.ex ファイルの構造」（概要だけ）、fxld（PC側ローダ）の .ex の読み方、
//       実物の .o、.ex（LIST1.O、LIST1.EX、_STARTUP.O、_STACK.O、PIOLIB.A の中身）を読んだ結果
//
// 【ファイルの配置】（読み取った実物はすべて、この並びだった。書き出しも、この並びにする）
//   0x00  ヘッダ（0x40バイト）
//   0x40  セグメントヘッダ（0x30バイト × セグメント数）
//   ...   セグメントの生データ（bss は持たない）。セグメントの順
//   ...   コマンドデータ（リロケーション。.o だけ）。セグメントの順
//   ...   公開シンボル表（1件が4バイト、または6バイト）、公開シンボルの文字列（NUL 区切り）
//   ...   外部シンボルの文字列（NUL 区切り）
//   ...   デバッグ情報の表、デバッグ情報の文字列
//
// 【ヘッダ】
//   +0x00 識別子 8バイト。"HuOBJ001"（.o）か "HuEXE001"（.ex）。ライブラリは "HuLIB001"
//   +0x08 作成した日時（4バイト。1970年からの秒数と読める。実物の日付は 1995〜1996年）
//   +0x0C セグメント数
//   +0x10 公開シンボル数
//   +0x14 公開シンボル表の位置、+0x18 その大きさ（各件の大きさの合計）、+0x1C 公開シンボルの文字列の大きさ
//   +0x20 外部シンボル数、+0x24 外部シンボルの文字列の位置、+0x28 その大きさ。個数が0なら位置も0
//   +0x2C 0（予約と思われる）
//   +0x30 デバッグ情報の個数、+0x34 表の位置、+0x38 表の大きさ、+0x3C 文字列の大きさ（表のすぐ後ろ）
//         デバッグ情報がなければ、すべて0
//
// 【セグメントヘッダ】
//   +0x00 名前 16バイト（NUL で埋める）、+0x10 生データの位置、+0x14 大きさ、
//   +0x18 コマンドデータの位置、+0x1C その大きさ、+0x20 フラグ、+0x24 アドレス、
//   +0x28 種類（先頭の1バイトが、セグメントの番号。.o の cseg=1、gdseg=5、ユーザー定義=7 を見た）、
//   +0x2C 0
//   フラグの意味は、下の HUSEG_FLAG_*（bit2 の bss は、生データなし。ローダは 0 で埋める）。.ex では 0x1000 が足される
//
// 【公開シンボル表の値】（4バイト）
//   .o: 0xA0、セグメント番号（1バイト）、セグメント内のオフセット（2バイト）
//   .ex: 0xA0、アドレス（3バイト）。または、0xA2、0x00、アドレス（4バイト）の6バイト（実物の fxlk の出力で確認。
//        アドレスが 0xFFFF を超えると、この形になる。ROLLOUT.EX の cseg では、0x893E が 0xA0、0x10026 が 0xA2 だった）
//        または、0xA6、0x00、gp との差（4バイト）、アドレス（4バイト）の10バイト（offset クラスのセグメントのシンボル。
//        実物の fxlk で、near 変数 2つが 0xA6 で、同じファイルの cseg の main は 0xA0 だった）
//   .o で、オフセットが 0xFFFF を超えるシンボルは、0xA2、セグメント番号、オフセット（4バイト）の6バイト（実物の fxas の出力で確認）。
//        公開した数（.equ）は、セグメント番号が 0
//   外部シンボルを参照するときの番号は 1 から（コマンドデータの中）
//
// 【資料にない、または推測で決めた点（CAUTION の一覧）】
//   - 日時は、1970年からの秒数だと思われる（0x3078AC37 → 1995-10-09）。時刻の基準（UTC か現地）は分からない。値はそのまま保つ
//   - 識別子の後ろ3文字は、見たものがすべて "001"。違うものは、読むときに失敗にする
//   - セグメントの種類の +0x29〜+0x2B、ヘッダの +0x2C は、0 以外を見ていない。値をそのまま保つ
//   - .ex の bss セグメントの生データの位置は、見ていない（.o は、その時点の位置だった）。書き出しは .o と同じにする
//   - .ex の、セグメントのコマンドデータの位置と大きさは、すべて 0 だった。書き出しも 0
//   - コマンドデータ（リロケーション）は、HUSEGMENT では生のバイトで持つ。解釈は decodeRelocs（範囲は下の説明）
//   - デバッグ情報の中身も、ここでは解釈しない
//   - .ex の 0xA2、0xA6 の2バイト目は、実物ではすべて 0x00 だった。0x00 でなければ、読み込みでエラーにする
//   - 公開シンボル数が0のとき、.o の表の位置は 0（実物の fxas で確認）。.ex は、見ていない（書き出しは、その時点の位置）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_HUFILE_H__
#define	__C62DEV_HUFILE_H__

#include <string>
#include <vector>
#include "common/types.h"

namespace c62dev {
namespace hufile {

#define	HUFILE_HEADER_SIZE		(0x40)
#define	HUFILE_SEGHEAD_SIZE		(0x30)
#define	HUFILE_SEGNAME_SIZE		(16)
#define	HUFILE_SEGMENT_MAX		(4096)		// 読むときの上限（fxlk の既定は64）

// セグメントのフラグ（実物の .o のセグメントから読み取った。標準の cseg=1、dseg=2、bseg=4、gdseg=0x42、gbseg=0x44、
// zseg=0x84。fxcc の #pragma defseg でも、同じ値になることを確かめた）
#define	HUSEG_FLAG_TEXT			(0x00000001u)	// text（コード）
#define	HUSEG_FLAG_DATA			(0x00000002u)	// data
#define	HUSEG_FLAG_BSS			(0x00000004u)	// bss。生データを持たない
#define	HUSEG_FLAG_OFFSET		(0x00000040u)	// offset クラス（gp 相対）
#define	HUSEG_FLAG_ZERO			(0x00000080u)	// zero クラス（zero レジスタ相対）
#define	HUSEG_FLAG_EXE			(0x00001000u)	// .ex で足される

// セグメントの種類の先頭1バイト（種類 = セグメント番号）
#define	HUSEG_KIND_NO(kind)		((u8)((kind) >> 24))
#define	HUSEG_KIND_MAKE(no)		((u32)(no) << 24)

// 公開シンボルの値（4バイト）
#define	HUSYM_ATTR				(0xA0)
#define	HUSYM_OBJ_MAKE(seg, off)	(((u32)HUSYM_ATTR << 24) | ((u32)(u8)(seg) << 16) | (u32)(u16)(off))
#define	HUSYM_OBJ_SEG(value)	((u8)(((value) >> 16) & 0xFF))
#define	HUSYM_OBJ_OFF(value)	((u16)((value) & 0xFFFF))
#define	HUSYM_ATTR_WIDE			(0xA2)		// .ex の32bitアドレスの形（6バイト）。value にアドレスをそのまま持つ
#define	HUSYM_ATTR_GP			(0xA6)		// .ex の gp 相対（offset クラス）の形（10バイト）。value が gp との差、address が実アドレス
#define	HUSYM_EXE_MAKE(addr)	(((u32)HUSYM_ATTR << 24) | ((u32)(addr) & 0x00FFFFFFu))
#define	HUSYM_EXE_ADDR(value)	((u32)((value) & 0x00FFFFFFu))

// ファイルの種類
enum HuKind {
	HUKIND_OBJ = 0,		// オブジェクトファイル（.o）
	HUKIND_EXE			// 実行形式ファイル（.ex）
};

// セグメント。生データの位置は持たない（書き出しで決める）
struct HUSEGMENT {
	std::string			name;		// 16文字まで
	u32					flags;
	u32					address;
	u32					kind;		// 生の値（HUSEG_KIND_NO で番号）
	u32					extra;		// ヘッダの +0x2C
	u32					size;		// 大きさ。bss は、領域の大きさ（data は空）
	std::vector<u8>		data;		// 生データ（bss は空）
	std::vector<u8>		cmd;		// コマンドデータ（生のバイト）
};

// 公開シンボル
struct HUSYMBOL {
	std::string	name;
	u32			value;				// 生の値（HUSYM_*）。attr が HUSYM_ATTR_WIDE のときは、アドレスそのもの（.o では、セグメント内のオフセット）
	u8			attr = HUSYM_ATTR;	// HUSYM_ATTR（4バイト）、HUSYM_ATTR_WIDE（6バイト）、HUSYM_ATTR_GP（10バイト）
	u32			address = 0;		// HUSYM_ATTR_GP のときの実アドレス
	u8			seg = 0;			// .o の HUSYM_ATTR_WIDE のときの、セグメント番号（.ex では 0）
};

// ファイル1つ
struct HUFILE {
	HuKind					kind;
	u32						stamp;			// +0x08 の日時
	u32						reserved;		// ヘッダの +0x2C
	std::vector<HUSEGMENT>	segments;
	std::vector<HUSYMBOL>	publics;
	std::vector<std::string>	externs;	// 外部シンボルの名前（番号は 1 から）
	u32						debugCount;
	std::vector<u8>			debugTable;
	std::vector<u8>			debugStrings;
};

// ---- リロケーション（コマンドデータ） ----------------------------------------------------------
// 実物を読んで分かった範囲だけ解釈する。形式（セグメントごとのコマンドデータ。.o だけ）:
//   { 位置を進める量(2バイト) または 記録 } ... 0x0000
//   位置を進める量: 0x0001〜0x7FFF（最上位ビットが 0）。前の記録の位置から（最初は先頭から）進める。0x7FFF を超えるときは、
//     0x7FFF を並べて、最後に残りを置く。位置0に記録があるときは、進める量を置かず、いきなり記録から始まる
//     （どちらも、実物の fxas の出力で確認）。位置は、書き換える部分の先頭（セグメント内）
//   記録は、先頭のバイト（フラグ）の最上位ビットが 1
//   記録(フラグ 0x80): 0x80、種類(2バイト)、オペランド3バイト
//     オペランド: 先頭が 0xFF なら外部シンボル（番号2バイト。1から）、それ以外はセグメント番号とオフセット(2バイト)
//   記録(フラグ 0x81): 0x81、種類(2バイト)、オペランド5バイト（先頭がセグメント番号、続く4バイトがオフセット。オフセットが
//     0xFFFF を超えるときの形。セグメント番号が 0 なら、4バイトは絶対アドレス）
//   種類:
//     0x03 32ビット（.long）、0x05 ld、st などの16ビットのオフセット（zero 相対にも gp 相対にも使われる。
//          どちらかは参照先のセグメントのクラスで決まる。fxcc の zero、near の実物で確認した）
//     0x10 lo（下位16ビット。movea、ld、st のオフセット）、0x17 hi1（上位16ビット+ビット15。movhi）
//     0x1B jal の26ビット相対
//   式の記録（実物の fxas に、いろいろな式を通して確かめた。VLIB.A と VPSGLIB.A の部品にもある）:
//     0x82、種類(1バイト)、外部シンボル番号(2バイト)、足す数(2バイト。符号付き)。0x83 は、足す数が4バイト
//     計算の手順。後置の並びで、最後に必ず 0x88 が来る。1つの式が、位置を進める量なしで続く:
//       0x84、セグメント番号、値(2バイト)     値を積む。セグメント番号は、0 なら数、0xFF なら外部シンボル（値は番号）
//       0x85、セグメント番号、値(4バイト)     同じ。値が 0xFFFF を超えるとき
//       0x89、演算子(1バイト)                 計算する。番号は hucalc.h の HuOperator
//       0x88、種類(1バイト)                   結果を書き込む
//   ほかの種類（上と同じく、fxas で確かめた）:
//     0x00 8ビット、0x01 16ビット、0x11 hi（上位16ビット）、0x18 命令の下5ビット（即値。符号なし）、0x19 同じ（符号付き。mov、add、cmp）、0x1A 条件分岐の9ビット相対
//     0x1A、0x1B は、セグメント番号が 0 なら絶対アドレス
// 【CAUTION】
//   - 種類 0x03 の意味は、使われ方（データの中身）からの推測
//   - 種類 0x05 は、fxcc の zero、near、#pragma defseg の実物（zero、offset クラスのセグメントを参照する ld、st）に
//     現れることを確認した。値の作り方（zero は絶対アドレス、offset は gp からの差）は、FXLK.TXT と FXAS.TXT からの推測
//   - 0x81 の絶対アドレスは、_STARTUP.O の jal（0xFFF0000C）だけが実物
//   - 計算の手順の途中で値が足りないもの、最後に値が1つにならないものは、読むときに失敗にする
//   - 0x81 で外部シンボル（0xFF）を指すもの、同じ位置に記録が2つあるもの、進めた後に記録がないものは、見ていない（失敗にする）
//   - 書き換える場所に入っている値は、fxas の出力ではすべて 0。シンボルに足す数は、0x82 か 0x83 の記録に入る

#define	HUREL_FLAG_REF			(0x80)
#define	HUREL_FLAG_ABS			(0x81)		// 4バイトの値。seg が 0 なら絶対アドレス、それ以外はセグメント内のオフセット
#define	HUREL_FLAG_ADD16		(0x82)		// 外部シンボル + 16ビットの数
#define	HUREL_FLAG_ADD32		(0x83)		// 外部シンボル + 32ビットの数
#define	HUREL_FLAG_PUSH16		(0x84)		// 計算の手順: 値を積む
#define	HUREL_FLAG_PUSH32		(0x85)
#define	HUREL_FLAG_STORE		(0x88)		// 計算の手順: 書き込む
#define	HUREL_FLAG_OP			(0x89)		// 計算の手順: 演算子
#define	HUREL_ADVANCE_MAX		(0x7FFF)	// 1回で進められる位置の最大
#define	HUREL_SEG_EXTERN		(0xFF)
#define	HUREL_KIND_BYTE			(0x00)
#define	HUREL_KIND_HALF			(0x01)
#define	HUREL_KIND_WORD32		(0x03)
#define	HUREL_KIND_DISP16		(0x05)
#define	HUREL_KIND_LO16			(0x10)
#define	HUREL_KIND_HI16			(0x11)
#define	HUREL_KIND_HI1			(0x17)
#define	HUREL_KIND_IMM5			(0x18)
#define	HUREL_KIND_IMM5S		(0x19)
#define	HUREL_KIND_DISP9		(0x1A)
#define	HUREL_KIND_JAL26		(0x1B)

// 計算の手順の1つ。値を積むか、演算子
struct HUTERM {
	bool	isOp;
	u8		code;		// 値ならセグメント番号（0 は数、HUREL_SEG_EXTERN は外部シンボル）、演算子なら番号（HuOperator）
	u32		value;		// 積む値（外部シンボルなら番号）
};

struct HURELOC {
	u32		pos;		// セグメント内の位置
	u8		flag;		// HUREL_FLAG_*。計算の手順は、HUREL_FLAG_STORE
	u16		kind;		// HUREL_KIND_*
	u8		seg;		// セグメント番号。HUREL_SEG_EXTERN なら外部シンボル。flag 0x81 で 0 なら、絶対アドレス
	u32		value;		// オフセット、外部シンボル番号、または絶対アドレス（flag 0x81）
	u32		addend = 0;				// 外部シンボルに足す数（flag 0x82、0x83）
	std::vector<HUTERM>	terms;		// 計算の手順（flag 0x88。seg と value は使わない）
};

// コマンドデータを解釈する。解釈できなければ false
bool decodeRelocs(const std::vector<u8> *cmd, std::vector<HURELOC> *out, std::string *err);

// コマンドデータにする（終端 0x0000 まで）
bool encodeRelocs(const std::vector<HURELOC> *relocs, std::vector<u8> *out, std::string *err);

// 空の HUFILE にする（種類を決める。stamp は0）
void init(HUFILE *file, HuKind kind);

// 読み込む。成功なら true。失敗したら false で、err に理由が入る（err は nullptr でもよい）
bool load(const u8 *data, size_t size, HUFILE *file, std::string *err);

// 書き出す。成功なら true。失敗（名前が長い、数が多いなど）したら false で、err に理由が入る
bool save(const HUFILE *file, std::vector<u8> *out, std::string *err);

}	// hufile
}	// c62dev

#endif	// __C62DEV_HUFILE_H__
