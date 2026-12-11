%{
#include "LexBase.h"
#include "stylesXHTML.h"
%}

%option  c++
%option  prefix="xhtml_"
%option  yyclass="CSciLexer<yyFlexLexer>"

SWC			[A-Za-z_]
WWC			[A-Za-z_0-9]
OC			[0-7]
DC			[0-9]
HC			[0-9A-Fa-f]
EOL			(\r?\n)
WS			[ \t]
SPACE		{WS}*
WORD		{SWC}{WWC}*
TAG_NAME	[A-Za-z_0-9][A-Za-z_0-9-]*
ATTR_NAME	{TAG_NAME}
HTMX_ATTR	(data-)?hx-[A-Za-z_0-9:.-]*
SYMB		[()\[\]{}<>~@#$%^&|_+\-*=\/\\`.,:;!?]
STYLE		[sS][tT][yY][lL][eE]
	// without "', esc - []-\/
 /* CSS (as in LexerCSS.L) */
NMSTART		([A-Za-z_\x80-\xFF]|\\[^\r\n])
NMCHAR		([A-Za-z0-9_\x80-\xFF-]|\\[^\r\n])
IDENT		-?{NMSTART}{NMCHAR}*
CUSTOM		--{NMCHAR}*
NUM			({DC}+(\.{DC}+)?|\.{DC}+)([eE][+-]?{DC}+)?
UNIT		([A-Za-z]+|%)
 /* the text of a CSS selector up to its '{': no comment start, no '<' (</style>); strings and {{...}} are skipped */
LOOK		([^;{}/"'<\r\n]|{EOL}|\/[^*;{}<]|\"[^"\r\n]*\"|'[^'\r\n]*'|\{\{([^}\r\n]|\}[^}\r\n])*\}\})

%x COMMENT INTAG STRING STRING2 UNDEF
	// intag CSS states
%x INTAG_CSS_ATTR INTAG_CSS_VALUE
	// CSS states (as in LexerCSS.L): CSS = selectors; CSS .. CSS_URL can be a return state (3 bits, relative to CSS)
%x CSS CSS_ATTRSEL CSS_BLOCK CSS_PROP CSS_VALUE CSS_ATRULE CSS_URL CSS_COMMENT CSS_SL_COMMENT CSS_STRING CSS_CHAR
	// JS States
%x JS JS_SLCOMMENT JS_COMMENT JS_STRING JS_CHAR JS_REGEXP

%{

bool isHTMLKeyword( const char* pText );	// lexCSS.cpp

bool isCssKeyword( const char* text );
bool isCssValue( const char* text );

/* m_stateExt (saved in the line state):
	bits 0-5:	the CSS {} depth
	bits 6-8:	the CSS state to return to after a comment / string (relative to CSS)
	bits 9-14:	LexerGoTpl: the state to return to after a {{...}} action */
#define CSS_DEPTH			(m_stateExt & 0x3F)
#define CSS_RET_STATE		(CSS + ((m_stateExt >> 6) & 0x7))
#define CSS_SAVE_RET(st)	m_stateExt = (m_stateExt & ~0x1C0) | (((st) - CSS) << 6)
#define CSS_RESET()			m_stateExt &= ~0x1FF
// the state after a rule / declaration / at-rule is finished: the content of a block or the top level
#define CSS_AFTER_ITEM		(CSS_DEPTH ? CSS_BLOCK : CSS)
#define CSS_BLOCK_OPEN()	{ SetStyle(STYLE_CSS_SYMBOL); if( CSS_DEPTH < 0x3F ) m_stateExt++; levelIncrease(); BEGIN(CSS_BLOCK); }
#define CSS_BLOCK_CLOSE()	{ SetStyle(STYLE_CSS_SYMBOL); if( CSS_DEPTH ) { m_stateExt--; levelDecrease(); } BEGIN(CSS_AFTER_ITEM); }

extern bool g_isJSRegExp;
bool isJSKeyword( const char* szKW );

%}

%%

	int after_tag = INITIAL; // UNDEF, INITIAL or CSS or SCR_JS

 /* ========================================================================================
 // comment
 // =======================================================================================*/

<INITIAL,UNDEF>{
	\<!--		BEGIN(COMMENT); SetStyle(); levelIncrease();
}
<COMMENT>{
	-->			SetStyle(); BEGIN(INITIAL); levelDecrease();
}

<INITIAL,UNDEF>\<!{SPACE}{TAG_NAME}		{
		SetStyle2( MatchStart(), STYLE_SYMBOL, MatchStart()+2, STYLE_TAG_NAME, MatchEnd() );
		BEGIN(INTAG);
}

<INITIAL,UNDEF>\<\??{SPACE}{TAG_NAME}	{
		char* pText = yytext;
		pText++;
		if( *pText=='!' ) pText++;
		BEGIN(INTAG);
		SetStyle2( MatchStart(), STYLE_SYMBOL, MatchStart()+(pText-yytext), STYLE_TAG_NAME, MatchEnd() );
		levelIncrease();
		after_tag = INITIAL;
		if( !strcmpi(pText,"script") )
			after_tag = JS;
		else
		if( !strcmpi(pText,"style") ) {
			after_tag = CSS;
			CSS_RESET();
		}
	}

<INITIAL,UNDEF,JS>\<\/{SPACE}{TAG_NAME} {
		char* pText = yytext;
		pText += 2;
		BEGIN(INTAG);
		SetStyle2( MatchStart(), STYLE_SYMBOL, MatchStart()+(pText-yytext), STYLE_TAG_NAME, MatchEnd() );
		levelDecrease();
		after_tag = INITIAL;
	}

<INTAG>{STYLE}{SPACE}={SPACE}\"	{
									SetStyle3( MatchStart(), STYLE_TAG_ATTR, MatchStart()+5, STYLE_SYMBOL, MatchEnd()-1, STYLE_CSS_SYMBOL, MatchEnd() );
									BEGIN(INTAG_CSS_ATTR);
								}

 /* style="color: red; margin: -.5em !important; --x: var(--y)" */
<INTAG_CSS_ATTR,INTAG_CSS_VALUE>\"	SetStyle(STYLE_CSS_SYMBOL); BEGIN(INTAG);
<INTAG_CSS_ATTR>{
	":"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(INTAG_CSS_VALUE);
	";"					SetStyle(STYLE_CSS_SYMBOL);
	{CUSTOM}			SetStyle(STYLE_CSS_VAR);
	{IDENT}				if( isCssKeyword(yytext) ) SetStyle(STYLE_CSS_ATTR_KW); else SetStyle();
}
<INTAG_CSS_VALUE>{
	";"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(INTAG_CSS_ATTR);
	"!"{WS}*important	SetStyle(STYLE_CSS_IMPORTANT);
	{CUSTOM}			SetStyle(STYLE_CSS_VAR);
	[+-]?{NUM}{UNIT}?	SetStyle(STYLE_CSS_NUMBER);
	"#"{HC}+			SetStyle(STYLE_CSS_NUMBER);
	{IDENT}\(			SetStyle2( MatchStart(), STYLE_CSS_FUNCTION, MatchEnd()-1, STYLE_CSS_VAL, MatchEnd() );
	'[^'"{\r\n]*'		SetStyle(STYLE_CSS_CHAR);
	{IDENT}				if( isCssValue(yytext) ) SetStyle(STYLE_CSS_VAL_KW); else SetStyle();
}

<INTAG>{
	{HTMX_ATTR}	SetStyle( STYLE_TAG_HTMX );
	{ATTR_NAME}	SetStyle( STYLE_TAG_ATTR );
	={SPACE}[0-9]+	|
	={SPACE}#[0-9a-fA-F]+	{
		SetStyle2( MatchStart(), STYLE_SYMBOL, MatchStart()+1, STYLE_TAG_NUMBER, MatchEnd() );
	}
	={SPACE}[a-zA-Z0-9_][a-zA-Z0-9_%]*	{
		SetStyle2( MatchStart(), STYLE_SYMBOL, MatchStart()+1, STYLE_TAG_TEXT, MatchEnd() );
	}
	=			SetStyle(STYLE_SYMBOL);
	\"			BEGIN(STRING); SetStyle();
	\'			BEGIN(STRING2);	SetStyle();
	>			SetStyle(STYLE_SYMBOL); BEGIN(after_tag);
	 /* the line of <style> / <script> is not EOL filled */
	>{EOL}		SetStyle2( MatchStart(), STYLE_SYMBOL, MatchStart()+1, CSciStyler::styleEOL, MatchEnd() ); BEGIN(after_tag);
	\?>			SetStyle(STYLE_SYMBOL); BEGIN(after_tag); levelDecrease();
	\/>			SetStyle(STYLE_SYMBOL); BEGIN(after_tag); levelDecrease();
}

<STRING>{
	{EOL}		SetStyle(STYLE_STRING_UNQ); BEGIN(after_tag);
	\"			SetStyle(); BEGIN(INTAG);
}
<STRING2>{
	{EOL}		SetStyle(STYLE_STRING_UNQ); BEGIN(after_tag);
	\'			SetStyle(); BEGIN(INTAG);
}

<INITIAL>{
	&[a-zA-Z0-9]+; if( isHTMLKeyword(yytext) ) SetStyle(STYLE_KW); else SetStyle();
}

 /* ========================================================================================
 // CSS: the rules of LexerCSS.L (selectors, at-rules, nested rules, functions ...)
 // ========================================================================================*/

 /* </style> ends the CSS everywhere, even inside a comment / string (as the browser does) */
<CSS,CSS_ATTRSEL,CSS_BLOCK,CSS_PROP,CSS_VALUE,CSS_ATRULE,CSS_URL,CSS_COMMENT,CSS_SL_COMMENT,CSS_STRING,CSS_CHAR>\<\/{SPACE}{STYLE}/[^A-Za-z_0-9-]	{
		// close the folds of the unclosed comment / blocks
		if( YY_START == CSS_COMMENT ) levelDecrease();
		for( int i = CSS_DEPTH; i > 0; i-- ) levelDecrease();
		CSS_RESET();
		char* pText = yytext;
		pText += 2;
		BEGIN(INTAG);
		SetStyle2( MatchStart(), STYLE_SYMBOL, MatchStart()+(pText-yytext), STYLE_TAG_NAME, MatchEnd() );
		levelDecrease();
		after_tag = INITIAL;
	}

 /* comments: everywhere except strings and url(...) */
<CSS,CSS_ATTRSEL,CSS_BLOCK,CSS_PROP,CSS_VALUE,CSS_ATRULE>"/*"	CSS_SAVE_RET(YY_START); BEGIN(CSS_COMMENT); SetStyle(); levelIncrease();
<CSS_COMMENT>{
	"*/"				SetStyle(); BEGIN(CSS_RET_STATE); levelDecrease();
	[^*<{\r\n]+			SetStyle();
}

 /* not CSS, but used in SCSS / LESS */
<CSS,CSS_BLOCK>"//"		CSS_SAVE_RET(YY_START); BEGIN(CSS_SL_COMMENT); SetStyle();
<CSS_SL_COMMENT>{
	[^<{\r\n]+			SetStyle();
	{EOL}				SetStyle(); BEGIN(CSS_RET_STATE);
}

 /* strings */
<CSS,CSS_ATTRSEL,CSS_VALUE,CSS_ATRULE,CSS_URL>\"	CSS_SAVE_RET(YY_START); BEGIN(CSS_STRING); SetStyle();
<CSS,CSS_ATTRSEL,CSS_VALUE,CSS_ATRULE,CSS_URL>'		CSS_SAVE_RET(YY_START); BEGIN(CSS_CHAR); SetStyle();
<CSS_STRING>\"			SetStyle(); BEGIN(CSS_RET_STATE);
<CSS_CHAR>'				SetStyle(); BEGIN(CSS_RET_STATE);
<CSS_STRING>[^"\\<{\r\n]+	SetStyle();
<CSS_CHAR>[^'\\<{\r\n]+		SetStyle();
<CSS_STRING,CSS_CHAR>{
	\\{EOL}				SetStyle();		// line continuation
	\\.					SetStyle();		// escaped char
	{EOL}				SetStyle(STYLE_CSS_UNQ); BEGIN(CSS_RET_STATE);
}

 /* selectors */
<CSS>{
	"{"					CSS_BLOCK_OPEN();
	"}"					CSS_BLOCK_CLOSE();
	";"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(CSS_AFTER_ITEM);
	"@"{IDENT}			SetStyle(STYLE_CSS_ATRULE); BEGIN(CSS_ATRULE);
	"."{IDENT}			SetStyle(STYLE_CSS_CLASS);
	"#"{NMCHAR}+		SetStyle(STYLE_CSS_ID);
	":"{1,2}{IDENT}		SetStyle(STYLE_CSS_PSEUDO);		// :hover ::before :not( :nth-child(
	"["					SetStyle(STYLE_CSS_SYMBOL); BEGIN(CSS_ATTRSEL);
	{IDENT}				SetStyle(STYLE_CSS_SELECTOR);	// element, from / to in @keyframes
	[*&]				SetStyle(STYLE_CSS_SELECTOR);	// universal, nesting selector
	{NUM}(%|[nN])?		SetStyle(STYLE_CSS_NUMBER);		// 50% in @keyframes, 2n+1 in :nth-child()
	[>+~,()|]			SetStyle(STYLE_CSS_SYMBOL);		// combinators
}

<CSS_ATTRSEL>{
	"]"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(CSS);
	[~|^$*]?=			SetStyle(STYLE_CSS_SYMBOL);
	{IDENT}				SetStyle(STYLE_CSS_ATTR);
}

 /* inside {...} */
<CSS_BLOCK>{
	/* a nested rule: a '{' (not "{{") follows before ';' or '}' => it's a selector, not a declaration */
	[^ \t\r\n;{}@/"'<]{LOOK}*"{"/[^{]	yyless(0); BEGIN(CSS);

	"@"{IDENT}			SetStyle(STYLE_CSS_ATRULE); BEGIN(CSS_ATRULE);
	{CUSTOM}			SetStyle(STYLE_CSS_VAR); BEGIN(CSS_PROP);
	{IDENT}				if( isCssKeyword(yytext) ) SetStyle(STYLE_CSS_ATTR_KW); else SetStyle(STYLE_CSS_ATTR); BEGIN(CSS_PROP);
	":"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(CSS_VALUE);
	";"					SetStyle(STYLE_CSS_SYMBOL);
	"{"					CSS_BLOCK_OPEN();
	"}"					CSS_BLOCK_CLOSE();
}

<CSS_PROP>{
	":"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(CSS_VALUE);
	";"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(CSS_BLOCK);
	"{"					CSS_BLOCK_OPEN();
	"}"					CSS_BLOCK_CLOSE();
}

<CSS_VALUE>{
	";"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(CSS_AFTER_ITEM);
	"{"					CSS_BLOCK_OPEN();
	"}"					CSS_BLOCK_CLOSE();
	"!"{WS}*important	SetStyle(STYLE_CSS_IMPORTANT);
	{CUSTOM}			SetStyle(STYLE_CSS_VAR);			// var(--name)
	[+-]?{NUM}{UNIT}?	SetStyle(STYLE_CSS_NUMBER);			// -5px
	"#"{HC}+			SetStyle(STYLE_CSS_NUMBER);			// color
	{IDENT}				if( isCssValue(yytext) ) SetStyle(STYLE_CSS_VAL_KW); else SetStyle();
}

 /* function: rgb( var( calc( ... */
<CSS_VALUE,CSS_ATRULE>{
	[uU][rR][lL]\(		SetStyle2( MatchStart(), STYLE_CSS_FUNCTION, MatchEnd()-1, STYLE_CSS_VAL, MatchEnd() ); BEGIN(CSS_URL);
	{IDENT}\(			SetStyle2( MatchStart(), STYLE_CSS_FUNCTION, MatchEnd()-1, STYLE_CSS_VAL, MatchEnd() );
}

<CSS_URL>{
	")"					SetStyle(STYLE_CSS_VAL); BEGIN(CSS_VALUE);
	[^)"'<{ \t\r\n]+	SetStyle();
	{EOL}				SetStyle(STYLE_CSS_UNQ); BEGIN(CSS_VALUE);
}

 /* @media screen and (min-width: 600px) { ... }  @import url(x) screen;  @font-face { ... } */
<CSS_ATRULE>{
	"{"					CSS_BLOCK_OPEN();
	"}"					CSS_BLOCK_CLOSE();
	";"					SetStyle(STYLE_CSS_SYMBOL); BEGIN(CSS_AFTER_ITEM);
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

 /* ========================================================================================
 // JS
 // ========================================================================================*/

<JS>{
	\/\/\<!\[CDATA\[	BEGIN(JS_SLCOMMENT); SetStyle(); levelIncrease();
	\/\/\]\]\>			BEGIN(JS_SLCOMMENT); SetStyle(); levelDecrease();

	\/\/		BEGIN(JS_SLCOMMENT); SetStyle();
	\/\*		BEGIN(JS_COMMENT); SetStyle(); levelIncrease();
	\/			if( g_isJSRegExp ) { BEGIN(JS_REGEXP); SetStyle(); } else SetStyle(STYLE_JS_SYMBOL);
	\"			BEGIN(JS_STRING); SetStyle();
	'			BEGIN(JS_CHAR); SetStyle();

	{WORD}		if( isJSKeyword(yytext) ) SetStyle( STYLE_JS_KW ); else SetStyle();
	[0-9]+		SetStyle(STYLE_JS_NUMBER);

	/* folding */
	[{}]		SetStyle(STYLE_JS_SYMBOL);	if( *yytext=='{' ) levelIncrease(); else levelDecrease();

	/* folding */
	[\(\)]		SetStyle(STYLE_JS_SYMBOL);	if( *yytext=='(' ) levelIncrease(); else { levelDecrease(); g_isJSRegExp=false; }

	/* folding */
	[\[\]]		SetStyle(STYLE_JS_SYMBOL);		if( *yytext=='[' ) levelIncrease(); else levelDecrease();

	{SYMB}		SetStyle(STYLE_JS_SYMBOL);
}

<JS_SLCOMMENT>{
	{EOL}	BEGIN(JS); SetStyle( STYLE_JS_COMMENT );
}
<JS_COMMENT>{
	\*\/	SetStyle(); BEGIN(JS); levelDecrease();
}
<JS_STRING,JS_CHAR>{
	/*escaped symbols*/
	\\[abfnrtv'"\/\\?] |
	\\u	|				// for JS unicode : \u04AF
	\\{OC}{OC}?{OC}? |
	\\[xX]{HC}{HC}		SetStyle();

	/*invalid escaped symbol*/
	\\.					SetStyle(CSciStyler::styleInvalidText);

	{EOL}	SetStyle(STYLE_JS_UNQ); BEGIN(JS);
}
<JS_STRING>{
	\\{EOL}	SetStyle(); BEGIN(JS);
	\"		SetStyle(); BEGIN(JS);
}
<JS_CHAR>{
	'		SetStyle(); BEGIN(JS);
}
<JS_REGEXP>{
	\\\\	SetStyle();  // "\\" escaped backslash
	\\\/	SetStyle();
	\[(\\.|[^\]\\\r\n])*\]	SetStyle(); // char class [^/] : '/' inside [] does not end regexp
	\/[dgimsuyv]+	SetStyle2( MatchStart(), STYLE_JS_REGEXP, MatchStart()+1, STYLE_JS_REGEXP_BOLD, MatchEnd() ); BEGIN(JS);
	\/		SetStyle(); BEGIN(JS);
	{EOL}	SetStyle(STYLE_JS_UNQ); BEGIN(JS);
}

 /* ========================================================================================
 // default rule
 // ========================================================================================*/

 /* the CSS / JS blocks are EOL filled: the line end gets the style of the block */
<CSS,CSS_ATTRSEL,CSS_BLOCK,CSS_PROP,CSS_VALUE,CSS_ATRULE,CSS_COMMENT,JS,JS_COMMENT>{EOL}	SetStyle();

<*>{
	{EOL}						SetStyle( CSciStyler::styleEOL );
	.		SetStyle();
}

%%

int CSciLexer<yyFlexLexer>::StateToStyle(int nState) {
	switch(nState) {
		case INITIAL:	return STYLE_TEXT;
		case COMMENT:	return STYLE_COMMENT;
		case STRING:	return STYLE_TAG_STRING;
		case STRING2:	return STYLE_TAG_STRING2;
		case INTAG:		return STYLE_TAG_TEXT;
		case UNDEF:		return STYLE_UNDEF;
		case INTAG_CSS_ATTR: return STYLE_CSS_ATTR;
		case INTAG_CSS_VALUE: return STYLE_CSS_VAL;
// CSS
		case CSS:
		case CSS_ATTRSEL:
		case CSS_ATRULE:	return STYLE_CSS;
		case CSS_BLOCK:
		case CSS_PROP:		return STYLE_CSS_ATTR;
		case CSS_VALUE:		return STYLE_CSS_VAL;
		case CSS_URL:		return STYLE_CSS_URL;
		case CSS_COMMENT:
		case CSS_SL_COMMENT:	return STYLE_CSS_COMMENT;
		case CSS_STRING:	return STYLE_CSS_STRING;
		case CSS_CHAR:		return STYLE_CSS_CHAR;
// JS
		case JS:			return STYLE_JS;
		case JS_SLCOMMENT:
		case JS_COMMENT:	return STYLE_JS_COMMENT;
		case JS_STRING:		return STYLE_JS_STRING;
		case JS_CHAR:		return STYLE_JS_CHAR;
		case JS_REGEXP:		return STYLE_JS_REGEXP;
	}
	return 0;
}
