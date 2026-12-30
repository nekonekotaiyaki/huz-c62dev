//--------------------------------------------------------------------------------------------------
// File		: hostfile.h
// Desc		: ボード上のプログラムの代わりに、ホストのファイルを読み書きする
//
// 出典: 関数の意味とエラーコードは PIOLIB.TXT 2.3〜2.7、2.11。ファイル番号が 2〜9 なのは、FXDB と同じ
// 【CAUTION】
//   - ファイル名の \ は / に置き換えて開く（Windows でも Linux でも開ける）。相対パスは、huzdb を起動したフォルダーから。
//     文字コードは変換しないので、Shift-JIS の漢字の名前は、日本語の Windows でだけ開ける
//   - いつもバイナリで開く（モードに b がなくても、改行を変換しない）
//   - 番号 0、1 は、バックアップメモリ（内蔵、カード）。huz が答えるので、ここには来ない
//   - エラーコードは MS-DOS の番号。ホストの OS のエラーを、近いものに置き換える
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_DB_HOSTFILE_H__
#define	__C62DEV_DB_HOSTFILE_H__

#include "common/types.h"
#include <stdio.h>
#include <string>

#define	HOSTFILE_FIRST		(2)
#define	HOSTFILE_MAX		(10)		// 番号は、これより小さい

namespace c62dev {
namespace db {

class HostFile {
public:
	HostFile();
	virtual ~HostFile();

	// どれも、失敗なら -1。理由は error()
	s32 open(const std::string &name, const std::string &mode);
	void close(u32 fh);
	s32 read(u32 fh, u8 *data, u32 size);
	s32 write(u32 fh, const u8 *data, u32 size);
	s32 seek(u32 fh, s32 pos, u32 from);

	void closeAll();

	// 最後の操作のエラーコード（0 = 成功）
	u32 error() const;

private:
	enum Access {
		ACCESS_NONE,
		ACCESS_READ,
		ACCESS_WRITE,
	};

	struct HOSTFILE {
		FILE	*fp;
		bool	canRead;
		bool	canWrite;
		Access	last;		// 読みと書きを切り替えるときは、位置を決め直す必要がある
	};

	s32 Fail(u32 error);
	HOSTFILE *Find(u32 fh);
	bool Switch(HOSTFILE *file, Access access);

	HOSTFILE	mFile[HOSTFILE_MAX];
	u32			mError;
};

}	// db
}	// c62dev

#endif	// __C62DEV_DB_HOSTFILE_H__
