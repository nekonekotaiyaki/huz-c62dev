//--------------------------------------------------------------------------------------------------
// File		: dump.h
// Desc		: huzc の構文木を、文字にする（確かめるため。huzc -T）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_C_DUMP_H__
#define	__C62DEV_C_DUMP_H__

#include "ast.h"

namespace c62dev {
namespace c {

// 全部を文字にする
std::string dumpUnit(UNIT *unit);

// 1つの式を文字にする
std::string dumpNode(const NODE *x);

}	// c
}	// c62dev

#endif	// __C62DEV_C_DUMP_H__
