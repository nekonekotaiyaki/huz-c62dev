//--------------------------------------------------------------------------------------------------
// File		: preproc.h
// Desc		: C のプリプロセッサの本体。ソース（UTF-8）を、マクロなどを広げた1つの文にする。ファイルの読み書きはしない
//
// 出典: ISO/IEC 9899:1990（C90）の 6.8。C90 にないところは、実物の fxcp（1.05）の出力。fxcp の説明書は手元にない
//
// 【対応するもの】
//   #include #define #undef #if #ifdef #ifndef #elif #else #endif #line #error #pragma、マクロの # と ##
//   #asm 〜 #endasm。中は、マクロの置き換えと、コメントの削除だけをして、行の形を変えずに出す。中でも #if などは使える
//   #warning（警告を出す）。# 行番号 "ファイル名"（#line と同じ。もう一度通せるように）
// 【はじめから定義してあるマクロ】
//   __FILE__ __LINE__ __DATE__ __TIME__ __STDC__（1） __FXCC__（1。当時のソースの #ifdef のため） __HUZCC__（1） __VERSION__
// 【#include の探し方】
//   "名前": 今のファイルのフォルダー、今のフォルダー、-I の順、環境変数 VINCLUDE（; で区切る）、配ったフォルダーの include
//   <名前>: -I の順、環境変数 VINCLUDE、配ったフォルダーの include
// 【出力】
//   ファイルと行が変わるところに、# 行番号 "ファイル名" を出す。空行は、8行までなら、そのまま出す
// 【fxcp に合わせたもの】
//   - マクロの引数の数が合わないときは、警告にして、足りない分は空にする。余りは捨てる
//   - #pragma の後ろも、マクロを置き換える
//   - #else と #endif の後ろに何か書いてあっても、読まない
// 【fxcp と違えたもの】（C90 に合わせた）
//   - "名前" は、まず、今のファイルのフォルダーを探す（fxcp は、今のフォルダーと -I だけ）
//   - コメントは、空白1つになる（fxcp は、何もなくなって、a/**/b が ab になる）。名前をつなぐときは ## を使う
//   - #if の式でも、引数付きのマクロを使える（fxcp はエラーになる）。0 での割り算はエラーにする（fxcp は止まる）
//   - お互いを呼び合うマクロは、そこで置き換えをやめる（fxcp はエラーにする）
//   - つながって別の意味になるところには、空白を入れる（-N で N が -1 なら、- -1）
//   - #文字列化で、間の空白は、いくつあっても1つにする
//   - __FILE__ の中の \ は、\\ にする
//   - #asm の中の、知らない # の行は、アセンブラのコメントとみなして捨てる（fxcp はエラーにする）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_CP_PREPROC_H__
#define	__C62DEV_CP_PREPROC_H__

#include <deque>
#include <map>
#include "lexer.h"

namespace c62dev {
namespace cp {

#define	CP_INCLUDE_NEST_MAX	(64)

// ファイルを読む関数。なければ false
typedef bool (*CPReadFunc)(const std::string *path, std::string *data, void *user);

// -D か -U
struct CPDEFINE {
	bool		undefine;
	std::string	text;		// 名前[=値]
};

struct CPCONFIG {
	std::vector<std::string>	paths;		// -I と、VINCLUDE と、配ったフォルダーの include。探す順
	std::vector<CPDEFINE>		defines;	// 書いた順
	bool		noMarker;		// -P。# 行番号 を出さない
	std::string	date;			// __DATE__（"Dec 27 2026" の形。引用符はなし）
	std::string	time;			// __TIME__
	std::string	version;		// __VERSION__
	CPReadFunc	readFile;
	void		*user;
};

// 設定を、何も指定しないときの値にする
void initConfig(CPCONFIG *config);

struct CPERROR {
	bool		warning;
	std::string	file;
	u32			line;
	std::string	message;
};

class Preprocessor {
public:
	Preprocessor();
	virtual ~Preprocessor();

	// 処理する。name は、ソースの名前。エラーがなければ true
	bool run(const std::string *name, const std::string *source, const CPCONFIG *config, std::string *out);

	// エラーと警告。出た順
	const std::vector<CPERROR> *errors() const {
		return (&mErrors);
	}

private:
	enum CpMacroKind {
		CPMACRO_OBJECT = 0,
		CPMACRO_FUNCTION,
		CPMACRO_FILE,			// __FILE__
		CPMACRO_LINE			// __LINE__
	};
	struct MACRO {
		CpMacroKind					kind;
		std::vector<std::string>	params;
		std::vector<CPTOKEN>		body;
	};
	// #if の1段
	struct CONDITION {
		bool	parent;		// 外側が有効
		bool	taken;		// もう、どれかが成り立った
		bool	now;		// 今の行が有効
		bool	closed;		// #else があった
		u32		line;
	};
	// 読んでいるファイル
	struct SOURCE {
		std::string		name;		// #line で変わる
		std::string		folder;		// 最後に / か \ が付く。今のフォルダーなら空
		Lexer			lexer;
		u32				offset;		// 行番号に足す数（#line）
		std::vector<CONDITION>	conditions;
	};
	struct DIRECTIVE {
		const char	*name;
		void		(Preprocessor::*func)(std::vector<CPTOKEN> *args);
		bool		always;			// 飛ばしている途中でも見る
	};
	static const DIRECTIVE Directives[];

	void AddMessage(bool warning, u32 line, const std::string *message);
	void Error(const char *message);
	void Error(const char *message, const std::string *name);
	void Warning(const char *message, const std::string *name);

	// 行を読む
	void ProcessSource(const std::string *name, const std::string *path, const std::string *text);
	bool ReadLine(std::vector<CPTOKEN> *line);
	bool IsActive() const {
		return (mSource->conditions.empty() || mSource->conditions.back().now);
	}
	bool PullLine(bool inArguments);
	void ProcessDirective(std::vector<CPTOKEN> *line);

	// マクロ
	static MACRO *FindMacro(std::map<std::string, MACRO> *macros, const CPTOKEN *t);
	void DefineText(const char *name, const std::string *text);
	void DefineOption(const CPDEFINE *option);
	void Expand(bool canPull, std::vector<CPTOKEN> *out);
	void ExpandAll(const std::vector<CPTOKEN> *in, std::vector<CPTOKEN> *out);
	bool ReadArguments(CPTOKEN *name, const MACRO *macro, bool canPull, std::vector<std::vector<CPTOKEN>> *args);
	void Substitute(const CPTOKEN *name, const MACRO *macro, const std::vector<std::vector<CPTOKEN>> *args, std::vector<CPTOKEN> *out);
	static void Stringize(const std::vector<CPTOKEN> *arg, CPTOKEN *out);
	static void Paste(std::vector<CPTOKEN> *out, const CPTOKEN *right);

	// ディレクティブ
	void DirDefine(std::vector<CPTOKEN> *args);
	void DirUndef(std::vector<CPTOKEN> *args);
	void DirInclude(std::vector<CPTOKEN> *args);
	void DirIf(std::vector<CPTOKEN> *args);
	void DirIfdef(std::vector<CPTOKEN> *args);
	void DirIfndef(std::vector<CPTOKEN> *args);
	void DirElif(std::vector<CPTOKEN> *args);
	void DirElse(std::vector<CPTOKEN> *args);
	void DirEndif(std::vector<CPTOKEN> *args);
	void DirLine(std::vector<CPTOKEN> *args);
	void DirError(std::vector<CPTOKEN> *args);
	void DirWarning(std::vector<CPTOKEN> *args);
	void DirPragma(std::vector<CPTOKEN> *args);
	void DirAsm(std::vector<CPTOKEN> *args);
	void DirEndasm(std::vector<CPTOKEN> *args);
	bool ReadCondition(const std::vector<CPTOKEN> *args);
	void PushCondition(bool result);
	bool ReadDefined(const std::vector<CPTOKEN> *args);
	bool OpenInclude(const std::string *name, bool quoted);

	// 出力
	void Sync(u32 line);
	void Put(const CPTOKEN *t);
	void PutLine(u32 line, const std::string *text);

	const CPCONFIG					*mConfig;
	std::string						*mOut;
	std::vector<CPERROR>			mErrors;
	std::map<std::string, MACRO>	mMacros;
	std::map<std::string, std::string>	mFiles;		// 読んだファイル
	SOURCE							*mSource;		// 今のファイル
	u32								mNest;			// #include の深さ
	u32								mLine;			// 今の行（ディレクティブとエラーの表示用）
	std::deque<CPTOKEN>				mInput;			// まだ置き換えていないトークン
	std::vector<CPTOKEN>			mPending;		// 先に読んでしまった、ディレクティブの行
	bool							mInAsm;
	u32								mAsmLine;		// #asm の行と、#include の深さ
	u32								mAsmNest;
	bool							mStop;			// #error があった

	std::string						mOutFile;		// 出力の今の場所
	u32								mOutLine;
	bool							mOutTop;		// 行の始め
	CPTOKEN							mLast;			// 最後に出したトークン
};

}	// cp
}	// c62dev

#endif	// __C62DEV_CP_PREPROC_H__
