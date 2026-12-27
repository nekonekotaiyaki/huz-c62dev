//--------------------------------------------------------------------------------------------------
// File		: parser_decl.cpp
// Desc		: huzc の構文解析のうち、宣言
//--------------------------------------------------------------------------------------------------
#include "parser.h"
#include <string.h>

namespace c62dev {
namespace c {

// 指定子の種類。型の単語は、ビットで数える
#define	CWORD_VOID		(0x001)
#define	CWORD_CHAR		(0x002)
#define	CWORD_SHORT		(0x004)
#define	CWORD_INT		(0x008)
#define	CWORD_LONG		(0x010)
#define	CWORD_FLOAT		(0x020)
#define	CWORD_DOUBLE	(0x040)
#define	CWORD_SIGNED	(0x080)
#define	CWORD_UNSIGNED	(0x100)

#define	CRECORD_SIZE_MAX	(0x7FFFFFFF)	// 型の大きさの上限

static const struct {
	const char	*name;
	u32			bit;
} TypeWords[] = {
	{ "void", CWORD_VOID },		{ "char", CWORD_CHAR },		{ "short", CWORD_SHORT },	{ "int", CWORD_INT },			{ "long", CWORD_LONG },
	{ "float", CWORD_FLOAT },	{ "double", CWORD_DOUBLE },	{ "signed", CWORD_SIGNED },	{ "unsigned", CWORD_UNSIGNED },
};

static const struct {
	const char	*name;
	CStorage	storage;
} StorageWords[] = {
	{ "auto", CSTORE_AUTO },		{ "register", CSTORE_REGISTER },	{ "static", CSTORE_STATIC },	{ "extern", CSTORE_EXTERN },	{ "typedef", CSTORE_TYPEDEF },
};

static const struct {
	const char	*name;
	CArea		area;
} AreaWords[] = {
	{ "zero", CAREA_ZERO },	{ "near", CAREA_NEAR },	{ "far", CAREA_FAR },
};

//--------------------------------------------------------------------------------------------------
// FindWord
// Desc		: 表から、単語を探す
// Param	: 表
//			: 表の大きさ
//			: 単語
// Return	: 表の中の番号。なければ -1
//--------------------------------------------------------------------------------------------------
template <typename T, size_t N>
static int FindWord(const T (&table)[N], const std::string *word)
{
	for (size_t i = 0; i < N; i++) {
		if (*word == table[i].name) {
			return ((int)i);
		}
	}
	return (-1);
}
//--------------------------------------------------------------------------------------------------
// IsTypeName
// Desc		: 型のはじまりになるトークンか
// Param	: トークン
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool Parser::IsTypeName(const CTOKEN *t) const
{
	if (t->kind != CTOK_NAME) {
		return (false);
	}
	if ((FindWord(TypeWords, &t->text) >= 0) || (t->text == "const") || (t->text == "volatile") || (t->text == "struct") || (t->text == "union") || (t->text == "enum")) {
		return (true);
	}
	const SYMBOL *s = Find(&t->text);
	return ((s != nullptr) && (s->kind == CSYM_TYPEDEF));
}
//--------------------------------------------------------------------------------------------------
// IsDeclaration
// Desc		: 今の場所から、宣言が始まるか
// Param	: なし
// Return	: 始まるなら true
//--------------------------------------------------------------------------------------------------
bool Parser::IsDeclaration() const
{
	const CTOKEN *t = Token();
	if (t->kind != CTOK_NAME) {
		return (false);
	}
	if (IsTypeName(t)) {
		// 型の名前と同じ、ラベルのこともある 
		return (!IsAt(PeekToken(1), ":"));
	}
	return ((FindWord(StorageWords, &t->text) >= 0) || (FindWord(AreaWords, &t->text) >= 0) || (t->text == "interrupt") || (t->text == "regmsk") || (t->text == "regsave"));
}
//--------------------------------------------------------------------------------------------------
// WordsToType
// Desc		: 型の単語の組み合わせから、型を決める
// Param	: 単語
//			: long の数
//			: char が unsigned なら true
// Return	: 種類。間違った組み合わせなら CTYPE_POINTER
//--------------------------------------------------------------------------------------------------
static CTypeKind WordsToType(u32 words, u32 longs, bool unsignedChar)
{
	bool isUnsigned = (words & CWORD_UNSIGNED) != 0;
	bool isSigned = (words & CWORD_SIGNED) != 0;
	u32 rest = words & ~(u32)(CWORD_SIGNED | CWORD_UNSIGNED);
	if ((isUnsigned && isSigned) || (longs > 1)) {
		return (CTYPE_POINTER);
	}
	switch (rest) {
	case CWORD_CHAR:
		return ((isUnsigned || (unsignedChar && !isSigned)) ? CTYPE_UCHAR : CTYPE_CHAR);
	case CWORD_SHORT:
	case CWORD_SHORT | CWORD_INT:
		return (isUnsigned ? CTYPE_USHORT : CTYPE_SHORT);
	case 0:
	case CWORD_INT:
	case CWORD_LONG:
	case CWORD_LONG | CWORD_INT:
		return (isUnsigned ? CTYPE_UINT : CTYPE_INT);
	default:
		break;
	}
	if (isUnsigned || isSigned) {
		return (CTYPE_POINTER);
	}
	switch (rest) {
	case CWORD_VOID:
		return (CTYPE_VOID);
	case CWORD_FLOAT:
	case CWORD_DOUBLE:
	case CWORD_DOUBLE | CWORD_LONG:
		return (CTYPE_FLOAT);
	default:
		return (CTYPE_POINTER);
	}
}
//--------------------------------------------------------------------------------------------------
// ParseSpec
// Desc		: 宣言の指定子を読む
// Param	: 格納先
// Return	: 1つでもあれば true
//--------------------------------------------------------------------------------------------------
bool Parser::ParseSpec(SPEC *spec)
{
	size_t top = mPos;
	u32 words = 0;
	u32 longs = 0;
	u32 qual = 0;
	bool bad = false;
	const CTYPE *type = nullptr;
	spec->storage = CSTORE_NONE;
	spec->area = CAREA_NORMAL;
	spec->interrupt = false;
	while (Token()->kind == CTOK_NAME) {
		const std::string *word = &Token()->text;
		int i = FindWord(TypeWords, word);
		if (i >= 0) {
			// 同じ単語を2回書いたら、間違い（long long も。C90 にはない） 
			bad = bad || ((words & TypeWords[i].bit) != 0);
			words |= TypeWords[i].bit;
			longs += (TypeWords[i].bit == CWORD_LONG) ? 1 : 0;
			Advance();
			continue;
		}
		i = FindWord(StorageWords, word);
		if (i >= 0) {
			if (spec->storage != CSTORE_NONE) {
				Error(CERR_STORAGE, word);
			}
			spec->storage = StorageWords[i].storage;
			Advance();
			continue;
		}
		i = FindWord(AreaWords, word);
		if (i >= 0) {
			if (spec->area != CAREA_NORMAL) {
				Error(CERR_STORAGE, word);
			}
			spec->area = AreaWords[i].area;
			Advance();
			continue;
		}
		if ((*word == "const") || (*word == "volatile")) {
			qual |= (*word == "const") ? CQUAL_CONST : CQUAL_VOLATILE;
			Advance();
		}
		else if (*word == "interrupt") {
			spec->interrupt = true;
			Advance();
		}
		else if ((*word == "struct") || (*word == "union") || (*word == "enum")) {
			bad = bad || (type != nullptr);
			type = (*word == "enum") ? ParseEnum() : ParseRecord();
			if (mPanic) {
				break;
			}
		}
		else {
			const SYMBOL *s = Find(word);
			if ((s == nullptr) || (s->kind != CSYM_TYPEDEF) || (type != nullptr) || (words != 0)) {
				break;
			}
			type = s->type;
			Advance();
		}
	}
	spec->implicitInt = (type == nullptr) && (words == 0);
	if (type == nullptr) {
		CTypeKind kind = WordsToType(words, longs, mConfig->unsignedChar);
		bad = bad || (kind == CTYPE_POINTER);
		type = mUnit->types.basic(bad ? CTYPE_INT : kind);
		if (!bad && ((words & CWORD_DOUBLE) != 0)) {
			mMessages->warning(CWARN_DOUBLE);
		}
	}
	else {
		bad = bad || (words != 0);
	}
	if (bad) {
		Error(CERR_TYPE);
	}
	spec->type = mUnit->types.qualified(type, qual);
	return (mPos != top);
}
//--------------------------------------------------------------------------------------------------
// ParseRecord
// Desc		: struct と union を読む
// Param	: なし
// Return	: 型
//--------------------------------------------------------------------------------------------------
const CTYPE *Parser::ParseRecord()
{
	bool isUnion = Is("union");
	std::string tag;
	Advance();
	bool named = TakeName(&tag);
	bool define = Is("{");
	if (!named && !define) {
		SyntaxError();
		return (mUnit->types.basic(CTYPE_INT));
	}
	CRECORD *record = nullptr;
	if (named) {
		// 定義と、「struct S;」は、今のブロックだけを見る 
		size_t last = (define || Is(";")) ? (mScopes.size() - 1) : 0;
		for (size_t i = mScopes.size(); (i > last) && (record == nullptr); i--) {
			std::map<std::string, CRECORD *>::iterator it = mScopes[i - 1].tags.find(tag);
			if (it != mScopes[i - 1].tags.end()) {
				record = it->second;
			}
			else if (mScopes[i - 1].enums.count(tag) != 0) {
				Error(CERR_TAG_KIND, &tag);
				break;
			}
		}
		if ((record != nullptr) && (record->isUnion != isUnion)) {
			Error(CERR_TAG_KIND, &tag);
			record = nullptr;
		}
		if ((record != nullptr) && define && record->complete) {
			Error(CERR_TAG, &tag);
			record = nullptr;
		}
	}
	if (record == nullptr) {
		record = mUnit->types.newRecord(&tag, isUnion);
		if (named) {
			mScopes.back().tags[tag] = record;
		}
	}
	if (define) {
		Advance();
		if (Enter()) {
			ParseMembers(record);
		}
		Leave();
	}
	return (mUnit->types.record(record));
}
//--------------------------------------------------------------------------------------------------
// ParseMembers
// Desc		: 構造体の { } の中を読む
// Param	: 構造体
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::ParseMembers(CRECORD *record)
{
	do {
		SPEC spec;
		if (!ParseSpec(&spec) || spec.implicitInt) {
			SyntaxError();
			return;
		}
		if ((spec.storage != CSTORE_NONE) || (spec.area != CAREA_NORMAL) || spec.interrupt) {
			Error(CERR_STORAGE);
		}
		do {
			DECLARATOR d;
			d.reg = CREG_NONE;
			const CTYPE *type = spec.type;
			if (!Is(":")) {
				if (!ParseDeclarator(&d, false)) {
					return;
				}
				type = BuildType(spec.type, &d);
			}
			s32 width = 0;
			bool isField = Accept(":");
			if (isField && !ParseConstant(&width, CERR_CONST_REQUIRED)) {
				width = 1;
			}
			if (mPanic) {
				return;
			}
			if (isField && ((width < 0) || (width > 32))) {
				Error(CERR_FIELD_WIDTH, &d.name);
				width = 1;
			}
			AddMember(record, &d.name, type, isField, (u32)width);
		} while (Accept(","));
		if (!Expect(";")) {
			return;
		}
	} while (!Is("}") && (Token()->kind != CTOK_END));
	if (!Expect("}")) {
		return;
	}
	record->size = (record->size + record->align - 1) & ~(record->align - 1);
	record->complete = true;
}
//--------------------------------------------------------------------------------------------------
// AddMember
// Desc		: 構造体のメンバーを足して、置く場所を決める
// Param	: 構造体
//			: 名前
//			: 型
//			: ビットフィールドなら true
//			: ビットの幅
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::AddMember(CRECORD *record, const std::string *name, const CTYPE *type, bool isField, u32 width)
{
	for (size_t i = 0; !name->empty() && (i < record->members.size()); i++) {
		if (record->members[i].name == *name) {
			Error(CERR_DUPLICATE_MEMBER, name);
			return;
		}
	}
	bool open = (type->kind == CTYPE_ARRAY) && type->unknown && isComplete(type->base);
	if (type->kind == CTYPE_VOID) {
		Error(CERR_VOID_VARIABLE, name);
		return;
	}
	if (!isComplete(type) && !open) {
		Error((type->kind == CTYPE_FUNCTION) ? CERR_DECLARATION : CERR_INCOMPLETE, name);
		return;
	}
	if (isField && !isInteger(type)) {
		Error(CERR_FIELD_TYPE, name);
		return;
	}
	CMEMBER m;
	m.name = *name;
	m.type = type;
	m.bitPos = 0;
	m.bitWidth = width;
	u32 size = isField ? 4 : sizeOf(type);
	u32 align = isField ? 4 : alignOf(type);
	const CMEMBER *last = record->members.empty() ? nullptr : &record->members.back();
	if (record->isUnion) {
		m.offset = 0;
	}
	else if (isField && (last != nullptr) && (last->bitWidth != 0) && (width != 0) && ((last->bitPos + last->bitWidth + width) <= 32)) {
		// 前のビットフィールドと同じ箱に入る 
		m.offset = last->offset;
		m.bitPos = last->bitPos + last->bitWidth;
	}
	else {
		m.offset = (record->size + align - 1) & ~(align - 1);
	}
	if (record->align < align) {
		record->align = align;
	}
	if (isField && (width == 0)) {
		// 次のビットフィールドを、新しい箱から始めるだけ。場所は取らない 
		if (!name->empty()) {
			Error(CERR_FIELD_WIDTH, name);
		}
		m.offset = record->size;
	}
	else {
		if (((u64)m.offset + size) > CRECORD_SIZE_MAX) {
			Error(CERR_SIZEOF, name);
			return;
		}
		if (record->size < (m.offset + size)) {
			record->size = m.offset + size;
		}
	}
	record->members.push_back(m);
}
//--------------------------------------------------------------------------------------------------
// ParseEnum
// Desc		: enum を読む
// Param	: なし
// Return	: 型（int）
//--------------------------------------------------------------------------------------------------
const CTYPE *Parser::ParseEnum()
{
	const CTYPE *type = mUnit->types.basic(CTYPE_INT);
	std::string tag;
	Advance();
	bool named = TakeName(&tag);
	if (!Is("{")) {
		if (!named) {
			SyntaxError();
			return (type);
		}
		for (size_t i = mScopes.size(); i > 0; i--) {
			if (mScopes[i - 1].enums.count(tag) != 0) {
				return (type);
			}
			if (mScopes[i - 1].tags.count(tag) != 0) {
				Error(CERR_TAG_KIND, &tag);
				return (type);
			}
		}
		Error(CERR_INCOMPLETE, &tag);
		return (type);
	}
	if (named) {
		if ((mScopes.back().enums.count(tag) != 0) || (mScopes.back().tags.count(tag) != 0)) {
			Error(CERR_TAG, &tag);
		}
		mScopes.back().enums[tag] = true;
	}
	Advance();
	s32 value = 0;
	do {
		std::string name;
		if (!TakeName(&name)) {
			SyntaxError();
			return (type);
		}
		if (Accept("=") && !ParseConstant(&value, CERR_CONST_REQUIRED)) {
			value = 0;
		}
		if (mPanic) {
			return (type);
		}
		if (FindLocal(&name) != nullptr) {
			Error(CERR_REDECLARED, &name);
		}
		else {
			SYMBOL *s = NewSymbol(&name, CSYM_ENUM, type);
			s->value = value;
			mScopes.back().names[name] = s;
		}
		value = (s32)((u32)value + 1);
	} while (Accept(",") && !Is("}"));
	Expect("}");
	return (type);
}
//--------------------------------------------------------------------------------------------------
// ParsePointers
// Desc		: * と、その後ろの修飾を読む
// Param	: near などの格納先
//			: 格納先（外側から）
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::ParsePointers(DECLARATOR *d, std::vector<MODIFIER> *mods)
{
	while (Accept("*")) {
		MODIFIER m;
		m.kind = CTYPE_POINTER;
		m.qual = 0;
		m.count = 0;
		m.unknown = false;
		m.variadic = false;
		m.oldStyle = false;
		for (;;) {
			int i = (Token()->kind == CTOK_NAME) ? FindWord(AreaWords, &Token()->text) : -1;
			if (i >= 0) {
				d->area = AreaWords[i].area;
			}
			else if (Is("const") || Is("volatile")) {
				m.qual |= Is("const") ? CQUAL_CONST : CQUAL_VOLATILE;
			}
			else {
				break;
			}
			Advance();
		}
		mods->push_back(m);
	}
}
//--------------------------------------------------------------------------------------------------
// ParseDeclarator
// Desc		: 宣言する名前と、その前後の * や [ ] や ( ) を読む
// Param	: 格納先。reg は、先に入れておく
//			: 名前がなくてもよいなら true
// Return	: 正しければ true
//--------------------------------------------------------------------------------------------------
bool Parser::ParseDeclarator(DECLARATOR *d, bool abstractOk)
{
	std::vector<MODIFIER> pointers;
	if (d->mods.empty() && d->name.empty()) {
		d->area = CAREA_NORMAL;
		d->line = Token()->line;
	}
	ParsePointers(d, &pointers);
	bool ok = Enter();
	const CTOKEN *next = PeekToken(1);
	if (ok && Is("(") && !(abstractOk && (IsTypeName(next) || IsAt(next, ")")))) {
		Advance();
		ok = ParseDeclarator(d, abstractOk) && Expect(")");
	}
	else if (ok) {
		d->line = Token()->line;
		if (!TakeName(&d->name) && !abstractOk) {
			SyntaxError();
			ok = false;
		}
	}
	while (ok && (Is("[") || Is("("))) {
		MODIFIER m;
		m.qual = 0;
		m.count = 0;
		m.unknown = false;
		m.variadic = false;
		m.oldStyle = false;
		if (Accept("[")) {
			m.kind = CTYPE_ARRAY;
			if (Is("]")) {
				m.unknown = true;
			}
			else {
				s32 count = 1;
				if (ParseConstant(&count, CERR_CONST_REQUIRED) && (count <= 0)) {
					Error((count < 0) ? CERR_NEGATIVE_ARRAY : CERR_DECLARATION, &d->name);
					count = 1;
				}
				m.count = (u32)count;
			}
			ok = Expect("]");
		}
		else {
			Advance();
			m.kind = CTYPE_FUNCTION;
			ok = ParseParams(&m);
		}
		d->mods.push_back(m);
	}
	// * は、右にあるものほど、名前に近い 
	for (size_t i = pointers.size(); i > 0; i--) {
		d->mods.push_back(pointers[i - 1]);
	}
	Leave();
	return (ok && !mPanic);
}
//--------------------------------------------------------------------------------------------------
// ParseParams
// Desc		: 関数の引数の ( の後ろから、) までを読む
// Param	: 格納先
// Return	: 正しければ true
//--------------------------------------------------------------------------------------------------
bool Parser::ParseParams(MODIFIER *m)
{
	if (Accept(")")) {
		m->oldStyle = true;
		return (true);
	}
	const CTOKEN *t = Token();
	if (!IsDeclaration() && (t->kind == CTOK_NAME) && (IsAt(PeekToken(1), ",") || IsAt(PeekToken(1), ")"))) {
		// 名前だけの、古い書き方 
		m->oldStyle = true;
		do {
			PARAM p;
			p.type = nullptr;
			p.storage = CSTORE_NONE;
			p.line = Token()->line;
			if (!TakeName(&p.name)) {
				SyntaxError();
				return (false);
			}
			m->params.push_back(p);
		} while (Accept(","));
		return (Expect(")"));
	}
	if (Is("void") && IsAt(PeekToken(1), ")")) {
		Advance();
		Advance();
		return (true);
	}
	// 引数の中で宣言したタグは、ここだけで使える 
	OpenScope();
	do {
		if (Is("...") && !m->params.empty()) {
			Advance();
			m->variadic = true;
			break;
		}
		SPEC spec;
		if (!ParseSpec(&spec) || spec.implicitInt) {
			SyntaxError();
			break;
		}
		DECLARATOR d;
		d.reg = CREG_NONE;
		if (!ParseDeclarator(&d, true)) {
			break;
		}
		if (((spec.storage != CSTORE_NONE) && (spec.storage != CSTORE_REGISTER)) || (spec.area != CAREA_NORMAL) || (d.area != CAREA_NORMAL)) {
			Error(CERR_PARAM_STORAGE, &d.name);
		}
		PARAM p;
		p.name = d.name;
		p.storage = spec.storage;
		p.line = d.line;
		p.type = BuildType(spec.type, &d);
		if (p.type->kind == CTYPE_ARRAY) {
			p.type = mUnit->types.pointer(p.type->base);
		}
		else if (p.type->kind == CTYPE_FUNCTION) {
			p.type = mUnit->types.pointer(p.type);
		}
		else if (p.type->kind == CTYPE_VOID) {
			Error(CERR_VOID_PARAM, &d.name);
			p.type = mUnit->types.basic(CTYPE_INT);
		}
		m->params.push_back(p);
	} while (Accept(","));
	CloseScope();
	return (!mPanic && Expect(")"));
}
//--------------------------------------------------------------------------------------------------
// BuildType
// Desc		: 指定子の型に、* や [ ] や ( ) を付ける
// Param	: 指定子の型
//			: 読んだもの
// Return	: 型
//--------------------------------------------------------------------------------------------------
const CTYPE *Parser::BuildType(const CTYPE *base, const DECLARATOR *d)
{
	const CTYPE *type = base;
	for (size_t i = d->mods.size(); i > 0; i--) {
		const MODIFIER *m = &d->mods[i - 1];
		if (m->kind == CTYPE_POINTER) {
			type = mUnit->types.qualified(mUnit->types.pointer(type), m->qual);
			continue;
		}
		if (m->kind == CTYPE_FUNCTION) {
			if ((type->kind == CTYPE_ARRAY) || (type->kind == CTYPE_FUNCTION)) {
				Error(CERR_DECLARATION, &d->name);
				type = mUnit->types.basic(CTYPE_INT);
			}
			std::vector<const CTYPE *> params;
			for (size_t k = 0; !m->oldStyle && (k < m->params.size()); k++) {
				params.push_back(mUnit->types.unqualified(m->params[k].type));
			}
			type = mUnit->types.function(mUnit->types.unqualified(type), &params, m->variadic, m->oldStyle);
			continue;
		}
		if (type->kind == CTYPE_VOID) {
			Error(CERR_VOID_VARIABLE, &d->name);
			type = mUnit->types.basic(CTYPE_INT);
		}
		else if (!isComplete(type)) {
			bool isRecord = (type->kind == CTYPE_RECORD);
			Error(isRecord ? CERR_INCOMPLETE : CERR_DECLARATION, isRecord ? &type->record->tag : &d->name);
			type = mUnit->types.basic(CTYPE_INT);
		}
		if (((u64)sizeOf(type) * m->count) > CRECORD_SIZE_MAX) {
			Error(CERR_SIZEOF, &d->name);
			type = mUnit->types.array(type, 1, false);
			continue;
		}
		type = mUnit->types.array(type, m->count, m->unknown);
	}
	return (type);
}
//--------------------------------------------------------------------------------------------------
// ParseTypeName
// Desc		: 型の名前（キャストと sizeof）を読む
// Param	: なし
// Return	: 型
//--------------------------------------------------------------------------------------------------
const CTYPE *Parser::ParseTypeName()
{
	SPEC spec;
	DECLARATOR d;
	d.reg = CREG_NONE;
	if (!ParseSpec(&spec) || spec.implicitInt) {
		SyntaxError();
		return (mUnit->types.basic(CTYPE_INT));
	}
	if ((spec.storage != CSTORE_NONE) || (spec.area != CAREA_NORMAL) || spec.interrupt) {
		Error(CERR_STORAGE);
	}
	if (!ParseDeclarator(&d, true)) {
		return (mUnit->types.basic(CTYPE_INT));
	}
	if (!d.name.empty()) {
		SyntaxError();
	}
	return (BuildType(spec.type, &d));
}
//--------------------------------------------------------------------------------------------------
// ParseRegister
// Desc		: 変数の後ろの : レジスタ を読む
// Param	: 番号の格納先
// Return	: なければ true。書き方が間違っていれば false
//--------------------------------------------------------------------------------------------------
bool Parser::ParseRegister(int *reg)
{
	*reg = CREG_NONE;
	if (!Accept(":")) {
		return (true);
	}
	int number = (Token()->kind == CTOK_NAME) ? findRegister(&Token()->text) : CREG_NONE;
	if (number <= 0) {
		// zero も書けない（fxcc と同じ） 
		SyntaxError();
		return (false);
	}
	*reg = number;
	Advance();
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ParseRegisterList
// Desc		: regmsk と regsave の、レジスタの並びを読む
// Param	: regsave なら true
//			: レジスタの格納先（ビットの番号が、レジスタの番号）
// Return	: 正しければ true
//--------------------------------------------------------------------------------------------------
bool Parser::ParseRegisterList(bool save, u32 *mask)
{
	Advance();
	do {
		int first = (Token()->kind == CTOK_NAME) ? findRegister(&Token()->text) : CREG_NONE;
		if (first <= 0) {
			SyntaxError();
			return (false);
		}
		Advance();
		int last = first;
		if (Accept("-")) {
			last = (Token()->kind == CTOK_NAME) ? findRegister(&Token()->text) : CREG_NONE;
			if (last <= 0) {
				SyntaxError();
				return (false);
			}
			Advance();
		}
		for (int i = (first < last) ? first : last; i <= ((first < last) ? last : first); i++) {
			if (!save && ((i < 11) || (i > 29))) {
				std::string name = "r" + std::to_string(i);
				mMessages->warning(CWARN_RESERVED, &name);
				continue;
			}
			*mask |= 1u << i;
		}
	} while (Accept(","));
	return (Expect(";"));
}
//--------------------------------------------------------------------------------------------------
// ParseExternal
// Desc		: 関数の外にあるものを、1つ読む
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::ParseExternal()
{
	if (Token()->kind == CTOK_ASM) {
		CITEM item = { CITEM_ASM, nullptr, nullptr, Token()->text };
		mUnit->items.push_back(item);
		Advance();
		return;
	}
	if (Is("regmsk")) {
		ParseRegisterList(false, &mMaskRegs);
		return;
	}
	if (Is("regsave")) {
		Error(CERR_REGSAVE);
		Recover(false);
		return;
	}
	if (Accept(";")) {
		return;
	}
	SPEC spec;
	bool any = ParseSpec(&spec);
	if (mPanic || (any && Accept(";"))) {
		return;
	}
	if ((spec.storage == CSTORE_AUTO) || (spec.storage == CSTORE_REGISTER)) {
		Error(CERR_STORAGE);
		spec.storage = CSTORE_NONE;
	}
	for (bool first = true; ; first = false) {
		DECLARATOR d;
		d.reg = CREG_NONE;
		if (!ParseDeclarator(&d, false)) {
			return;
		}
		Mark(d.line);
		const CTYPE *type = BuildType(spec.type, &d);
		MarkHere();
		if (first && (type->kind == CTYPE_FUNCTION) && !d.mods.empty() && (d.mods[0].kind == CTYPE_FUNCTION) && (Is("{") || IsDeclaration())) {
			ParseFunction(&spec, &d, type);
			return;
		}
		if (first && !any && (type->kind != CTYPE_FUNCTION) && !Is(";") && !Is("=") && !Is(",")) {
			SyntaxError();
			return;
		}
		int reg;
		if (!ParseRegister(&reg)) {
			return;
		}
		if (reg != CREG_NONE) {
			Error(CERR_STORAGE, &d.name);
		}
		ParseGlobal(&spec, &d, type);
		if (mPanic) {
			return;
		}
		if (!Accept(",")) {
			break;
		}
	}
	Expect(";");
}
//--------------------------------------------------------------------------------------------------
// MergeTypes
// Desc		: 前の宣言と、型が合うかを調べて、2つを合わせた型にする
// Param	: 前に宣言した名前
//			: 今度の型
// Return	: 合えば true
//--------------------------------------------------------------------------------------------------
bool Parser::MergeTypes(SYMBOL *s, const CTYPE *type)
{
	const CTYPE *old = s->type;
	if ((old->kind == CTYPE_FUNCTION) && (type->kind == CTYPE_FUNCTION)) {
		if (!isCompatible(old->base, type->base)) {
			Error(CERR_REDECLARED, &s->name);
			return (false);
		}
		if (!isCompatible(old, type)) {
			Error((old->params.size() != type->params.size()) ? CERR_PARAM_COUNT : CERR_PROTOTYPE, &s->name);
			return (false);
		}
		s->type = type->oldStyle ? old : type;
		return (true);
	}
	if (!isCompatible(old, type) || (old->qual != type->qual)) {
		Error(CERR_REDECLARED, &s->name);
		return (false);
	}
	if ((type->kind == CTYPE_ARRAY) && !type->unknown) {
		s->type = type;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DeclareGlobal
// Desc		: 外から見える名前か、static の名前を、宣言する
// Param	: 指定子
//			: 名前など
//			: 型
// Return	: 宣言した名前。前の宣言と合わなければ nullptr
//--------------------------------------------------------------------------------------------------
SYMBOL *Parser::DeclareGlobal(const SPEC *spec, const DECLARATOR *d, const CTYPE *type)
{
	bool isFunction = (type->kind == CTYPE_FUNCTION);
	CArea area = (d->area != CAREA_NORMAL) ? d->area : spec->area;
	if (isFunction && (area != CAREA_NORMAL)) {
		static const std::string names[] = { "", "zero", "near", "far" };
		Error(CERR_STORAGE, &names[area]);
		area = CAREA_NORMAL;
	}
	if (type->kind == CTYPE_VOID) {
		Error(CERR_VOID_VARIABLE, &d->name);
		return (nullptr);
	}
	if (spec->interrupt && isFunction && (type->base->kind != CTYPE_VOID)) {
		mMessages->warning(CWARN_INTERRUPT, &d->name);
	}
	if (spec->interrupt && !isFunction) {
		std::string word = "interrupt";
		Error(CERR_STORAGE, &word);
	}
	if (!isFunction && (area == CAREA_NORMAL) && mConfig->nearDefault) {
		area = CAREA_NEAR;
	}
	std::map<std::string, SYMBOL *>::iterator it = mGlobals.find(d->name);
	SYMBOL *visible = FindLocal(&d->name);
	SYMBOL *s = (it == mGlobals.end()) ? nullptr : it->second;
	if ((visible != nullptr) && (visible != s)) {
		// 変数でも関数でもない名前か、ブロックの中の別の変数と、ぶつかった 
		Error(CERR_REDECLARED, &d->name);
		return (nullptr);
	}
	if (s != nullptr) {
		if ((s->kind == CSYM_FUNCTION) != isFunction) {
			Error(CERR_REDECLARED, &d->name);
			return (nullptr);
		}
		if (!MergeTypes(s, type)) {
			return (nullptr);
		}
		if ((area != CAREA_NORMAL) && (s->area != area)) {
			if (s->area != CAREA_NORMAL) {
				Error(CERR_REDECLARED, &d->name);
			}
			s->area = area;
		}
		s->implicit = false;
	}
	else {
		s = NewSymbol(&d->name, isFunction ? CSYM_FUNCTION : CSYM_VARIABLE, type);
		s->storage = CSTORE_EXTERN;
		s->global = true;
		s->area = area;
		s->line = d->line;
		mGlobals[d->name] = s;
		if (!isFunction) {
			CITEM item = { CITEM_VARIABLE, nullptr, s, std::string() };
			mUnit->items.push_back(item);
		}
	}
	if (spec->storage == CSTORE_STATIC) {
		s->storage = CSTORE_STATIC;
	}
	s->interrupt = s->interrupt || spec->interrupt;
	mScopes.back().names[d->name] = s;
	return (s);
}
//--------------------------------------------------------------------------------------------------
// ParseGlobal
// Desc		: 関数の外の、変数と関数と typedef の宣言。初期値も読む
// Param	: 指定子
//			: 名前など
//			: 型
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::ParseGlobal(const SPEC *spec, const DECLARATOR *d, const CTYPE *type)
{
	Mark(d->line);
	if (spec->storage == CSTORE_TYPEDEF) {
		const SYMBOL *old = FindLocal(&d->name);
		if ((old != nullptr) && ((old->kind != CSYM_TYPEDEF) || (typeName(old->type) != typeName(type)) || !isCompatible(old->type, type))) {
			Error(CERR_REDECLARED, &d->name);
			return;
		}
		if (old == nullptr) {
			SYMBOL *s = NewSymbol(&d->name, CSYM_TYPEDEF, type);
			s->storage = CSTORE_TYPEDEF;
			mScopes.back().names[d->name] = s;
		}
		MarkHere();
		if (Is("=")) {
			SyntaxError();
		}
		return;
	}
	SYMBOL *s = DeclareGlobal(spec, d, type);
	bool isVariable = (s != nullptr) && (s->kind == CSYM_VARIABLE);
	bool define = isVariable && ((spec->storage != CSTORE_EXTERN) || Is("="));
	if (define) {
		// 中身のない構造体は、あとで定義されることもあるので、最後に調べる 
		s->segments = mSegmentsNow;
		s->tentative = true;
	}
	if (!Is("=")) {
		MarkHere();
		return;
	}
	if ((s != nullptr) && !isVariable) {
		Error(CERR_INITIALIZE, &d->name);
	}
	else if (isVariable && s->defined) {
		Error(CERR_DUPLICATED, &d->name);
	}
	else if (isVariable && (s->area == CAREA_ZERO)) {
		Error(CERR_ZERO, &d->name);
	}
	else if (isVariable) {
		MarkHere();
		Advance();
		s->type = ParseInitializer(s, true);
		s->defined = true;
		return;
	}
	MarkHere();
	Advance();
	SYMBOL *dummy = NewSymbol(&d->name, CSYM_VARIABLE, isComplete(type) ? type : mUnit->types.basic(CTYPE_INT));
	ParseInitializer(dummy, false);
}
//--------------------------------------------------------------------------------------------------
// ParseOldParams
// Desc		: 古い書き方の関数の、引数の宣言を読む
// Param	: 引数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::ParseOldParams(std::vector<PARAM> *params)
{
	while (!mPanic && !Is("{")) {
		SPEC spec;
		if (!ParseSpec(&spec)) {
			SyntaxError();
			return;
		}
		if (((spec.storage != CSTORE_NONE) && (spec.storage != CSTORE_REGISTER)) || (spec.area != CAREA_NORMAL)) {
			Error(CERR_PARAM_STORAGE);
		}
		do {
			DECLARATOR d;
			d.reg = CREG_NONE;
			if (!ParseDeclarator(&d, false)) {
				return;
			}
			const CTYPE *type = BuildType(spec.type, &d);
			if (type->kind == CTYPE_ARRAY) {
				type = mUnit->types.pointer(type->base);
			}
			else if (type->kind == CTYPE_FUNCTION) {
				type = mUnit->types.pointer(type);
			}
			else if (type->kind == CTYPE_VOID) {
				Error(CERR_VOID_PARAM, &d.name);
				type = mUnit->types.basic(CTYPE_INT);
			}
			PARAM *found = nullptr;
			for (size_t i = 0; i < params->size(); i++) {
				if ((*params)[i].name == d.name) {
					found = &(*params)[i];
				}
			}
			if (found == nullptr) {
				Error(CERR_PARAM_DEFINE, &d.name);
			}
			else if (found->type != nullptr) {
				Error(CERR_REDECLARED, &d.name);
			}
			else {
				found->type = type;
				found->storage = spec.storage;
			}
		} while (Accept(","));
		if (!Expect(";")) {
			return;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// ParseFunction
// Desc		: 関数の本体を読む
// Param	: 指定子
//			: 名前など
//			: 型
// Return	: 正しければ true
//--------------------------------------------------------------------------------------------------
bool Parser::ParseFunction(const SPEC *spec, const DECLARATOR *d, const CTYPE *type)
{
	std::vector<PARAM> params = d->mods[0].params;
	bool named = d->mods[0].oldStyle;
	u32 align = mAlign;
	const CSEGMENTS *segments = mSegmentsNow;
	mAlign = 0;
	if (named) {
		ParseOldParams(&params);
		if (mPanic) {
			return (false);
		}
	}
	if (!Is("{")) {
		SyntaxError();
		return (false);
	}
	Mark(d->line);
	if (spec->storage == CSTORE_TYPEDEF) {
		Error(CERR_STORAGE, &d->name);
	}
	SYMBOL *s = DeclareGlobal(spec, d, type);
	if ((s != nullptr) && s->defined) {
		Error(CERR_DUPLICATED, &d->name);
		s = nullptr;
	}
	if (s == nullptr) {
		// エラーのあとも、本体を調べる 
		s = NewSymbol(&d->name, CSYM_FUNCTION, type);
		s->storage = CSTORE_STATIC;
		s->global = true;
	}
	s->defined = true;
	s->segments = segments;
	if (named && !s->type->oldStyle && (s->type->params.size() != params.size())) {
		Error(CERR_PARAM_COUNT, &d->name);
	}
	if ((type->base->kind != CTYPE_VOID) && !isComplete(type->base)) {
		Error(CERR_INCOMPLETE, &d->name);
	}
	FUNCTION f;
	f.symbol = s;
	f.body = nullptr;
	f.align = align;
	f.lastLine = 0;
	mUnit->functions.push_back(f);
	mFunction = &mUnit->functions.back();
	mLabels.clear();
	mSwitches.clear();
	mLoops = 0;
	mBreaks = 0;
	OpenScope();
	for (size_t i = 0; i < params.size(); i++) {
		const PARAM *p = &params[i];
		if (p->name.empty()) {
			Error(CERR_PARAM_NAME);
			continue;
		}
		if (FindLocal(&p->name) != nullptr) {
			Error(CERR_REDECLARED, &p->name);
			continue;
		}
		const CTYPE *t = (p->type == nullptr) ? mUnit->types.basic(CTYPE_INT) : p->type;
		if (!isComplete(t)) {
			Error(CERR_INCOMPLETE, &p->name);
			t = mUnit->types.basic(CTYPE_INT);
		}
		SYMBOL *v = NewSymbol(&p->name, CSYM_VARIABLE, t);
		v->storage = (p->storage == CSTORE_REGISTER) ? CSTORE_REGISTER : CSTORE_AUTO;
		v->param = true;
		v->line = p->line;
		mScopes.back().names[p->name] = v;
		mFunction->params.push_back(v);
	}
	MarkHere();
	CITEM item = { CITEM_FUNCTION, mFunction, s, std::string() };
	mUnit->items.push_back(item);
	mFunction->body = ParseBlock(true);
	CloseScope();
	for (std::map<std::string, LABEL>::iterator it = mLabels.begin(); it != mLabels.end(); ++it) {
		Mark(it->second.line);
		if (!it->second.defined) {
			Error(CERR_LABEL, &it->first);
		}
		else if (!it->second.used) {
			mMessages->warning(CWARN_LABEL, &it->first);
		}
	}
	Mark(mFunction->lastLine);
	if ((type->base->kind != CTYPE_VOID) && CanFinish(mFunction->body)) {
		mMessages->warning(CWARN_RETURN, &d->name);
	}
	MarkHere();
	mFunction = nullptr;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ParseLocal
// Desc		: ブロックの中の宣言を、1つ読む
// Param	: ブロック
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::ParseLocal(STMT *block)
{
	if (Is("regmsk")) {
		ParseRegisterList(false, &block->maskRegs);
		return;
	}
	if (Is("regsave")) {
		ParseRegisterList(true, &block->saveRegs);
		return;
	}
	SPEC spec;
	ParseSpec(&spec);
	if (mPanic || Accept(";")) {
		return;
	}
	do {
		DECLARATOR d;
		if (!ParseDeclarator(&d, false) || !ParseRegister(&d.reg)) {
			return;
		}
		ParseLocalItem(&spec, &d, block);
		if (mPanic) {
			return;
		}
	} while (Accept(","));
	Expect(";");
}
//--------------------------------------------------------------------------------------------------
// ParseLocalItem
// Desc		: ブロックの中の、1つの名前の宣言。初期値も読む
// Param	: 指定子
//			: 名前など
//			: ブロック
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::ParseLocalItem(const SPEC *spec, const DECLARATOR *d, STMT *block)
{
	Mark(d->line);
	const CTYPE *type = BuildType(spec->type, d);
	if ((spec->storage == CSTORE_TYPEDEF) || (type->kind == CTYPE_FUNCTION) || (spec->storage == CSTORE_EXTERN && (d->reg == CREG_NONE))) {
		if ((spec->storage != CSTORE_TYPEDEF) && Is("=")) {
			Error(CERR_DECLARATION, &d->name);
			MarkHere();
			Advance();
			ParseInitializer(NewSymbol(&d->name, CSYM_VARIABLE, isComplete(type) ? type : mUnit->types.basic(CTYPE_INT)), false);
			return;
		}
		ParseGlobal(spec, d, type);
		return;
	}
	CArea area = (d->area != CAREA_NORMAL) ? d->area : spec->area;
	bool isStatic = (spec->storage == CSTORE_STATIC) && (d->reg == CREG_NONE);
	if (spec->interrupt || ((area != CAREA_NORMAL) && !isStatic)) {
		Error(CERR_STORAGE, &d->name);
		area = CAREA_NORMAL;
	}
	if (type->kind == CTYPE_VOID) {
		Error(CERR_VOID_VARIABLE, &d->name);
		type = mUnit->types.basic(CTYPE_INT);
	}
	if ((FindLocal(&d->name) != nullptr) || ((mScopes.size() == 3) && (mScopes[1].names.count(d->name) != 0))) {
		// 引数と、関数の一番外のブロックは、同じ範囲とみなす 
		Error(CERR_REDECLARED, &d->name);
	}
	SYMBOL *s = NewSymbol(&d->name, CSYM_VARIABLE, type);
	s->line = d->line;
	s->area = area;
	s->storage = isStatic ? CSTORE_STATIC : (((spec->storage == CSTORE_REGISTER) || (d->reg != CREG_NONE)) ? CSTORE_REGISTER : CSTORE_AUTO);
	mScopes.back().names[d->name] = s;
	if (d->reg != CREG_NONE) {
		s->reg = d->reg;
		if (!isScalar(type)) {
			Error(CERR_REGISTER, &d->name);
		}
		for (size_t i = 0; i < mScopes.size(); i++) {
			if ((mScopes[i].usedRegs & (1u << d->reg)) != 0) {
				std::string name = Registers[d->reg];
				Error(CERR_REGISTER_USED, &name);
			}
		}
		mScopes.back().usedRegs |= 1u << d->reg;
	}
	if (isStatic) {
		mSerial++;
		s->serial = mSerial;
		s->tentative = true;
		if ((s->area == CAREA_NORMAL) && mConfig->nearDefault) {
			s->area = CAREA_NEAR;
		}
		mUnit->statics.push_back(s);
	}
	else {
		mFunction->locals.push_back(s);
	}
	MarkHere();
	if (Is("=")) {
		if ((type->kind == CTYPE_RECORD) && !isComplete(type)) {
			Error(CERR_INCOMPLETE, &d->name);
			SyntaxError();
			return;
		}
		if (isStatic && (area == CAREA_ZERO)) {
			Error(CERR_ZERO, &d->name);
		}
		Advance();
		s->type = ParseInitializer(s, isStatic);
		s->defined = true;
		if (!isStatic) {
			STMT *init = NewStmt(CSTMT_INIT);
			init->symbol = s;
			init->line = d->line;
			block->children.push_back(init);
		}
	}
	if (!isComplete(s->type)) {
		Mark(d->line);
		bool isRecord = (s->type->kind == CTYPE_RECORD);
		Error(isRecord ? CERR_INCOMPLETE : CERR_DECLARATION, &d->name);
		s->type = mUnit->types.basic(CTYPE_INT);
		MarkHere();
	}
}
//--------------------------------------------------------------------------------------------------
// Finish
// Desc		: 全部読んだあとに、変数の大きさが決まっているかを調べる
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::Finish()
{
	for (size_t i = 0; i < mUnit->items.size(); i++) {
		const CITEM *item = &mUnit->items[i];
		if (item->kind != CITEM_VARIABLE) {
			continue;
		}
		const SYMBOL *s = item->symbol;
		if ((s->tentative || s->defined) && !isComplete(s->type)) {
			mMessages->setPlace(&mUnit->files[s->file], s->line);
			Error((s->type->kind == CTYPE_RECORD) ? CERR_INCOMPLETE : CERR_DECLARATION, &s->name);
		}
	}
}

}	// c
}	// c62dev
