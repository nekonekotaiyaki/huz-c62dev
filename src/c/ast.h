//--------------------------------------------------------------------------------------------------
// File		: ast.h
// Desc		: huzc の構文木。型の検査が終わった、1つのファイルの中身
//
// 【式】 NODE
//   - 暗黙の型変換は、すべて CNODE_CAST になっている。2つの項の演算は、左右の型がそろっている
//   - 値として使う配列と関数は、CNODE_ADDRESS（先頭の番地）になっている
//   - ポインタの足し算と引き算は、バイト単位にしてある（要素の大きさを掛けてある）
//   - 変数などの、代入できる式（CNODE_SYMBOL、CNODE_DEREF、CNODE_MEMBER）は、値として使うと、読み出しになる
//   - 複合代入（+= など）は、calcType で計算してから、左の型にする。右は、calcType になっている
// 【初期値】 INITITEM の並び。書いていないところは 0 にする
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_C_AST_H__
#define	__C62DEV_C_AST_H__

#include "vartype.h"

namespace c62dev {
namespace c {

struct NODE;
struct SYMBOL;

// 名前を付けたセグメント。#pragma seg で変わる
struct CSEGMENTS {
	std::string	code;		// -C
	std::string	data;		// -D
	std::string	bss;		// -B
	std::string	nearData;	// -d
	std::string	nearBss;	// -b
	std::string	zero;		// -Z
};

// #pragma defseg で定義したセグメント
struct CSEGDEF {
	char		kind;		// C、D、B、d、b、Z
	std::string	name;
};

struct INITITEM {
	const CTYPE	*type;		// 文字列なら、char の配列
	u32			offset;		// 変数の先頭から
	u32			bitPos;
	u32			bitWidth;	// 0 なら、ビットフィールドではない
	NODE		*value;		// nullptr なら、bytes を使う
	std::string	bytes;		// 文字列。大きさは type と同じにしてある
};

enum CSymbolKind {
	CSYM_VARIABLE = 0,
	CSYM_FUNCTION,
	CSYM_TYPEDEF,
	CSYM_ENUM,			// enum の定数
	CSYM_STRING,		// 名前のない、文字列の置き場所
	CSYM_BUILTIN		// __INPORTB など
};

enum CStorage {
	CSTORE_NONE = 0,
	CSTORE_AUTO,
	CSTORE_REGISTER,
	CSTORE_STATIC,
	CSTORE_EXTERN,		// 外から見える（関数の外の、何も付けない変数も）
	CSTORE_TYPEDEF
};

enum CArea {
	CAREA_NORMAL = 0,
	CAREA_ZERO,
	CAREA_NEAR,
	CAREA_FAR
};

enum CBuiltin {
	CBUILTIN_IN_B = 0,
	CBUILTIN_IN_H,
	CBUILTIN_IN_W,
	CBUILTIN_OUT_B,
	CBUILTIN_OUT_H,
	CBUILTIN_OUT_W
};

#define	CREG_NONE		(-1)
#define	CREG_SYSTEM		(32)		// これ以上は、システムレジスタ（CREG_SYSTEM + 番号）

struct SYMBOL {
	std::string	name;
	CSymbolKind	kind;
	CStorage	storage;
	const CTYPE	*type;
	CArea		area;
	int			reg;			// 決まったレジスタ。なければ CREG_NONE
	s32			value;			// enum の値、CBuiltin
	bool		global;			// 関数の外の名前（関数の中の extern も）
	bool		defined;		// 初期値か、関数の本体がある
	bool		tentative;		// 初期値のない定義がある
	bool		param;
	bool		interrupt;
	bool		implicit;		// 宣言しないで呼ばれた関数
	bool		addressTaken;
	bool		used;
	u32			serial;			// 関数の中の static と、文字列を区別する番号
	u32			line;
	u32			file;
	const CSEGMENTS			*segments;
	std::vector<INITITEM>	inits;
};

enum CNodeOp {
	CNODE_ERROR = 0,	// エラーになった式
	CNODE_INT,			// value
	CNODE_FLOAT,		// number
	CNODE_SYMBOL,		// symbol
	CNODE_DEREF,		// *left
	CNODE_MEMBER,		// left の、offset のところ
	CNODE_ADDRESS,		// &left
	CNODE_CAST,
	CNODE_NEG,
	CNODE_NOT,			// ~
	CNODE_LOGNOT,		// !
	CNODE_ADD,
	CNODE_SUB,
	CNODE_MUL,
	CNODE_DIV,
	CNODE_MOD,
	CNODE_AND,
	CNODE_OR,
	CNODE_XOR,
	CNODE_SHL,
	CNODE_SHR,
	CNODE_EQ,
	CNODE_NE,
	CNODE_LT,
	CNODE_GT,
	CNODE_LE,
	CNODE_GE,
	CNODE_LOGAND,
	CNODE_LOGOR,
	CNODE_COND,			// left ? right : third
	CNODE_COMMA,
	CNODE_ASSIGN,
	CNODE_ASSIGNOP,		// left sub= right
	CNODE_POSTFIX,		// left++ など。left を sub right した値を入れて、前の値を返す
	CNODE_CALL,			// left（関数の番地）を、args で呼ぶ
	CNODE_BUILTIN		// value（CBuiltin）を、args で使う
};

struct NODE {
	CNodeOp		op;
	const CTYPE	*type;
	NODE		*left;
	NODE		*right;
	NODE		*third;
	std::vector<NODE *>	args;
	SYMBOL		*symbol;
	u32			value;
	float		number;
	u32			offset;
	u32			bitPos;
	u32			bitWidth;	// 0 なら、ビットフィールドではない
	CNodeOp		sub;
	const CTYPE	*calcType;
	u32			line;
};

enum CStmtKind {
	CSTMT_EMPTY = 0,
	CSTMT_EXPR,			// expr
	CSTMT_BLOCK,		// children
	CSTMT_INIT,			// symbol の初期値（inits）を入れる
	CSTMT_IF,			// expr、body、elseBody
	CSTMT_WHILE,		// expr、body
	CSTMT_DO,			// body、expr
	CSTMT_FOR,			// init、expr、step、body。expr は nullptr のこともある
	CSTMT_SWITCH,		// expr、body、cases
	CSTMT_CASE,			// value、body
	CSTMT_DEFAULT,		// body
	CSTMT_BREAK,
	CSTMT_CONTINUE,
	CSTMT_RETURN,		// expr。値がなければ nullptr
	CSTMT_LABEL,		// text、body
	CSTMT_GOTO,			// text
	CSTMT_ASM			// text
};

struct STMT {
	CStmtKind	kind;
	NODE		*expr;
	NODE		*init;
	NODE		*step;
	STMT		*body;
	STMT		*elseBody;
	SYMBOL		*symbol;
	std::vector<STMT *>	children;
	std::vector<STMT *>	cases;	// switch の case と default
	std::string	text;
	u32			value;
	u32			maskRegs;	// ブロックの regmsk。外側の分も入っている
	u32			saveRegs;	// ブロックの regsave
	u32			optimize;	// COPT_xxx
	u32			line;
	u32			file;
};

// #pragma optimize の項目
#define	COPT_COPY		(0x01)		// -c
#define	COPT_DEAD		(0x02)		// -d
#define	COPT_PIPE		(0x04)		// -p
#define	COPT_REGISTER	(0x08)		// -r
#define	COPT_COMMON		(0x10)		// -s
#define	COPT_VARIABLE	(0x20)		// -v
#define	COPT_ALL		(COPT_COPY | COPT_DEAD | COPT_REGISTER | COPT_COMMON | COPT_VARIABLE)	// -O

struct FUNCTION {
	SYMBOL		*symbol;
	std::vector<SYMBOL *>	params;
	std::vector<SYMBOL *>	locals;		// 引数と static と extern は、入っていない
	STMT		*body;
	u32			align;		// #pragma align。0 ならなし
	u32			lastLine;
};

enum CItemKind {
	CITEM_FUNCTION = 0,
	CITEM_VARIABLE,		// 関数の外の変数。最後の定義や宣言が分かってから使う
	CITEM_ASM
};

// 関数の外にあるもの。書いた順
struct CITEM {
	CItemKind	kind;
	FUNCTION	*function;
	SYMBOL		*symbol;
	std::string	text;
};

// 1つのファイルの中身
struct UNIT {
	TypeTable				types;
	std::deque<SYMBOL>		symbols;
	std::deque<NODE>		nodes;
	std::deque<STMT>		stmts;
	std::deque<FUNCTION>	functions;
	std::deque<CSEGMENTS>	segments;
	std::vector<CSEGDEF>	segdefs;
	std::vector<CITEM>		items;
	std::vector<SYMBOL *>	statics;	// 関数の中の static 変数
	std::vector<SYMBOL *>	strings;	// 文字列
	std::vector<std::string>	files;
};

}	// c
}	// c62dev

#endif	// __C62DEV_C_AST_H__
