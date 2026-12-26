//--------------------------------------------------------------------------------------------------
// File		: cmdline.cpp
// Desc		: huzlk のコマンドラインの解釈
//--------------------------------------------------------------------------------------------------
#include "cmdline.h"

namespace c62dev {
namespace lk {

#define	CMD_RESPONSE_DEPTH_MAX	(8)		// インダイレクトファイルの入れ子の上限
#define	CMD_TOKEN_MAX			(100000)	// 展開後の引数の上限

//--------------------------------------------------------------------------------------------------
// SetError
// Desc		: エラーメッセージを入れる。false を返す
//--------------------------------------------------------------------------------------------------
static bool SetError(std::string *err, const std::string &msg)
{
	if (err != nullptr) {
		*err = msg;
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// parseHex
// Desc		: 16進数の文字列を読む
// Param	: 文字列（先頭の $、0x は読み飛ばす）
//			: 値の格納先
// Return	: 成功なら true（空、16進数でない文字、32ビットを超えるものは失敗）
//--------------------------------------------------------------------------------------------------
bool parseHex(const std::string &text, u32 *value)
{
	size_t i = 0;
	if ((text.size() > i) && (text[i] == '$')) {
		i++;
	}
	else if ((text.size() > i + 1) && (text[i] == '0') && ((text[i + 1] == 'x') || (text[i + 1] == 'X'))) {
		i += 2;
	}
	if (i >= text.size()) {
		return (false);
	}
	u64 v = 0;
	for (; i < text.size(); i++) {
		char c = text[i];
		u32 d;
		if ((c >= '0') && (c <= '9')) {
			d = (u32)(c - '0');
		}
		else if ((c >= 'a') && (c <= 'f')) {
			d = (u32)(c - 'a') + 10;
		}
		else if ((c >= 'A') && (c <= 'F')) {
			d = (u32)(c - 'A') + 10;
		}
		else {
			return (false);
		}
		v = v * 16 + d;
		if (v > 0xFFFFFFFFull) {
			return (false);
		}
	}
	*value = (u32)v;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Split
// Desc		: 区切り文字で分ける（空の要素も残す）
//--------------------------------------------------------------------------------------------------
static std::vector<std::string> Split(const std::string &text, char sep)
{
	std::vector<std::string> out;
	size_t start = 0;
	for (;;) {
		size_t p = text.find(sep, start);
		if (p == std::string::npos) {
			out.push_back(text.substr(start));
			return (out);
		}
		out.push_back(text.substr(start, p - start));
		start = p + 1;
	}
}
//--------------------------------------------------------------------------------------------------
// Expand
// Desc		: @ファイル名 を展開して、引数の並びにする
// Param	: 引数
//			: 読み込み関数
//			: 読み込み関数に渡す値
//			: 入れ子の深さ
//			: 結果の格納先
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Expand(const std::vector<std::string> *args, LKReadTextFunc readText, void *user, int depth,
	std::vector<std::string> *out, std::string *err)
{
	for (size_t i = 0; i < args->size(); i++) {
		const std::string *a = &(*args)[i];
		if (a->empty() || ((*a)[0] != '@')) {
			out->push_back(*a);
			if (out->size() > CMD_TOKEN_MAX) {
				return (SetError(err, "too many arguments"));
			}
			continue;
		}
		if (depth >= CMD_RESPONSE_DEPTH_MAX) {
			return (SetError(err, "indirect file nested too deep: " + *a));
		}
		std::string path = a->substr(1);
		std::string text;
		if (path.empty() || (readText == nullptr) || !readText(&path, &text, user)) {
			return (SetError(err, "indirect file not found: " + path));
		}
		std::vector<std::string> tokens;
		std::string cur;
		for (size_t k = 0; k <= text.size(); k++) {
			char c = (k < text.size()) ? text[k] : ' ';
			if ((c == ' ') || (c == '\t') || (c == '\r') || (c == '\n')) {
				if (!cur.empty()) {
					tokens.push_back(cur);
					cur.clear();
				}
			}
			else {
				cur.push_back(c);
			}
		}
		if (!Expand(&tokens, readText, user, depth + 1, out, err)) {
			return (false);
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ParsePlace
// Desc		: -p、/ の指定を読む
// Param	: 文字列
//			: 書式（false なら書式1「seg,addr[,size]」、true なら書式2「seg:addr[,rom[,size]]」）
//			: 結果の格納先
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ParsePlace(const std::string &text, bool format2, LKPLACE *out, std::string *err)
{
	size_t sep = text.find(format2 ? ':' : ',');
	if ((sep == std::string::npos) || (sep == 0)) {
		return (SetError(err, "illegal segment specification: " + text));
	}
	out->segments = Split(text.substr(0, sep), '+');
	for (size_t i = 0; i < out->segments.size(); i++) {
		if (out->segments[i].empty()) {
			return (SetError(err, "empty segment name: " + text));
		}
	}
	std::vector<std::string> rest = Split(text.substr(sep + 1), ',');
	out->maxSize = 0;
	if (!parseHex(rest[0], &out->address)) {
		return (SetError(err, "illegal address: " + text));
	}
	size_t sizeIndex = format2 ? 2 : 1;
	if (format2 && (rest.size() >= 2) && !rest[1].empty()) {
		// 先頭アドレスと同じなら、書かないのと同じ 
		u32 rom;
		if (!parseHex(rest[1], &rom) || (rom != out->address)) {
			return (SetError(err, "ROM address not supported: " + text));
		}
	}
	if (rest.size() > sizeIndex + 1) {
		return (SetError(err, "too many fields in segment specification: " + text));
	}
	if (rest.size() > sizeIndex) {
		if (!parseHex(rest[sizeIndex], &out->maxSize)) {
			return (SetError(err, "illegal size: " + text));
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// IsPlace
// Desc		: 「/セグメント名:アドレス」の形か。/ で始まるファイル名（/fxga/lib/vlib.a）と見分けるため、: があって、
//			: 先頭のほかに / と \ がないものだけにする
// Param	: 引数
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool IsPlace(const std::string *text)
{
	return (((*text)[0] == '/') && (text->find(':') != std::string::npos) && (text->find_first_of("/\\", 1) == std::string::npos));
}
//--------------------------------------------------------------------------------------------------
// parseCommandLine
// Desc		: コマンドラインを解釈する
// Param	: 引数（プログラム名を除く）
//			: インダイレクトファイルの読み込み関数
//			: 読み込み関数に渡す値
//			: 結果の格納先
//			: エラーメッセージの格納先（nullptr でもよい）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool parseCommandLine(const std::vector<std::string> *args, LKReadTextFunc readText, void *user,
	LKCOMMAND *cmd, std::string *err)
{
	cmd->outputPath.clear();
	cmd->format = LKFORMAT_EX;
	cmd->formatPath.clear();
	cmd->map = false;
	cmd->mapPath.clear();
	cmd->sym = false;
	cmd->symPath.clear();
	cmd->inputs.clear();
	initConfig(&cmd->config);
	cmd->verbose = false;

	std::vector<std::string> tokens;
	if (!Expand(args, readText, user, 0, &tokens, err)) {
		return (false);
	}
	std::string prefix;
	std::vector<std::string> files;
	for (size_t i = 0; i < tokens.size(); i++) {
		const std::string *t = &tokens[i];
		bool isSwitch = (t->size() >= 2) && ((*t)[0] == '-');
		bool isSlash = ((*t) == "/") || IsPlace(t);
		if (!isSwitch && !isSlash) {
			files.push_back(*t);
			continue;
		}
		if (isSlash || (*t)[1] == 'p') {
			// 書式1: -p seg,addr または -pseg,addr。書式2: / seg:addr または /seg:addr 
			std::string v;
			if (isSlash) {
				if (t->size() > 1) {
					v = t->substr(1);
				}
				else if (i + 1 < tokens.size()) {
					v = tokens[++i];
				}
				else {
					return (SetError(err, "/ requires an argument"));
				}
			}
			else if (t->size() > 2) {
				v = t->substr(2);
			}
			else {
				if (i + 1 >= tokens.size()) {
					return (SetError(err, "-p requires an argument"));
				}
				v = tokens[++i];
			}
			LKPLACE pl;
			if (!ParsePlace(v, isSlash, &pl, err)) {
				return (false);
			}
			cmd->config.places.push_back(pl);
			continue;
		}
		char sw = (*t)[1];
		switch (sw) {
		case 'o':
		case 'l':
		case 'S': {
			std::string v;
			if (t->size() > 2) {
				v = t->substr(2);
			}
			else {
				if (i + 1 >= tokens.size()) {
					return (SetError(err, "-" + std::string(1, sw) + " requires an argument"));
				}
				v = tokens[++i];
			}
			if (sw == 'o') {
				cmd->outputPath = v;
			}
			else if (sw == 'l') {
				prefix = v;
			}
			else {
				if (v.empty() || (v.find_first_not_of("0123456789") != std::string::npos)) {
					return (SetError(err, "illegal number for -S: " + v));
				}
			}
			break;
		}
		case 'n':
		case 'v':
		case 'I':
			if (t->size() != 2) {
				return (SetError(err, "illegal switch: " + *t));
			}
			if (sw == 'v') {
				cmd->verbose = true;
			}
			else if (sw == 'I') {
				cmd->config.noOverlapCheck = true;
			}
			break;
		case 'B':
		case 'b':
		case 'M':
		case 'H':
			// 出力形式（ファイル名は、スイッチにくっつける。なければ -o の名前）。最後の指定だけが有効 
			cmd->format = (sw == 'B') ? LKFORMAT_BIN : ((sw == 'b') ? LKFORMAT_BX : ((sw == 'M') ? LKFORMAT_MOT : LKFORMAT_HEX));
			cmd->formatPath = t->substr(2);
			break;
		case 'm':
			cmd->map = true;
			cmd->mapPath = t->substr(2);
			break;
		case 'y':
			cmd->sym = true;
			cmd->symPath = t->substr(2);
			break;
		default:
			return (SetError(err, "unsupported switch: " + *t));
		}
	}
	if (files.empty()) {
		return (SetError(err, "no input file"));
	}
	for (size_t i = 0; i < files.size(); i++) {
		if (prefix.empty()) {
			cmd->inputs.push_back(files[i]);
		}
		else {
			char last = prefix[prefix.size() - 1];
			bool hasSep = ((last == '/') || (last == '\\'));
			cmd->inputs.push_back(prefix + (hasSep ? "" : "/") + files[i]);
		}
	}
	return (true);
}

}	// lk
}	// c62dev
