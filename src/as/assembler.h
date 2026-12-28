//--------------------------------------------------------------------------------------------------
// File		: assembler.h
// Desc		: アセンブラの本体。1つのソース（UTF-8）から、オブジェクト（HUFILE）を作る。ファイルの読み書きはしない
//
// 出典: FXAS.TXT（第2章 構文、第3章 アドレッシングモード、第4章 疑似命令、第7章 エラーメッセージ）、実物の fxas の出力
//
// 【行の形】 [ラベル[:[:]]] 命令 [オペランド[,オペランド]...] [; コメント]
//   1桁目から始まる名前は、ラベル（: は省略できる）。2桁目以降のラベルには : が要る。:: は、外部からも見えるラベル
//   1桁目が # の行は、コメント。Ctrl-Z から後ろは読まない
// 【. で始まる名前】（資料にない。SDK のサンプルが使っているので、実物の fxas の出力に合わせた）
//   .name は、直前のラベルの中だけの名前。中では「ラベル.name」という名前になるので、別のラベルの後ろで、同じ名前を使える
//   直前のラベルに数えるのは、. と @ で始まらないラベル（.equ などの名前は数えない）
//   1桁目の .db などは、疑似命令。疑似命令と同じ名前のラベルを置くときは、: を付ける
// 【対応するもの】
//   命令: V810 の機械語命令すべて（optable.h）と、命令の展開（FXAS.TXT の第6章。assembler_inst.cpp）
//   疑似命令（先頭の . は省略できる）:
//     .seg .defseg .text .data .bss .align .globl .public .entry .extrn .extern .nextrn .nextern .zextrn .zextern .zglobl
//     .allpub .equ .set = .end
//     .db .byte .dh .hword .dw .word .ds .space .str .ascii .strz .lcomm .file .fail
//     .include .binclude .binload .macro .endm .local .exitm .rept
//     .if .iff .ifdef .ifndef .ifidn .ifdif .ifb .ifnb .ifcon .elseif .else .endif（assembler_pre.cpp）
//     .list .nlist .lall .sall
//     .struct .ends .defs push pop（assembler_frame.cpp）
//     _if _elseif _else _endif _while _endwhile _do _until _loop _endloop _break _continue（assembler_flow.cpp）
//     .ln .sline .line .bgnf .endf .bgnb .endb .dbdef（ソースデバッグ用。-g が未対応なので、読み飛ばす）
//   標準のセグメント: cseg、dseg、bseg、zseg、gdseg、gbseg（番号は 1 から順。.defseg のものは 7 から）
// 【未対応（エラーにする）】
//   - .comm（fxas の .o には、大きさがどこにも入らなかったため）
// 【CAUTION】（資料にないので、実物の fxas の出力に合わせたもの）
//   - 各セグメントの最後は、4の倍数まで 0 で埋める
//   - 何も置いていないセグメントは、.o に書かない。ラベルだけを置いたセグメントは、大きさ 0 で書く
//   - オリジン値を付けたセグメントは、フラグに 0x1000 が足され、アドレスにその値が入る
//   - .file は、.o のデバッグ情報の表に「FF 02、文字列の位置(4バイト)」の1件を足す。表の最後には、0 を2バイト置く
//   - .globl、.extrn で宣言したが、使わなかった外部シンボルは、.o に書かない。外部シンボルの番号は、
//     セグメントの順（同じセグメントの中では、使った順）
//   - .nextern は、.extern と同じ
//   - 命令と疑似命令の名前は、大文字でも小文字でもよい
//   - 符号付き16ビットの場所でも、lo( ) の結果は 0xFFFF まで入る
// 【fxas と違えたもの】
//   - 「ラベル: 命令 .name」の .name は、その行のラベルの中の名前になる（fxas は、1つ前のラベルの中の名前にしてしまう）
//   - 奇数の番地への br、jr、jal は、エラーにする（V810 は、偶数の番地しか実行できない）
//   - bss のセグメントに .db などでデータを置くと、エラーにする（fxas は、データを捨てる）
//   - .ds と .lcomm の大きさは、65535 を超えてもよい（fxas はエラーにする）
//   - 命令のオペランドの中でも、比較と && を使える（fxas はエラーにする）
//   - .align は 1〜4096。資料では 1024 までだが、実物の fxas は 4096 まで受け付けて、SDK のサンプル（INFO.S）も 2048 を使う
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_AS_ASSEMBLER_H__
#define	__C62DEV_AS_ASSEMBLER_H__

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "common/types.h"
#include "lib/hufile/hufile.h"
#include "expr.h"
#include "optable.h"
#include "reloc.h"
#include "source.h"
#include "symtab.h"

namespace c62dev {
namespace as {

#define	AS_SEGMENT_MAX		(64)		// セグメントの最大数（FXAS.TXT の 4.1.1）

// .include などのファイルを読む関数。なければ false
typedef bool (*ASReadFunc)(const std::string *name, std::string *data, void *user);

struct ASCONFIG {
	bool		undefExtern;	// -u。定義のないシンボルを、外部のシンボルとして扱う
	bool		longBranch;		// -z。届かない条件分岐（bcond と br）を、jcond と jr の形に広げる
	bool		noEscape;		// -e。文字列の \ を、普通の文字にする
	bool		locals;			// -x。公開していないラベルも、.o に公開シンボルとして書く
	bool		list;			// -p。listing() を作る
	u32			stamp;			// .o に入れる日時（1970年からの秒数）
	std::vector<std::string>	defines;	// -d。定義しておくシンボル（値は 1）
	ASReadFunc	readFile;		// nullptr なら、.include などは「見つからない」になる
	void		*user;			// readFile に渡すもの
};

// 設定を、何も指定しないときの値にする
void initConfig(ASCONFIG *config);

struct ASERROR {
	size_t		statement;	// 広げたあとの行の番号（0から）
	std::string	file;		// インクルードしたファイルの名前。最初のソースなら空
	u32			line;		// 1から。マクロの中なら、呼び出した行。繰り返しの中なら、.endm の行
	std::string	message;
	std::string	source;		// その行（マクロの中なら、置き換えたあとの形）
};

// リストの1行。書いてあるとおり（マクロの中なら、置き換えたあとの形）
struct ASLISTLINE {
	size_t		statement;	// ASERROR の statement と同じ番号
	std::string	file;		// 最初のソースなら空
	u32			line;
	u32			seg;		// セグメントの番号。.struct の中なら 0
	u32			offset;
	bool		expanded;	// マクロか繰り返しを広げた行
	std::string	source;
};

class Assembler {
public:
	Assembler();
	virtual ~Assembler();

	// アセンブルする。成功なら true。失敗なら false で、errors() に理由が入る
	bool assemble(const std::string *source, const ASCONFIG *config, hufile::HUFILE *out);

	const std::vector<ASERROR> *errors() const {
		return (&mErrors);
	}

	// リスト。ASCONFIG の list が true のときだけ
	const std::vector<ASLISTLINE> *listing() const {
		return (&mList);
	}

	// 疑似命令の名前か（小文字、先頭の . は取ったもの）
	static bool isDirective(const std::string *name);

private:
	// リンカーが書き換える場所。.o の形にするのは、最後
	struct RELOC {
		u32			pos;
		u32			kind;		// HUREL_KIND_*
		ASVALUE		value;		// 数なら、絶対番地への分岐
	};
	struct SEGMENT {
		std::string		name;
		u32				flags;
		bool			hasOrigin;
		u32				origin;
		bool			used;
		u32				size;
		std::vector<u8>	data;		// bss なら空
		std::vector<RELOC>	relocs;	// 位置の順
	};
	// 値を作る命令の選び方（assembler_inst.cpp の冒頭）
	enum AsShape {
		ASSHAPE_IMM5 = 0,	// -16〜15 の数
		ASSHAPE_IMM16,		// -32768〜32767 の数
		ASSHAPE_HIGH,		// 下位16ビットが 0 の数
		ASSHAPE_NUMBER,		// ほかの数
		ASSHAPE_BASE,		// レジスタからの差が16ビットに収まるシンボル（ゼロページ、gp 相対）
		ASSHAPE_WIDE		// 32ビットのシンボルと、まだ値の決まらないもの
	};
	struct SHAPE {
		AsShape		kind;
		u32			reg;		// ASSHAPE_BASE のレジスタ
	};
	enum AsOperandKind {
		ASOPERAND_REGISTER = 0,
		ASOPERAND_SYSTEM,		// システムレジスタ
		ASOPERAND_IMMEDIATE,	// #値
		ASOPERAND_MEMORY,		// 値(reg)、値[reg]
		ASOPERAND_DIRECT,		// 値
		ASOPERAND_INDIRECT		// 値[target]
	};
	enum AsStep {
		ASSTEP_NONE = 0,
		ASSTEP_PRE_INC,			// (+reg)
		ASSTEP_PRE_DEC,			// (-reg)
		ASSTEP_POST_INC,		// (reg+)
		ASSTEP_POST_DEC			// (reg-)
	};
	struct OPERAND {
		AsOperandKind	kind;
		u32				reg;
		AsStep			step;
		ASVALUE			value;
		ASVALUE			target;
		SHAPE			shape;		// value の作り方（ASOPERAND_IMMEDIATE と ASOPERAND_DIRECT）
	};
	// ld、st の1命令で使える形のアドレス
	struct ADDRESS {
		u32				reg;
		const ASVALUE	*disp;
		u32				kind;		// HUREL_KIND_*
	};
	struct DIRECTIVE {
		const char	*name;
		bool		(Assembler::*func)(ASCURSOR *cur, u32 arg);
		u32			arg;
	};
	static const DIRECTIVE Directives[];

	// 条件アセンブルの1段
	struct CONDITION {
		bool		parent;		// 外側が有効
		bool		taken;		// もう、どれかの条件が成り立った
		bool		now;		// 今の行が有効
		size_t		statement;	// .if の行
	};
	// DirIf の arg
	enum AsIf {
		ASIF_TRUE = 0,
		ASIF_FALSE,
		ASIF_DEFINED,
		ASIF_NOT_DEFINED,
		ASIF_DIFFERENT,
		ASIF_IDENTICAL,
		ASIF_BLANK,
		ASIF_NOT_BLANK,
		ASIF_CONSTANT
	};

	// _if などの条件の、1つの節
	enum AsTestKind {
		ASTEST_COMPARE = 0,		// left 比較 right
		ASTEST_FLAG,			// 今のフラグだけを見る
		ASTEST_AND,
		ASTEST_OR,
		ASTEST_NOT				// a だけ
	};
	struct TEST {
		AsTestKind		kind;
		int				a;			// mTests の添字
		int				b;
		u32				condition;	// 成り立つときの、条件分岐の番号
		OPERAND			left;
		OPERAND			right;
		AsSize			leftSize;
		AsSize			rightSize;
	};
	// 閉じていない _if など。値は、RunPass の Missing の添字
	enum AsBlockKind {
		ASBLOCK_IF = 0,
		ASBLOCK_WHILE,
		ASBLOCK_DO,
		ASBLOCK_LOOP
	};
	struct BLOCK {
		AsBlockKind	kind;
		size_t		statement;	// 始めた行
		u32			top;		// 繰り返しの先頭（中のラベルの番号）
		u32			next;		// _if: 次の条件か _else。ほか: _continue の行き先
		u32			end;
		bool		closed;		// _if: もう _else があった
		bool		counted;	// _loop: カウンタがある
		u32			reg;		// カウンタ
		std::string	text;		// _while: 条件の行と、条件の始まり
		size_t		pos;
	};
	// 中で使うラベル。名前はない
	struct INNER {
		u32			seg;
		u32			offset;
	};
	// push、pop の1つ
	struct PUSHITEM {
		std::string	name;		// 付けた名前。なければ空
		AsOperandKind	kind;	// ASOPERAND_REGISTER、ASOPERAND_SYSTEM、ASOPERAND_IMMEDIATE（大きさだけ）
		u32			reg;
		u32			size;
		bool		outside;	// ( ) の中。もう積んであるもの
		u32			offset;
	};

	void ResetSegments();
	void DefineOptions(const ASCONFIG *config);
	void BeginPass(u32 pass);
	void ReadPass(const std::string *source, const ASCONFIG *config);
	void RunPass();
	bool DoLine(bool skip);
	void InitCursor(ASCURSOR *cur, const std::string *line);
	static bool IsNameEnd(const ASCURSOR *cur);
	bool ProcessLine(const std::string *line);
	bool ProcessStatement(ASCURSOR *cur, const std::string *name);
	void AddError();
	void MakeFile(const ASCONFIG *config, hufile::HUFILE *out);
	bool CheckOverlap();

	// ラベルとシンボル
	ASSYMBOL *FindSymbol(const std::string *name);
	bool DefineLabel(const std::string *name, bool isPublic);
	bool DefineSymbol(ASCURSOR *cur, const std::string *name, AsSymbolKind kind);
	static bool LookupThunk(const std::string *name, ASTERM *term, std::string *err, void *user);
	bool Lookup(const std::string *name, ASTERM *term, std::string *err);
	void NumberExterns(ASVALUE *value);

	// 命令（assembler_inst.cpp）
	bool Instruction(ASCURSOR *cur, const ASOPCODE *op, AsSize size);
	bool InstMov(ASCURSOR *cur, AsSize size);
	bool InstCalc(ASCURSOR *cur, const ASOPCODE *op, AsSize size);
	bool InstLea(ASCURSOR *cur);
	bool InstNeg(ASCURSOR *cur);
	bool CalcRegister(const ASOPCODE *op, AsSize size, OPERAND *src, u32 reg);
	bool CalcImmediate(const ASOPCODE *op, AsSize size, OPERAND *src);

	bool TryRegister(ASCURSOR *cur, u32 *reg);
	bool TryBase(ASCURSOR *cur, OPERAND *op);
	bool ReadRegister(ASCURSOR *cur, u32 *reg);
	bool ReadSystemRegister(ASCURSOR *cur, u32 *reg);
	bool ReadImmediate(ASCURSOR *cur, ASVALUE *value);
	bool ReadOperand(ASCURSOR *cur, OPERAND *op, bool side);
	bool ReadComma(ASCURSOR *cur);
	bool Classify(ASVALUE *value, bool immediate, SHAPE *shape);

	bool CheckAt(u32 reg);
	bool CheckBase(const OPERAND *op);
	bool Move(OPERAND *src, OPERAND *dst, AsSize size);
	bool Calc(const ASOPCODE *op, AsSize size, OPERAND *src, OPERAND *dst);
	bool LoadImmediate(const OPERAND *op, AsSize size, u32 reg);
	bool LoadMemory(const OPERAND *op, u32 code, AsSize size, bool canUseAt, u32 reg);
	bool StoreMemory(const OPERAND *op, u32 code, AsSize size, bool canUseAt, u32 reg);
	bool ResolveAddress(const OPERAND *op, bool canUseAt, ADDRESS *addr);
	bool PutStep(const OPERAND *op, AsSize size, bool before);
	bool PutZeroExtend(AsSize size, u32 reg);
	bool PutCalc(const ASOPCODE *op, AsSize size, u32 reg1, u32 reg2);

	void AddReloc(u32 pos, u32 kind, const ASVALUE *value);
	bool PutField(u32 pos, u32 kind, const ASVALUE *value, u32 *field);
	bool PutBranch(u32 pos, u32 kind, const ASVALUE *value, u32 *field);
	bool PutJump(u32 code, const ASVALUE *value);
	bool PutCondition(u32 condition, const ASVALUE *value);
	bool PutImm16(u32 code, const ASVALUE *value, u32 kind, u32 reg1, u32 reg2);
	bool PutImm5(u32 code, const ASVALUE *value, u32 kind, u32 reg2);
	bool PutReg(u32 code, u32 reg1, u32 reg2);

	// マクロ、条件アセンブル、インクルード（assembler_pre.cpp）
	static bool IsCondition(const std::string *line);
	bool SkippedCondition(const std::string *line);
	bool TestCondition(ASCURSOR *cur, u32 arg, bool *result);
	bool DefineMacro(ASCURSOR *cur, const std::string *name);
	bool CallMacro(ASCURSOR *cur, const std::string *name);
	bool CollectBody(ASTEXT *body);
	bool ReadFileName(ASCURSOR *cur, std::string *name);
	const std::string *LoadBinary(const std::string *name);
	bool DirIf(ASCURSOR *cur, u32 arg);
	bool DirElseif(ASCURSOR *cur, u32 arg);
	bool DirElse(ASCURSOR *cur, u32 arg);
	bool DirEndif(ASCURSOR *cur, u32 arg);
	bool DirMacro(ASCURSOR *cur, u32 arg);
	bool DirEndm(ASCURSOR *cur, u32 arg);
	bool DirLocal(ASCURSOR *cur, u32 arg);
	bool DirExitm(ASCURSOR *cur, u32 arg);
	bool DirRept(ASCURSOR *cur, u32 arg);
	bool DirInclude(ASCURSOR *cur, u32 arg);
	bool DirBinload(ASCURSOR *cur, u32 arg);

	// _if など（assembler_flow.cpp）
	int AddTest(AsTestKind kind, int a, int b);
	int ReadTest(ASCURSOR *cur, int level, u32 depth);
	int ReadCompareTest(ASCURSOR *cur);
	bool ReadSize(ASCURSOR *cur, AsSize *size);
	bool PutCompare(const TEST *test, u32 *condition);
	bool PutTest(int no, bool sense, const ASVALUE *target);
	bool PutTestTo(int no, bool sense, u32 label);
	bool ReadCondition(ASCURSOR *cur, int *root);
	u32 NewInner();
	void PlaceInner(u32 label);
	void InnerValue(u32 label, ASVALUE *value) const;
	bool JumpInner(u32 condition, u32 label);
	BLOCK *OpenBlock(AsBlockKind kind);
	bool FlowIf(ASCURSOR *cur, u32 arg);
	bool FlowElse(ASCURSOR *cur, u32 arg);
	bool FlowEndif(ASCURSOR *cur, u32 arg);
	bool FlowWhile(ASCURSOR *cur, u32 arg);
	bool FlowEndwhile(ASCURSOR *cur, u32 arg);
	bool FlowDo(ASCURSOR *cur, u32 arg);
	bool FlowUntil(ASCURSOR *cur, u32 arg);
	bool FlowLoop(ASCURSOR *cur, u32 arg);
	bool FlowEndloop(ASCURSOR *cur, u32 arg);
	bool FlowJump(ASCURSOR *cur, u32 arg);

	// .struct、.defs、push、pop（assembler_frame.cpp）
	bool DefineStruct(ASCURSOR *cur, const std::string *name, bool isPublic);
	bool DefineText(ASCURSOR *cur, const std::string *name);
	static bool IsRawText(const std::string *directive);
	bool ReplaceTexts(ASCURSOR *cur);
	bool AppendReplaced(const std::string *text, size_t top, std::vector<std::string> *active, std::string *out);
	bool DirNoName(ASCURSOR *cur, u32 arg);
	bool DirEnds(ASCURSOR *cur, u32 arg);
	bool ReadPushItem(ASCURSOR *cur, bool outside, std::vector<PUSHITEM> *items);
	bool ReadPushList(ASCURSOR *cur, std::vector<PUSHITEM> *items, u32 *size);
	bool DirPush(ASCURSOR *cur, u32 arg);

	// 疑似命令
	bool DirSeg(ASCURSOR *cur, u32 arg);
	bool DirDefseg(ASCURSOR *cur, u32 arg);
	bool DirClass(ASCURSOR *cur, u32 arg);
	bool DirAlign(ASCURSOR *cur, u32 arg);
	bool DirSymbols(ASCURSOR *cur, u32 arg);
	bool DirZextern(ASCURSOR *cur, u32 arg);
	bool DirAllpub(ASCURSOR *cur, u32 arg);
	bool DirData(ASCURSOR *cur, u32 arg);
	bool DirSpace(ASCURSOR *cur, u32 arg);
	bool DirString(ASCURSOR *cur, u32 arg);
	bool DirLcomm(ASCURSOR *cur, u32 arg);
	bool DirFile(ASCURSOR *cur, u32 arg);
	bool DirFail(ASCURSOR *cur, u32 arg);
	bool DirEnd(ASCURSOR *cur, u32 arg);
	bool DirList(ASCURSOR *cur, u32 arg);
	bool DirIgnore(ASCURSOR *cur, u32 arg);
	bool DirUnsupported(ASCURSOR *cur, u32 arg);

	bool Fail(const char *msg);
	bool Abort(const char *msg);
	bool ReadNumber(ASCURSOR *cur, u32 *value);
	int FindSegment(const std::string *name) const;
	int AddSegment(const std::string *name, u32 flags);
	SEGMENT *Current() {
		return (mInStruct ? &mStructArea : &mSegments[mSeg]);
	}
	u8 SegmentNumber() const {
		return (mInStruct ? 0 : (u8)(mSeg + 1));
	}
	void AddList(const ASLINE *line);
	void PutByte(u32 v);
	bool PutData(u32 v, u32 size);
	bool PutZero(u32 count, u32 fill);

	std::vector<SEGMENT>	mSegments;		// 番号は 添字 + 1
	size_t					mSeg;			// 今のセグメント
	SymbolTable				mSymbols;
	std::string				mScope;		// . で始まる名前の前に付ける、直前のラベル
	std::vector<std::string>	mExterns;	// .o に書く外部シンボル（番号の順）
	std::vector<std::string>	mFiles;		// .file（Shift-JIS）
	std::vector<ASERROR>	mErrors;
	std::string				mError;			// 今の行のエラーの理由
	u32						mPass;			// 1 か 2
	const ASCONFIG			*mConfig;		// assemble の間だけ使う
	SourceReader			mSource;
	std::vector<ASLINE>		mLines;			// 広げたあとの行。パス1で作って、パス2でも使う
	std::map<std::string, ASMACRO>		mMacros;
	std::map<std::string, std::string>	mBinaries;		// .binclude と .binload で読んだファイル
	std::vector<CONDITION>	mConditions;
	size_t					mStatement;		// 今の行（mLines の添字。パス1とパス2で同じ）
	std::vector<std::vector<SHAPE>>	mShapes;	// パス1で決めた、値の作り方（行ごとに、読んだ順）
	size_t					mShapeIndex;	// 今の行で、次に使うもの
	bool					mForward;		// 今のオペランドで、まだ定義のないシンボルを使った（パス1）
	bool					mUndecided;		// 今の行で、まだ値の決まらないシンボルを使った（パス1）
	bool					mFixed;			// パス1でも値が決まっていないといけない行（.ds、.equ など）
	bool					mEnd;			// .end があった
	bool					mAllPublic;
	bool					mUndefExtern;
	bool					mLongBranch;	// -z
	std::set<std::pair<size_t, u32>>	mWideBranches;	// 広げた条件分岐（行と、その行の中で何番目か）
	u32						mBranchIndex;	// 今の行で、次の条件分岐の番号
	bool					mGrown;			// 今回のパスで、広げる行が増えた
	bool					mNoEscape;
	bool					mAborted;		// パス1を、途中でやめた

	std::vector<BLOCK>		mBlocks;
	std::vector<INNER>		mInner;			// パス1で決めた位置を、パス2で使う
	u32						mInnerNo;		// 次のラベルの番号
	std::vector<TEST>		mTests;			// 今の条件

	bool					mInStruct;
	SEGMENT					mStructArea;	// .struct の中の、今の位置
	std::string				mStructName;
	int						mStructReg;		// なければ -1
	bool					mStructPublic;
	size_t					mStructStatement;
	std::map<std::string, std::string>	mTexts;		// .defs（パス1だけ）

	std::vector<ASLISTLINE>	mList;
	bool					mListOn;		// .list、.nlist
	bool					mListMacro;		// .lall、.sall
};

}	// as
}	// c62dev

#endif	// __C62DEV_AS_ASSEMBLER_H__
