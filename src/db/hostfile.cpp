//--------------------------------------------------------------------------------------------------
// File		: hostfile.cpp
// Desc		: ボード上のプログラムの代わりに、ホストのファイルを読み書きする
//--------------------------------------------------------------------------------------------------
#include "hostfile.h"
#include <errno.h>

// エラーコード（PIOLIB.TXT 2.11）
#define	ERROR_FILE_NONE			(0x00)
#define	ERROR_FILE_NOT_FOUND	(0x02)
#define	ERROR_FILE_TOO_MANY		(0x04)
#define	ERROR_FILE_DENIED		(0x05)
#define	ERROR_FILE_NUMBER		(0x06)
#define	ERROR_FILE_MODE			(0x0C)
#define	ERROR_FILE_SEEK			(0x19)
#define	ERROR_FILE_WRITE		(0x1D)
#define	ERROR_FILE_READ			(0x1E)
#define	ERROR_FILE_OTHER		(0x1F)

namespace c62dev {
namespace db {

//--------------------------------------------------------------------------------------------------
// HostFile
// Desc		: コンストラクタ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
HostFile::HostFile()
{
	for (u32 i = 0; i < HOSTFILE_MAX; i++) {
		mFile[i].fp = nullptr;
		mFile[i].canRead = false;
		mFile[i].canWrite = false;
		mFile[i].last = ACCESS_NONE;
	}
	mError = ERROR_FILE_NONE;
}
//--------------------------------------------------------------------------------------------------
// ~HostFile
// Desc		: デストラクタ。開いたままのファイルを閉じる
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
HostFile::~HostFile()
{
	closeAll();
}
//--------------------------------------------------------------------------------------------------
// open
// Desc		: ファイルを開く
// Param	: ファイル名
//			: モード（r、w、a と +）
// Return	: ファイル番号。失敗なら -1
//--------------------------------------------------------------------------------------------------
s32 HostFile::open(const std::string &name, const std::string &mode)
{
	mError = ERROR_FILE_NONE;
	if (mode.empty() || ((mode[0] != 'r') && (mode[0] != 'w') && (mode[0] != 'a'))) {
		return (Fail(ERROR_FILE_MODE));
	}
	bool isUpdate = (mode.find('+') != std::string::npos);
	std::string binary(1, mode[0]);
	binary += isUpdate ? "b+" : "b";

	// Shift-JIS の2バイト目には \ と同じ値があるので、1バイト目の次は飛ばす 
	std::string path(name);
	for (size_t i = 0; i < path.size(); i++) {
		u8 c = (u8)path[i];
		if (((c >= 0x81) && (c <= 0x9F)) || ((c >= 0xE0) && (c <= 0xFC))) {
			i++;
		}
		else if (c == '\\') {
			path[i] = '/';
		}
	}

	for (u32 fh = HOSTFILE_FIRST; fh < HOSTFILE_MAX; fh++) {
		if (mFile[fh].fp != nullptr) {
			continue;
		}
		errno = 0;
		FILE *fp = fopen(path.c_str(), binary.c_str());
		if (fp == nullptr) {
			switch (errno) {
			case ENOENT:	return (Fail(ERROR_FILE_NOT_FOUND));
			case EMFILE:	return (Fail(ERROR_FILE_TOO_MANY));
			case EACCES:
			case EISDIR:	return (Fail(ERROR_FILE_DENIED));
			default:		return (Fail(ERROR_FILE_OTHER));
			}
		}
		mFile[fh].fp = fp;
		mFile[fh].canRead = isUpdate || (mode[0] == 'r');
		mFile[fh].canWrite = isUpdate || (mode[0] != 'r');
		mFile[fh].last = ACCESS_NONE;
		return ((s32)fh);
	}
	return (Fail(ERROR_FILE_TOO_MANY));
}
//--------------------------------------------------------------------------------------------------
// close
// Desc		: ファイルを閉じる
// Param	: ファイル番号
// Return	: なし
//--------------------------------------------------------------------------------------------------
void HostFile::close(u32 fh)
{
	HOSTFILE *file = Find(fh);
	if (file == nullptr) {
		return;
	}
	if (fclose(file->fp) != 0) {
		Fail(ERROR_FILE_WRITE);
	}
	file->fp = nullptr;
}
//--------------------------------------------------------------------------------------------------
// read
// Desc		: 読む
// Param	: ファイル番号
//			: 格納先
//			: 長さ
// Return	: 読んだ長さ（ファイルの終わりなら、指定より短い）。失敗なら -1
//--------------------------------------------------------------------------------------------------
s32 HostFile::read(u32 fh, u8 *data, u32 size)
{
	HOSTFILE *file = Find(fh);
	if (file == nullptr) {
		return (-1);
	}
	if (!file->canRead) {
		return (Fail(ERROR_FILE_DENIED));
	}
	if (!Switch(file, ACCESS_READ)) {
		return (Fail(ERROR_FILE_READ));
	}
	size_t n = fread(data, 1, size, file->fp);
	if ((n == 0) && (ferror(file->fp) != 0)) {
		clearerr(file->fp);
		return (Fail(ERROR_FILE_READ));
	}
	return ((s32)n);
}
//--------------------------------------------------------------------------------------------------
// write
// Desc		: 書く。すぐにファイルへ反映する
// Param	: ファイル番号
//			: データ
//			: 長さ
// Return	: 書いた長さ。失敗なら -1
//--------------------------------------------------------------------------------------------------
s32 HostFile::write(u32 fh, const u8 *data, u32 size)
{
	HOSTFILE *file = Find(fh);
	if (file == nullptr) {
		return (-1);
	}
	if (!file->canWrite) {
		return (Fail(ERROR_FILE_DENIED));
	}
	if (!Switch(file, ACCESS_WRITE)) {
		return (Fail(ERROR_FILE_WRITE));
	}
	size_t n = fwrite(data, 1, size, file->fp);
	if ((fflush(file->fp) != 0) || ((n == 0) && (size != 0))) {
		clearerr(file->fp);
		return (Fail(ERROR_FILE_WRITE));
	}
	return ((s32)n);
}
//--------------------------------------------------------------------------------------------------
// seek
// Desc		: 読み書きの位置を動かす。ファイルの先頭より前、終わりより後ろには動かせない
// Param	: ファイル番号
//			: 位置
//			: 基準（0: 先頭、1: 今の位置、2: 終わり）
// Return	: 動かしたあとの位置（先頭から）。失敗なら -1 で、位置は変わらない
//--------------------------------------------------------------------------------------------------
s32 HostFile::seek(u32 fh, s32 pos, u32 from)
{
	HOSTFILE *file = Find(fh);
	if (file == nullptr) {
		return (-1);
	}
	long now = ftell(file->fp);
	if ((from > 2) || (now < 0) || (fseek(file->fp, 0, SEEK_END) != 0)) {
		return (Fail(ERROR_FILE_SEEK));
	}
	long end = ftell(file->fp);
	s64 target = (s64)pos + ((from == 0) ? 0 : ((from == 1) ? now : end));
	bool ok = (target >= 0) && (target <= end);
	if (fseek(file->fp, ok ? (long)target : now, SEEK_SET) != 0) {
		ok = false;
	}
	file->last = ACCESS_NONE;
	return (ok ? (s32)target : Fail(ERROR_FILE_SEEK));
}
//--------------------------------------------------------------------------------------------------
// closeAll
// Desc		: 開いているファイルを、全部閉じる
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void HostFile::closeAll()
{
	for (u32 i = 0; i < HOSTFILE_MAX; i++) {
		if (mFile[i].fp != nullptr) {
			fclose(mFile[i].fp);
			mFile[i].fp = nullptr;
		}
	}
	mError = ERROR_FILE_NONE;
}
//--------------------------------------------------------------------------------------------------
// error
// Desc		: 最後の操作のエラーコード
// Param	: なし
// Return	: エラーコード（0 = 成功）
//--------------------------------------------------------------------------------------------------
u32 HostFile::error() const
{
	return (mError);
}
//--------------------------------------------------------------------------------------------------
// private
//--------------------------------------------------------------------------------------------------
// Fail
// Desc		: エラーコードを覚える
// Param	: エラーコード
// Return	: いつも -1
//--------------------------------------------------------------------------------------------------
s32 HostFile::Fail(u32 error)
{
	mError = error;
	return (-1);
}
//--------------------------------------------------------------------------------------------------
// Find
// Desc		: 番号から、開いているファイルを探す。操作の最初に呼ぶ（エラーコードを消す）
// Param	: ファイル番号
// Return	: ファイル。開いていなければ nullptr
//--------------------------------------------------------------------------------------------------
HostFile::HOSTFILE *HostFile::Find(u32 fh)
{
	mError = ERROR_FILE_NONE;
	if ((fh >= HOSTFILE_MAX) || (mFile[fh].fp == nullptr)) {
		Fail(ERROR_FILE_NUMBER);
		return (nullptr);
	}
	return (&mFile[fh]);
}
//--------------------------------------------------------------------------------------------------
// Switch
// Desc		: 読みと書きを切り替える（C の標準関数の決まりで、間に位置決めが要る）
// Param	: ファイル
//			: これからする操作
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool HostFile::Switch(HOSTFILE *file, Access access)
{
	bool ok = (file->last == ACCESS_NONE) || (file->last == access) || (fseek(file->fp, 0, SEEK_CUR) == 0);
	file->last = access;
	return (ok);
}

}	// db
}	// c62dev
