//--------------------------------------------------------------------------------------------------
// File		: lbrun.cpp
// Desc		: huzlib の実行
//--------------------------------------------------------------------------------------------------
#include "lbrun.h"
#include <ctype.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <set>
#include "lib/hufile/hulib.h"
#include "version.h"

using namespace c62dev::hufile;

namespace c62dev {
namespace lb {

#define	LB_INFO_MODE		(0x01B60000u)	// 部品の表の +0x3C（DOS の実物が書く値）
#define	LB_TEMP_EXT			".tmp"			// 書いている途中のライブラリの名前に付ける

// コマンドラインの解釈の結果
struct LBCOMMAND {
	char						mode;		// 'r' 'u' 'm' 'd' 'x' 'e' 't' 'p'
	bool						verbose;	// -v
	bool						version;	// -V
	std::vector<std::string>	files;		// 1つ目がライブラリ
};

//--------------------------------------------------------------------------------------------------
// ReadAll
// Desc		: ファイルを全部読む
// Param	: パス
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadAll(const std::string *path, std::vector<u8> *out)
{
	FILE *fp = fopen(path->c_str(), "rb");
	if (fp == nullptr) {
		return (false);
	}
	u8 buf[4096];
	size_t n;
	out->clear();
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
		out->insert(out->end(), buf, buf + n);
	}
	bool ok = (ferror(fp) == 0);
	fclose(fp);
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// WriteAll
// Desc		: ファイルに全部書く
// Param	: パス
//			: 内容
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool WriteAll(const std::string *path, const std::vector<u8> *data)
{
	FILE *fp = fopen(path->c_str(), "wb");
	if (fp == nullptr) {
		return (false);
	}
	bool ok = (fwrite(data->data(), 1, data->size(), fp) == data->size());
	return ((fclose(fp) == 0) && ok);
}
//--------------------------------------------------------------------------------------------------
// FileTime
// Desc		: ファイルの日時（1970年からの秒数）
// Param	: パス
// Return	: 日時。分からなければ、今の日時
//--------------------------------------------------------------------------------------------------
static u32 FileTime(const std::string *path)
{
	struct stat st;
	if (stat(path->c_str(), &st) != 0) {
		return ((u32)time(nullptr));
	}
	return ((u32)st.st_mtime);
}
//--------------------------------------------------------------------------------------------------
// BaseName
// Desc		: フォルダーを除いた名前
// Param	: パス
// Return	: 名前
//--------------------------------------------------------------------------------------------------
static std::string BaseName(const std::string *path)
{
	size_t p = path->find_last_of("/\\:");
	return ((p == std::string::npos) ? *path : path->substr(p + 1));
}
//--------------------------------------------------------------------------------------------------
// AddExtension
// Desc		: 拡張子がなければ補う（大文字でもよい）
// Param	: ファイル名
//			: 拡張子の文字（'a' か 'o'）
// Return	: 補った名前
//--------------------------------------------------------------------------------------------------
static std::string AddExtension(const std::string &name, char ext)
{
	size_t n = name.size();
	if ((n >= 2) && (name[n - 2] == '.') && (tolower((u8)name[n - 1]) == ext)) {
		return (name);
	}
	return (name + "." + ext);
}
//--------------------------------------------------------------------------------------------------
// GetTime
// Desc		: 部品の日時を読む（部品の表の +0x34。実物の -u は、ここと比べる）
// Param	: 部品
// Return	: 日時
//--------------------------------------------------------------------------------------------------
static u32 GetTime(const HULIBMEMBER *member)
{
	const u8 *p = member->info + 4;
	return (((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3]);
}
//--------------------------------------------------------------------------------------------------
// SetInfo
// Desc		: 部品の表の +0x30 からの16バイトを作る
// Param	: 部品
//			: ファイルの日時
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void SetInfo(HULIBMEMBER *member, u32 stamp)
{
	const u32 value[4] = { stamp, stamp, 0, LB_INFO_MODE };
	for (int i = 0; i < 16; i++) {
		member->info[i] = (u8)(value[i / 4] >> (24 - (i % 4) * 8));
	}
}
//--------------------------------------------------------------------------------------------------
// LoadLibrary
// Desc		: ライブラリを読む。失敗したら、エラーを出す
// Param	: パス
//			: 格納先
//			: エラーの出力
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool LoadLibrary(const std::string *path, HULIB *lib, FILE *errOut)
{
	std::vector<u8> bin;
	std::string err;
	if (!ReadAll(path, &bin)) {
		fprintf(errOut, "huzlib: cannot open %s\n", path->c_str());
		return (false);
	}
	if ((bin.size() < 8) || (memcmp(bin.data(), "HuLIB001", 8) != 0)) {
		fprintf(errOut, "huzlib: %s is not library file.\n", path->c_str());
		return (false);
	}
	if (!loadLib(bin.data(), bin.size(), lib, &err)) {
		fprintf(errOut, "huzlib: %s: %s\n", path->c_str(), err.c_str());
		return (false);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// SaveLibrary
// Desc		: ライブラリを書く。途中で失敗しても元のものが残るように、別の名前で書いてから、置き換える
// Param	: パス
//			: ライブラリ
//			: エラーの出力
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool SaveLibrary(const std::string *path, HULIB *lib, FILE *errOut)
{
	std::vector<u8> bin;
	std::string err;
	lib->stamp = (u32)time(nullptr);
	if (!saveLib(lib, &bin, &err)) {
		fprintf(errOut, "huzlib: %s: %s\n", path->c_str(), err.c_str());
		return (false);
	}
	std::string temp = *path + LB_TEMP_EXT;
	if (!WriteAll(&temp, &bin)) {
		remove(temp.c_str());
		fprintf(errOut, "huzlib: cannot open %s\n", path->c_str());
		return (false);
	}
	remove(path->c_str());			// Windows の rename は、同じ名前があると失敗する 
	if (rename(temp.c_str(), path->c_str()) != 0) {
		fprintf(errOut, "huzlib: cannot open %s (saved as %s)\n", path->c_str(), temp.c_str());
		return (false);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Update
// Desc		: 登録、更新（-r、-u、-m）
// Param	: コマンドライン
//			: 通常の出力
//			: エラーの出力
// Return	: 成功なら 0、失敗なら 1
//--------------------------------------------------------------------------------------------------
static int Update(const LBCOMMAND *cmd, FILE *out, FILE *errOut)
{
	const std::string *path = &cmd->files[0];
	HULIB old;
	initLib(&old);
	FILE *fp = fopen(path->c_str(), "rb");
	if (fp != nullptr) {
		fclose(fp);
		if (!LoadLibrary(path, &old, errOut)) {
			return (1);
		}
	}

	// 書いたものを全部読む 
	HULIB lib;
	initLib(&lib);
	std::vector<std::string> used;			// 登録したファイル 
	std::set<std::string> names;
	for (size_t i = 1; i < cmd->files.size(); i++) {
		const std::string *file = &cmd->files[i];
		HULIBMEMBER m;
		HUFILE obj;
		std::string err;
		m.name = BaseName(file);
		if (!ReadAll(file, &m.data)) {
			fprintf(errOut, "huzlib: cannot open %s\n", file->c_str());
			return (1);
		}
		if (m.name.size() > HULIB_NAME_MAX) {
			fprintf(errOut, "huzlib: %s: name is too long.\n", m.name.c_str());
			return (1);
		}
		if (!load(m.data.data(), m.data.size(), &obj, &err) || (obj.kind != HUKIND_OBJ)) {
			fprintf(errOut, "huzlib: %s is not object file.\n", file->c_str());
			return (1);
		}
		u32 stamp = FileTime(file);
		SetInfo(&m, stamp);
		if (cmd->mode == 'u') {
			const HULIBMEMBER *now = findMember(&old, m.name.c_str());
			if ((now != nullptr) && (stamp <= GetTime(now))) {
				if (cmd->verbose) {
					fprintf(out, "%s is same or older.\n", file->c_str());
				}
				continue;
			}
		}
		if (!names.insert(m.name).second) {
			for (size_t k = 0; k < lib.members.size(); k++) {
				if (lib.members[k].name == m.name) {
					lib.members[k] = m;
				}
			}
		}
		else {
			lib.members.push_back(m);
		}
		used.push_back(*file);
	}
	if (used.empty()) {
		return (0);
	}

	// 前からあったものを、後ろにつなぐ 
	for (size_t i = 0; i < old.members.size(); i++) {
		if (names.count(old.members[i].name) == 0) {
			lib.members.push_back(old.members[i]);
		}
	}
	if (!SaveLibrary(path, &lib, errOut)) {
		return (1);
	}
	for (size_t i = 0; cmd->verbose && (i < used.size()); i++) {
		fprintf(out, "update %s\n", used[i].c_str());
	}
	if (cmd->mode != 'm') {
		return (0);
	}

	// 移動なら、元のファイルを消す 
	int result = 0;
	std::set<std::string> removed;
	for (size_t i = 0; i < used.size(); i++) {
		if (!removed.insert(used[i]).second) {
			continue;
		}
		if (remove(used[i].c_str()) != 0) {
			fprintf(errOut, "huzlib: cannot delete %s\n", used[i].c_str());
			result = 1;
		}
		else if (cmd->verbose) {
			fprintf(out, "delete %s\n", used[i].c_str());
		}
	}
	return (result);
}
//--------------------------------------------------------------------------------------------------
// Delete
// Desc		: 削除（-d）
// Param	: コマンドライン
//			: 通常の出力
//			: エラーの出力
// Return	: 成功なら 0、失敗なら 1
//--------------------------------------------------------------------------------------------------
static int Delete(const LBCOMMAND *cmd, FILE *out, FILE *errOut)
{
	const std::string *path = &cmd->files[0];
	HULIB lib;
	if (!LoadLibrary(path, &lib, errOut)) {
		return (1);
	}
	std::set<std::string> names;
	for (size_t i = 1; i < cmd->files.size(); i++) {
		std::string name = BaseName(&cmd->files[i]);
		if (findMember(&lib, name.c_str()) == nullptr) {
			fprintf(errOut, "huzlib: cannot open %s\n", cmd->files[i].c_str());
			return (1);
		}
		names.insert(name);
	}
	HULIB rest;
	initLib(&rest);
	for (size_t i = 0; i < lib.members.size(); i++) {
		if (names.count(lib.members[i].name) == 0) {
			rest.members.push_back(lib.members[i]);
		}
	}
	if (rest.members.empty()) {
		if (lib.members.size() == 1) {
			fprintf(errOut, "huzlib: %s has only 1 object file.\n", path->c_str());
		}
		else {
			fprintf(errOut, "huzlib: %s: cannot delete all contents.\n", path->c_str());
		}
		return (1);
	}
	if (!SaveLibrary(path, &rest, errOut)) {
		return (1);
	}
	for (size_t i = 1; cmd->verbose && (i < cmd->files.size()); i++) {
		fprintf(out, "delete %s\n", cmd->files[i].c_str());
	}
	return (0);
}
//--------------------------------------------------------------------------------------------------
// Extract
// Desc		: 取り出す（-x、-e）。今のフォルダーに書く
// Param	: コマンドライン
//			: 通常の出力
//			: エラーの出力
// Return	: 成功なら 0、失敗なら 1
//--------------------------------------------------------------------------------------------------
static int Extract(const LBCOMMAND *cmd, FILE *out, FILE *errOut)
{
	HULIB lib;
	if (!LoadLibrary(&cmd->files[0], &lib, errOut)) {
		return (1);
	}
	std::set<std::string> names(cmd->files.begin() + 1, cmd->files.end());
	int result = 0;
	for (size_t i = 0; i < lib.members.size(); i++) {
		const HULIBMEMBER *m = &lib.members[i];
		if ((cmd->mode == 'x') && (names.count(m->name) == 0)) {
			continue;
		}
		// 名前にフォルダーが入っていたら、別の場所に書いてしまうので、取り出さない 
		if ((BaseName(&m->name) != m->name) || !WriteAll(&m->name, &m->data)) {
			fprintf(errOut, "huzlib: cannot open %s\n", m->name.c_str());
			result = 1;
			continue;
		}
		if (cmd->verbose) {
			fprintf(out, "extract %s\n", m->name.c_str());
		}
	}
	for (size_t i = 1; (cmd->mode == 'x') && (i < cmd->files.size()); i++) {
		if (findMember(&lib, cmd->files[i].c_str()) == nullptr) {
			fprintf(errOut, "huzlib: cannot open %s\n", cmd->files[i].c_str());
			result = 1;
		}
	}
	return (result);
}
//--------------------------------------------------------------------------------------------------
// List
// Desc		: 一覧を出す（-t、-p）。ライブラリが2つ以上なら、名前も出す
// Param	: コマンドライン
//			: 通常の出力
//			: エラーの出力
// Return	: 成功なら 0、失敗なら 1
//--------------------------------------------------------------------------------------------------
static int List(const LBCOMMAND *cmd, FILE *out, FILE *errOut)
{
	int result = 0;
	for (size_t f = 0; f < cmd->files.size(); f++) {
		HULIB lib;
		if (!LoadLibrary(&cmd->files[f], &lib, errOut)) {
			result = 1;
			continue;
		}
		if (cmd->files.size() > 1) {
			fprintf(out, "==> %s <==\n", cmd->files[f].c_str());
		}
		for (size_t i = 0; i < lib.members.size(); i++) {
			const HULIBMEMBER *m = &lib.members[i];
			if (cmd->mode == 't') {
				fprintf(out, "%s\n", m->name.c_str());
				continue;
			}
			HUFILE obj;
			std::string err;
			load(m->data.data(), m->data.size(), &obj, &err);		// 読めることは、loadLib が確かめている 
			for (size_t k = 0; k < obj.publics.size(); k++) {
				fprintf(out, "%s\n", obj.publics[k].name.c_str());
			}
		}
	}
	return (result);
}
//--------------------------------------------------------------------------------------------------
// ExpandFile
// Desc		: @ファイル名 を読んで、引数の並びにする
// Param	: ファイル名（@ を除く）
//			: 引数の並び（後ろに足す）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ExpandFile(const std::string *path, std::vector<std::string> *out)
{
	std::vector<u8> text;
	if (!ReadAll(path, &text)) {
		return (false);
	}
	std::string cur;
	for (size_t i = 0; i <= text.size(); i++) {
		char c = (i < text.size()) ? (char)text[i] : '\n';
		if ((c != ' ') && (c != '\t') && (c != '\r') && (c != '\n') && (c != 0x1A)) {
			cur.push_back(c);
		}
		else if (!cur.empty()) {
			out->push_back(cur);
			cur.clear();
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Parse
// Desc		: コマンドラインを解釈する
// Param	: 引数
//			: 結果の格納先
//			: エラーの出力
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Parse(const std::vector<std::string> *args, LBCOMMAND *cmd, FILE *errOut)
{
	std::vector<std::string> list;
	for (size_t i = 0; i < args->size(); i++) {
		const std::string *a = &(*args)[i];
		if ((a->size() < 2) || ((*a)[0] != '@')) {
			list.push_back(*a);
			continue;
		}
		std::string path = a->substr(1);
		if (!ExpandFile(&path, &list)) {
			fprintf(errOut, "huzlib: cannot open %s\n", path.c_str());
			return (false);
		}
	}
	cmd->mode = 'r';
	cmd->verbose = false;
	cmd->version = false;
	cmd->files.clear();
	for (size_t i = 0; i < list.size(); i++) {
		const std::string *a = &list[i];
		if ((*a)[0] != '-') {
			cmd->files.push_back(*a);
			continue;
		}
		for (size_t k = 1; k < a->size(); k++) {
			char c = (*a)[k];
			if (c == 'v') {
				cmd->verbose = true;
			}
			else if (c == 'V') {
				cmd->version = true;
			}
			else if (strchr("rumdxetp", c) != nullptr) {
				cmd->mode = c;
			}
			else {
				fprintf(errOut, "huzlib: illegal switch -%c\n", c);
				return (false);
			}
		}
	}
	// 登録するものがなければ、一覧 
	if ((cmd->files.size() == 1) && (strchr("rum", cmd->mode) != nullptr)) {
		cmd->mode = 't';
	}
	bool libs = (cmd->mode == 't') || (cmd->mode == 'p');
	for (size_t i = 0; i < cmd->files.size(); i++) {
		cmd->files[i] = AddExtension(cmd->files[i], ((i == 0) || libs) ? 'a' : 'o');
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// printBanner
// Desc		: タイトル（バージョンと著作権）を出力する
// Param	: 出力先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void printBanner(FILE *out)
{
	fprintf(out, "HUZLIB Version %d.%d %s\n", HUZLIB_VERSION_MAJOR, HUZLIB_VERSION_MINOR, HUZLIB_COPYRIGHT);
}
//--------------------------------------------------------------------------------------------------
// printUsage
// Desc		: 使い方を出力する（並びと書式は、fxlib の使い方表示に合わせる）
// Param	: 出力先
//			: プログラム名
// Return	: なし
//--------------------------------------------------------------------------------------------------
void printUsage(FILE *out, const char *prog)
{
	fprintf(out, "Usage: %s [options] lib_file [file...]\n", prog);
	fprintf(out, "\t@xxx\tindirect file\n");
	fprintf(out, "\t-d\tdelete\n");
	fprintf(out, "\t-e\textract all\n");
	fprintf(out, "\t-x\textract\n");
	fprintf(out, "\t-m\tmove to archive\n");
	fprintf(out, "\t-r\tupdate (default)\n");
	fprintf(out, "\t-u\tupdate only newer\n");
	fprintf(out, "\t-t\tshow object file list\n");
	fprintf(out, "\t-p\tshow public symbol list\n");
	fprintf(out, "\t-V\tshow version\n");
	fprintf(out, "\t-v\tverbose mode\n");
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: 実行する
// Param	: 引数
//			: 通常の出力
//			: エラーの出力
// Return	: 成功なら 0、失敗なら 1
//--------------------------------------------------------------------------------------------------
int run(const std::vector<std::string> *args, FILE *out, FILE *errOut)
{
	LBCOMMAND cmd;
	if (!Parse(args, &cmd, errOut)) {
		return (1);
	}
	if (cmd.files.empty()) {
		printBanner(errOut);
		printUsage(errOut, "huzlib");
		return (1);
	}
	if (cmd.version) {
		printBanner(out);
	}
	switch (cmd.mode) {
	case 't':
	case 'p':
		return (List(&cmd, out, errOut));
	case 'e':
		return (Extract(&cmd, out, errOut));
	case 'd':
	case 'x':
		if (cmd.files.size() < 2) {
			fprintf(errOut, "huzlib: too few arguments.\n");
			return (1);
		}
		return ((cmd.mode == 'd') ? Delete(&cmd, out, errOut) : Extract(&cmd, out, errOut));
	default:
		return (Update(&cmd, out, errOut));
	}
}

}	// lb
}	// c62dev
