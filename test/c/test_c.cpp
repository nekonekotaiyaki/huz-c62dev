//--------------------------------------------------------------------------------------------------
// File		: test_c.cpp
// Desc		: huzc（C コンパイラ）の、文法と型の検査のテスト
//
// Cases の期待する値は、同じ文を、実物の fxcc に通した結果。Own は、わざと違えたところ
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string>
#include "c/dump.h"
#include "c/parser.h"

using namespace c62dev::c;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_STR(a, b)	do { gCount++; std::string _a = (a), _b = (b); if (_a != _b) { gFail++; printf("FAIL %s:%d: %s\n  %s\n  %s\n", __FILE__, __LINE__, #a, _a.c_str(), _b.c_str()); } } while (0)

struct CASE {
	const char	*errors;	// E はエラー、W は警告。番号の順
	const char	*source;
};

static const CASE Cases[] = {
	{ "",	"float f(void){ return 1.5f + 1e3 + 1.L; }" },
	{ "",	"int a = 10L + 10u + 10UL + 0x7fffffff + 'a';" },
	{ "E5",	"int a = 08;" },
	{ "E5",	"int a = 1x;" },
	{ "W0",	"int a = 'abcde';" },
	{ "",	"int f(a, b) int a; char b; { return a + b; }" },
	{ "",	"int f(a, b) int a; { return a + b; }" },
	{ "E59",	"int f(a) int a, c; { return a; }" },
	{ "W1",	"f(){ }" },
	{ "W1",	"f(){ return; }" },
	{ "W1",	"int f(void){ return; }" },
	{ "E31",	"void f(void){ return 1; }" },
	{ "W1",	"int f(void){ }" },
	{ "E77",	"int f(int); int f(char);" },
	{ "E61",	"int f(int); int f(int a, int b);" },
	{ "E10",	"int a = 1; int a = 2;" },
	{ "E15",	"int a; char a;" },
	{ "",	"extern int a; int a; extern int a;" },
	{ "E14",	"int a[];" },
	{ "",	"int a[] = {1,2,3}; int b = sizeof(a);" },
	{ "E13",	"int a[3] = {1,2,3,4};" },
	{ "E74",	"int a[-1];" },
	{ "E14",	"int a[0];" },
	{ "E64",	"int a = {1,2};" },
	{ "W16",	"char s[3] = \"abc\";" },
	{ "W16",	"char s[2] = \"abc\";" },
	{ "",	"struct S { int a; char b[3]; } s = {1,\"ab\"};" },
	{ "",	"struct S { int a; struct { int b, c; } d; } s = {1,{2,3}};" },
	{ "E99",	"struct S { int a; struct { int b, c; }; } s;" },
	{ "E78",	"struct S { int a; int a; };" },
	{ "E11",	"struct S s;" },
	{ "E11",	"struct S { struct S s; };" },
	{ "E44",	"struct S { int a; }; struct S { int b; };" },
	{ "",	"struct { int a; } s, t; void f(void){ s = t; }" },
	{ "E58",	"struct A { int a; } s; struct B { int a; } t; void f(void){ s = t; }" },
	{ "E19",	"struct S { int a:33; };" },
	{ "E20",	"struct S { float a:3; };" },
	{ "",	"struct S { char a:3; char b:7; } s; int z = sizeof(s);" },
	{ "",	"struct S { short a:3; int b:30; } s; int z = sizeof(s);" },
	{ "E51",	"struct S { int a:3; } s; int *f(void){ return &s.a; }" },
	{ "E99",	"struct S { };" },
	{ "",	"enum E { A, B = 5, C, }; int x = C;" },
	{ "",	"enum E { A, B = 5, C } e; int x = C; void f(void){ e = 1; }" },
	{ "E44",	"enum E { A }; enum E { B };" },
	{ "E11",	"enum E e;" },
	{ "",	"int x = sizeof(int) + sizeof(char *) + sizeof(short) + sizeof(long) + sizeof(float);" },
	{ "W15",	"int f(void){ return sizeof(void); }" },
	{ "",	"int f(void){ goto a; a: return 1; }" },
	{ "E23",	"int f(void){ goto a; return 1; }" },
	{ "W4",	"int f(void){ a: return 1; }" },
	{ "E15 W4",	"int f(void){ a: a: return 1; }" },
	{ "E17",	"void f(void){ break; }" },
	{ "E18",	"void f(void){ continue; }" },
	{ "E25",	"void f(void){ case 1: ; }" },
	{ "E26",	"void f(void){ default: ; }" },
	{ "E35",	"void f(int a){ switch(a){ case 1: case 1: break; } }" },
	{ "E28",	"void f(int a){ switch(a){ default: default: break; } }" },
	{ "E62",	"void f(int a, int b){ switch(a){ case b: break; } }" },
	{ "",	"void f(int a){ switch(a){ int b; case 1: b = 1; } }" },
	{ "",	"void f(int a){ switch(a) case 1: a = 1; }" },
	{ "E99",	"void f(int a){ if(a) else a = 1; }" },
	{ "",	"void f(int a){ for(;;) break; while(a); do a--; while(a); }" },
	{ "E15",	"void f(int a){ int a; a = 1; }" },
	{ "",	"void f(int a){ { int a; a = 1; } }" },
	{ "E15",	"void f(int a, int a){ }" },
	{ "E4",	"void f(int a){ b = 1; }" },
	{ "E4",	"void f(int a){ b = 1; b = 2; }" },
	{ "W10 W11",	"void f(int a){ g(a); }" },
	{ "W11",	"int g(); void f(int a){ g(a); g(); }" },
	{ "E43",	"int g(void); void f(int a){ g(a); }" },
	{ "E42",	"int g(int); void f(int a){ g(); }" },
	{ "E42 E43",	"int g(int, int); void f(int a){ g(a); g(1,2,3); }" },
	{ "W5",	"int g(char *); void f(int a){ g(a); }" },
	{ "W7",	"int g(char *); void f(int *a){ g(a); }" },
	{ "",	"int g(int); void f(float a){ g(a); }" },
	{ "",	"int g(char); void f(int a){ g(a); }" },
	{ "",	"void f(int (*p)(int)){ p(1); (*p)(1); }" },
	{ "E54",	"void f(void){ 1 = 2; }" },
	{ "E54",	"void f(int a){ a + 1 = 2; }" },
	{ "E54",	"void f(int a){ a++ = 2; }" },
	{ "E51",	"void f(int a){ &1; }" },
	{ "E30",	"void f(int a){ *a = 1; }" },
	{ "W15",	"void f(void *p){ p++; p + 1; }" },
	{ "E52",	"void f(register int a){ &a; }" },
	{ "E52",	"void f(void){ register int a; int *p; p = &a; }" },
	{ "E54",	"int a[3]; void f(void){ a++; a = 0; }" },
	{ "E49",	"void f(const int a){ a = 1; }" },
	{ "E49",	"void f(const int *p){ *p = 1; }" },
	{ "E49",	"void f(int * const p){ *p = 1; p = 0; }" },
	{ "",	"const int a = 1; void f(int *p){ p = &a; }" },
	{ "W7",	"void f(int *p, char *q){ p = q; }" },
	{ "W7",	"void f(int *p, unsigned *q){ p = q; }" },
	{ "",	"void f(int *p, long *q){ p = q; }" },
	{ "",	"void f(int *p, void *q){ p = q; q = p; }" },
	{ "W6",	"void f(int *p, int q){ p = q; }" },
	{ "W6",	"void f(int *p, int q){ q = p; }" },
	{ "W6",	"void f(int *p){ p = 0; p = 1; }" },
	{ "E39",	"void f(int *p, float q){ p = q; }" },
	{ "E39",	"void f(int *p, float q){ q = p; }" },
	{ "W7",	"int f(int *p, char *q){ return p == q; }" },
	{ "W6",	"int f(int *p, int q){ return p == q; }" },
	{ "W6",	"int f(int *p, int q){ return p < q; }" },
	{ "",	"int f(int *p, int *q){ return p - q; }" },
	{ "W7",	"int f(int *p, char *q){ return p - q; }" },
	{ "E55",	"int f(float p){ return p % 2; }" },
	{ "E55",	"int f(float p){ return p << 2; }" },
	{ "E55",	"int f(float p){ return ~p; }" },
	{ "E55",	"int f(float p){ return p & 1; }" },
	{ "W6",	"int f(int a){ return a ? 1 : \"a\"; }" },
	{ "",	"int *f(int a, int *p){ return a ? p : 0; }" },
	{ "W7",	"char *f(int a, int *p, char *q){ return a ? p : q; }" },
	{ "E57",	"void g(void); int f(int a){ return a + g(); }" },
	{ "E57",	"void g(void); int f(int a){ return g(); }" },
	{ "",	"void g(void); void f(int a){ a ? g() : g(); }" },
	{ "E32",	"void g(void); void f(int a){ if(g()) a = 1; }" },
	{ "E38",	"struct S { int a; } s; int f(void){ return s; }" },
	{ "E38",	"struct S { int a; } s; int f(void){ return s + 1; }" },
	{ "E40",	"struct S { int a; } s; int f(void){ return s->a; }" },
	{ "E40",	"struct S { int a; } *s; int f(void){ return s.a; }" },
	{ "E40",	"int s; int f(void){ return s.a; }" },
	{ "",	"int f(char *p){ return (int)p + (char)1 + (long)2; }" },
	{ "",	"char *f(int p){ return (char *)p; }" },
	{ "E39",	"char *f(float p){ return (char *)p; }" },
	{ "E14 W1",	"int f(int a){ int b[]; }" },
	{ "",	"int f(void){ int b[3] = {1,2,3}; return b[0]; }" },
	{ "",	"int f(void){ int b[] = {1,2,3}; return b[0]; }" },
	{ "",	"int f(void){ char b[] = \"abc\"; return b[0]; }" },
	{ "",	"struct S { int a, b; }; int f(void){ struct S s = {1,2}; return s.a; }" },
	{ "",	"struct S { int a, b; }; int f(struct S t){ struct S s = t; return s.a; }" },
	{ "",	"int f(int a){ int b = a; static int c = 3; return b + c; }" },
	{ "E36",	"int f(int a){ static int c = a; return c; }" },
	{ "E36",	"int a = 1; int b = a;" },
	{ "",	"int a; int *b = &a; int *c = &a + 1; int d = (int)&a;" },
	{ "",	"int a[3]; int *b = &a[2]; int *c = a + 1;" },
	{ "",	"float a = 1; float b = 1.5 * 2; int c = 1.7; float d = 1 / 2.0f;" },
	{ "W8",	"int f(char a){ return a == 300; }" },
	{ "W8",	"int f(unsigned char a){ return a == -1; }" },
	{ "",	"int f(unsigned a){ return a < 0; }" },
	{ "W1",	"int f(int a){ ; ; {} }" },
	{ "E99",	"int f(int a){ return a }" },
	{ "E99",	"int f(int a){ return (a; }" },
	{ "E0 W1",	"int f(int a){ @ }" },
	{ "E0 W1",	"int f(int a){ $a = 1; }" },
	{ "W1",	"int f(int a){ int b; }" },
	{ "",	"typedef int T; T a; void f(void){ T T; T = 1; }" },
	{ "",	"typedef int T; void f(T T){ T = 1; }" },
	{ "",	"typedef int T, *P; P p; int a = sizeof(P);" },
	{ "E15",	"typedef int T; T T;" },
	{ "",	"int static a; int const b = 1; int long c; long int unsigned d; short int e;" },
	{ "E66",	"long long a;" },
	{ "E66",	"long float a;" },
	{ "E66",	"unsigned float a;" },
	{ "E66",	"short char a;" },
	{ "E66",	"int char a;" },
	{ "",	"signed char a; signed b; unsigned c;" },
	{ "E66",	"int int a;" },
	{ "E7",	"static extern int a;" },
	{ "E7",	"auto int a;" },
	{ "E7",	"register int a;" },
	{ "E47",	"void a;" },
	{ "E47",	"void f(void){ void a; }" },
	{ "E65",	"void f(int){ }" },
	{ "E99",	"int f(...){ return 1; }" },
	{ "E99",	"int f(int a, b){ return 1; }" },
	{ "E99",	"int f(int a; int b){ return 1; }" },
	{ "",	"void f(void){ extern int a; a = 1; }" },
	{ "E14",	"void f(void){ extern int a = 1; }" },
	{ "",	"void f(void){ static int g(void); }" },
	{ "",	"void f(void){ int g(void); g(); }" },
	{ "E99",	"int f(void), g(void){ return 1; }" },
	{ "",	"int abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz;" },
	{ "",	"volatile int *p; int f(void){ *p; return *p; }" },
	{ "",	"int f(void){ return sizeof(int[3]) + sizeof(int(*)(void)) + sizeof(char *[2]); }" },
	{ "E55",	"int f(int a){ a += 1; a <<= 2; a %= 3; a &= 1.5; return a; }" },
	{ "E56 W1",	"int f(int *p){ p += 1; p -= 1; p *= 2; }" },
	{ "W1 W6",	"int f(int *p, int a){ a += p; }" },
	{ "",	"int f(int a){ while(1) { return a; } }" },
	{ "",	"int f(int a){ return a; a = 1; return 2; }" },
	{ "W1",	"int f(int a){ if(a = 1) return 1; }" },
	{ "W1",	"int f(int a){ 1; a; a == 1; }" },
	{ "",	"int f(int a){ return a < sizeof(int); }" },
	{ "",	"int f(int a){ return a < 0xffffffff; }" },
	{ "",	"int f(int a){ return a < 4294967295; }" },
	{ "",	"int f(int a){ return a < 2147483648; }" },
	{ "",	"int f(int a, unsigned short b){ return a < b; }" },
	{ "",	"int f(int a, unsigned char b){ return (b - 1) < a; }" },
	{ "",	"int f(int a, unsigned b){ return a < b; }" },
	{ "",	"int f(int a, unsigned b){ return a / b; }" },
	{ "",	"int f(char *a, char *b){ return a < b; }" },
	{ "",	"int f(unsigned char b){ return b >> 1; }" },
	{ "",	"int f(unsigned short b){ return (b << 16) >> 8; }" },
	{ "",	"int f(unsigned b, int c){ return b >> c; }" },
	{ "",	"int f(int b, unsigned c){ return b >> c; }" },
	{ "",	"unsigned f(int a){ return (unsigned)a >> 3; }" },
	{ "",	"int f(unsigned a){ a >>= 3; return a / 3 + a % 5; }" },
	{ "",	"int f(int a){ a >>= 3u; return a / 3u; }" },
	{ "",	"int f(unsigned char a, int b){ a += b; return a; }" },
	{ "",	"int f(char a){ return a++ + ++a; }" },
	{ "",	"int f(int a, unsigned b){ return (a ? a : b) < 1; }" },
	{ "",	"int f(float a){ return a < 1 && a > 0; }" },
	{ "",	"unsigned f(float a){ return (unsigned)a; }" },
	{ "",	"char g(int); int f(int a){ return g(a); }" },
	{ "",	"unsigned char g(int); int f(int a){ return g(a) + 1; }" },
	{ "",	"short g(int); int f(int a){ int b; b = g(a); return b; }" },
	{ "",	"int f(short a){ short b; b = a * 2; return b; }" },
	{ "",	"int f(int a){ short b; return b = a; }" },
	{ "",	"int f(int a){ unsigned char b; return (b = a) + 1; }" },
	{ "",	"int link, sp, at, r1, rg0, ut; int f(void){ return link + sp + at + r1 + rg0 + ut; }" },
	{ "",	"int f(void){ int a:rg0; return a; }" },
	{ "",	"int f(void){ int a:r12; return a; }" },
	{ "",	"int f(void){ int a:rg1, b:rs0; return a+b; }" },
	{ "",	"int f(void){ int a:ra1; return a; }" },
	{ "",	"int f(void){ int a:sp; return a; }" },
	{ "",	"int f(void){ int a:ut; return a; }" },
	{ "",	"int f(void){ int *a:rg4; return *a; }" },
	{ "",	"int f(void){ float a:rg4; return a; }" },
	{ "",	"int f(void){ char a:rg4; a = 300; return a; }" },
	{ "E99",	"void f(int a){ regsave zero; }" },
	{ "",	"void f(int a){ regsave gp,tp,hsp,link; }" },
	{ "",	"void f(int a){ regsave rs3-rs1; }" },
	{ "E99",	"void f(int a){ regsave _RG2; }" },
	{ "E99",	"void f(int a){ regmsk zero; }" },
	{ "W13",	"void f(int a){ regmsk rg0, at, ra1, sp, link, ut; }" },
	{ "E99",	"void f(int a){ regmsk; }" },
	{ "E99",	"void f(int a){ regsave; }" },
	{ "E99",	"void f(int a){ regsave rg1 rg2; }" },
	{ "",	"struct T { char c; int a:3; short d; } t = {1,2,3}; int y = sizeof(t);" },
	{ "",	"struct U { unsigned char a:4; unsigned char b:4; unsigned char c:1; } u = {1,2,1}; int x = sizeof(u);" },
	{ "",	"struct W { unsigned short a:15; unsigned short b:2; char c; } k = {1,2,1}; int kk = sizeof(k);" },
	{ "",	"struct S { int a:32; int b:1; } s = {-1, -1}; int z = sizeof(s);" },
	{ "",	"struct S { int a:3; int b[2]; int c:1; } s = {-1, 5, 6, -1}; int z = sizeof(s);" },
	{ "",	"struct S { int a:3; } *p; int f(int x){ return (p->a = x) + p->a++; }" },
	{ "",	"char a[] = \"\\x4142\", b[] = \"\\1234\", c[] = \"\\e\\z\", d[] = \"\\8\";" },
	{ "",	"char a = '\\x4142', b = '\\123', c = '\\e';" },
	{ "",	"float a = 1e40; float b = .5; float c = 5.; float d = 1e-50;" },
	{ "",	"int a = 1.0f + 1; int b = 1.5 == 1.5;" },
	{ "",	"int f(int a){ return a == 1 == 1; }" },
	{ "",	"int f(int *p){ return *p++ + (*p)++; }" },
	{ "",	"int f(int *p, int *q){ return p > 0; }" },
	{ "",	"void f(int *p){ if(p) *p = 1; while(p) p = 0; }" },
	{ "",	"void f(int *p){ if(p != 0) *p = 1; }" },
	{ "",	"struct S { int a; }; int f(struct S *p, struct S *q){ *p = *q; return (*p).a; }" },
	{ "",	"struct S { int a; }; struct S g(void); int f(void){ return g().a; }" },
	{ "",	"struct S { int a[3]; }; struct S g(void); int f(void){ return g().a[1]; }" },
	{ "",	"union U { int a; float b; }; int f(float x){ union U u; u.b = x; return u.a; }" },
	{ "",	"int a[2][3]; int f(int i, int j){ return a[i][j] + *a[i] + **a; }" },
	{ "",	"int f(int (*a)[3], int i){ return a[i][1] + sizeof(*a) + sizeof a[0][0]; }" },
	{ "",	"int (*g(void))[3]; int f(void){ return (*g())[1]; }" },
	{ "",	"int (*g(int a))(int){ return 0; } int f(void){ return g(1)(2); }" },
	{ "",	"void g(int, ...); void f(char c, float d){ g(c, c, d); g(1); }" },
	{ "",	"void f(void){ int a, *p; p = &a; p[1] = 2; }" },
	{ "",	"int f(int a){ switch(a){ case 'a': return 1; case 1 + 2: return 3; case -1: return 2; case 0x7fffffff: return 4; } return 0; }" },
	{ "",	"int f(char a){ switch(a){ case 300: return 1; } return 0; }" },
	{ "E62",	"int f(int a){ switch(a){ case 1.5: return 1; } return 0; }" },
	{ "",	"int f(int a){ switch(a){ } return 0; }" },
	{ "E30",	"int f(int *a){ switch(a){ case 1: return 1; } return 0; }" },
	{ "",	"int f(int a){ L: if(a--) goto L; return a; }" },
	{ "",	"int f(int a){ { goto L; } { L: a = 1; } return a; }" },
	{ "E15",	"int a; int f(void){ extern char a; return a; }" },
	{ "E4",	"int f(void){ { extern int q; q = 1; } return q; }" },
	{ "W10 W11",	"int f(void){ g(); return 1; } int g(int a){ return a; }" },
	{ "W10 W11",	"int f(void){ g(); return 1; } static int g(void){ return 1; }" },
	{ "E10",	"int f(void){ return 1; } int f(void){ return 2; }" },
	{ "",	"int f(void); static int f(void){ return 2; }" },
	{ "W11",	"int f(a) char a; { return a; } int g(void){ return f(1, 2); }" },
	{ "",	"int f(char); int f(a) char a; { return a; }" },
	{ "",	"int f(int a, int b); int f(a, b){ return a; }" },
	{ "",	"int f(); int f(int a){ return a; }" },
	{ "",	"int f(); int f(char a){ return a; }" },
	{ "",	"extern int a[]; int f(void){ return a[1]; } int a[3];" },
	{ "E76",	"extern int a[]; int f(void){ return sizeof(a); }" },
	{ "",	"char *f(void){ return \"abc\" + 1; }" },
	{ "",	"const char *s; char *t; void f(void){ s = t; t = s; *t = 1; }" },
	{ "",	"void g(char *); void f(const char *p){ g(p); }" },
	{ "",	"volatile int v; int f(void){ v; return v + v; }" },
	{ "",	"int f(int a){ (void)a; return (char)a; }" },
	{ "E38",	"int f(int a){ return (struct S)a; }" },
	{ "",	"struct S { int a; } s; struct S f(void){ return s; } void g(void){ s = f(); f(); }" },
	{ "W6",	"int f(void){ return f; }" },
	{ "",	"int f(void); int g(void){ return f == 0; }" },
	{ "E54 W1",	"int f(void); int g(void){ f = 0; }" },
	{ "E54 W1",	"int f(void); int g(void){ f++; }" },
	{ "",	"void f(int a){ a ? 1 : 2; a, a; ; }" },
	{ "",	"void f(int a){ if(a){ } else if(a == 1){ } else { } }" },
	{ "E31",	"void f(int a){ return (a); }" },
	{ "",	"int f(int a){ return -2147483648; }" },
	{ "",	"int a = sizeof(struct { int b; char c; });" },
	{ "",	"struct { int a; struct T { int b; } c; } s; struct T t;" },
	{ "",	"struct S { struct S *n; int a:3, b:4; } s;" },
	{ "",	"enum { X = 3, Y = X * 2, Z = -1 }; int a[Y]; int b = Z;" },
	{ "",	"enum E { P } e; int f(int *p){ e = 5; return e + P; }" },
	{ "E36",	"int a = {{1}};" },
	{ "E36",	"int a[2] = {1,2,}; int b[3] = 1;" },
	{ "E13",	"int a[2][3] = {{1,2,3,4}};" },
	{ "",	"struct S { int a; int b[2]; int c; } s = {1,2,3,4}, t = {1,{2},3}, u[2] = {{1,{2,3},4},5,6,7,8};" },
	{ "E13",	"union U { char c; int i; } u = {1}; union U v = {1,2};" },
	{ "",	"char *p = 0; int *q = (int *)0x8000; int r = (int)\"abc\"; char *s = \"abc\" + 1;" },
	{ "E36",	"int x; char c = (char)&x;" },
	{ "",	"struct S { int a, b; } s; int *p = &s.b; int *q = &(&s)->b; char *r = (char *)&s + 1;" },
};

static const CASE Own[] = {
	{ "W100",		"double g; double f(double a){ return a * 2.5; }" },
	{ "W101",		"int c = 99999999999;" },
	{ "E5",			"int a = '';" },
	{ "E5",			"int a = 0x, b = 1.5e;" },
	{ "",			"int a = 0b1010; int f(int x){ switch(x){ case 0b1010: case 10 + 1: return 1; } return 0; }" },
	{ "",			"struct S; struct S *p; struct S { int a; }; int f(void){ return p->a; }" },
	{ "",			"struct S { struct T *t; } s; struct T { int b; }; int f(void){ return s.t->b; }" },
	{ "",			"struct S { int a:3, :2, b:5; unsigned :0; char c; } s;" },
	{ "E19",		"struct S { int a:0; };" },
	{ "E55",		"void f(float a){ switch(a){ case 1: break; } }" },
	{ "E38",		"struct S { int a; } s, t; int f(int a){ return s == t; }" },
	{ "",			"struct S { int a; } s, t; int f(int a){ return (a ? s : t).a; }" },
	{ "",			"int f(void); int (*p)(void) = f; int (*q)(void) = &f; int g(void){ p = *f; return (**p)(); }" },
	{ "E110",		"int a = 1 / 0;" },
	{ "",			"int a = 1 ? 2 : 3, b = 1 && 0, c = !5; int d[3]; int n = &d[2] - &d[0];" },
	{ "",			"int f(int *a){ return 1[a]; }" },
	{ "",			"typedef int T; typedef int T; T a;" },
	{ "E15",		"typedef int T; typedef char T;" },
	{ "E7",			"int e:rg3;" },
	{ "",			"void f(int a){ a = 1; int b; b = 2; { a = b; char a = 1; b = a; } }" },
	{ "",			"void f(int a){ for (int i = 0, *p = &a; i < 3; i++) *p += i; for (int i = 0; ; ) break; }" },
	{ "E4",			"void f(int a){ for (int i = 0; i < 3; i++) ; a = i; }" },
	{ "E15",		"void f(int a){ a = 1; int b; int b; }" },
	{ "E99",		"void f(int a){ a = 1; regsave rg1; }" },
	{ "E99",		"void f(int a){ for (regsave rg1; ; ) ; }" },
	{ "",			"int f(void){ int a:rg3 = 5; return a; }" },
	{ "E4 E99",		"void f(int a){ a = ; b = 1; } int g(void){ return 1; }" },
	{ "E4 E30 E99",	"void f(int a){ a = ); { *a = 1; } b = 1; }" },
	{ "E103",		"void f(int a){ if (a) {" },
	{ "",			"void g(char *, ...); void f(char c, float x){ g(\"%d\", c, x, &c, \"s\"); }" },
	{ "W9",			"struct S { int a; } s; void g(struct S); void f(void){ g(s); }" },
	{ "E72 E107",	"#pragma defseg(-C,T)\n#pragma defseg(-D,T)\n#pragma defseg(-Q,U)\n#pragma seg(T)\nvoid f(void){ }" },
	{ "E73 W17",	"#pragma foo\n#pragma seg(Foo)\n" },
	{ "",			"int a;\n#asm\n nop\n#endasm\nvoid f(int x){ if(x)\n#asm\n nop\n#endasm\n x = 1; }" },
	{ "E1",			"int a;\n#foo\nint b;" },
};

//--------------------------------------------------------------------------------------------------
// Run
// Desc		: 1つの文を調べる
// Param	: 文
//			: 警告のレベル
//			: 構文木の格納先。いらなければ nullptr
// Return	: エラーと警告の番号。番号の順
//--------------------------------------------------------------------------------------------------
static std::string Run(const std::string *source, u32 level, std::string *tree)
{
	UNIT unit;
	MessageList messages;
	CCONFIG config;
	initConfig(&config);
	unit.files.push_back("t.c");
	messages.setLevel(level);
	Parser parser(&unit, &messages);
	bool ok = parser.run(source, &config);
	bool found[2][128] = { { false } };
	for (size_t i = 0; i < messages.messages()->size(); i++) {
		const CMESSAGE *m = &(*messages.messages())[i];
		found[m->warning ? 1 : 0][m->number] = true;
	}
	std::string text;
	for (int i = 0; i < 256; i++) {
		if (found[i / 128][i % 128]) {
			text += (text.empty() ? "" : " ") + std::string((i < 128) ? "E" : "W") + std::to_string(i % 128);
		}
	}
	CHECK(ok == (text.find('E') == std::string::npos));
	if (tree != nullptr) {
		*tree = dumpUnit(&unit);
	}
	return (text);
}
//--------------------------------------------------------------------------------------------------
// TestCases
// Desc		: 表の文を、全部調べる
// Param	: 表
//			: 表の数
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestCases(const CASE *table, size_t count)
{
	for (size_t i = 0; i < count; i++) {
		std::string source = table[i].source;
		CHECK_STR(source + " -> " + Run(&source, 3, nullptr), source + " -> " + table[i].errors);
	}
}
//--------------------------------------------------------------------------------------------------
// Tree
// Desc		: 構文木を作る
// Param	: 文
// Return	: 構文木
//--------------------------------------------------------------------------------------------------
static std::string Tree(const std::string &source)
{
	std::string tree;
	std::string errors = Run(&source, 1, &tree);
	return (errors + tree);
}
//--------------------------------------------------------------------------------------------------
// Expr
// Desc		: 関数の中に式を1つ書いて、その木だけを返す
// Param	: 式
// Return	: 木
//--------------------------------------------------------------------------------------------------
static std::string Expr(const std::string &text)
{
	std::string tree = Tree("struct S { int a; char b; int c:5; } s, *sp; union U { int i; float f; } u; int m[2][3]; void vf(char *, ...); char cg(int);\n"
		"void f(int i, unsigned n, char c, unsigned char b, short h, float x, int *p, char *q) {\n" + text + ";\n}\n");
	size_t top = tree.rfind("    expr ");
	return ((top == std::string::npos) ? tree : tree.substr(top + 9, tree.size() - top - 10));
}
//--------------------------------------------------------------------------------------------------
// TestLayout
// Desc		: 構造体の並びと、初期値。実物の fxcc の出力と同じ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestLayout(void)
{
	CHECK_STR(Tree("struct S { char a:3; char b:7; char c; } s = {1,2,3}; int z = sizeof(s);"),
		"s extern struct S defined\n  @0:0:3 char 1\n  @0:3:7 char 2\n  @4 char 3\nz extern int defined\n  @0 int 8\n");
	CHECK_STR(Tree("struct T { short a:3; int b:30; char c; } t = {1,2,3}; int y = sizeof(t);"),
		"t extern struct T defined\n  @0:0:3 short 1\n  @4:0:30 int 2\n  @8 char 3\ny extern int defined\n  @0 int 12\n");
	CHECK_STR(Tree("struct T { char c; int a:3; short d; } t = {1,2,3}; int y = sizeof(t);"),
		"t extern struct T defined\n  @0 char 1\n  @4:0:3 int 2\n  @8 short 3\ny extern int defined\n  @0 int 12\n");
	CHECK_STR(Tree("struct S { char c; short s; char d; int i; char e; } s = {1,2,3,4,5}; int z = sizeof(s);"),
		"s extern struct S defined\n  @0 char 1\n  @2 short 2\n  @4 char 3\n  @8 int 4\n  @12 char 5\nz extern int defined\n  @0 int 16\n");
	CHECK_STR(Tree("struct T { char c[3]; } t; int y = sizeof(t); struct U { char c; struct T t; short s; } u; int x = sizeof(u); union V { char c; char d[7]; int i; } v; int w = sizeof(v);"),
		"t extern struct T tentative\ny extern int defined\n  @0 int 3\nu extern struct U tentative\nx extern int defined\n  @0 int 6\nv extern union V tentative\nw extern int defined\n  @0 int 8\n");
	CHECK_STR(Tree("int m[2][3] = { {1}, 4, 5 }; char w[2][3] = { \"ab\", {'c'} }; char t[] = \"ab\\0c\";"),
		"m extern [2][3]int defined\n  @0 int 1\n  @12 int 4\n  @16 int 5\nw extern [2][3]char defined\n  @0 [3]char \"ab\\00\"\n  @3 char 99\nt extern [5]char defined\n  @0 [5]char \"ab\\00c\\00\"\n");
	CHECK_STR(Tree("struct P { int x, y; } a[3] = { 1, 2, {3}, 5 }; struct Q { char n[4]; struct P p; } q[2] = { \"ab\", 1, 2, \"cd\", {3} };"),
		"a extern [3]struct P defined\n  @0 int 1\n  @4 int 2\n  @8 int 3\n  @16 int 5\n"
		"q extern [2]struct Q defined\n  @0 [4]char \"ab\\00\\00\"\n  @4 int 1\n  @8 int 2\n  @12 [4]char \"cd\\00\\00\"\n  @16 int 3\n");
	CHECK_STR(Tree("int a[] = {1,2,3}; int n = sizeof(a) / sizeof(a[0]); int *p = &a[2]; int *q = a + 1; char *s = \"\xE8\xA1\xA8\\x41\" \"\\101\";"),
		"a extern [3]int defined\n  @0 int 1\n  @4 int 2\n  @8 int 3\nn extern int defined\n  @0 int 3\np extern *int defined\n  @0 *int (+ *int (addr *int a) 8)\n"
		"q extern *int defined\n  @0 *int (+ *int (addr *int a) 4)\ns extern *char defined\n  @0 *char (addr *char \"\\95\\5cAA\\00\")\n");
	CHECK_STR(Tree("int a = 'ab', b = '\\377', c = (short)0x18000, d = -7 / 2, e = -7 % 3, f = (unsigned)-1 >> 28, g = -1 >> 28; float h = 1.0f / 3, i = 1;"),
		"a extern int defined\n  @0 int 24930\nb extern int defined\n  @0 int -1\nc extern int defined\n  @0 int -32768\nd extern int defined\n  @0 int -3\n"
		"e extern int defined\n  @0 int -1\nf extern int defined\n  @0 int 15\ng extern int defined\n  @0 int -1\nh extern float defined\n  @0 float f3eaaaaab\ni extern float defined\n  @0 float f3f800000\n");
}
//--------------------------------------------------------------------------------------------------
// TestTree
// Desc		: 式の型と、暗黙の変換
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestTree(void)
{
	CHECK_STR(Expr("i = c + b"), "(= int i (+ int (cast int c) (cast int b)))");
	CHECK_STR(Expr("i < n"), "(< int (cast uint i) n)");
	CHECK_STR(Expr("i < sizeof(int)"), "(< int (cast uint i) 4u)");
	CHECK_STR(Expr("b >> n"), "(>> int (cast int b) n)");
	CHECK_STR(Expr("n >> c"), "(>> uint n (cast int c))");
	CHECK_STR(Expr("c = x"), "(= char c (cast char x))");
	CHECK_STR(Expr("x = 1.5 + i"), "(= float x (+ float f3fc00000 (cast float i)))");
	CHECK_STR(Expr("c += x"), "(op=+:float char c x)");
	CHECK_STR(Expr("h++"), "(post+:int short h 1)");
	CHECK_STR(Expr("--p"), "(op=-:*int *int p 4)");
	CHECK_STR(Expr("p + i"), "(+ *int p (* int i 4))");
	CHECK_STR(Expr("i + q"), "(+ *char q i)");
	CHECK_STR(Expr("p - &p[i]"), "(/ int (- int p (+ *int p (* int i 4))) 4)");
	CHECK_STR(Expr("m[i][2]"), "(deref int (+ *int (cast *int (+ *[3]int (addr *[3]int m) (* int i 12))) 8))");
	CHECK_STR(Expr("sp->c = s.b"), "(= int (member 8:0:5 int (deref struct S sp)) (cast int (member 4 char s)))");
	CHECK_STR(Expr("u.f = u.i"), "(= float (member 0 float u) (cast float (member 0 int u)))");
	CHECK_STR(Expr("s = *sp"), "(= struct S s (deref struct S sp))");
	CHECK_STR(Expr("i ? c : n"), "(?: uint i (cast uint c) n)");
	CHECK_STR(Expr("i ? p : 0"), "(?: *int i p 0)");
	CHECK_STR(Expr("vf(\"%d\", c, x, h)"), "(call void (addr *(*char,...)void vf) (addr *char \"%d\\00\") (cast int c) x (cast int h))");
	CHECK_STR(Expr("i = cg(x)"), "(= int i (cast int (call char (addr *(int)char cg) (cast int x))))");
	CHECK_STR(Expr("*&i = 0 && i / 0"), "(= int i 0)");
	CHECK_STR(Expr("_RG8 = __INPORTB(0x80)"), "(= int _RG8 (cast int (builtin0 uchar 128u)))");
	CHECK_STR(Expr("(char)n == 'a' && !q"), "(&& int (== int (cast int (cast char n)) 97) (! int q))");
	CHECK_STR(Tree("void f(int a){ regmsk rg1-rg3; regsave rs0, link; switch (a) { case 2: a = 0; break; default: ; } for (;;) { L: goto L; } }"),
		"f extern (int)void defined\n  param a auto int\n  block mask=00003800 save=80100000\n    switch a\n      block mask=00003800 save=00000000\n        case 2\n          expr (= int a 0)\n        break\n        default\n          empty\n"
		"    for - - -\n      block mask=00003800 save=00000000\n        label L\n          goto L\n");
	CHECK_STR(Tree("near int a; static zero int b; void f(void){ static far int c = 1; extern near int d; int e:rs1; { extern int a; a = b = c = d = e; } }"),
		"a extern near int tentative\nb static zero int tentative\nf extern ()void defined\n  local e register int r21\n  block\n    block\n"
		"      expr (= int a (= int b (= int c#1 (= int d e))))\nd extern near int\nstatic c#1 static far int defined\n  @0 int 1\n");
}
//--------------------------------------------------------------------------------------------------
// TestPlace
// Desc		: エラーの場所
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestPlace(void)
{
	UNIT unit;
	MessageList messages;
	CCONFIG config;
	initConfig(&config);
	unit.files.push_back("t.p");
	Parser parser(&unit, &messages);
	std::string source = "# 1 \"a.c\"\nint a;\n# 5 \"b.h\"\nint b = c;\n# 2 \"a.c\"\nvoid f(void) {\n\ta =\n\t1 +\n\tz;\n}\n";
	parser.run(&source, &config);
	CHECK(messages.messages()->size() == 2);
	if (messages.messages()->size() == 2) {
		const CMESSAGE *m = &(*messages.messages())[0];
		CHECK_STR(m[0].file + ":" + std::to_string(m[0].line) + ":" + m[0].text, "b.h:5:undefined identifier (c)");
		CHECK_STR(m[1].file + ":" + std::to_string(m[1].line) + ":" + m[1].text, "a.c:5:undefined identifier (z)");
	}
}
//--------------------------------------------------------------------------------------------------
// TestBroken
// Desc		: 壊れた入力で、落ちないこと
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestBroken(void)
{
	static const char *const Words[] = {
		"int", "char", "struct S", "{", "}", "(", ")", "[", "]", ";", ";", ",", "=", "*", "&", "a", "b", "f", "1", "\"s\"", "'c'", "if (", "else", "for (", "switch (", "case 1:",
		"default:", "return", "goto a;", "a:", "typedef", "static", "extern", "near", "zero", "interrupt", "regmsk rg1;", "regsave", ":", "rg3", "?", "+", "->", ".", "sizeof", "...",
		"\n#asm\n nop\n#endasm\n", "\n#pragma seg(cseg)\n", "\n# 3 \"x\"\n", "void f(void) {", "int a[] = {", "enum {", "union", "1.5", "while (", "do", "break;", "\\", "\xE8", "\"",
	};
	u32 seed = 1;
	for (int n = 0; n < 20000; n++) {
		std::string source = "int a; struct S { int b; } s; void f(int a) { ";
		for (int i = 0; i < 24; i++) {
			seed = seed * 1103515245u + 12345u;
			source += std::string(Words[(seed >> 16) % (sizeof(Words) / sizeof(Words[0]))]) + " ";
		}
		std::string tree;
		Run(&source, 3, &tree);
	}
	static const char *const Deep[][2] = { { "(", ")" }, { "-", "" }, { "(int)", "" }, { "sizeof ", "" }, { "a?", ":1" }, { "f(", ")" }, { "a[", "]" } };
	for (size_t i = 0; i < sizeof(Deep) / sizeof(Deep[0]); i++) {
		std::string source = "int a[3]; void g(void) { int f(); ";
		for (int k = 0; k < 3000; k++) {
			source += Deep[i][0];
		}
		source += "1";
		for (int k = 0; k < 3000; k++) {
			source += Deep[i][1];
		}
		source += "; }";
		CHECK(Run(&source, 1, nullptr).find("E111") != std::string::npos);
	}
}

int main()
{
	TestCases(Cases, sizeof(Cases) / sizeof(Cases[0]));
	TestCases(Own, sizeof(Own) / sizeof(Own[0]));
	TestLayout();
	TestTree();
	TestPlace();
	TestBroken();
	printf("%d checks, %d failed\n", gCount, gFail);
	return ((gFail == 0) ? 0 : 1);
}
