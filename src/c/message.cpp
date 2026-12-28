//--------------------------------------------------------------------------------------------------
// File		: message.cpp
// Desc		: huzc のエラーと警告
//--------------------------------------------------------------------------------------------------
#include "message.h"

namespace c62dev {
namespace c {

#define	CMESSAGE_MAX	(200)		// これより多いエラーは、出さない

struct MESSAGETEXT {
	u32			number;
	const char	*text;
};

static const MESSAGETEXT ErrorTexts[] = {
	{ CERR_CHARACTER,			"unknown character" },
	{ CERR_PREPROCESSOR,		"bad # line" },
	{ CERR_STRING,				"string or character constant is not closed" },
	{ CERR_UNDEFINED,			"undefined identifier" },
	{ CERR_NUMBER,				"bad number" },
	{ CERR_STORAGE,				"illegal storage class" },
	{ CERR_DUPLICATED,			"defined twice" },
	{ CERR_INCOMPLETE,			"struct/union is not defined" },
	{ CERR_MANY_INIT,			"too many initializers" },
	{ CERR_DECLARATION,			"bad declaration" },
	{ CERR_REDECLARED,			"does not match the previous declaration" },
	{ CERR_BREAK,				"break is not in a loop or switch" },
	{ CERR_CONTINUE,			"continue is not in a loop" },
	{ CERR_FIELD_WIDTH,			"bad bit-field width" },
	{ CERR_FIELD_TYPE,			"bit-field must be an integer" },
	{ CERR_LABEL,				"label is not defined" },
	{ CERR_CASE,				"case is not in a switch" },
	{ CERR_DEFAULT,				"default is not in a switch" },
	{ CERR_MULTI_DEFAULT,		"more than one default" },
	{ CERR_CONST_REQUIRED,		"constant expression required" },
	{ CERR_OPERAND,				"invalid operand type" },
	{ CERR_VOID_FUNCTION,		"void function returns a value" },
	{ CERR_VOID_VALUE,			"condition has no value" },
	{ CERR_REGISTER,			"variable does not fit in a register" },
	{ CERR_DUPLICATE_CASE,		"same case value" },
	{ CERR_INITIALIZE,			"cannot initialize" },
	{ CERR_STRUCT,				"illegal struct/union operation" },
	{ CERR_POINTER_CONV,		"cannot convert between pointer and float" },
	{ CERR_STRUCT_REF,			"not a struct/union" },
	{ CERR_MEMBER,				"no such member" },
	{ CERR_FEW_ARGS,			"too few arguments" },
	{ CERR_MANY_ARGS,			"too many arguments" },
	{ CERR_TAG,					"tag is defined twice" },
	{ CERR_PARAM_STORAGE,		"illegal storage class for a parameter" },
	{ CERR_VOID_PARAM,			"parameter is void" },
	{ CERR_VOID_VARIABLE,		"variable is void" },
	{ CERR_CONST,				"assignment to const" },
	{ CERR_INDIRECT,			"* needs a pointer" },
	{ CERR_ADDRESS,				"cannot take the address" },
	{ CERR_REGISTER_ADDRESS,	"cannot take the address of a register" },
	{ CERR_CALL,				"not a function" },
	{ CERR_LVALUE,				"cannot assign to this expression" },
	{ CERR_FLOAT,				"operator needs an integer" },
	{ CERR_POINTER,				"illegal pointer operation" },
	{ CERR_VOID_EXPR,			"void value in expression" },
	{ CERR_STRUCT_TYPE,			"different struct/union types" },
	{ CERR_PARAM_DEFINE,		"not in the parameter list" },
	{ CERR_PARAM_COUNT,			"number of parameters does not match the previous declaration" },
	{ CERR_CONST_EXPR,			"case value must be an integer constant" },
	{ CERR_TAG_KIND,			"wrong kind of tag" },
	{ CERR_INIT_OVERFLOW,		"more than one initializer for a variable" },
	{ CERR_PARAM_NAME,			"parameter has no name" },
	{ CERR_TYPE,				"illegal combination of types" },
	{ CERR_REGSAVE,				"regsave must be in a function" },
	{ CERR_REGISTER_USED,		"register is already used" },
	{ CERR_UNDEFINED_GLOBAL,	"undefined identifier" },
	{ CERR_ZERO,				"zero variable cannot be initialized" },
	{ CERR_SEGMENT,				"segment is defined twice" },
	{ CERR_NO_SEGMENT,			"undefined segment" },
	{ CERR_NEGATIVE_ARRAY,		"negative array size" },
	{ CERR_CAST,				"illegal cast" },
	{ CERR_SIZEOF,				"size is unknown or too large" },
	{ CERR_PROTOTYPE,			"parameter types do not match the previous declaration" },
	{ CERR_DUPLICATE_MEMBER,	"member is defined twice" },
	{ CERR_SYNTAX,				"syntax error" },
	{ CERR_PRAGMA,				"bad #pragma" },
	{ CERR_END_OF_FILE,			"unexpected end of file" },
	{ CERR_DIVIDE,				"division by zero in a constant expression" },
	{ CERR_TOO_DEEP,			"nested too deeply" },
	{ CERR_ENCODING,			"character is not in Shift-JIS" },
	{ CERR_REGISTERS,			"not enough registers" },
	{ CERR_RESERVED,			"name is reserved by the assembler" },
};

static const MESSAGETEXT WarningTexts[] = {
	{ CWARN_CHARACTER,			"character constant is too long" },
	{ CWARN_RETURN,				"function does not return a value" },
	{ CWARN_LABEL,				"label is never used" },
	{ CWARN_ARGUMENT,			"argument type mismatch" },
	{ CWARN_TYPE_CONV,			"conversion between integer and pointer" },
	{ CWARN_POINTER_CONV,		"conversion between different pointers" },
	{ CWARN_COMPARE,			"constant is out of range in comparison" },
	{ CWARN_STRUCT_ARG,			"struct/union is passed by value" },
	{ CWARN_IMPLICIT,			"function is not declared" },
	{ CWARN_NO_PROTOTYPE,		"function has no prototype" },
	{ CWARN_RESERVED,			"register cannot be masked" },
	{ CWARN_INTERRUPT,			"interrupt function is not void" },
	{ CWARN_SIZE,				"size is unknown" },
	{ CWARN_STRING,				"string is too long for the array" },
	{ CWARN_PRAGMA,				"unknown #pragma" },
	{ CWARN_DOUBLE,				"double is treated as float" },
	{ CWARN_OVERFLOW,			"constant is too large" },
};

//--------------------------------------------------------------------------------------------------
// MessageList
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
MessageList::MessageList()
	: mLine(0)
	, mLevel(1)
	, mErrorCount(0)
{
}
//--------------------------------------------------------------------------------------------------
// ~MessageList
// Desc		: デストラクタ
//--------------------------------------------------------------------------------------------------
MessageList::~MessageList()
{
}
//--------------------------------------------------------------------------------------------------
// setPlace
// Desc		: 今の場所を決める
// Param	: ファイルの名前
//			: 行番号
// Return	: なし
//--------------------------------------------------------------------------------------------------
void MessageList::setPlace(const std::string *file, u32 line)
{
	mFile = *file;
	mLine = line;
}
//--------------------------------------------------------------------------------------------------
// error
// Desc		: エラーを足す
// Param	: 番号
//			: 名前。なければ nullptr
// Return	: なし
//--------------------------------------------------------------------------------------------------
void MessageList::error(CErrorNumber number, const std::string *name)
{
	for (size_t i = 0; i < sizeof(ErrorTexts) / sizeof(ErrorTexts[0]); i++) {
		if (ErrorTexts[i].number == (u32)number) {
			Add(false, number, ErrorTexts[i].text, name);
			return;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// warning
// Desc		: 警告を足す。レベルによっては、足さない
// Param	: 番号
//			: 名前。なければ nullptr
// Return	: なし
//--------------------------------------------------------------------------------------------------
void MessageList::warning(CWarningNumber number, const std::string *name)
{
	u32 level = ((number == CWARN_IMPLICIT) || (number == CWARN_NO_PROTOTYPE)) ? 2 : 1;
	if (mLevel < level) {
		return;
	}
	for (size_t i = 0; i < sizeof(WarningTexts) / sizeof(WarningTexts[0]); i++) {
		if (WarningTexts[i].number == (u32)number) {
			Add(true, number, WarningTexts[i].text, name);
			return;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// Add
// Desc		: 1つ足す。同じ行の同じものは、1回だけにする
// Param	: 警告なら true
//			: 番号
//			: 文
//			: 名前。なければ nullptr
// Return	: なし
//--------------------------------------------------------------------------------------------------
void MessageList::Add(bool warning, u32 number, const char *text, const std::string *name)
{
	mErrorCount += warning ? 0 : 1;
	if (mMessages.size() >= CMESSAGE_MAX) {
		return;
	}
	CMESSAGE m;
	m.warning = warning;
	m.number = number;
	m.file = mFile;
	m.line = mLine;
	m.text = text;
	if (name != nullptr) {
		m.text += " (" + *name + ")";
	}
	for (size_t i = mMessages.size(); (i > 0) && (mMessages[i - 1].line == m.line); i--) {
		const CMESSAGE *p = &mMessages[i - 1];
		if ((p->warning == m.warning) && (p->number == m.number) && (p->text == m.text) && (p->file == m.file)) {
			return;
		}
	}
	mMessages.push_back(m);
}

}	// c
}	// c62dev
