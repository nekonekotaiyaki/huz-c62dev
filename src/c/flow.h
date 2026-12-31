//--------------------------------------------------------------------------------------------------
// File		: flow.h
// Desc		: huzc の中間の命令の、流れを調べる
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_C_FLOW_H__
#define	__C62DEV_C_FLOW_H__

#include "ir.h"

namespace c62dev {
namespace c {

typedef std::vector<u64>	BITS;	// 仮のレジスタの番号 - CIR_VIRTUAL ごとに、1ビット

// 途中に分岐も合流もない、ひと続きの命令
struct BLOCK {
	size_t	first;
	size_t	last;		// この番号も入る
	int		next[2];	// 次のブロック。なければ -1
	BITS	liveIn;
	BITS	liveOut;
};

// rg0-rg9 を壊す命令か
bool isClobber(const INST *inst);

// 命令の並びを、かたまりに分ける
void makeBlocks(const CODE *code, std::vector<BLOCK> *blocks);

// かたまりの始まりと終わりで、まだ使われる値を調べる
void findLive(const CODE *code, std::vector<BLOCK> *blocks);

// そのビットが立っているか。本物のレジスタなら false
bool isLive(const BITS *bits, int reg);

}	// c
}	// c62dev

#endif	// __C62DEV_C_FLOW_H__
