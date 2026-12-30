//--------------------------------------------------------------------------------------------------
// File		: toolhome.h
// Desc		: 配ったフォルダーの場所。環境変数なしで、ヘッダーとライブラリを見つけるため
//
//   huz/bin/      ツール（実行ファイル）。ここに PATH を通すだけで使える
//   huz/include/  ヘッダー。huzcp が、最後に探す
//   huz/lib/      ライブラリと起動コード。huzcc が、最後に探す
//
// 今動いている実行ファイルの場所から数える。上のような並びになっていなければ、何も見つからないだけで、害はない
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_TOOLHOME_H__
#define	__C62DEV_TOOLHOME_H__

#include <string>

namespace c62dev {
namespace toolhome {

// 実行ファイルのあるフォルダーの、1つ上（上の例なら huz）の、中のフォルダーの場所。分からなければ空
std::string folder(const char *name);

// 1つ上のフォルダーを、決めてしまう。テストのため。nullptr で、元に戻す
void set(const char *path);

}	// toolhome
}	// c62dev

#endif	// __C62DEV_TOOLHOME_H__
