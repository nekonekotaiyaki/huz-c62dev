//--------------------------------------------------------------------------------------------------
// File		: assembler.h
// Desc		: アセンブラの本体。1つのソース（UTF-8）から、オブジェクト（HUFILE）を作る。ファイルの読み書きはしない
//
// 出典: FXAS.TXT（第2章 構文、第3章 アドレッシングモード、第4章 疑似命令、第7章 エラーメッセージ）、実物の fxas の出力
//
// 【行の形】 [ラベル[:[:]]] 命令 [オペランド[,オペランド]...] [; コメント]
//   1桁目から始まる名前は、ラベル（: は省略できる）。2桁目以降のラベルには : が要る。:: は、外部からも見えるラベル
//   1桁目が # の行は、コメント。Ctrl-Z から後ろは読まない
// 【対応するもの】
//   命令: V810 の機械語命令すべて（optable.h）
//   疑似命令（先頭の . は省略できる）:
//     .seg .defseg .text .data .bss .align .globl .public .entry .extrn .extern .allpub .equ .set = .end
//     .db .byte .dh .hword .dw .word .ds .space .str .ascii .strz .lcomm .file .fail
//     .ln .sline .line .bgnf .endf .bgnb .endb .dbdef（ソースデバッグ用。-g が未対応なので、読み飛ばす）
//   標準のセグメント: cseg、dseg、bseg、zseg、gdseg、gbseg（番号は 1 から順。.defseg のものは 7 から）
// 【未対応（エラーにする）】
//   - 命令の展開（FXAS.TXT の第6章）: 5ビットに収まらない mov、add、cmp、ラベルのアドレスの mov、lea、jeq など
//   - マクロ、.include、.binclude、.if など、.rept、.struct、.defs、_if など、.zextern、.nextern、リスト制御
//   - .comm（fxas の .o には、大きさがどこにも入らなかったため）
// 【CAUTION】（資料にないので、実物の fxas の出力に合わせたもの）
//   - 各セグメントの最後は、4の倍数まで 0 で埋める
//   - 何も置いていないセグメントは、.o に書かない。ラベルだけを置いたセグメントは、大きさ 0 で書く
//   - オリジン値を付けたセグメントは、フラグに 0x1000 が足され、アドレスにその値が入る
//   - .file は、.o のデバッグ情報の表に「FF 02、文字列の位置(4バイト)」の1件を足す。表の最後には、0 を2バイト置く
//   - .globl、.extrn で宣言したが、使わなかった外部シンボルは、.o に書かない。外部シンボルの番号は、
//     セグメントの順（同じセグメントの中では、使った順）
//   - 命令と疑似命令の名前は、大文字でも小文字でもよい
//   - 符号付き16ビットの場所でも、lo( ) の結果は 0xFFFF まで入る
// 【fxas と違えたもの】
//   - 奇数の番地への br、jr、jal は、エラーにする（V810 は、偶数の番地しか実行できない）
//   - bss のセグメントに .db などでデータを置くと、エラーにする（fxas は、データを捨てる）
//   - .ds と .lcomm の大きさは、65535 を超えてもよい（fxas はエラーにする）
//   - 命令のオペランドの中でも、比較と && を使える（fxas はエラーにする）
//   - .align は、資料のとおり 1〜1024（fxas は 2048 も受け付ける）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_AS_ASSEMBLER_H__
#define	__C62DEV_AS_ASSEMBLER_H__

#include <string>
#include <vector>
#include "common/types.h"
#include "lib/hufile/hufile.h"
#include "expr.h"
#include "optable.h"
#include "reloc.h"
#include "symtab.h"

namespace c62dev {
namespace as {

#define	AS_SEGMENT_MAX		(64)		// セグメントの最大数（FXAS.TXT の 4.1.1）

struct ASCONFIG {
	bool	undefExtern;	// -u。定義のないシンボルを、外部のシンボルとして扱う
	bool	noEscape;		// -e。文字列の \ を、普通の文字にする
	u32		stamp;			// .o に入れる日時（1970年からの秒数）
};

struct ASERROR {
	u32			line;		// 1から
	std::string	message;
	std::string	source;		// その行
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
	struct DIRECTIVE {
		const char	*name;
		bool		(Assembler::*func)(ASCURSOR *cur, u32 arg);
		u32			arg;
	};
	static const DIRECTIVE Directives[];

	void ResetSegments();
	void RunPass(const std::vector<std::string> *lines, u32 pass);
	bool ProcessLine(const std::string *line);
	bool ProcessStatement(ASCURSOR *cur, const std::string *name);
	void AddError(const std::string *line);
	void MakeFile(const ASCONFIG *config, hufile::HUFILE *out);
	bool CheckOverlap();

	// ラベルとシンボル
	bool DefineLabel(const std::string *name, bool isPublic);
	bool DefineSymbol(ASCURSOR *cur, const std::string *name, AsSymbolKind kind);
	static bool LookupThunk(const std::string *name, ASTERM *term, std::string *err, void *user);
	bool Lookup(const std::string *name, ASTERM *term, std::string *err);
	void NumberExterns(ASVALUE *value);

	// 命令
	bool Instruction(ASCURSOR *cur, const ASOPCODE *op);
	bool ReadRegister(ASCURSOR *cur, u32 *reg);
	bool TryRegister(ASCURSOR *cur, u32 *reg);
	bool ReadSystemRegister(ASCURSOR *cur, u32 *reg);
	bool ReadImmediate(ASCURSOR *cur, ASVALUE *value);
	bool ReadMemory(ASCURSOR *cur, ASVALUE *disp, u32 *reg);
	bool ReadComma(ASCURSOR *cur);
	void AddReloc(u32 pos, u32 kind, const ASVALUE *value);
	bool PutField(u32 pos, u32 kind, ASVALUE *value, u32 *field);
	bool PutBranch(u32 pos, u32 kind, ASVALUE *value, u32 *field);

	// 疑似命令
	bool DirSeg(ASCURSOR *cur, u32 arg);
	bool DirDefseg(ASCURSOR *cur, u32 arg);
	bool DirClass(ASCURSOR *cur, u32 arg);
	bool DirAlign(ASCURSOR *cur, u32 arg);
	bool DirSymbols(ASCURSOR *cur, u32 arg);
	bool DirAllpub(ASCURSOR *cur, u32 arg);
	bool DirData(ASCURSOR *cur, u32 arg);
	bool DirSpace(ASCURSOR *cur, u32 arg);
	bool DirString(ASCURSOR *cur, u32 arg);
	bool DirLcomm(ASCURSOR *cur, u32 arg);
	bool DirFile(ASCURSOR *cur, u32 arg);
	bool DirFail(ASCURSOR *cur, u32 arg);
	bool DirEnd(ASCURSOR *cur, u32 arg);
	bool DirIgnore(ASCURSOR *cur, u32 arg);
	bool DirUnsupported(ASCURSOR *cur, u32 arg);

	bool Fail(const char *msg);
	bool ReadNumber(ASCURSOR *cur, u32 *value);
	int FindSegment(const std::string *name) const;
	int AddSegment(const std::string *name, u32 flags);
	SEGMENT *Current() {
		return (&mSegments[mSeg]);
	}
	void PutByte(u32 v);
	bool PutData(u32 v, u32 size);
	bool PutZero(u32 count, u32 fill);

	std::vector<SEGMENT>	mSegments;		// 番号は 添字 + 1
	size_t					mSeg;			// 今のセグメント
	SymbolTable				mSymbols;
	std::vector<std::string>	mExterns;	// .o に書く外部シンボル（番号の順）
	std::vector<std::string>	mFiles;		// .file（Shift-JIS）
	std::vector<ASERROR>	mErrors;
	std::string				mError;			// 今の行のエラーの理由
	u32						mPass;			// 1 か 2
	u32						mLine;
	bool					mUndecided;		// 今の行で、まだ値の決まらないシンボルを使った（パス1）
	bool					mFixed;			// パス1でも値が決まっていないといけない行（.ds、.equ など）
	bool					mEnd;			// .end があった
	bool					mAllPublic;
	bool					mUndefExtern;
	bool					mNoEscape;
};

}	// as
}	// c62dev

#endif	// __C62DEV_AS_ASSEMBLER_H__
