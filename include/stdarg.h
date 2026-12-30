//--------------------------------------------------------------------------------------------------
// File		: stdarg.h
// Desc		: ... の引数を、順に取り出す（huzc 用）
// License	: zlib（全文は、同じフォルダーの LICENSE）。ゲームに入るものなので、ツール本体（GPLv3）とは分けている
//
// 使い方:
//   void myprintf(char *format, ...)
//   {
//       va_list ap;
//       va_start(ap, format);          最後の、名前のある引数を書く
//       n = va_arg(ap, int);           呼ぶたびに、次の引数を1つ取り出す
//       va_end(ap);
//   }
// 【決まり】
//   - ... の引数は、最後の名前のある引数の後ろに、4バイトずつ並んでいる（char と short は int になっている）
//   - 実数は float のまま並んでいる。va_arg(ap, float) で取り出す（va_arg(ap, double) でも同じ）
//   - いくつあるか、どの型かは、呼ばれた側には分からない。書式の文字列などで、呼ぶ側が伝える
//--------------------------------------------------------------------------------------------------
#ifndef	__STDARG_H__
#define	__STDARG_H__

typedef char	*va_list;

#define	__va_size(type)		((sizeof(type) + 3) & ~3)
#define	va_start(ap, last)	((ap) = (char *)&(last) + __va_size(last))
#define	va_arg(ap, type)	(*(type *)(((ap) += __va_size(type)) - __va_size(type)))
#define	va_end(ap)			((void)0)

#endif	// __STDARG_H__
