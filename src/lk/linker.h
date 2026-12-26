//--------------------------------------------------------------------------------------------------
// File		: linker.h
// Desc		: リンカーの本体（ファイルの入出力を持たない）。.o と .A を受け取り、.ex（HUFILE）にする。
//			: コマンドラインの処理と、ファイルの読み書きは、別の層（huzlk）が行う。
//
// 出典: FXLK.TXT（第4章 セグメントの指定、第5章 特殊シンボル）、実物の .o、.A、.ex の読み取り
//       （LIST1.O + PIOLIB.A → LIST1.EX の一致を確認した。本のサンプルの 3DTEST.EX、3DTEST2.EX、STEST.EX も、手元にない
//       部品を .EX から補ってリンクすると、セグメントの並び、番号、アドレス、中身と、公開シンボルが一致した）
//
// 【動作】
//   1. 入力の .o を順に取り込み、公開シンボルを登録する（同じ名前が2つあればエラー）
//   2. 外部参照が未解決なら、公開している部品を .A から取り込む。.A は与えた順に1つずつ調べて、前のものには戻らない
//      （FXLK.TXT 3.3）。1つの .A の中では、部品の表を先頭から見て、取り込んだものがあれば、先頭からもう一度見る
//   3. 同じ名前のセグメントを、取り込んだ順につなげて、1つのセグメントにする
//   4. セグメントの配置を決める。-p の指定がないものは、base から、text、data、offset クラスの data、同じく bss、bss の
//      順に連続。同じクラスの中は、.o に出てきた順。-p で置いたものがあれば、次はその後ろから続ける
//   5. シンボルのアドレスを決め、リロケーションを適用して、.ex の HUFILE を作る
//
// 【資料にない、または推測で決めた点（CAUTION の一覧）】
//   - 配置の順で、実物の .EX で見たのは、text、data、gdseg、bss の並びと、cseg を既定と同じ 0x8000 に置いた例だけ。
//     gbseg の位置（gdseg の次）、-p で別の場所に置いたセグメントの後ろから続けること、-p がない zero クラスを
//     最後に置くことは、推測
//   - セグメントをつなぐときの境界合わせは、していない（実物にそれらしい隙間がなかった）
//   - 特殊シンボル _S<名前>、_E<名前> の _E は、開始 + 長さ（最後のバイトの次）にした。実物の fxlk のマップで
//     cseg が FFFFC000〜FFFFC017（長さ 0x18）のとき _Ecseg が FFFFC018 だった。offset クラスのセグメントの
//     _E が同じ形かは、確かめていない（FXLK.TXT の _Egdseg の例は、別の書き方）
//   - 公開シンボルの形: offset クラスは 0xA6（gp との差とアドレス。gp は GpBase）、アドレスが 0xFFFF を超えるものは
//     0xA2（32bit）、それ以外は 0xA0（実物の .EX で、0xA0 は 0xFFFF まで、0xA2 は 0x10026 から。zero クラスも 0xA0）
//   - セグメントのクラスは、フラグで見分ける（0x40 = offset クラス = gp 相対、0x80 = zero クラス。fxcc の
//     near、zero、#pragma defseg の実物で確認した）。標準の gdseg、gbseg に限らない
//   - 種類 0x05（ld、st の16ビットのオフセット）は、参照先のクラスで値が決まる（推測。FXLK.TXT 5.2、FXAS.TXT 4.1.2 から）:
//       zero クラス: 絶対アドレス（-0x8000〜0x7FFF の範囲。つまり 0x0000〜0x7FFF と 0xFFFF8000〜0xFFFFFFFF）
//       offset クラス: gp との差。gp の値は、gdseg の先頭 + 0x8000（gdseg がなければ、offset クラスで一番低いセグメント）
//     それ以外のクラスへの参照は、エラーにする。数（公開した .equ）と、計算の手順の結果は、そのまま範囲を調べる。
//     offset クラスのセグメントの _S、_E には、0x8000 を足す
//   - リロケーションの書き込み場所に最初から入っている値（加算値）は、実物ではすべて 0 だった。0 でなければ
//     エラーにする（意味が確認できないため）
//   - デバッグ情報は、出力しない（.ex の形式でのまとめ方が不明）
//   - 出力の公開シンボルは、アドレスの順で、すべて出す（実物の .EX がこの順）。同じアドレスなら、取り込んだ順（推測）
//   - 計算の手順（hufile.h）は、fxas と同じ計算をする（lib/hufile/hucalc.h）。種類 0x01（16ビット）と 0x05 では、offset
//     クラスのシンボルの値を gp との差にして計算する。ほかの種類では、アドレスにする
//   - 値の範囲（FXLK.TXT 第6章のエラー）は、fxas が数を調べる範囲と同じにした
//   - 公開された数（.globl した .equ。セグメント番号 0）は、アドレスと同じ形（0xA0、大きければ 0xA2）で .ex に書く（推測）
//   - .o でアドレスが決まっているセグメント（フラグ 0x1000。アセンブラの .text "名前",アドレス など）は、そこに置く。
//     2つの .o で決まっているか、-p でも指定したら、エラーにする（FXLK.TXT の Invalid segment origin）
//   - 知らない種類のリロケーションを含む部品は、エラーにする
//   - 出力セグメントの並びと番号は、-p に書いた名前の順、続いて、.o に出てきた順。使われない名前も、番号には数える
//     （実物の .EX がこの形）。フラグは、元に 0x1000 を足す
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_LINKER_H__
#define	__C62DEV_LINKER_H__

#include <string>
#include <vector>
#include "common/types.h"
#include "lib/hufile/hufile.h"
#include "lib/hufile/hulib.h"

namespace c62dev {
namespace lk {

#define	LK_BASE_DEFAULT			(0x8000)		// 指定がないときの先頭アドレス
#define	LK_GP_OFFSET			(0x8000)		// offset クラスのセグメントの _S、_E に足す値。gp と先頭の差

// 入力の .o
struct LKOBJECT {
	std::string				name;		// エラーメッセージ用（ファイル名）
	hufile::HUFILE			file;
};

// 入力の .A
struct LKLIBRARY {
	std::string				name;		// エラーメッセージ用（ファイル名）
	hufile::HULIB			lib;
};

// セグメントの配置指定（fxlk の -p seg1+seg2,addr[,size] と同じ）
struct LKPLACE {
	std::vector<std::string>	segments;	// 連続して置くセグメント
	u32							address;
	u32							maxSize;	// 0 なら、大きさの確認をしない（合計の大きさ）
};

// 設定
struct LKCONFIG {
	u32						base;		// 指定がないセグメントの先頭
	u32						stamp;		// 出力の日時
	bool					noOverlapCheck;	// true なら、セグメントの重なりを調べない（fxlk の -I）
	std::vector<LKPLACE>	places;
};

// リンクの結果の詳細（マップ、シンボルファイル用）
struct LKINFOSEG {					// 入力の .o の1セグメントの置き場所
	std::string				name;
	u32						start;
	u32						end;		// 最後のバイト
	u32						size;
};
struct LKINFOMODULE {				// 入力の .o（.A の部品は、リンクに使ったものだけ。名前は 「.Aのファイル名(部品名)」）
	std::string				name;
	std::vector<LKINFOSEG>	segments;	// 大きさが0のものは、入れない
};
struct LKINFOSYMBOL {				// 公開シンボルと、特殊シンボル（_S<名前>、_E<名前>）
	std::string				name;
	u32						value;		// gp 相対の公開シンボルは gp との差。特殊シンボルは、その値（offset クラスは +0x8000 を含む）
	u32						address;	// gp 相対のときの実アドレス
	u32						file;		// 入力ファイルの番号（1から。.A の部品も、リンクに使った順に数える）。特殊シンボルは 1
	bool					gp;			// マップの「値/アドレス/」の形で出すもの（gp 相対の公開シンボルと、offset クラスの _S、_E）
};
struct LKINFO {
	std::vector<LKINFOMODULE>	modules;
	std::vector<LKINFOSYMBOL>	symbols;	// 公開シンボル（.ex の順）、続いて、セグメントごとの _S、_E
};

// 設定の初期値にする
void initConfig(LKCONFIG *config);

// リンクする。成功なら true。失敗したら false で、err に理由が入る（err は nullptr でもよい）
// info が nullptr でなければ、マップ、シンボルファイル用の情報も返す
bool link(const std::vector<LKOBJECT> *objects, const std::vector<LKLIBRARY> *libs, const LKCONFIG *config,
	hufile::HUFILE *out, std::string *err, LKINFO *info = nullptr);

}	// lk
}	// c62dev

#endif	// __C62DEV_LINKER_H__
