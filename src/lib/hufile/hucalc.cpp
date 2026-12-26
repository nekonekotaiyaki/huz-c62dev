//--------------------------------------------------------------------------------------------------
// File		: hucalc.cpp
// Desc		: 式の計算
//--------------------------------------------------------------------------------------------------
#include "hucalc.h"

namespace c62dev {
namespace hufile {

//--------------------------------------------------------------------------------------------------
// Fail
// Desc		: エラーの理由を入れる
// Param	: 格納先
//			: 理由
// Return	: false
//--------------------------------------------------------------------------------------------------
static bool Fail(std::string *err, const char *msg)
{
	*err = msg;
	return (false);
}
//--------------------------------------------------------------------------------------------------
// isUnaryOperator
// Desc		: 単項演算子か
// Param	: 演算子
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool isUnaryOperator(HuOperator op)
{
	switch (op) {
	case HUOP_PLUS:
	case HUOP_NEG:
	case HUOP_NOT:
	case HUOP_HIGH:
	case HUOP_LOW:
	case HUOP_SBYTE:
	case HUOP_REV:
	case HUOP_LNOT:
	case HUOP_HI:
	case HUOP_LO:
	case HUOP_HI1:
		return (true);
	default:
		return (false);
	}
}
//--------------------------------------------------------------------------------------------------
// calcUnary
// Desc		: 数の単項演算
// Param	: 演算子
//			: 値（結果も入る）
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool calcUnary(HuOperator op, u32 *v, std::string *err)
{
	u32 a = *v;
	switch (op) {
	case HUOP_PLUS:		break;
	case HUOP_NEG:		*v = 0u - a;	break;
	case HUOP_NOT:		*v = ~a;	break;
	case HUOP_LNOT:		*v = (a == 0) ? 1 : 0;	break;
	case HUOP_HIGH:		*v = (a >> 8) & 0xFF;	break;
	case HUOP_LOW:		*v = a & 0xFF;	break;
	case HUOP_HI:		*v = a >> 16;	break;
	case HUOP_LO:		*v = a & 0xFFFF;	break;
	case HUOP_HI1:		*v = ((a >> 16) + ((a >> 15) & 1)) & 0xFFFF;	break;
	case HUOP_REV:		*v = ((a >> 8) & 0xFF) | ((a & 0xFF) << 8);	break;
	case HUOP_SBYTE:
		if (((s32)a < -128) || ((s32)a > 127)) {
			return (Fail(err, "relative byte out of range"));
		}
		break;
	default:
		return (Fail(err, "illegal expression"));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// calcBinary
// Desc		: 数の二項演算
// Param	: 演算子
//			: 左、右
//			: 結果の格納先
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool calcBinary(HuOperator op, u32 a, u32 b, u32 *out, std::string *err)
{
	s32 sa = (s32)a;
	s32 sb = (s32)b;
	switch (op) {
	case HUOP_MUL:	*out = a * b;	break;
	case HUOP_DIV:
	case HUOP_MOD:
		if (b == 0) {
			return (Fail(err, "division by zero"));
		}
		// 0x80000000 / -1 は、32ビットに収まらない
		if (sb == -1) {
			*out = (op == HUOP_DIV) ? (0u - a) : 0;
		}
		else {
			*out = (u32)((op == HUOP_DIV) ? (sa / sb) : (sa % sb));
		}
		break;
	case HUOP_SHR:	*out = a >> (b & 31);	break;
	case HUOP_SHL:	*out = a << (b & 31);	break;
	case HUOP_ASR:	*out = (u32)((s64)sa >> (b & 31));	break;
	case HUOP_ADD:	*out = a + b;	break;
	case HUOP_SUB:	*out = a - b;	break;
	case HUOP_EQ:	*out = (a == b);	break;
	case HUOP_NE:	*out = (a != b);	break;
	case HUOP_LT:	*out = (a < b);		break;
	case HUOP_LE:	*out = (a <= b);	break;
	case HUOP_GT:	*out = (a > b);		break;
	case HUOP_GE:	*out = (a >= b);	break;
	case HUOP_SLT:	*out = (sa < sb);	break;
	case HUOP_SLE:	*out = (sa <= sb);	break;
	case HUOP_SGT:	*out = (sa > sb);	break;
	case HUOP_SGE:	*out = (sa >= sb);	break;
	case HUOP_AND:	*out = a & b;	break;
	case HUOP_XOR:	*out = a ^ b;	break;
	case HUOP_OR:	*out = a | b;	break;
	case HUOP_LAND:	*out = ((a != 0) && (b != 0));	break;
	case HUOP_LOR:	*out = ((a != 0) || (b != 0));	break;
	default:
		return (Fail(err, "illegal expression"));
	}
	return (true);
}

}	// hufile
}	// c62dev
