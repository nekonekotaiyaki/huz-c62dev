//--------------------------------------------------------------------------------------------------
// File		: hulib.h
// Desc		: PC-FXGA の SDK のライブラリ（.A、HuLIB）の読み書き。中身は、オブジェクトファイル（.o）の並び。
//			: 値はすべてビッグエンディアン。
//
// 出典: 実物（SDK 付属の PIOLIB.A、VLIB.A、VPSGLIB.A、FILELIB.A、LIBAGL.A、LIBASL.A、LIBFARL.A）を読んだ結果。
//       これ以外の資料は見ていない。
//
// 【ファイルの配置】（7本とも、この並びだった。書き出しも、この並びにする）
//   0x00  ヘッダ（0x20バイト）
//   0x20  部品の表（0x40バイト × 部品数）
//   ...   公開シンボルの索引（部品の順に、公開シンボルの名前を NUL 区切りで並べたもの）
//   ...   部品の中身（.o そのもの）。部品の順に、すき間なく
//
// 【ヘッダ】
//   +0x00 識別子 8バイト "HuLIB001"、+0x08 作成した日時（4バイト。.o と同じ形）
//   +0x0C 部品数、+0x10 公開シンボルの総数、+0x14 索引の位置（= 0x20 + 0x40 × 部品数）、
//   +0x18 索引の大きさ、+0x1C 0
// 【部品の表】
//   +0x00 名前 32バイト（NUL で埋める。つまり31文字まで）、+0x20 その部品の公開シンボル数、
//   +0x24 その部品の、索引での大きさ、+0x28 中身の位置、+0x2C 中身の大きさ、
//   +0x30 16バイト（日時と属性のように見える。下の CAUTION）
//
// 【資料にない、または推測で決めた点（CAUTION の一覧）】
//   - 部品の +0x30 の16バイトは、4つの32ビット。2つ目は、登録したファイルの日時（fxlib の -u が、これと比べる）。
//     1つ目も日時（DOS の fxlib では2つ目と同じ。SDK の7本では違う。ctime か atime と思われる）。3つ目は、SDK の7本では
//     0x03F4120E、DOS の fxlib では 0（Unix のユーザー番号と思われる）。4つ目は、上の16ビットがファイルモード
//     （SDK の7本は 0x81A4、DOS の fxlib は 0x01B6）と思われる。読み書きでは、値をそのまま保つ
//   - 名前の長さの上限は、表の幅（31文字）から決めた。SDK がもっと短く制限しているかは、見ていない
//   - 索引は、部品の公開シンボルと必ず同じ。読むときに、違えば失敗にする（索引だけを信じることはしない）
//   - 部品が .o でないもの（別の識別子）は、見ていない。読むときに失敗にする
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_HULIB_H__
#define	__C62DEV_HULIB_H__

#include <string>
#include <vector>
#include "common/types.h"
#include "hufile.h"

namespace c62dev {
namespace hufile {

#define	HULIB_HEADER_SIZE		(0x20)
#define	HULIB_ENTRY_SIZE		(0x40)
#define	HULIB_NAME_MAX			(31)			// 名前の最大の長さ
#define	HULIB_MEMBER_MAX		(65536)			// 読むときの上限

// 部品1つ
struct HULIBMEMBER {
	std::string			name;
	u8					info[16];		// 表の +0x30（日時など。上の CAUTION）
	std::vector<u8>		data;			// .o の中身
};

// ライブラリ1つ
struct HULIB {
	u32						stamp;			// ヘッダの +0x08（日時）
	std::vector<HULIBMEMBER>	members;
};

// 空の HULIB にする
void initLib(HULIB *lib);

// 読み込む。成功なら true。失敗したら false で、err に理由が入る（err は nullptr でもよい）
bool loadLib(const u8 *data, size_t size, HULIB *lib, std::string *err);

// 書き出す。部品は、.o として読めるものだけ（公開シンボルの索引を作るため）
bool saveLib(const HULIB *lib, std::vector<u8> *out, std::string *err);

// 名前で部品を探す。なければ nullptr
const HULIBMEMBER *findMember(const HULIB *lib, const char *name);

}	// hufile
}	// c62dev

#endif	// __C62DEV_HULIB_H__
