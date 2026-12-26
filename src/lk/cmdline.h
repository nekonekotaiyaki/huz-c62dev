//--------------------------------------------------------------------------------------------------
// File		: cmdline.h
// Desc		: huzlk のコマンドラインの解釈（ファイルの入出力は、読み込み関数を受け取って行う）
//
// 出典: FXLK.TXT（第3章 使用方法、第4章 セグメントの指定について）
//
// 【対応するもの】
//   @ファイル名              インダイレクトファイル（空白で区切ったスイッチとファイル名。入れ子も可）
//   -o ファイル名            出力する .ex の名前（-oファイル名 も可）
//   -p セグメント名,アドレス[,サイズ]   セグメントの配置。セグメント名は seg1+seg2+... も可
//   / セグメント名:アドレス[,ROMアドレス[,サイズ]]   同上（書式2）。ROMアドレスは、先頭アドレスと同じ値だけ
//                            / のあとの空白は、なくてもよい
//   -l パス名                入力ファイルの前に付けるフォルダー（-lパス名 も可）
//   -n                       ソースコードデバッグ情報を出さない（huzlk は、もともと出さない）
//   -v                       リンク終了後に、各セグメントの先頭、終了、長さを出す
//   -I                       セグメントの重複確認をしない
//   -B[ファイル名]           bin 出力（.ex の代わりに、生データだけを書く。ファイル名は、スイッチにくっつける）
//   -b[ファイル名]           bx 出力。-M[ファイル名] は Motorola S、-H[ファイル名] は Intel hex
//                            （これら4つは .ex の代わりの出力で、複数あれば最後の指定だけが有効。実機の fxlk と同じ）
//   -m[ファイル名]           マップファイルを出す。-y[ファイル名] は、シンボルファイル（.ex などとは別に、追加で書く）
//   -S 数                    最大セグメント数（10進数。受け取るだけで、使わない）
//   ファイル名               .o、.A（中身の識別子で見分ける）
// 【未対応（指定するとエラー）】
//   -s -r -P -e 、書式2の、先頭アドレスと違う ROMアドレス
// 【CAUTION】
//   - アドレス、サイズは、16進数のみ（先頭の $ か 0x は読み飛ばす）。FXLK.TXT の例にある式（64*1024）は未対応
//   - -l のフォルダーは、すべての入力ファイルに付ける。「フォルダー/ファイル名」と、/ でつなぐ
//   - 出力名は、-B などのファイル名、なければ -o、なければ最初の入力ファイルの拡張子を、形式の拡張子
//     （.ex、.bin、.bx、.mot、.hex）に変えた名前にする（実機の fxlk で、-o と -B を併用したとき、-o の名前で
//     bin が書かれた。-o を省略した場合の規則は、FXLK.TXT にない）
//   - -m、-y のファイル名は、スイッチにくっつけた名前、なければ出力ファイルの拡張子を .map、.sym に変えた名前
//     （実機の fxlk で、-o d.ex に -m -y を付けたとき d.map、d.sym が書かれた）
//   - スイッチの大文字、小文字は区別する（-b と -B が別のものなので）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_CMDLINE_H__
#define	__C62DEV_CMDLINE_H__

#include <string>
#include <vector>
#include "common/types.h"
#include "linker.h"
#include "outfmt.h"

namespace c62dev {
namespace lk {

// コマンドラインの解釈の結果
struct LKCOMMAND {
	std::string					outputPath;		// -o。空なら、指定なし
	LKFormat					format;			// 出力の形式（既定は .ex）
	std::string					formatPath;		// -B などに付けたファイル名。空なら、指定なし
	std::vector<std::string>	inputs;			// .o、.A のファイル名（-l を付けたもの）
	LKCONFIG					config;
	bool						verbose;
	bool						map;			// -m
	std::string					mapPath;		// -m に付けたファイル名。空なら、指定なし
	bool						sym;			// -y
	std::string					symPath;
};

// インダイレクトファイルを読む関数。成功なら true
typedef bool (*LKReadTextFunc)(const std::string *path, std::string *text, void *user);

// 解釈する。args は、プログラム名を除いた引数。成功なら true、失敗なら false で err に理由が入る
bool parseCommandLine(const std::vector<std::string> *args, LKReadTextFunc readText, void *user,
	LKCOMMAND *cmd, std::string *err);

// 16進数の文字列を読む（先頭の $、0x を読み飛ばす）。成功なら true
bool parseHex(const std::string &text, u32 *value);

}	// lk
}	// c62dev

#endif	// __C62DEV_CMDLINE_H__
