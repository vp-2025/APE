%{
#include "LexBase.h"
%}

%option  c++
%option  prefix="cpp_"
%option  yyclass="CSciLexer<yyFlexLexer>"

%x COMMENT SLCOMMENT STRING CHAR PREPROCESSOR UID

SWC		[A-Za-z_]
WWC		[_A-Za-z0-9]
OC		[0-7]
DC		[0-9]
HC		[0-9A-Fa-f]
EOL		(\r?\n)
WS		[ \t]
SPACE	{WS}*
WORD	{SWC}{WWC}*
SYMB	[<>(){}\[\]+\-*=&|~`\/\\,.:;!$?%]
	// without - "'	esc []-\/   !

%{

bool isCppKeyword( const char* text, int lang ) {
	switch( lang ) {
		case 1: {	// C++
		    static CKeywords kw("alignas alignof and and_eq asm auto bitand bitor bool break case catch char char8_t char16_t char32_t class compl concept const const_cast consteval constexpr constinit continue co_await co_return co_yield decltype default delete do double dynamic_cast else enum explicit export extern false final float for friend goto if inline int long mutable namespace new noexcept not not_eq nullptr operator or or_eq override private protected public register reinterpret_cast requires return short signed sizeof static static_assert static_cast struct switch template this thread_local throw true try typedef typeid typename union unsigned using virtual void volatile wchar_t while xor xor_eq __cdecl __declspec __except __fastcall __finally __int8 __int16 __int32 __int64 __leave __stdcall __try __uuidof",true);
		    return kw.is(text); }
		case 2: {	// C
		    static CKeywords kw("alignas alignof auto bool break case char const constexpr continue default do double else enum extern false float for goto if inline int long nullptr register restrict return short signed sizeof static static_assert struct switch thread_local true typedef typeof typeof_unqual union unsigned void volatile while _Alignas _Alignof _Atomic _BitInt _Bool _Complex _Decimal32 _Decimal64 _Decimal128 _Generic _Imaginary _Noreturn _Static_assert _Thread_local __cdecl __declspec __except __fastcall __finally __int8 __int16 __int32 __int64 __leave __stdcall __try",true);
		    return kw.is(text); }
		case 3: {	// C#
		    static CKeywords kw("abstract as async await base bool break byte case catch char checked class const continue decimal default delegate do double dynamic else enum event explicit extern false finally fixed float for foreach get goto if implicit in init int interface internal is lock long nameof namespace new nint nuint null object operator out override params partial private protected public readonly record ref required return sbyte sealed set short sizeof stackalloc static string struct switch this throw true try typeof uint ulong unchecked unsafe ushort using var virtual void volatile while yield",true);
		    return kw.is(text); }
		case 4: {	// IDL
		    static CKeywords kw("appobject bool char const coclass double default defaultvalue dispinterface dual enum float hidden helpcontext helpstring helpfile int id in interface importlib import long library methods noncreatable out optional object propget propput properties pointer_default retval short source typedef uuid unique unsigned void version",true);
		    return kw.is(text); }
		case 5: {	// RC
		    static CKeywords kw("ACCELERATORS ALT ASCII AUTO3STATE AUTOCHECKBOX AUTORADIOBUTTON BEGIN BITMAP BLOCK BUTTON CAPTION CHARACTERISTICS CHECKBOX CHECKED CLASS COMBOBOX CONTROL CTEXT CURSOR DEFPUSHBUTTON DESIGNINFO DIALOG DIALOGEX DISCARDABLE DLGINIT EDITTEXT END EXSTYLE FILEFLAGS FILEFLAGSMASK FILEOS FILESUBTYPE FILETYPE FILEVERSION FIXED FONT GRAYED GROUPBOX GUIDELINES HELP HTML ICON IMPURE INACTIVE LANGUAGE LISTBOX LOADONCALL LTEXT MENU MENUBARBREAK MENUBREAK MENUEX MENUITEM MESSAGETABLE MOVEABLE NOINVERT NOT POPUP PRELOAD PRODUCTVERSION PURE PUSHBUTTON RADIOBUTTON RCDATA RTEXT SCROLLBAR SEPARATOR SHIFT STATE3 STRINGTABLE STYLE TEXTINCLUDE TOOLBAR VALUE VERSION VERSIONINFO VIRTKEY",true);
		    return kw.is(text); }
		case 6: {	// Java
		    static CKeywords kw("abstract assert boolean break byte case catch char class const continue default do double else enum extends false final finally float for goto if implements import instanceof int interface long native new null package permits private protected public record return sealed short static strictfp super switch synchronized this throw throws transient true try var void volatile while yield",true);
		    return kw.is(text); }
		case 7: {	// ProtoBuf
		    static CKeywords kw("bool bytes default double edition enum extend extensions false fixed32 fixed64 float group import int32 int64 map max message oneof option optional package packed public repeated required reserved returns rpc service sfixed32 sfixed64 sint32 sint64 stream string syntax to true uint32 uint64 weak",true);
		    return kw.is(text); }
	}
	return false;
}

#define STYLE_TEXT			0
#define STYLE_KW			1
#define STYLE_COMMENT		2
#define STYLE_SYMBOL		3
#define STYLE_STRING		4
#define STYLE_CHAR			5
#define STYLE_NUMBER		6
#define STYLE_PREP			7
#define STYLE_UNQ			8
#define STYLE_UID			9
#define STYLE_AT			10

%}

%%

<INITIAL>{	
	\/\/					BEGIN(SLCOMMENT); SetStyle();
	\/\*					BEGIN(COMMENT);   SetStyle(); levelIncrease();
	\"						BEGIN(STRING);	  SetStyle();
	'						BEGIN(CHAR);	  SetStyle();

	^{SPACE}#{SPACE}[a-z]+	{ //preprocessor
								char* pText;
								for( pText=yytext; *pText!='#'; pText++ );
								SetStyle2( MatchStart(), STYLE_TEXT, MatchStart()+(pText-yytext), STYLE_PREP, MatchEnd() );							
								BEGIN(PREPROCESSOR);
								pText++;
								bool bDec, bInc;
								checkPreprocessor( pText, m_langId, bDec, bInc );
								if( bDec ) levelDecrease();
								if( bInc ) levelIncrease();
							}

	uuid{SPACE}\(			{
			SetStyle(MatchStart(), MatchStart()+4, STYLE_KW );
			SetStyle(MatchEnd()-1, MatchEnd(), STYLE_SYMBOL );
			BEGIN(UID); 
	}

	/* VC++ message maps */
	^{SPACE}BEGIN_[A-Z_]+ 	SetStyle(STYLE_TEXT); levelIncrease(); 
	^{SPACE}END_[A-Z_]+		SetStyle(STYLE_TEXT); levelDecrease();

	/* RC */
	^{SPACE}BEGIN/{EOL} 	SetStyle(STYLE_KW); levelIncrease(); 
	^{SPACE}END/{EOL}		SetStyle(STYLE_KW); levelDecrease();

	@[a-zA-Z]+				SetStyle(STYLE_AT); 
	
	[_a-zA-Z][_a-zA-Z0-9]*		if( isCppKeyword(yytext,m_langId) ) SetStyle(STYLE_KW); else SetStyle();

	 /* numbers */
	[1-9]{DC}* |
	0{OC}* |
	0[Xx]{HC}+[Uu]? |
	{DC}+(\.{DC}+)?([Ee][+-]?{DC}+)?	SetStyle(STYLE_NUMBER);

	/* folding */
	[{]			SetStyle(STYLE_SYMBOL);	levelIncrease();
	[}]			SetStyle(STYLE_SYMBOL);	levelDecrease();
	
	/* folding */
	[\(]			SetStyle(STYLE_SYMBOL);	levelIncrease();
	[\)]			SetStyle(STYLE_SYMBOL);	levelDecrease();

	/* folding for IDL only ! */
	[\[]			SetStyle(STYLE_SYMBOL); levelIncrease();
	[\]]			SetStyle(STYLE_SYMBOL); levelDecrease();
	
	\/\/\{\{		BEGIN(SLCOMMENT); SetStyle(); levelIncrease();

	\/\/\}\}		BEGIN(SLCOMMENT); SetStyle(); levelDecrease();

	{SYMB}			SetStyle(STYLE_SYMBOL);
	
	 /* invalid chars - all second part of the ASCII table */
	[\x80-\xFF]+	SetStyle(CSciStyler::styleInvalidText);
}

<SLCOMMENT>{
	{EOL}		BEGIN(INITIAL); SetStyle( CSciStyler::styleEOL ); 
}
<COMMENT>{
	\*\/		SetStyle();	BEGIN(INITIAL); levelDecrease();
}

<STRING>{
	\\{EOL}		SetStyle(); BEGIN(INITIAL);
	\"			SetStyle(); BEGIN(INITIAL);
}

<CHAR>{
	'			SetStyle(); BEGIN(INITIAL);
}

<STRING,CHAR>{
	/*escaped symbols*/
	\\[abfnrtv'"\/\\?] |
	\\u	|				// for JS unicode : \u04AF
	\\{OC}{OC}?{OC}? |
	\\[xX]{HC}{HC}		SetStyle();

	/*invalid escaped symbol*/
	\\.					SetStyle(CSciStyler::styleInvalidText);

	/*invalid end-of-line*/
	{EOL}				SetStyle(STYLE_UNQ); BEGIN(INITIAL);
}

<PREPROCESSOR>{
	/*folding*/
	start_map_region	SetStyle(); levelIncrease();
	stop_map_region		SetStyle(); levelDecrease();

	/* comments */
	/* \/\/				BEGIN(SLCOMMENT); SetStyle(); */
	/* \/\*				BEGIN(COMMENT);   SetStyle(); levelIncrease(); */

	\\{EOL}				SetStyle();
	{EOL}				BEGIN(INITIAL);   SetStyle( CSciStyler::styleEOL );
}

<UID>{
	[0-9a-fA-F -]*	SetStyle();
	{EOL}			SetStyle(STYLE_UNQ); BEGIN(INITIAL);
	\)				SetStyle(STYLE_SYMBOL); BEGIN(INITIAL);
	.				SetStyle(CSciStyler::styleInvalidText);
}

<*>{
	{EOL}						SetStyle( CSciStyler::styleEOL );
	{WORD} |
	{SPACE}+ |
	.				SetStyle();
}

%%

int CSciLexer<yyFlexLexer>::StateToStyle(int nState) {
	switch(nState) {
		case INITIAL:		return STYLE_TEXT;
		case SLCOMMENT:
		case COMMENT:		return STYLE_COMMENT;
		case STRING:		return STYLE_STRING;
		case CHAR:			return STYLE_CHAR;
		case PREPROCESSOR:	return STYLE_PREP;
		case UID:			return STYLE_UID;
	}
	return 0;
}