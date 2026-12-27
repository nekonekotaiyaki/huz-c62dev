//--------------------------------------------------------------------------------------------------
// File		: clexer.cpp
// Desc		: huzc の字句解析
//--------------------------------------------------------------------------------------------------
#include "clexer.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "lib/sjis/sjisenc.h"

namespace c62dev {
namespace c {

// 読んでいる途中の状態
struct SCAN {
	const std::string			*text;
	size_t						pos;
	u32							line;
	u32							file;
	bool						unsignedChar;
	MessageList					*messages;
	std::vector<CTOKEN>			*out;
	std::vector<std::string>	*files;
};

//--------------------------------------------------------------------------------------------------
// Peek
// Desc		: 先の文字を見る
// Param	: 状態
//			: いくつ先か
// Return	: 文字。終わりなら 0
//--------------------------------------------------------------------------------------------------
static char Peek(const SCAN *s, size_t ahead)
{
	return (((s->pos + ahead) < s->text->size()) ? (*s->text)[s->pos + ahead] : 0);
}
//--------------------------------------------------------------------------------------------------
// IsNameChar
// Desc		: 名前に使える文字か
// Param	: 文字
// Return	: 使えるなら true
//--------------------------------------------------------------------------------------------------
static bool IsNameChar(char c)
{
	return ((isalnum((u8)c) != 0) || (c == '_'));
}
//--------------------------------------------------------------------------------------------------
// SetPlace
// Desc		: エラーの場所を、今の行にする
// Param	: 状態
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void SetPlace(const SCAN *s)
{
	s->messages->setPlace(&(*s->files)[s->file], s->line);
}
//--------------------------------------------------------------------------------------------------
// AddToken
// Desc		: トークンを1つ足す
// Param	: 状態
//			: 種類
//			: 文字
// Return	: 足したトークン
//--------------------------------------------------------------------------------------------------
static CTOKEN *AddToken(SCAN *s, CTokenKind kind, const std::string *text)
{
	CTOKEN t;
	t.kind = kind;
	t.text = *text;
	t.value = 0;
	t.number = 0;
	t.file = s->file;
	t.line = s->line;
	s->out->push_back(t);
	return (&s->out->back());
}
//--------------------------------------------------------------------------------------------------
// ReadLine
// Desc		: 今の場所から行末までを取り出して、次の行に進む
// Param	: 状態
// Return	: 行（改行は入っていない）
//--------------------------------------------------------------------------------------------------
static std::string ReadLine(SCAN *s)
{
	size_t end = s->text->find('\n', s->pos);
	std::string line = s->text->substr(s->pos, (end == std::string::npos) ? end : (end - s->pos));
	s->pos = (end == std::string::npos) ? s->text->size() : (end + 1);
	s->line++;
	if (!line.empty() && (line.back() == '\r')) {
		line.pop_back();
	}
	return (line);
}
//--------------------------------------------------------------------------------------------------
// SetLine
// Desc		: # 行番号 "ファイル名" を処理する
// Param	: 状態
//			: # の後ろ
// Return	: 正しい形なら true
//--------------------------------------------------------------------------------------------------
static bool SetLine(SCAN *s, const std::string *rest)
{
	size_t i = 0;
	u32 number = 0;
	while ((i < rest->size()) && (isdigit((u8)(*rest)[i]) != 0)) {
		number = number * 10 + (u32)((*rest)[i] - '0');
		i++;
	}
	if (i == 0) {
		return (false);
	}
	s->line = number;
	size_t top = rest->find('"', i);
	size_t end = rest->rfind('"');
	if ((top == std::string::npos) || (end == top)) {
		return (true);
	}
	std::string name = rest->substr(top + 1, end - top - 1);
	for (s->file = 0; s->file < s->files->size(); s->file++) {
		if ((*s->files)[s->file] == name) {
			return (true);
		}
	}
	s->files->push_back(name);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ReadDirective
// Desc		: 行の先頭の # を処理する
// Param	: 状態
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void ReadDirective(SCAN *s)
{
	u32 line = s->line;
	std::string text = ReadLine(s);
	size_t top = text.find_first_not_of(" \t", text.find('#') + 1);
	text = (top == std::string::npos) ? std::string() : text.substr(top);
	size_t len = 0;
	while ((len < text.size()) && IsNameChar(text[len])) {
		len++;
	}
	std::string name = text.substr(0, len);
	if (text.empty() || SetLine(s, &text)) {
		return;
	}
	if (name == "line") {
		size_t number = text.find_first_not_of(" \t", len);
		std::string rest = (number == std::string::npos) ? std::string() : text.substr(number);
		if (SetLine(s, &rest)) {
			return;
		}
	}
	if (name == "pragma") {
		std::string rest = text.substr(len);
		AddToken(s, CTOK_PRAGMA, &rest)->line = line;
		return;
	}
	if (name == "asm") {
		std::string body;
		while (s->pos < s->text->size()) {
			std::string l = ReadLine(s);
			size_t mark = l.find_first_not_of(" \t");
			if ((mark != std::string::npos) && (l[mark] == '#')) {
				size_t word = l.find_first_not_of(" \t", mark + 1);
				if ((word != std::string::npos) && (l.compare(word, 6, "endasm") == 0)) {
					AddToken(s, CTOK_ASM, &body)->line = line;
					return;
				}
				// #asm の中の #include で、行番号が変わる 
				std::string rest = (word == std::string::npos) ? std::string() : l.substr(word);
				if (SetLine(s, &rest)) {
					continue;
				}
			}
			body += l + "\n";
		}
		SetPlace(s);
		s->messages->error(CERR_END_OF_FILE);
		return;
	}
	s->line = line;
	SetPlace(s);
	s->messages->error(CERR_PREPROCESSOR, &name);
	s->line = line + 1;
}
//--------------------------------------------------------------------------------------------------
// ReadNumber
// Desc		: 数を読む
// Param	: 状態
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void ReadNumber(SCAN *s)
{
	std::string text;
	bool hex = (Peek(s, 0) == '0') && ((Peek(s, 1) == 'x') || (Peek(s, 1) == 'X'));
	for (;;) {
		char c = Peek(s, 0);
		bool sign = ((c == '+') || (c == '-')) && !hex && !text.empty() && ((text.back() == 'e') || (text.back() == 'E'));
		if (!IsNameChar(c) && (c != '.') && !sign) {
			break;
		}
		text.push_back(c);
		s->pos++;
	}
	SetPlace(s);
	if (!hex && (text.find_first_of(".eE") != std::string::npos)) {
		char *end;
		float number = strtof(text.c_str(), &end);
		if ((*end == 'f') || (*end == 'F') || (*end == 'l') || (*end == 'L')) {
			end++;
		}
		// strtof は inf や nan も読むが、数字か . で始まるので、ここには来ない 
		if (*end != 0) {
			s->messages->error(CERR_NUMBER, &text);
		}
		AddToken(s, CTOK_FLOAT, &text)->number = number;
		return;
	}
	bool binary = (text[0] == '0') && (text.size() >= 2) && ((text[1] == 'b') || (text[1] == 'B'));
	u32 base = hex ? 16 : (binary ? 2 : ((text[0] == '0') ? 8 : 10));
	size_t i = (hex || binary) ? 2 : 0;
	size_t top = i;
	u64 value = 0;
	bool over = false;
	for (; i < text.size(); i++) {
		char c = (char)tolower((u8)text[i]);
		u32 digit = (isdigit((u8)c) != 0) ? (u32)(c - '0') : ((hex && (c >= 'a') && (c <= 'f')) ? (u32)(c - 'a' + 10) : 99);
		if (digit >= base) {
			break;
		}
		value = value * base + digit;
		over = over || (value > 0xFFFFFFFFull);
		value &= 0xFFFFFFFFull;
	}
	bool bad = (i == top);
	bool isUnsigned = false;
	bool isLong = false;
	for (; i < text.size(); i++) {
		char c = (char)tolower((u8)text[i]);
		bad = bad || !(((c == 'u') && !isUnsigned) || ((c == 'l') && !isLong));
		isUnsigned = isUnsigned || (c == 'u');
		isLong = isLong || (c == 'l');
	}
	if (bad) {
		s->messages->error(CERR_NUMBER, &text);
	}
	else if (over) {
		s->messages->warning(CWARN_OVERFLOW, &text);
	}
	AddToken(s, (isUnsigned || (value > 0x7FFFFFFF)) ? CTOK_UINT : CTOK_INT, &text)->value = (u32)value;
}
//--------------------------------------------------------------------------------------------------
// ReadEscape
// Desc		: 
//			:  の後ろを読む
// Param	: 状態
// Return	: 1バイトの値
//--------------------------------------------------------------------------------------------------
static char ReadEscape(SCAN *s)
{
	static const char From[] = "ntrabfv";
	static const char To[] = "\n\t\r\a\b\f\v";
	char c = Peek(s, 0);
	u32 value = 0;
	if (c == 'x') {
		s->pos++;
		while (isxdigit((u8)Peek(s, 0)) != 0) {
			char d = (char)tolower((u8)Peek(s, 0));
			value = value * 16 + (u32)((d <= '9') ? (d - '0') : (d - 'a' + 10));
			s->pos++;
		}
		return ((char)value);
	}
	if ((c >= '0') && (c <= '7')) {
		for (int i = 0; (i < 3) && (Peek(s, 0) >= '0') && (Peek(s, 0) <= '7'); i++) {
			value = value * 8 + (u32)(Peek(s, 0) - '0');
			s->pos++;
		}
		return ((char)value);
	}
	s->pos++;
	const char *p = (c == 0) ? nullptr : strchr(From, c);
	return ((p == nullptr) ? c : To[p - From]);
}
//--------------------------------------------------------------------------------------------------
// ReadQuoted
// Desc		: 引用符の中を読んで、Shift-JIS にする
// Param	: 状態
//			: 引用符
//			: 格納先
// Return	: 閉じていれば true
//--------------------------------------------------------------------------------------------------
static bool ReadQuoted(SCAN *s, char quote, std::string *out)
{
	std::string part;
	bool closed = false;
	bool ok = true;
	s->pos++;
	for (;;) {
		char c = Peek(s, 0);
		if ((c == quote) || (c == '\n') || (s->pos >= s->text->size())) {
			closed = (c == quote);
			break;
		}
		s->pos++;
		if (c != '\\') {
			part.push_back(c);
			continue;
		}
		// \x で書いたバイトは、変換しない。その前までを変換しておく 
		ok = sjis::appendFromUtf8(&part, out) && ok;
		part.clear();
		if ((Peek(s, 0) == '\n') || (s->pos >= s->text->size())) {
			break;
		}
		if (((u8)Peek(s, 0) & 0x80) == 0) {
			out->push_back(ReadEscape(s));
		}
	}
	ok = sjis::appendFromUtf8(&part, out) && ok;
	SetPlace(s);
	if (!ok) {
		s->messages->error(CERR_ENCODING);
	}
	if (!closed) {
		s->messages->error(CERR_STRING);
		return (false);
	}
	s->pos++;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ReadCharacter
// Desc		: 文字定数を読む
// Param	: 状態
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void ReadCharacter(SCAN *s)
{
	std::string bytes;
	bool closed = ReadQuoted(s, '\'', &bytes);
	u32 value = 0;
	for (size_t i = 0; (i < bytes.size()) && (i < 4); i++) {
		value = (value << 8) | (u8)bytes[i];
	}
	if (closed && bytes.empty()) {
		std::string text = "''";
		s->messages->error(CERR_NUMBER, &text);
	}
	if (bytes.size() > 4) {
		s->messages->warning(CWARN_CHARACTER);
	}
	if ((bytes.size() == 1) && !s->unsignedChar) {
		value = (u32)(s32)(signed char)bytes[0];
	}
	std::string text;
	AddToken(s, CTOK_INT, &text)->value = value;
}
//--------------------------------------------------------------------------------------------------
// ReadPunct
// Desc		: 演算子と区切りを読む
// Param	: 状態
// Return	: 読めたら true
//--------------------------------------------------------------------------------------------------
static bool ReadPunct(SCAN *s)
{
	static const char *const Table[] = {
		"<<=", ">>=", "...", "->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "*=", "/=", "%=", "+=", "-=", "&=", "^=", "|=",
	};
	for (size_t i = 0; i < sizeof(Table) / sizeof(Table[0]); i++) {
		if (s->text->compare(s->pos, strlen(Table[i]), Table[i]) == 0) {
			std::string text = Table[i];
			AddToken(s, CTOK_PUNCT, &text);
			s->pos += text.size();
			return (true);
		}
	}
	char c = Peek(s, 0);
	if ((c == 0) || (strchr("[](){}.&*+-~!/%<>^|?:;=,", c) == nullptr)) {
		return (false);
	}
	std::string text(1, c);
	AddToken(s, CTOK_PUNCT, &text);
	s->pos++;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// tokenize
// Desc		: 文を、トークンの並びにする
// Param	: 文（huzcp の出力）
//			: char が unsigned なら true
//			: エラーの格納先
//			: 格納先
//			: ファイルの名前の格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void tokenize(const std::string *source, bool unsignedChar, MessageList *messages, std::vector<CTOKEN> *out, std::vector<std::string> *files)
{
	SCAN s = { source, 0, 1, 0, unsignedChar, messages, out, files };
	bool lineTop = true;
	if (files->empty()) {
		files->push_back("");
	}
	while (s.pos < source->size()) {
		char c = Peek(&s, 0);
		if (c == '\n') {
			s.pos++;
			s.line++;
			lineTop = true;
			continue;
		}
		if ((c == ' ') || (c == '\t') || (c == '\r') || (c == '\f') || (c == '\v')) {
			s.pos++;
			continue;
		}
		if ((c == '#') && lineTop) {
			ReadDirective(&s);
			continue;
		}
		lineTop = false;
		if ((isdigit((u8)c) != 0) || ((c == '.') && (isdigit((u8)Peek(&s, 1)) != 0))) {
			ReadNumber(&s);
		}
		else if (IsNameChar(c)) {
			size_t top = s.pos;
			while (IsNameChar(Peek(&s, 0))) {
				s.pos++;
			}
			std::string name = source->substr(top, s.pos - top);
			AddToken(&s, CTOK_NAME, &name);
		}
		else if (c == '"') {
			std::string bytes;
			ReadQuoted(&s, '"', &bytes);
			if (!out->empty() && (out->back().kind == CTOK_STRING)) {
				out->back().text += bytes;
			}
			else {
				AddToken(&s, CTOK_STRING, &bytes);
			}
		}
		else if (c == '\'') {
			ReadCharacter(&s);
		}
		else if (!ReadPunct(&s)) {
			std::string text(1, c);
			s.pos++;
			while (((u8)c >= 0x80) && (((u8)Peek(&s, 0) & 0xC0) == 0x80)) {
				text.push_back(Peek(&s, 0));
				s.pos++;
			}
			SetPlace(&s);
			messages->error(CERR_CHARACTER, ((u8)c < 0x20) ? nullptr : &text);
		}
	}
	std::string empty;
	AddToken(&s, CTOK_END, &empty);
}

}	// c
}	// c62dev
