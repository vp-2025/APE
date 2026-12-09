%{
#include "LexBase.h"
#include "stylesXHTML.h"
%}

%option  c++
%option  prefix="css_"
%option  yyclass="CSciLexer<yyFlexLexer>"

 /*
	INITIAL		selectors (top level, nested rules, @keyframes selectors)
	ATTRSEL		attribute selector [name="value" i]
	BLOCK		inside {...}: a declaration (property) or a nested rule / at-rule
	PROP		after the property name, before ':'
	VALUE		the value of a declaration, up to ';' or '}'
	ATRULE		the prelude of an at-rule: @media screen and (...) { or @import "x";
	URL			unquoted url(...)
	COMMENT, SL_COMMENT, STRING, CHAR return to the state they started in

	m_stateExt (saved in the line state):
		bits 0-7:	the {} depth
		bits 8-11:	the state to return to after a comment / string
 */
%x ATTRSEL BLOCK PROP VALUE ATRULE URL COMMENT SL_COMMENT STRING CHAR

DC		[0-9]
HC		[0-9A-Fa-f]
EOL		(\r?\n)
WS		[ \t]
NMSTART	([A-Za-z_\x80-\xFF]|\\[^\r\n])
NMCHAR	([A-Za-z0-9_\x80-\xFF-]|\\[^\r\n])
IDENT	-?{NMSTART}{NMCHAR}*
CUSTOM	--{NMCHAR}*
NUM		({DC}+(\.{DC}+)?|\.{DC}+)([eE][+-]?{DC}+)?
UNIT	([A-Za-z]+|%)
/* the text of a selector up to its '{': not a comment start, strings are skipped (they can contain { ; }) */
LOOK	([^;{}/"'\r\n]|{EOL}|\/[^*;{}]|\"[^"\r\n]*\"|'[^'\r\n]*')

%{

bool isCssKeyword( const char* text );
bool isCssValue( const char* text );

#define DEPTH				(m_stateExt & 0xFF)
#define RET_STATE			((m_stateExt >> 8) & 0xF)
#define SAVE_RET(state)		m_stateExt = (m_stateExt & 0xFF) | ((state) << 8)

// the state after a rule / declaration / at-rule is finished: the content of a block or the top level
#define AFTER_ITEM			(DEPTH ? BLOCK : INITIAL)

#define BLOCK_OPEN()		{ SetStyle(STYLE_CSS_SYMBOL); if( DEPTH < 0xFF ) m_stateExt++; levelIncrease(); BEGIN(BLOCK); }
#define BLOCK_CLOSE()		{ SetStyle(STYLE_CSS_SYMBOL); if( DEPTH ) { m_stateExt--; levelDecrease(); } BEGIN(AFTER_ITEM); }

%}

%%

 /* comments: everywhere except strings and url(...) */
<INITIAL,ATTRSEL,BLOCK,PROP,VALUE,ATRULE>"/*"	SAVE_RET(YY_START); BEGIN(COMMENT); SetStyle(); levelIncrease();
<COMMENT>{
	"*/"				SetStyle(); BEGIN(RET_STATE); levelDecrease();
	[^*\r\n]+			SetStyle();
}

 /* not CSS, but used in SCSS / LESS */
<INITIAL,BLOCK>"//"		SAVE_RET(YY_START); BEGIN(SL_COMMENT); SetStyle();
<SL_COMMENT>{
	[^\r\n]+			SetStyle();
	{EOL}				SetStyle(CSciStyler::styleEOL); BEGIN(RET_STATE);
}

 /* strings */
<INITIAL,ATTRSEL,VALUE,ATRULE,URL>\"	SAVE_RET(YY_START); BEGIN(STRING); SetStyle();
<INITIAL,ATTRSEL,VALUE,ATRULE,URL>'		SAVE_RET(YY_START); BEGIN(CHAR); SetStyle();
<STRING>\"				SetStyle(); BEGIN(RET_STATE);
<CHAR>'					SetStyle(); BEGIN(RET_STATE);
<STRING>[^"\\\r\n]+		SetStyle();
<CHAR>[^'\\\r\n]+		SetStyle();
<STRING,CHAR>{
	\\{EOL}				SetStyle();		// line continuation
	\\.					SetStyle();		// escaped char
	{EOL}				SetStyle(STYLE_CSS_UNQ); BEGIN(RET_STATE);
}

 /* selectors */
<INITIAL>{
	"{"					BLOCK_OPEN();
	"}"					BLOCK_CLOSE();
	";"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(AFTER_ITEM);
	"@"{IDENT}			SetStyle(STYLE_CSS_ATRULE); BEGIN(ATRULE);
	"."{IDENT}			SetStyle(STYLE_CSS_CLASS);
	"#"{NMCHAR}+		SetStyle(STYLE_CSS_ID);
	":"{1,2}{IDENT}		SetStyle(STYLE_CSS_PSEUDO);		// :hover ::before :not( :nth-child(
	"["					SetStyle(STYLE_CSS_SYMBOL); BEGIN(ATTRSEL);
	{IDENT}				SetStyle(STYLE_CSS_SELECTOR);	// element, from / to in @keyframes
	[*&]				SetStyle(STYLE_CSS_SELECTOR);	// universal, nesting selector
	{NUM}(%|[nN])?		SetStyle(STYLE_CSS_NUMBER);		// 50% in @keyframes, 2n+1 in :nth-child()
	[>+~,()|]			SetStyle(STYLE_CSS_SYMBOL);		// combinators
}

<ATTRSEL>{
	"]"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(INITIAL);
	[~|^$*]?=			SetStyle(STYLE_CSS_SYMBOL);
	{IDENT}				SetStyle(STYLE_CSS_ATTR);
}

 /* inside {...} */
<BLOCK>{
	/* a nested rule: a '{' follows before ';' or '}' => it's a selector, not a declaration */
	[^ \t\r\n;{}@/"']{LOOK}*"{"		yyless(0); BEGIN(INITIAL);

	"@"{IDENT}			SetStyle(STYLE_CSS_ATRULE); BEGIN(ATRULE);
	{CUSTOM}			SetStyle(STYLE_CSS_VAR); BEGIN(PROP);
	{IDENT}				if( isCssKeyword(yytext) ) SetStyle(STYLE_CSS_ATTR_KW); else SetStyle(STYLE_CSS_ATTR); BEGIN(PROP);
	":"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(VALUE);
	";"					SetStyle(STYLE_CSS_SYMBOL);
	"{"					BLOCK_OPEN();
	"}"					BLOCK_CLOSE();
}

<PROP>{
	":"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(VALUE);
	";"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(BLOCK);
	"{"					BLOCK_OPEN();
	"}"					BLOCK_CLOSE();
}

<VALUE>{
	";"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(AFTER_ITEM);
	"{"					BLOCK_OPEN();
	"}"					BLOCK_CLOSE();
	"!"{WS}*important	SetStyle(STYLE_CSS_IMPORTANT);
	{CUSTOM}			SetStyle(STYLE_CSS_VAR);			// var(--name)
	[+-]?{NUM}{UNIT}?	SetStyle(STYLE_CSS_NUMBER);			// -5px
	"#"{HC}+			SetStyle(STYLE_CSS_NUMBER);			// color
	{IDENT}				if( isCssValue(yytext) ) SetStyle(STYLE_CSS_VAL_KW); else SetStyle();
}

 /* function: rgb( var( calc( ... */
<VALUE,ATRULE>{
	[uU][rR][lL]\(		SetStyle2( MatchStart(), STYLE_CSS_FUNCTION, MatchEnd()-1, STYLE_CSS_VAL, MatchEnd() ); BEGIN(URL);
	{IDENT}\(			SetStyle2( MatchStart(), STYLE_CSS_FUNCTION, MatchEnd()-1, STYLE_CSS_VAL, MatchEnd() );
}

<URL>{
	")"					SetStyle(STYLE_CSS_VAL); BEGIN(VALUE);
	[^)"' \t\r\n]+		SetStyle();
	{EOL}				SetStyle(STYLE_CSS_UNQ); BEGIN(VALUE);
}

 /* @media screen and (min-width: 600px) { ... }  @import url(x) screen;  @font-face { ... } */
<ATRULE>{
	"{"					BLOCK_OPEN();
	"}"					BLOCK_CLOSE();
	";"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(AFTER_ITEM);
	{IDENT}{WS}*":"		{	// media feature: (min-width: 600px)
		int n = 0;
		while( n < yyleng && yytext[n]!=' ' && yytext[n]!='\t' && yytext[n]!=':' ) n++;
		char ch = yytext[n]; yytext[n] = 0;
		int style = isCssKeyword(yytext) ? STYLE_CSS_ATTR_KW : STYLE_CSS_ATTR;
		yytext[n] = ch;
		SetStyle3( MatchStart(), style, MatchStart()+n, STYLE_CSS, MatchEnd()-1, STYLE_CSS_SYMBOL, MatchEnd() );
	}
	{IDENT}				if( isCssValue(yytext) ) SetStyle(STYLE_CSS_VAL_KW); else SetStyle(STYLE_CSS_VAL);	// screen and not only ...
	{NUM}{UNIT}?		SetStyle(STYLE_CSS_NUMBER);
	[(),:<>=/]			SetStyle(STYLE_CSS_SYMBOL);
}

<*>{
	{EOL}				SetStyle( CSciStyler::styleEOL );
	{WS}+ |
	.					SetStyle();
}

%%

int CSciLexer<yyFlexLexer>::StateToStyle(int nState) {
	switch(nState) {
		case INITIAL:		return STYLE_CSS;
		case ATTRSEL:		return STYLE_CSS;
		case BLOCK:
		case PROP:			return STYLE_CSS_ATTR;
		case VALUE:			return STYLE_CSS_VAL;
		case ATRULE:		return STYLE_CSS;
		case URL:			return STYLE_CSS_URL;
		case COMMENT:
		case SL_COMMENT:	return STYLE_CSS_COMMENT;
		case STRING:		return STYLE_CSS_STRING;
		case CHAR:			return STYLE_CSS_CHAR;
	}
	return 0;
}
