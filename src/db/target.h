//--------------------------------------------------------------------------------------------------
// File		: target.h
// Desc		: ボード上のモニタ（ROM）に命令を送る
//
// 出典: 実機のホスト側ドライバの動き（huz-c62env の docs/rom-design.md 4 節に、まとめてある）
//   - 動いているプログラムを NMI で止めると、ROM が理由を1バイト送る（値は PIO.TXT の実行ステータス）。
//     それから、命令 0x48 0x75（"Hu"）、番号を送る。数値は4バイトで、下位が先
//   - 4 再開、5 レジスタを読む、6 レジスタを書く、7 主メモリを読む、8 主メモリに書く
//   - 実行は、5 で読んで、0x41 を送り、PC と PSW（0x1000）を書き換えて 6 で戻し、4 で再開する
//   - 動いているプログラムは、ホストへリクエストを送ることがある（番号は PIO.TXT の実行ステータスの 0x80 以上）。止まった理由と
//     同じところに来るが、プログラムは止まらない。文字の表示と、ファイルの読み書きに
//     対応する（0x82 キー入力は、まだ）。続くデータの形は、FXDB の受け方から分かったこと（huz-c62env の docs/rom-design.md 4 節）
// 【CAUTION】
//   - レジスタの 0xA8 バイトの並びは、r0〜r31、EIPC、FEPC、PSW、PIR、PC の位置だけを使う（ほかは未確認）
//   - 命令 0x41 の意味は分からない。ドライバに合わせて送る
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_DB_TARGET_H__
#define	__C62DEV_DB_TARGET_H__

#include "hostfile.h"
#include "link.h"
#include <string>
#include <vector>

#define	TARGET_CTX_SIZE			(0xA8)
#define	TARGET_REG_COUNT		(32)
#define	TARGET_REG_SP			(3)
#define	TARGET_REG_LP			(31)
#define	TARGET_STATUS_KEYBREAK	(0x01)
#define	TARGET_STATUS_DOUBLE	(0x04)		// 二重例外
#define	TARGET_STATUS_SOFTBREAK	(0x07)		// trap $1F
#define	TARGET_STATUS_BRK_FIRST	(0x12)		// trap $10
#define	TARGET_STATUS_BRK_LAST	(0x19)		// trap $17

// プログラムの始め方
struct TARGETSTART {
	u32		address;
	bool	isMain;		// main から始める。sp と lp も決める
	u32		sp;
	u32		lp;
};

namespace c62dev {
namespace db {

// 止まっているプログラムのレジスタ
struct TARGETREGS {
	u32		r[TARGET_REG_COUNT];
	u32		psw;
	u32		pir;
	u32		pc;
	u32		eipc;			// 割り込みの処理中なら、戻り先
	u32		fepc;
};

class Target {
public:
	Target(ILink *link);
	virtual ~Target();

	// どれも、成功なら true。失敗の理由は error()。止まっていなければ、先に止める
	bool readMemory(u32 address, u32 size, std::vector<u8> *out);
	bool writeMemory(u32 address, const u8 *data, u32 size);
	bool readRegs(TARGETREGS *regs);
	bool stop();

	// 止まっているプログラムの PC だけを変える
	bool writePc(u32 address);

	// 次の resume で、start のとおりに動くようにする（まだ動かさない）
	bool prepare(const TARGETSTART *start);

	// 実行する。resume は、止まった所から続ける
	bool run(const TARGETSTART *start);
	bool run(u32 address);
	bool resume();

	// 動いているプログラムが止まるのを、最大 timeout ミリ秒待つ。止まったら、*status に理由。まだなら *status は 0
	// 待っている間にリクエストが来たら、1つ処理して戻る
	bool waitStop(u32 timeout, u32 *status);

	// プログラムが表示した文字を取り出す（取り出したら空になる）。文字コードは、プログラムが送ったまま
	std::string takeText();

	// プログラムが開いたままのファイルを、全部閉じる
	void closeFiles();

	// ブレークを送る（止まるのは待たない）
	bool requestBreak();

	bool reset();
	bool isStopped() const;
	bool isConnected() const;
	const std::string &error() const;

	// 使う側が見つけた失敗を、error() に入れて、false を返す
	bool fail(const std::string &message);

private:
	bool SendCommand(u32 cmd);
	bool SendWords(u32 a, u32 b);
	bool Recv(u8 *data, u32 size);
	bool RecvWord(u32 *value);
	bool RecvString(std::string *text);
	bool SendWord(u32 value);
	bool ReadContext(u8 *ctx);
	bool WriteContext(const u8 *ctx);
	bool Request(u8 no);
	bool RequestOpen();
	bool RequestRead();
	bool RequestWrite();
	bool RequestSeek();

	ILink		*mLink;
	bool		mStopped;		// ROM のモニタが、命令を待っている
	std::string	mText;			// プログラムが表示した文字で、まだ取り出していないもの
	HostFile	mFiles;			// プログラムが開いたファイル
	std::string	mError;
};

// 止まった理由の表示（FXDB.TXT 6.2 の文言。なければ番号）
std::string statusText(u32 status);

}	// db
}	// c62dev

#endif	// __C62DEV_DB_TARGET_H__
