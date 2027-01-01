//--------------------------------------------------------------------------------------------------
// File		: link.h
// Desc		: ボードとの通信路の口。DBPIO を流れるバイトの列と、ブレーク、リセットだけを扱う
//			: huz（TCP）のほかに、実機のドライバなどを、後から足せるようにするため
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_DB_LINK_H__
#define	__C62DEV_DB_LINK_H__

#include "common/types.h"

namespace c62dev {
namespace db {

class ILink {
public:
	ILink() { }
	virtual ~ILink() { }

	// 送る。成功なら true（ボードが受け取ったかどうかは、分からない）
	virtual bool send(const u8 *data, u32 size) = 0;

	// 受け取る。何か届くまで、最大 timeout ミリ秒待つ。
	// 届いたバイト数を返す。0 は時間切れ、-1 は通信路が切れた
	virtual s32 recv(u8 *data, u32 size, u32 timeout) = 0;

	// 次に送るもので、プログラムが動き始めることを知らせる。止まるまでの間、バックアップメモリの読み書きは、相手（huz）が答える。
	// 成功なら true
	virtual bool startProgram() = 0;

	// ボード上のプログラムを止める（NMI）。成功なら true
	virtual bool breakProgram() = 0;

	// ボードをリセットして、終わるまで待つ。それまでに届いていたデータは捨てる。成功なら true
	virtual bool resetBoard() = 0;

	// つながっているか。送るか受け取るときに分かるので、切れてすぐには、分からない
	virtual bool isConnected() const = 0;
};

}	// db
}	// c62dev

#endif	// __C62DEV_DB_LINK_H__
