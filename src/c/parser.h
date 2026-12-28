//--------------------------------------------------------------------------------------------------
// File		: parser.h
// Desc		: huzc の構文解析。トークンの並びから、型の検査が終わった構文木を作る
//
// 出典: ISO/IEC 9899:1990（C90）の 6.5 から 6.7。FXCC.TXT の6章。それぞれの動作は、実物の fxcc で確かめた
//
// 構文解析は手書き（再帰下降）。文法は、C90 と、次の拡張
//   宣言の指定子    interrupt（関数だけ）、zero、near、far（関数の外の変数と、static と extern だけ）
//   宣言する名前    名前 : レジスタ       （関数の中だけ。int a:rg8; 記憶クラスは register になる）
//   ブロックの宣言  regmsk レジスタの並び ;   regsave レジスタの並び ;      （regmsk は関数の外でもよい）
//   レジスタの並び  レジスタ、または レジスタ-レジスタ を , で区切ったもの
//   式の中の名前    _RG0 などのレジスタ、_PSW などのシステムレジスタ、__INPORTB などの関数
//   文と、関数の外  #asm 〜 #endasm
//   宣言の場所      ブロックの途中と、for の ( ) の中にも書ける（C90 にも fxcc にもない。C99 と同じ）
//
// 【fxcc と違うところ】
//   - double は、警告を出して float にする（fxcc はエラー）
//   - 名前のないビットフィールド（int :3; と int :0;）を使える
//   - 0 での割り算の定数などを、エラーにする（expr.h）
//   - 中身を定義していない構造体を指すポインタを、宣言できる
//   - 関数の外の int a:rg8; はエラーにする（説明書どおり。fxcc は、何も出さずに捨てる）
//   - エラーがあっても、次の文から続ける。fxcc の Warning 20 は、Error 31 と同じことなので、出さない
// 【CAUTION】
//   - 同じ内容の typedef は、2回書いてもよい（fxcc と同じ。C90 ではエラー）
//   - 同じ変数を static と、static なしで宣言したら、fxcc と同じく、エラーにしないで static にする（C90 では決まっていない）
//   - regmsk で、使えないように指定できるのは、rg1-rg9 と rs0-rs9。ほかは、警告を出して無視する（fxcc と同じ）
//   - #pragma optimize( on -r ) などは、書いた場所からの文に付ける。-r と -v の範囲は、関数の全体（説明書どおり）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_C_PARSER_H__
#define	__C62DEV_C_PARSER_H__

#include <map>
#include "clexer.h"
#include "expr.h"

namespace c62dev {
namespace c {

struct CCONFIG {
	bool		unsignedChar;	// -u
	bool		nearDefault;	// -x。何も付けない、関数の外の変数を near にする
	bool		mergeStrings;	// -q。同じ文字列を、1つにまとめる
	u32			optimize;		// COPT_xxx。#pragma optimize の、最初の状態
};

// 設定を、何も指定しないときの値にする
void initConfig(CCONFIG *config);

class Parser {
public:
	Parser(UNIT *unit, MessageList *messages);
	virtual ~Parser();

	// 全部読む。エラーがなければ true
	bool run(const std::string *source, const CCONFIG *config);

private:
	// 宣言の指定子
	struct SPEC {
		const CTYPE	*type;
		CStorage	storage;
		CArea		area;
		bool		interrupt;
		bool		implicitInt;	// 型を書いていない
	};
	struct PARAM {
		std::string	name;
		const CTYPE	*type;		// 型の分からない引数（古い書き方）なら nullptr
		CStorage	storage;
		u32			line;
	};
	// 名前に付いている * や [ ] や ( )
	struct MODIFIER {
		CTypeKind	kind;		// CTYPE_POINTER、CTYPE_ARRAY、CTYPE_FUNCTION
		u32			qual;
		u32			count;
		bool		unknown;
		bool		variadic;
		bool		oldStyle;
		std::vector<PARAM>	params;
	};
	struct DECLARATOR {
		std::string	name;
		CArea		area;		// * の後ろに書いた near など
		int			reg;
		u32			line;
		std::vector<MODIFIER>	mods;	// 名前に近い順
	};
	struct LABEL {
		bool		defined;
		bool		used;
		u32			line;		// 定義か、最初に使ったところ
	};
	struct SCOPE {
		std::map<std::string, SYMBOL *>		names;
		std::map<std::string, CRECORD *>	tags;
		std::map<std::string, bool>			enums;		// enum のタグ
		u32			usedRegs;	// int a:rg8; で使ったレジスタ
	};

	// トークン（parser.cpp）
	const CTOKEN *Token() const {
		return (&(*mTokens)[mPos]);
	}
	const CTOKEN *PeekToken(size_t ahead) const;
	void Advance();
	void SkipHidden();
	bool Is(const char *text) const;
	bool IsAt(const CTOKEN *t, const char *text) const;
	bool Accept(const char *text);
	bool Expect(const char *text);
	void Mark(u32 line);
	void MarkHere();
	void Error(CErrorNumber number, const std::string *name = nullptr);
	void SyntaxError();
	void Recover(bool toBlockEnd);
	bool Enter();
	void Leave() {
		mDepth--;
	}
	bool TakeName(std::string *name);

	// 名前（parser.cpp）
	SYMBOL *NewSymbol(const std::string *name, CSymbolKind kind, const CTYPE *type);
	SYMBOL *Find(const std::string *name) const;
	SYMBOL *FindLocal(const std::string *name) const;
	void OpenScope();
	void CloseScope();
	void AddBuiltins();
	void Pragma(const CTOKEN *t);
	bool PragmaSegment(const std::vector<std::string> *words, bool define);

	// 宣言（parser_decl.cpp）
	bool IsTypeName(const CTOKEN *t) const;
	bool IsDeclaration() const;
	bool ParseSpec(SPEC *spec);
	const CTYPE *ParseRecord();
	void ParseMembers(CRECORD *record);
	void AddMember(CRECORD *record, const std::string *name, const CTYPE *type, bool isField, u32 width);
	const CTYPE *ParseEnum();
	bool ParseDeclarator(DECLARATOR *d, bool abstractOk);
	void ParsePointers(DECLARATOR *d, std::vector<MODIFIER> *mods);
	bool ParseParams(MODIFIER *m);
	bool ParseRegister(int *reg);
	const CTYPE *BuildType(const CTYPE *base, const DECLARATOR *d);
	const CTYPE *ParseTypeName();
	void ParseExternal();
	void ParseGlobal(const SPEC *spec, const DECLARATOR *d, const CTYPE *type);
	SYMBOL *DeclareGlobal(const SPEC *spec, const DECLARATOR *d, const CTYPE *type);
	bool MergeTypes(SYMBOL *s, const CTYPE *type);
	bool ParseFunction(const SPEC *spec, const DECLARATOR *d, const CTYPE *type);
	void ParseOldParams(std::vector<PARAM> *params);
	void ParseLocal(STMT *block);
	void ParseLocalItem(const SPEC *spec, const DECLARATOR *d, STMT *block);
	bool ParseRegisterList(bool save, u32 *mask);
	void Finish();

	// 初期値（parser_init.cpp）
	const CTYPE *ParseInitializer(SYMBOL *symbol, bool constant);
	u32 InitObject(const CTYPE *type, u32 offset, bool top);
	u32 InitList(const CTYPE *type, u32 offset, bool braced);
	void InitScalar(const CTYPE *type, u32 offset, u32 bitPos, u32 bitWidth);
	bool InitString(const CTYPE *type, u32 offset, u32 *count);
	bool NextItem(bool braced);
	void SkipBraces();

	// 文（parser_stmt.cpp）
	STMT *NewStmt(CStmtKind kind);
	STMT *ParseBlock(bool function);
	STMT *ParseStatement();
	STMT *ParseBody(bool loop);
	STMT *ParseIf();
	STMT *ParseFor();
	STMT *ParseSwitch();
	STMT *ParseCase(bool isDefault);
	STMT *ParseReturn();
	STMT *ParseLabel();
	NODE *ParseCondition();
	LABEL *FindLabel(const std::string *name);
	bool CanFinish(const STMT *s) const;

	// 式（parser_expr.cpp）
	NODE *ParseExpression();
	NODE *ParseAssignment();
	NODE *ParseConditional();
	NODE *ParseBinary(int level);
	NODE *ParseCast();
	NODE *ParseUnary();
	NODE *ParseSizeof();
	NODE *ParsePostfix(NODE *x);
	NODE *ParsePrimary();
	NODE *ParseName();
	bool ParseConstant(s32 *value, CErrorNumber number);
	NODE *StringNode(const std::string *bytes);

	UNIT				*mUnit;
	MessageList			*mMessages;
	ExprBuilder			mExpr;
	const CCONFIG		*mConfig;
	const std::vector<CTOKEN>	*mTokens;
	size_t				mPos;
	bool				mPanic;			// 文法のエラーのあと。次の文まで、文法のエラーを出さない
	u32					mDepth;
	std::vector<SCOPE>	mScopes;		// 0 が、関数の外
	std::map<std::string, SYMBOL *>	mGlobals;	// 外から見える名前と、static の名前の全部
	u32					mSerial;

	// #pragma の状態
	CSEGMENTS			mSegments;
	const CSEGMENTS		*mSegmentsNow;
	u32					mAlign;
	u32					mOptimize;
	u32					mMaskRegs;

	// 関数の中の状態
	FUNCTION			*mFunction;
	std::map<std::string, LABEL>	mLabels;
	std::vector<STMT *>	mSwitches;
	u32					mLoops;
	u32					mBreaks;

	// 初期値の状態
	SYMBOL				*mInitSymbol;
	bool				mInitConstant;
	NODE				*mPending;		// 先に読んだ式。まだ使っていない
};

// レジスタの名前（zero から link）。番号の順
extern const char *const Registers[32];

// レジスタの名前（小文字）から、番号を探す。なければ CREG_NONE
int findRegister(const std::string *name);

}	// c
}	// c62dev

#endif	// __C62DEV_C_PARSER_H__
