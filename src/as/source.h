//--------------------------------------------------------------------------------------------------
// File		: source.h
// Desc		: ソースの行を、1行ずつ取り出す（インクルード、マクロ、繰り返しを広げる）
//
// 出典: FXAS.TXT（4.6 マクロ、4.7 インクルード、4.11 繰り返し）、実物の fxas の出力
//
// 【しくみ】 読んでいる途中のものを、FRAME として積む。一番上の FRAME から行を取り出して、終わったら下に戻る
//   ファイル     行をそのまま出す
//   マクロ       本体の行の仮パラメータとローカルシンボルを、置き換えて出す
//   繰り返し     本体の行を、回数だけ出す
//   条件アセンブルや、疑似命令の意味は、ここでは扱わない（assembler_pre.cpp）
// 【置き換え】
//   - 名前（英字、_、?、@ で始まり、数字も続けられる）が、まるごと仮パラメータと同じなら、置き換える。大文字と小文字は区別する
//   - 文字列と文字定数の中では、&名前& だけを置き換える。外でも &名前& は使えて、前後の文字とつながる（sh&dir& など）
//   - コメントは置き換えない
// 【CAUTION】（資料にないので、実物の fxas の出力に合わせたもの）
//   - x&y の & は、論理積のまま。x&y&1 は、&y& のほうが先に効く
//   - マクロの中でマクロを定義するとき、内側の仮パラメータと同じ名前は、外側の値に置き換えない
//   - ローカルシンボルは、@M0000 からの続き番号の名前になる。@ で始まるので、公開できない
// 【fxas と違えたもの】
//   - fxas は、% のすぐ後ろの名前を置き換えない（7%x がエラーになる）。ここでは置き換える
//   - fxas は、文字列の中の \" を文字列の終わりと間違えて、その後ろの名前を置き換える。ここでは置き換えない
//   - fxas は、文字列の最後に、仮パラメータではない &名前& があると、文字列の終わりを読み落とす。ここではそのまま残す
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_AS_SOURCE_H__
#define	__C62DEV_AS_SOURCE_H__

#include <memory>
#include <string>
#include <vector>
#include "common/types.h"
#include "expr.h"

namespace c62dev {
namespace as {

#define	AS_MACRO_NEST_MAX	(32)		// マクロと繰り返しの深さ（FXAS.TXT の 4.11）
#define	AS_INCLUDE_NEST_MAX	(16)		// インクルードの深さ（FXAS.TXT の 4.7）

typedef std::shared_ptr<const std::vector<std::string>>	ASTEXT;		// 行の並び

// マクロ
struct ASMACRO {
	std::vector<std::string>	params;
	ASTEXT						body;
};

// パス2で、その行をどう扱うか
enum AsLineKind {
	ASLINE_NORMAL = 0,
	ASLINE_LABEL,		// ラベルだけを処理する（後ろは、パス1で済んでいる）
	ASLINE_DONE			// 何もしない
};

// 広げたあとの1行
struct ASLINE {
	AsLineKind	kind;
	u32			file;		// SourceReader::fileName() の番号
	u32			line;		// ファイルの行（1から）。マクロと繰り返しの中なら、呼び出した行
	bool		failed;		// もうエラーを記録した
	bool		expanded;	// マクロか繰り返しの中の行
	std::string	text;
};

class SourceReader {
public:
	SourceReader();
	virtual ~SourceReader();

	// 最初のファイルを入れる。名前は空にする
	void begin(const std::string *text, bool noEscape);

	// 読んでいる途中のものを足す。深すぎるなら false
	bool pushFile(const std::string *name, const std::string *text);
	bool pushMacro(const ASMACRO *macro, const std::vector<std::string> *args, size_t conditions);
	bool pushRepeat(const ASTEXT *body, u32 count, size_t conditions);

	// 次の行を取り出す。もうなければ false
	bool next(ASLINE *line);

	// .local。マクロか繰り返しの中でなければ false
	bool addLocal(const std::string *name);

	// .exitm。一番内側のマクロか、繰り返しの今の回を、終わりにする。なければ false。
	// conditions には、それを始めたときの条件アセンブルの深さを返す
	bool leave(size_t *conditions);

	const std::string *fileName(u32 file) const {
		return (&mFileNames[file]);
	}

private:
	enum FrameKind {
		FRAME_FILE = 0,
		FRAME_MACRO,
		FRAME_REPEAT
	};
	struct FRAME {
		FrameKind	kind;
		ASTEXT		lines;
		size_t		pos;
		u32			file;
		u32			repeat;		// 残りの回数（今の回を除く）
		size_t		conditions;
		std::vector<std::string>	names;		// 置き換える名前。.local で増える
		std::vector<std::string>	values;
		std::vector<std::vector<std::string>>	hidden;	// 中で定義しているマクロの、仮パラメータとローカルシンボル
	};

	void PushFrame(FrameKind kind, const ASTEXT *lines, size_t conditions);
	void MakeLine(FRAME *f, const std::string *src, std::string *out);

	std::vector<FRAME>			mFrames;
	std::vector<std::string>	mFileNames;
	u32							mLocalNo;		// 次のローカルシンボルの番号
	u32							mMacroDepth;	// 積んでいるマクロと繰り返しの数
	u32							mFileDepth;		// 積んでいるファイルの数（最初のファイルも数える）
	bool						mNoEscape;
};

// 行の始めのラベルを読む。なければ false で、位置は変わらない。global は、:: が付いているか
bool readLabel(ASCURSOR *cur, std::string *label, bool *global);

// 行の中の、命令か疑似命令の名前を読む（小文字、先頭の . は取る）。ラベルがあれば label に入れる。
// 名前がなければ false。cur は、名前の次の位置になる
bool readStatement(const std::string *line, ASCURSOR *cur, std::string *label, std::string *name);

// マクロの実引数を1つ、書いてあるとおりに読む（, か行の終わりまで。, は読まない）。comma が false なら、, も中身にする
bool readArgument(ASCURSOR *cur, bool comma, std::string *out, std::string *err);

}	// as
}	// c62dev

#endif	// __C62DEV_AS_SOURCE_H__
