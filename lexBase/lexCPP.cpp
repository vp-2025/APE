#include "stdafx.h"
#include "lexBase.h"
using namespace std;

bool isCppKeyword( const char* text, int lang ) {
	switch( lang ) {
		case 1: {	// C++
		    static CKeywords kw("alignas alignof and and_eq asm auto bitand bitor bool break case catch char char8_t char16_t char32_t class compl concept const const_cast consteval constexpr constinit continue co_await co_return co_yield decltype default delete do double dynamic_cast else enum explicit export extern false final float for friend goto if inline int long mutable namespace new noexcept not not_eq nullptr operator or or_eq override private protected public register reinterpret_cast requires return short signed sizeof static static_assert static_cast struct switch template this thread_local throw true try typedef typeid typename union unsigned using virtual void volatile wchar_t while xor xor_eq __cdecl __declspec __except __fastcall __finally __int8 __int16 __int32 __int64 __leave __stdcall __try __uuidof");
		    return kw.is(text); }
		case 2: {	// C
		    static CKeywords kw("alignas alignof auto bool break case char const constexpr continue default do double else enum extern false float for goto if inline int long nullptr register restrict return short signed sizeof static static_assert struct switch thread_local true typedef typeof typeof_unqual union unsigned void volatile while _Alignas _Alignof _Atomic _BitInt _Bool _Complex _Decimal32 _Decimal64 _Decimal128 _Generic _Imaginary _Noreturn _Static_assert _Thread_local __cdecl __declspec __except __fastcall __finally __int8 __int16 __int32 __int64 __leave __stdcall __try");
		    return kw.is(text); }
		case 3: {	// C#
		    static CKeywords kw("abstract as async await base bool break byte case catch char checked class const continue decimal default delegate do double dynamic else enum event explicit extern false finally fixed float for foreach get goto if implicit in init int interface internal is lock long nameof namespace new nint nuint null object operator out override params partial private protected public readonly record ref required return sbyte sealed set short sizeof stackalloc static string struct switch this throw true try typeof uint ulong unchecked unsafe ushort using var virtual void volatile while yield");
		    return kw.is(text); }
		case 4: {	// IDL
		    static CKeywords kw("appobject bool char const coclass double default defaultvalue dispinterface dual enum float hidden helpcontext helpstring helpfile int id in interface importlib import long library methods noncreatable out optional object propget propput properties pointer_default retval short source typedef uuid unique unsigned void version");
		    return kw.is(text); }
		case 5: {	// RC
		    static CKeywords kw("ACCELERATORS ALT ASCII AUTO3STATE AUTOCHECKBOX AUTORADIOBUTTON BEGIN BITMAP BLOCK BUTTON CAPTION CHARACTERISTICS CHECKBOX CHECKED CLASS COMBOBOX CONTROL CTEXT CURSOR DEFPUSHBUTTON DESIGNINFO DIALOG DIALOGEX DISCARDABLE DLGINIT EDITTEXT END EXSTYLE FILEFLAGS FILEFLAGSMASK FILEOS FILESUBTYPE FILETYPE FILEVERSION FIXED FONT GRAYED GROUPBOX GUIDELINES HELP HTML ICON IMPURE INACTIVE LANGUAGE LISTBOX LOADONCALL LTEXT MENU MENUBARBREAK MENUBREAK MENUEX MENUITEM MESSAGETABLE MOVEABLE NOINVERT NOT POPUP PRELOAD PRODUCTVERSION PURE PUSHBUTTON RADIOBUTTON RCDATA RTEXT SCROLLBAR SEPARATOR SHIFT STATE3 STRINGTABLE STYLE TEXTINCLUDE TOOLBAR VALUE VERSION VERSIONINFO VIRTKEY");
		    return kw.is(text); }
		case 6: {	// Java
		    static CKeywords kw("abstract assert boolean break byte case catch char class const continue default do double else enum extends false final finally float for goto if implements import instanceof int interface long native new null package permits private protected public record return sealed short static strictfp super switch synchronized this throw throws transient true try var void volatile while yield");
		    return kw.is(text); }
		case 7: {	// ProtoBuf
		    static CKeywords kw("bool bytes default double edition enum extend extensions false fixed32 fixed64 float group import int32 int64 map max message oneof option optional package packed public repeated required reserved returns rpc service sfixed32 sfixed64 sint32 sint64 stream string syntax to true uint32 uint64 weak");
		    return kw.is(text); }
	}
	return false;
}
