%{
#include "LexBase.h"
%}

%option  c++
%option  prefix="pascal_"
%option  yyclass="CSciLexer<yyFlexLexer>"

%x COMMENT COMMENT2 SLCOMMENT STRING CHAR

SWC		[A-Za-z_]
WWC		[_A-Za-z0-9]
OC		[0-7]
DC		[0-9]
HC		[0-9A-Fa-f]
EOL		(\r?\n)
WS		[ \t]
SPACE	{WS}*
WORD	{SWC}{WWC}*
SYMB	[@<>(){}\[\]+\-*=&|~`\/\\,.:;!$?%^]
	// without - "'	esc []-\/   !
IDENT	[_a-zA-Z][_a-zA-Z0-9]*

%{

bool isPascalKeyword( const char* text, bool& bInc, bool& bDec ) 
{
	if( !strcmpi(text,"class") || !strcmpi(text,"object") || !strcmpi(text,"dispinterface") || 
		!strcmpi(text,"record") || !strcmpi(text,"try") || !strcmpi(text,"case") || !strcmpi(text,"begin") ||
		!strcmpi(text,"interface") )
		bInc = true;
	if( !strcmpi(text,"end") )
		bDec = true;
	if( !strcmpi(text,"finally") || !strcmpi(text,"except") || !strcmpi(text,"implementation") ) {
		bDec = true;
		bInc = true;
	}
	static CKeywordsIC kwPascal("and array as AnsiString abstract begin boolean break Byte class const continue case Cardinal Comp Currency constructor cdecl do Double destructor dispinterface dispid deprecated default else end except exit Extended exports finally for function false finalization if implementation interface initialization in is Int64 Integer inherited Longint Longword library not nil on or of object override overload private procedure protected public published program pascal property packed record repeat Real Real48 raise register readonly read resourcestring result reintroduce Shortint ShortString Single Smallint String safecall stdcall set self stored then to try type true ThreadVar unit uses until var virtual while WideString Word with write",true);
	return kwPascal.is(text);
}

#define STYLE_TEXT			0
#define STYLE_KW			1
#define STYLE_COMMENT		2
#define STYLE_SYMBOL		3
#define STYLE_STRING		4
#define STYLE_CHAR			5
#define STYLE_NUMBER		6
#define STYLE_UNQ			8

%}

%%

<INITIAL>{
	\/\/				BEGIN(SLCOMMENT); SetStyle();
	\{					BEGIN(COMMENT); SetStyle(); levelIncrease();
	\(\*				BEGIN(COMMENT2); SetStyle(); levelIncrease();
	'					BEGIN(STRING);	  SetStyle();

	={SPACE}interface{SPACE};	{
						char* pText;
						for( pText=yytext; *pText!='i'; pText++ );
						int len = (pText-yytext);
						SetStyle3( MatchStart(), STYLE_SYMBOL, MatchStart()+1, STYLE_TEXT, MatchStart()+len, STYLE_KW, MatchStart()+len+9 );
						SetStyle2( MatchStart()+len+9, STYLE_TEXT, MatchEnd()-1, STYLE_SYMBOL, MatchEnd() );
						}

	={SPACE}interface	{
						char* pText;
						for( pText=yytext; *pText!='i'; pText++ );
						int len = (pText-yytext);
						SetStyle3( MatchStart(), STYLE_SYMBOL, MatchStart()+1, STYLE_TEXT, MatchStart()+len, STYLE_KW, MatchEnd() );
						levelIncrease();
						}

	of{SPACE}object;	{ // sample : procedure ... of object;
						SetStyle2( MatchStart(), STYLE_KW, MatchEnd()-1, STYLE_SYMBOL, MatchEnd() );
						}

	class{SPACE};		{
						SetStyle3( MatchStart(), STYLE_KW, MatchStart()+5, STYLE_TEXT, MatchEnd()-1, STYLE_SYMBOL, MatchEnd() );
						}

	class{SPACE}[oO][fF]{SPACE}{IDENT}; {
						SetStyle3( MatchStart(), STYLE_KW, MatchStart()+8, STYLE_TEXT, MatchEnd()-1, STYLE_SYMBOL, MatchEnd() ); // class of IDENT ;
						}

	class{SPACE}\({SPACE}{IDENT}{SPACE}\){SPACE}; {
						SetStyle( MatchStart(), MatchStart()+5, STYLE_KW );
						char* pText=yytext+5;
						for( ; *pText; pText++ ) {
							int p = MatchStart()+pText-yytext;
							SetStyle( p, p+1, (*pText=='(' || *pText==')') ? STYLE_SYMBOL : STYLE_TEXT );
						}
						SetStyle( MatchEnd()-1, MatchEnd(), STYLE_SYMBOL );
						}

	[eE][nN][dD].		{
						SetStyle2( MatchStart(), STYLE_KW, MatchEnd()-1, STYLE_SYMBOL, MatchEnd() );
						levelDecrease();
						}

	[_a-zA-Z]+			{
						bool bInc=false, bDec=false;
						if( isPascalKeyword(yytext,bInc,bDec) ) SetStyle(STYLE_KW); else SetStyle();
						if( bDec ) levelDecrease();
						if( bInc ) levelIncrease();
						}

	 /* numbers */
	[1-9]{DC}* |
	0{OC}* |
	${HC}+ |
	{DC}+(\.{DC}+)?([Ee][+-]?{DC}+)?	SetStyle(STYLE_NUMBER);

	/* folding */
	[\(]			SetStyle(STYLE_SYMBOL);	levelIncrease();
	[\)]			SetStyle(STYLE_SYMBOL);	levelDecrease();
	[\[]			SetStyle(STYLE_SYMBOL);	levelIncrease();
	[\]]			SetStyle(STYLE_SYMBOL);	levelDecrease();

	{SYMB}			SetStyle(STYLE_SYMBOL);

	 /* invalid chars - all second part of the ASCII table */
	[\x80-\xFF]+	SetStyle(CSciStyler::styleInvalidText);
}

<SLCOMMENT>{
	{EOL}		BEGIN(INITIAL); SetStyle( CSciStyler::styleEOL ); 
}
<COMMENT>{
	\}			SetStyle();	BEGIN(INITIAL); levelDecrease();
}
<COMMENT2>{
	\*\)		SetStyle();	BEGIN(INITIAL); levelDecrease();
}

<STRING>{
	\\{EOL}		SetStyle();
	\'			SetStyle(); BEGIN(INITIAL);
}

<STRING,CHAR>{
	/*invalid end-of-line*/
	{EOL}				SetStyle(STYLE_UNQ); BEGIN(INITIAL);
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
		case COMMENT2:
		case COMMENT:		return STYLE_COMMENT;
		case STRING:		return STYLE_STRING;
		case CHAR:			return STYLE_CHAR;
	}
	return 0;
}