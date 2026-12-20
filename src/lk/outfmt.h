//--------------------------------------------------------------------------------------------------
// File		: outfmt.h
// Desc		: リンク結果（.ex の HUFILE）を、.ex 以外の出力形式にする（-B、-b、-M、-H）
//
// 出典: 実機の fxlk の出力（cseg 24バイトの1セグメント、cseg 0x8000 + dseg 0x9000 の2セグメント、配置
//       0x8000、0x12348000、0xFFFFC000 の、bin、bx、mot、hex）を、2026-12-20 に読み取った。FXLK.TXT は、
//       これらの中身を書いていない
//
// 【形式】いずれも、データを持つセグメント（bss は出さない）を、出力のセグメントの順に書く
//   bin: 生データだけ。最低アドレスから、最高アドレスの次まで並べ、隙間は 0xFF で埋める
//   bx : 'HU00BIN' + 0x1A + 00×8 の16バイト。セグメントごとに { u16 長さ(LE)、u32 アドレス(LE)、データ }。最後に u16 0
//   mot: Motorola S。セグメントごとに S2 の行（24bit アドレス。上位8bit は落ちる）。最後は S804000000FB。改行は CR LF
//   hex: Intel hex。セグメントごとに :LLAAAA00データCC の行。アドレスの上位16bit が変わるときは、先に
//        :03000002XXXXXXCC（XXXXXX = (上位16bit << 12) の下位24bit）。最後は :00000001FF。改行は CR LF
//
// 【資料にない、または推測で決めた点（CAUTION の一覧）】
//   - mot、hex の1行のデータは、最大32バイトにした（実物は、24バイトが1行に入ることしか見ていない）
//   - hex で、1行が上位16bitの境目（64KB）をまたぐときは、そこで行を分けて、種別 02 の行を出し直す（推測）。
//     上位16bit が0に戻るときも、000000 の行を出す（推測）
//   - bx の長さは u16 なので、0xFFFF バイトを超えるセグメントは、0xFFFF バイトずつに分ける（推測）
//   - -P（開始アドレス）は未対応なので、mot の終端は、常に実物と同じ S804000000FB
//   - アドレスが 32bit を超える並びと、データが空のセグメントの扱いは、見ていない（空のセグメントは出さない）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_OUTFMT_H__
#define	__C62DEV_OUTFMT_H__

#include <string>
#include <vector>
#include "common/types.h"
#include "lib/hufile/hufile.h"

namespace c62dev {
namespace lk {

#define	LK_BIN_MAX_SIZE			(0x10000000u)	// bin の大きさの上限（256MB。隙間を埋めるので、間違った指定を止める）
#define	LK_TEXT_LINE_MAX		(32)			// mot、hex の1行のデータの最大バイト数

enum LKFormat {
	LKFORMAT_EX = 0,	// .ex（既定）
	LKFORMAT_BIN,		// -B
	LKFORMAT_BX,		// -b
	LKFORMAT_MOT,		// -M
	LKFORMAT_HEX		// -H
};

// 形式の標準の拡張子（ドット付き）
const char *formatExtension(LKFormat format);

// .ex 以外の形式にする。ex は HUKIND_EXE。成功なら true、失敗なら false で err に理由が入る
bool makeOutput(const hufile::HUFILE *ex, LKFormat format, std::vector<u8> *out, std::string *err);

}	// lk
}	// c62dev

#endif	// __C62DEV_OUTFMT_H__
