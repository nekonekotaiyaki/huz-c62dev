//--------------------------------------------------------------------------------------------------
// File		: dump.cpp
// Desc		: huzc の構文木を、文字にする
//--------------------------------------------------------------------------------------------------
#include "dump.h"
#include <stdio.h>
#include <string.h>

namespace c62dev {
namespace c {

static const char *const NodeNames[] = {
	"error", "int", "float", "symbol", "deref", "member", "addr", "cast", "neg", "~", "!", "+", "-", "*", "/", "%", "&", "|", "^", "<<", ">>",
	"==", "!=", "<", ">", "<=", ">=", "&&", "||", "?:", ",", "=", "op=", "post", "call", "builtin",
};

//--------------------------------------------------------------------------------------------------
// BytesText
// Desc		: バイトの並びを、文字にする
// Param	: バイト
// Return	: 文字
//--------------------------------------------------------------------------------------------------
static std::string BytesText(const std::string *bytes)
{
	std::string text = "\"";
	char buf[8];
	for (size_t i = 0; i < bytes->size(); i++) {
		u8 c = (u8)(*bytes)[i];
		if ((c >= 0x20) && (c < 0x7F) && (c != '"') && (c != '\\')) {
			text.push_back((char)c);
			continue;
		}
		snprintf(buf, sizeof(buf), "\\%02x", c);
		text += buf;
	}
	return (text + "\"");
}
//--------------------------------------------------------------------------------------------------
// SymbolText
// Desc		: 名前を文字にする
// Param	: 名前
// Return	: 文字
//--------------------------------------------------------------------------------------------------
static std::string SymbolText(const SYMBOL *s)
{
	if (s->kind == CSYM_STRING) {
		return (BytesText(&s->inits[0].bytes));
	}
	return (s->name + ((s->serial != 0) ? ("#" + std::to_string(s->serial)) : std::string()));
}
//--------------------------------------------------------------------------------------------------
// dumpNode
// Desc		: 式を文字にする
// Param	: 式
// Return	: 文字
//--------------------------------------------------------------------------------------------------
std::string dumpNode(const NODE *x)
{
	char buf[64];
	if (x == nullptr) {
		return ("-");
	}
	switch (x->op) {
	case CNODE_INT:
		if (isUnsigned(x->type)) {
			return (std::to_string(x->value) + "u");
		}
		return (std::to_string((s32)x->value));
	case CNODE_FLOAT: {
		u32 bits;
		memcpy(&bits, &x->number, 4);
		snprintf(buf, sizeof(buf), "f%08x", bits);
		return (buf);
	}
	case CNODE_SYMBOL:
		return (SymbolText(x->symbol));
	default:
		break;
	}
	std::string text = std::string("(") + NodeNames[x->op];
	if ((x->op == CNODE_ASSIGNOP) || (x->op == CNODE_POSTFIX)) {
		text += std::string(NodeNames[x->sub]) + ":" + typeName(x->calcType);
	}
	if (x->op == CNODE_BUILTIN) {
		text += std::to_string(x->value);
	}
	if (x->op == CNODE_MEMBER) {
		text += " " + std::to_string(x->offset);
		if (x->bitWidth != 0) {
			text += ":" + std::to_string(x->bitPos) + ":" + std::to_string(x->bitWidth);
		}
	}
	text += " " + typeName(x->type);
	if (x->left != nullptr) {
		text += " " + dumpNode(x->left);
	}
	if (x->right != nullptr) {
		text += " " + dumpNode(x->right);
	}
	if (x->third != nullptr) {
		text += " " + dumpNode(x->third);
	}
	for (size_t i = 0; i < x->args.size(); i++) {
		text += " " + dumpNode(x->args[i]);
	}
	return (text + ")");
}
//--------------------------------------------------------------------------------------------------
// DumpInits
// Desc		: 初期値を文字にする
// Param	: 変数
//			: 字下げ
// Return	: 文字
//--------------------------------------------------------------------------------------------------
static std::string DumpInits(const SYMBOL *s, const std::string *indent)
{
	std::string text;
	for (size_t i = 0; i < s->inits.size(); i++) {
		const INITITEM *item = &s->inits[i];
		text += *indent + "@" + std::to_string(item->offset);
		if (item->bitWidth != 0) {
			text += ":" + std::to_string(item->bitPos) + ":" + std::to_string(item->bitWidth);
		}
		text += " " + typeName(item->type) + " " + ((item->value == nullptr) ? BytesText(&item->bytes) : dumpNode(item->value)) + "\n";
	}
	return (text);
}
//--------------------------------------------------------------------------------------------------
// DumpStmt
// Desc		: 文を文字にする
// Param	: 文
//			: 字下げ
// Return	: 文字
//--------------------------------------------------------------------------------------------------
static std::string DumpStmt(const STMT *s, const std::string *indent)
{
	static const char *const Names[] = {
		"empty", "expr", "block", "init", "if", "while", "do", "for", "switch", "case", "default", "break", "continue", "return", "label", "goto", "asm",
	};
	char buf[64];
	std::string deep = *indent + "  ";
	std::string text = *indent + Names[s->kind];
	switch (s->kind) {
	case CSTMT_BLOCK:
		if ((s->maskRegs | s->saveRegs) != 0) {
			snprintf(buf, sizeof(buf), " mask=%08x save=%08x", s->maskRegs, s->saveRegs);
			text += buf;
		}
		break;
	case CSTMT_INIT:
		return (text + " " + SymbolText(s->symbol) + "\n" + DumpInits(s->symbol, &deep));
	case CSTMT_FOR:
		text += " " + dumpNode(s->init) + " " + dumpNode(s->expr) + " " + dumpNode(s->step);
		break;
	case CSTMT_CASE:
		text += " " + std::to_string((s32)s->value);
		break;
	case CSTMT_LABEL:
	case CSTMT_GOTO:
		text += " " + s->text;
		break;
	case CSTMT_ASM:
		return (text + "\n" + s->text);
	default:
		text += (s->expr == nullptr) ? std::string() : (" " + dumpNode(s->expr));
		break;
	}
	text += "\n";
	for (size_t i = 0; i < s->children.size(); i++) {
		text += DumpStmt(s->children[i], &deep);
	}
	if (s->body != nullptr) {
		text += DumpStmt(s->body, &deep);
	}
	if (s->elseBody != nullptr) {
		text += *indent + "else\n" + DumpStmt(s->elseBody, &deep);
	}
	return (text);
}
//--------------------------------------------------------------------------------------------------
// DumpSymbol
// Desc		: 変数か関数の宣言を文字にする
// Param	: 名前
// Return	: 文字
//--------------------------------------------------------------------------------------------------
static std::string DumpSymbol(const SYMBOL *s)
{
	static const char *const Areas[] = { "", " zero", " near", " far" };
	static const char *const Storages[] = { "", " auto", " register", " static", " extern", " typedef" };
	std::string text = SymbolText(s) + Storages[s->storage] + Areas[s->area] + (s->interrupt ? " interrupt" : "") + " " + typeName(s->type);
	if (s->global || (s->storage == CSTORE_STATIC)) {
		text += s->defined ? " defined" : (s->tentative ? " tentative" : "");
	}
	if (s->reg != CREG_NONE) {
		text += " r" + std::to_string(s->reg);
	}
	return (text + "\n");
}
//--------------------------------------------------------------------------------------------------
// dumpUnit
// Desc		: 全部を文字にする
// Param	: ファイルの中身
// Return	: 文字
//--------------------------------------------------------------------------------------------------
std::string dumpUnit(UNIT *unit)
{
	std::string text;
	std::string indent = "  ";
	for (size_t i = 0; i < unit->items.size(); i++) {
		const CITEM *item = &unit->items[i];
		if (item->kind == CITEM_ASM) {
			text += "asm\n" + item->text;
			continue;
		}
		text += DumpSymbol(item->symbol);
		if (item->kind == CITEM_VARIABLE) {
			text += DumpInits(item->symbol, &indent);
			continue;
		}
		const FUNCTION *f = item->function;
		for (size_t k = 0; k < f->params.size(); k++) {
			text += "  param " + DumpSymbol(f->params[k]);
		}
		for (size_t k = 0; k < f->locals.size(); k++) {
			text += "  local " + DumpSymbol(f->locals[k]);
		}
		text += DumpStmt(f->body, &indent);
	}
	for (size_t i = 0; i < unit->statics.size(); i++) {
		text += "static " + DumpSymbol(unit->statics[i]) + DumpInits(unit->statics[i], &indent);
	}
	return (text);
}

}	// c
}	// c62dev
