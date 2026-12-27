//--------------------------------------------------------------------------------------------------
// File		: source.cpp
// Desc		: ソースの行を、1行ずつ取り出す
//--------------------------------------------------------------------------------------------------
#include "source.h"
#include <stdio.h>
#include "assembler.h"

#define	AS_CTRL_Z			'\x1A'

namespace c62dev {
namespace as {

//--------------------------------------------------------------------------------------------------
// SplitLines
// Desc		: 行に分ける。CR と、Ctrl-Z から後ろは捨てる。UTF-8 の BOM は読み飛ばす
// Param	: 中身
// Return	: 行の並び
//--------------------------------------------------------------------------------------------------
static ASTEXT SplitLines(const std::string *text)
{
	std::shared_ptr<std::vector<std::string>> lines = std::make_shared<std::vector<std::string>>(1);
	size_t i = (text->compare(0, 3, "\xEF\xBB\xBF") == 0) ? 3 : 0;
	for (; (i < text->size()) && ((*text)[i] != AS_CTRL_Z); i++) {
		char c = (*text)[i];
		if (c == '\n') {
			lines->push_back(std::string());
		}
		else if (c != '\r') {
			lines->back().push_back(c);
		}
	}
	if (lines->back().empty()) {
		lines->pop_back();
	}
	return (lines);
}
//--------------------------------------------------------------------------------------------------
// FindName
// Desc		: 名前を探す
// Param	: 名前の並び
//			: 名前
// Return	: 添字。なければ -1
//--------------------------------------------------------------------------------------------------
static int FindName(const std::vector<std::string> *names, const std::string *name)
{
	for (size_t i = 0; i < names->size(); i++) {
		if ((*names)[i] == *name) {
			return ((int)i);
		}
	}
	return (-1);
}
//--------------------------------------------------------------------------------------------------
// ReadNames
// Desc		: , で区切った名前を、読めるところまで読む
// Param	: 位置
//			: 格納先（後ろに足す）
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void ReadNames(ASCURSOR *cur, std::vector<std::string> *out)
{
	std::string name;
	while (readName(cur, &name)) {
		out->push_back(name);
		if (!acceptChar(cur, ',')) {
			return;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// readLabel
// Desc		: 行の始めのラベルを読む。2桁目以降なら、: が付いているものだけ
// Param	: 位置（行の始め）
//			: 格納先（なければ空）
//			: :: が付いていたら true
// Return	: ラベルがあれば true。なければ、位置は変わらない
//--------------------------------------------------------------------------------------------------
bool readLabel(ASCURSOR *cur, std::string *label, bool *global)
{
	const std::string *line = cur->text;
	bool top = (cur->pos < line->size()) && ((*line)[cur->pos] != ' ') && ((*line)[cur->pos] != '\t');
	size_t start = cur->pos;
	*global = false;
	if (readSymbol(cur, label)) {
		// 1桁目の .db などは、疑似命令 
		std::string word = ((*label)[0] == '.') ? toLower(label->substr(1)) : std::string();
		bool colon = acceptChar(cur, ':');
		if (colon && (cur->pos < line->size()) && ((*line)[cur->pos] == ':')) {
			*global = true;
			cur->pos++;
		}
		if (colon || (top && !Assembler::isDirective(&word))) {
			return (true);
		}
	}
	*global = false;
	label->clear();
	cur->pos = start;
	return (false);
}
//--------------------------------------------------------------------------------------------------
// readStatement
// Desc		: 行の中の、命令か疑似命令の名前を読む
// Param	: 行
//			: 位置の格納先（名前の次。式を読むための中身は、入れない）
//			: ラベルの格納先（なければ空）
//			: 名前の格納先（小文字）
// Return	: 名前があれば true
//--------------------------------------------------------------------------------------------------
bool readStatement(const std::string *line, ASCURSOR *cur, std::string *label, std::string *name)
{
	cur->text = line;
	cur->pos = 0;
	label->clear();
	name->clear();
	if (line->empty() || ((*line)[0] == '#')) {
		return (false);
	}

	bool global;
	readLabel(cur, label, &global);
	acceptChar(cur, '.');
	if (!readName(cur, name)) {
		return (false);
	}
	*name = toLower(*name);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// readArgument
// Desc		: マクロの実引数を1つ、書いてあるとおりに読む。引用符の中の , と ; は、区切りにしない
// Param	: 位置
//			: , で区切るなら true
//			: 格納先（前と後ろの空白は取る）
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool readArgument(ASCURSOR *cur, bool comma, std::string *out, std::string *err)
{
	const std::string *s = cur->text;
	skipSpace(cur);
	size_t top = cur->pos;
	char quote = 0;
	for (; cur->pos < s->size(); cur->pos++) {
		char c = (*s)[cur->pos];
		if (quote != 0) {
			if ((c == '\\') && !cur->noEscape && ((cur->pos + 1) < s->size())) {
				cur->pos++;
			}
			else if (c == quote) {
				quote = 0;
			}
		}
		else if ((c == '"') || (c == '\'')) {
			quote = c;
		}
		else if ((c == ';') || ((c == ',') && comma)) {
			break;
		}
	}
	if (quote != 0) {
		*err = "string unterminated";
		return (false);
	}
	size_t end = cur->pos;
	while ((end > top) && (((*s)[end - 1] == ' ') || ((*s)[end - 1] == '\t'))) {
		end--;
	}
	*out = s->substr(top, end - top);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// SourceReader
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
SourceReader::SourceReader()
{
	mLocalNo = 0;
	mMacroDepth = 0;
	mFileDepth = 0;
	mNoEscape = false;
}
//--------------------------------------------------------------------------------------------------
// ~SourceReader
// Desc		: デストラクタ
//--------------------------------------------------------------------------------------------------
SourceReader::~SourceReader()
{
}
//--------------------------------------------------------------------------------------------------
// begin
// Desc		: 最初のファイルを入れて、始める
// Param	: ソース
//			: 文字列の \ を、普通の文字にするなら true（-e）
// Return	: なし
//--------------------------------------------------------------------------------------------------
void SourceReader::begin(const std::string *text, bool noEscape)
{
	std::string none;
	mFrames.clear();
	mFileNames.clear();
	mLocalNo = 0;
	mMacroDepth = 0;
	mFileDepth = 0;
	mNoEscape = noEscape;
	pushFile(&none, text);
}
//--------------------------------------------------------------------------------------------------
// PushFrame
// Desc		: FRAME を積む
// Param	: 種類
//			: 行
//			: 条件アセンブルの深さ
// Return	: なし
//--------------------------------------------------------------------------------------------------
void SourceReader::PushFrame(FrameKind kind, const ASTEXT *lines, size_t conditions)
{
	FRAME f;
	f.kind = kind;
	f.lines = *lines;
	f.pos = 0;
	f.file = 0;
	f.repeat = 0;
	f.conditions = conditions;
	mFrames.push_back(f);
	if (kind == FRAME_FILE) {
		mFileDepth++;
	}
	else {
		mMacroDepth++;
	}
}
//--------------------------------------------------------------------------------------------------
// pushFile
// Desc		: ファイルを読み始める
// Param	: 名前（エラーの表示用）
//			: 中身
// Return	: 成功なら true。深すぎるなら false
//--------------------------------------------------------------------------------------------------
bool SourceReader::pushFile(const std::string *name, const std::string *text)
{
	if (mFileDepth > AS_INCLUDE_NEST_MAX) {
		return (false);
	}
	ASTEXT lines = SplitLines(text);
	PushFrame(FRAME_FILE, &lines, 0);

	int no = FindName(&mFileNames, name);
	if (no < 0) {
		no = (int)mFileNames.size();
		mFileNames.push_back(*name);
	}
	mFrames.back().file = (u32)no;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// pushMacro
// Desc		: マクロを広げ始める
// Param	: マクロ
//			: 実引数（足りない分は、空になる）
//			: 条件アセンブルの深さ
// Return	: 成功なら true。深すぎるなら false
//--------------------------------------------------------------------------------------------------
bool SourceReader::pushMacro(const ASMACRO *macro, const std::vector<std::string> *args, size_t conditions)
{
	if (mMacroDepth >= AS_MACRO_NEST_MAX) {
		return (false);
	}
	PushFrame(FRAME_MACRO, &macro->body, conditions);
	mFrames.back().names = macro->params;
	mFrames.back().values = *args;
	mFrames.back().values.resize(macro->params.size());
	return (true);
}
//--------------------------------------------------------------------------------------------------
// pushRepeat
// Desc		: 繰り返しを始める
// Param	: 行
//			: 回数（1以上）
//			: 条件アセンブルの深さ
// Return	: 成功なら true。深すぎるなら false
//--------------------------------------------------------------------------------------------------
bool SourceReader::pushRepeat(const ASTEXT *body, u32 count, size_t conditions)
{
	if (mMacroDepth >= AS_MACRO_NEST_MAX) {
		return (false);
	}
	PushFrame(FRAME_REPEAT, body, conditions);
	mFrames.back().repeat = count - 1;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// next
// Desc		: 次の行を取り出す
// Param	: 格納先
// Return	: 行があれば true
//--------------------------------------------------------------------------------------------------
bool SourceReader::next(ASLINE *line)
{
	while (!mFrames.empty()) {
		FRAME *f = &mFrames.back();
		if (f->pos < f->lines->size()) {
			break;
		}
		if ((f->repeat > 0) && !f->lines->empty()) {
			f->repeat--;
			f->pos = 0;
			f->names.clear();
			f->values.clear();
			f->hidden.clear();
			break;
		}
		if (f->kind == FRAME_FILE) {
			mFileDepth--;
		}
		else {
			mMacroDepth--;
		}
		mFrames.pop_back();
	}
	if (mFrames.empty()) {
		return (false);
	}
	FRAME *f = &mFrames.back();
	line->kind = ASLINE_NORMAL;
	line->failed = false;
	line->expanded = (mMacroDepth > 0);
	MakeLine(f, &(*f->lines)[f->pos], &line->text);
	f->pos++;

	// 行の番号は、一番内側のファイルのもの 
	size_t i = mFrames.size() - 1;
	while (mFrames[i].kind != FRAME_FILE) {
		i--;
	}
	line->file = mFrames[i].file;
	line->line = (u32)mFrames[i].pos;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// MakeLine
// Desc		: 1行の、仮パラメータとローカルシンボルを置き換える
// Param	: 読んでいる途中のもの
//			: 元の行
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void SourceReader::MakeLine(FRAME *f, const std::string *src, std::string *out)
{
	if (f->names.empty()) {
		*out = *src;
		return;
	}

	// 中でマクロを定義しているときは、その仮パラメータとローカルシンボルを、置き換えない 
	ASCURSOR cur;
	std::string label;
	std::string name;
	bool closing = false;
	cur.noEscape = mNoEscape;
	if (readStatement(src, &cur, &label, &name)) {
		if ((name == "macro") || (name == "rept")) {
			f->hidden.push_back(std::vector<std::string>());
			if (name == "macro") {
				ReadNames(&cur, &f->hidden.back());
			}
		}
		else if ((name == "local") && !f->hidden.empty()) {
			ReadNames(&cur, &f->hidden.back());
		}
		closing = (name == "endm") && !f->hidden.empty();
	}

	const std::string *s = src;
	char quote = 0;
	size_t i = 0;
	out->clear();
	while (i < s->size()) {
		char c = (*s)[i];
		bool amp = (c == '&');
		if (amp || ((quote == 0) && isNameTop(c))) {
			size_t top = i + (amp ? 1 : 0);
			size_t end = top;
			if ((top < s->size()) && isNameTop((*s)[top])) {
				while ((end < s->size()) && isNameChar((*s)[end])) {
					end++;
				}
			}
			std::string word = s->substr(top, end - top);
			int no = -1;
			if (!word.empty() && (!amp || ((end < s->size()) && ((*s)[end] == '&')))) {
				no = FindName(&f->names, &word);
				for (size_t k = 0; k < f->hidden.size(); k++) {
					no = (FindName(&f->hidden[k], &word) >= 0) ? -1 : no;
				}
			}
			if (no >= 0) {
				*out += f->values[no];
				i = end + (amp ? 1 : 0);
			}
			else {
				*out += amp ? std::string("&") : word;
				i = amp ? (i + 1) : end;
			}
			continue;
		}
		if ((quote == 0) && (c >= '0') && (c <= '9')) {
			// 数値。0x10 の x10 を、名前と間違えないように、まとめて写す 
			while ((i < s->size()) && isNameChar((*s)[i])) {
				out->push_back((*s)[i]);
				i++;
			}
			continue;
		}
		if ((quote == 0) && ((c == ';') || ((i == 0) && (c == '#')))) {
			*out += s->substr(i);
			break;
		}
		if ((quote != 0) && (c == '\\') && !mNoEscape && ((i + 1) < s->size())) {
			out->push_back(c);
			i++;
			c = (*s)[i];
		}
		else if (c == quote) {
			quote = 0;
		}
		else if ((quote == 0) && ((c == '"') || (c == '\''))) {
			quote = c;
		}
		out->push_back(c);
		i++;
	}
	if (closing) {
		f->hidden.pop_back();
	}
}
//--------------------------------------------------------------------------------------------------
// addLocal
// Desc		: 一番内側のマクロか繰り返しに、ローカルシンボルを足す
// Param	: 名前
// Return	: 成功なら true。マクロか繰り返しの中でなければ false
//--------------------------------------------------------------------------------------------------
bool SourceReader::addLocal(const std::string *name)
{
	if (mFrames.empty() || (mFrames.back().kind == FRAME_FILE)) {
		return (false);
	}
	char buf[16];
	snprintf(buf, sizeof(buf), "@M%04X", (unsigned)mLocalNo);
	mLocalNo++;

	// 仮パラメータと同じ名前なら、ローカルシンボルのほうを使う 
	FRAME *f = &mFrames.back();
	int no = FindName(&f->names, name);
	if (no >= 0) {
		f->values[no] = buf;
		return (true);
	}
	f->names.push_back(*name);
	f->values.push_back(buf);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// leave
// Desc		: 一番内側のマクロか、繰り返しの今の回を、終わりにする。その中でインクルードしたファイルも、終わりにする
// Param	: それを始めたときの、条件アセンブルの深さの格納先
// Return	: 成功なら true。マクロか繰り返しの中でなければ false
//--------------------------------------------------------------------------------------------------
bool SourceReader::leave(size_t *conditions)
{
	if (mMacroDepth == 0) {
		return (false);
	}
	while (mFrames.back().kind == FRAME_FILE) {
		mFileDepth--;
		mFrames.pop_back();
	}
	*conditions = mFrames.back().conditions;
	mFrames.back().pos = mFrames.back().lines->size();
	return (true);
}

}	// as
}	// c62dev
