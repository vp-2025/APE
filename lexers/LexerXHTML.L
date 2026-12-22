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
 /* JS (as in LexerJS.L) */
SCRIPT		[sS][cC][rR][iI][pP][tT]
JS_SWC		[A-Za-z_$\x80-\xFF]
JS_WWC		[A-Za-z_$0-9\x80-\xFF]
JS_WORD		{JS_SWC}{JS_WWC}*
DECS		{DC}(_?{DC})*
HEXS		{HC}(_?{HC})*
DEXP		([eE][+-]?{DECS})
JS_SYMB		[-+*/%&|^~<>=!?:;,.]
 /* the first char of a regular expression is not * or / (a comment) */
RECLASS		\[(\\.|[^\]\\\r\n])*\]
REGEXP		\/([^*\/\\\[\r\n]|\\.|{RECLASS})([^\/\\\[\r\n]|\\.|{RECLASS})*\/[dgimsuyv]*

%x COMMENT INTAG STRING STRING2 UNDEF
	// intag CSS states
%x INTAG_CSS_ATTR INTAG_CSS_VALUE
	// CSS states (as in LexerCSS.L): CSS = selectors; CSS .. CSS_URL can be a return state (3 bits, relative to CSS)
%x CSS CSS_ATTRSEL CSS_BLOCK CSS_PROP CSS_VALUE CSS_ATRULE CSS_URL CSS_COMMENT CSS_SL_COMMENT CSS_STRING CSS_CHAR
	// JS states (as in LexerJS.L)
%x JS JS_SLCOMMENT JS_COMMENT JS_DOCCOMMENT JS_STRING JS_CHAR JS_TEMPLATE
	// template {{...}} states
%x TPL TPL_COMMENT TPL_STRING TPL_RAWSTRING TPL_CHAR

%{

/* style ids must match styleHTML in lexerStyles.cpp, the HTML / CSS / JS ones are from stylesXHTML.h */
#define STYLE_TPL				80	// parent: the background
#define STYLE_TPL_TEXT			81
#define STYLE_TPL_DELIM			82	// {{ }} {{- -}}
#define STYLE_TPL_KW			83
#define STYLE_TPL_BUILTIN		84
#define STYLE_TPL_FUNC			85
#define STYLE_TPL_VAR			86	// $x
#define STYLE_TPL_FIELD			87	// .Name
#define STYLE_TPL_STRING		88
#define STYLE_TPL_RAWSTRING		89
#define STYLE_TPL_CHAR			90
#define STYLE_TPL_NUMBER		91
#define STYLE_TPL_COMMENT		92
#define STYLE_TPL_SYMBOL		93
#define STYLE_TPL_UNQ			94

bool isHTMLKeyword( const char* sz ) {
	static CKeywordsIC htmlKW("&nbsp; &amp; &lt; &gt; &quote; &apos; &quot; &curren; &middot;",true);
	return htmlKW.is(sz);
}

bool isCssKeyword( const char* text );
bool isCssValue( const char* text );

/* m_stateExt (saved in the line state):
	bits 0-5:	CSS: the {} depth
	bits 6-8:	CSS: the state to return to after a comment / string (relative to CSS)
	bits 0-7:	JS: the stack of the open ${ } of the templates (CSS and JS are never open at the same time)
	bits 9-14:	the state to return to after a {{...}} action */
#define CSS_DEPTH			(m_stateExt & 0x3F)
#define CSS_RET_STATE		(CSS + ((m_stateExt >> 6) & 0x7))
#define CSS_SAVE_RET(st)	m_stateExt = (m_stateExt & ~0x1C0) | (((st) - CSS) << 6)
#define CSS_RESET()			m_stateExt &= ~0x1FF
// the state after a rule / declaration / at-rule is finished: the content of a block or the top level
#define CSS_AFTER_ITEM		(CSS_DEPTH ? CSS_BLOCK : CSS)
#define CSS_BLOCK_OPEN()	{ SetStyle(STYLE_CSS_SYMBOL); if( CSS_DEPTH < 0x3F ) m_stateExt++; levelIncrease(); BEGIN(CSS_BLOCK); }
#define CSS_BLOCK_CLOSE()	{ SetStyle(STYLE_CSS_SYMBOL); if( CSS_DEPTH ) { m_stateExt--; levelDecrease(); } BEGIN(CSS_AFTER_ITEM); }

// {{...}}: keep the CSS bits of m_stateExt, the state to return to in bits 9-14
#define TPL_ENTER()			m_stateExt = (m_stateExt & 0x1FF) | (YY_START << 9)
#define TPL_RET_STATE		((m_stateExt >> 9) & 0x3F)

/* JS: lexJS.cpp */
bool isJSKeyword( const char* szKW );			// the objects of js_api.txt
bool isJSReserved( const char* sz );			// await break case ...
bool isJSContextKeyword( const char* sz );	// async as from get of set static: keywords only before a name
bool isJSGlobal( const char* sz );			// Array Math JSON console document ...
bool isJSBeforeValue( const char* sz );		// return typeof ...: a regular expression can follow

/* JS: the stack of the open ${ } - the count in bits 0-1, the brace depth inside each level in 3 bits */
#define SUBST_COUNT			(m_stateExt & 3)
#define SUBST_SHIFT(i)		(2 + 3*(i))
#define SUBST_DEPTH(i)		((m_stateExt >> SUBST_SHIFT(i)) & 7)
#define SUBST_MAX			2
#define JS_RESET()			m_stateExt &= ~0x1FF

static CKeywords kwTplBlock( "if range with define block", true );
static CKeywords kwTpl( "else end template break continue nil true false", true );
static CKeywords kwTplBuiltin("and or not len index slice print printf println html js urlquery call eq ne lt le gt ge", true );
static CKeywords kwTplFunc( "inc stripe every3 abx", true );

%}

%%

	int after_tag = INITIAL; // UNDEF, INITIAL or CSS or SCR_JS

%{
	bool bValue = true;						// JS: a value is expected: a '/' starts a regular expression
	bool bDot = false;						// JS: after . or ?. : the next word is a property

	auto setDepth = [&]( int i, int depth ) {
		m_stateExt = (m_stateExt & ~(7 << SUBST_SHIFT(i))) | ((depth & 7) << SUBST_SHIFT(i));
	};

	/* JS: style a word; bCall: '(' follows, bBeforeName: a name (or * # [ { string) follows */
	auto styleWord = [&]( const char* word, bool bCall, bool bBeforeName ) {
		bool bProp = bDot;
		bDot = false;
		if( !bProp && isJSReserved(word) ) {
			SetStyle( STYLE_JS_KW );
			bValue = isJSBeforeValue(word);
			return;
		}
		bValue = false;
		if( !bProp && isJSContextKeyword(word) && bBeforeName ) {
			SetStyle( STYLE_JS_KW );
			bValue = isJSBeforeValue(word);
			return;
		}
		if( bCall )
			SetStyle( STYLE_JS_FUNCTION );
		else if( !bProp && (isJSGlobal(word) || (*word!='#' && isJSKeyword(word))) )
			SetStyle( STYLE_JS_GLOBAL );
		else
			SetStyle( STYLE_JS );
	};
%}

 /* ========================================================================================
 // template action {{...}}: from every HTML / CSS / JS state
 // =======================================================================================*/

<INITIAL,UNDEF,COMMENT,INTAG,STRING,STRING2,INTAG_CSS_ATTR,INTAG_CSS_VALUE,CSS,CSS_ATTRSEL,CSS_BLOCK,CSS_PROP,CSS_VALUE,CSS_ATRULE,CSS_URL,CSS_COMMENT,CSS_SL_COMMENT,CSS_STRING,CSS_CHAR,JS,JS_SLCOMMENT,JS_COMMENT,JS_DOCCOMMENT,JS_STRING,JS_CHAR,JS_TEMPLATE>{
	\{\{			TPL_ENTER(); BEGIN(TPL); SetStyle(STYLE_TPL_DELIM);
	 /* "{{-" trims the spaces before, "{{-3}}" is a number */
	\{\{-/[ \t\r\n]	TPL_ENTER(); BEGIN(TPL); SetStyle(STYLE_TPL_DELIM);
}

<TPL>{
	\}\}		|
	-\}\}		SetStyle(STYLE_TPL_DELIM); BEGIN(TPL_RET_STATE);

	\/\*		BEGIN(TPL_COMMENT); SetStyle(); levelIncrease();
	\"			BEGIN(TPL_STRING); SetStyle();
	`			BEGIN(TPL_RAWSTRING); SetStyle();
	'			BEGIN(TPL_CHAR); SetStyle();

	 /* folding: {{if}} ... {{else if}} ... {{else}} ... {{end}} */
	else{WS}+(if|with)	SetStyle(STYLE_TPL_KW); levelDecrease(); levelIncrease();
	{WORD}		{
		if( kwTplBlock.is(yytext) ) {
			SetStyle(STYLE_TPL_KW); levelIncrease();
		} else if( !strcmp(yytext,"end") ) {
			SetStyle(STYLE_TPL_KW); levelDecrease();
		} else if( !strcmp(yytext,"else") ) {
			SetStyle(STYLE_TPL_KW); levelDecrease(); levelIncrease();
		} else if( kwTpl.is(yytext) )
			SetStyle(STYLE_TPL_KW);
		else if( kwTplBuiltin.is(yytext) )
			SetStyle(STYLE_TPL_BUILTIN);
		else if( kwTplFunc.is(yytext) )
			SetStyle(STYLE_TPL_FUNC);
		else
			SetStyle();
	}

	\${WWC}*	SetStyle(STYLE_TPL_VAR);
	\.{WORD}	|
	\.			SetStyle(STYLE_TPL_FIELD);

	0[xX]{HC}+	|
	-?{DC}+(\.{DC}+)?([eE][+-]?{DC}+)?	SetStyle(STYLE_TPL_NUMBER);

	:=			|
	[()|=,]		SetStyle(STYLE_TPL_SYMBOL);
}

<TPL_COMMENT>{
	\*\/		SetStyle(); BEGIN(TPL); levelDecrease();
}
<TPL_STRING,TPL_CHAR>{
	\\.			SetStyle();
	{EOL}		SetStyle(STYLE_TPL_UNQ); BEGIN(TPL);
}
<TPL_STRING>{
	\"			SetStyle(); BEGIN(TPL);
}
<TPL_CHAR>{
	'			SetStyle(); BEGIN(TPL);
}
 /* a raw string may span lines */
<TPL_RAWSTRING>{
	`			SetStyle(); BEGIN(TPL);
}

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
		if( !strcmpi(pText,"script") ) {
			after_tag = JS;
			JS_RESET();
		}
		else
		if( !strcmpi(pText,"style") ) {
			after_tag = CSS;
			CSS_RESET();
		}
	}

<INITIAL,UNDEF>\<\/{SPACE}{TAG_NAME} {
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
 // JS: the rules of LexerJS.L (keywords, globals, functions, numbers, regexp, templates ...)
 // ========================================================================================*/

 /* </script> ends the JS everywhere, even inside a comment / string (as the browser does) */
<JS,JS_SLCOMMENT,JS_COMMENT,JS_DOCCOMMENT,JS_STRING,JS_CHAR,JS_TEMPLATE>\<\/{SPACE}{SCRIPT}/[^A-Za-z_0-9-]	{
		// close the folds of the unclosed comment and of the open template substitutions
		if( YY_START == JS_COMMENT || YY_START == JS_DOCCOMMENT ) levelDecrease();
		for( int i = SUBST_COUNT; i > 0; i-- ) levelDecrease();
		JS_RESET();
		char* pText = yytext;
		pText += 2;
		BEGIN(INTAG);
		SetStyle2( MatchStart(), STYLE_SYMBOL, MatchStart()+(pText-yytext), STYLE_TAG_NAME, MatchEnd() );
		levelDecrease();
		after_tag = INITIAL;
	}

<JS>{
	"//<![CDATA["			BEGIN(JS_SLCOMMENT); SetStyle(STYLE_JS_COMMENT); levelIncrease();
	"//]]>"					BEGIN(JS_SLCOMMENT); SetStyle(STYLE_JS_COMMENT); levelDecrease();
	"//"					BEGIN(JS_SLCOMMENT); SetStyle(STYLE_JS_COMMENT);
	"/**"/[^/]				BEGIN(JS_DOCCOMMENT); SetStyle(STYLE_JS_DOCCOMMENT); levelIncrease();
	"/*"					BEGIN(JS_COMMENT); SetStyle(STYLE_JS_COMMENT); levelIncrease();

	{REGEXP}				{
		if( bValue ) {
			int n = yyleng;							// the flags after the last '/'
			while( yytext[n-1] != '/' ) n--;
			SetStyle2( MatchStart(), STYLE_JS_REGEXP, MatchStart()+n, STYLE_JS_REGEXP_BOLD, MatchEnd() );
			bValue = false;
		} else {
			yyless( 1 );
			SetStyle( STYLE_JS_SYMBOL );
			bValue = true;
		}
		bDot = false;
	}

	\'						BEGIN(JS_CHAR); SetStyle(STYLE_JS_CHAR); bDot = false;
	\"						BEGIN(JS_STRING); SetStyle(STYLE_JS_STRING); bDot = false;
	`						BEGIN(JS_TEMPLATE); SetStyle(STYLE_JS_TEMPLATE); bDot = false;

	"@"{JS_WORD}(\.{JS_WORD})*	SetStyle(STYLE_JS_DECORATOR); bValue = false;

	 /* a function name: name( or name ( - the ( is styled by the rule below */
	"#"?{JS_WORD}{WS}*"("	{
		int n = 0;
		while( n < yyleng && yytext[n]!=' ' && yytext[n]!='\t' && yytext[n]!='(' ) n++;
		yyless( n );
		// if( for( function( stay keywords, also async () => ...
		bool bCall = !isJSReserved(yytext) && (bDot || strcmp(yytext, "async") != 0);
		styleWord( yytext, bCall, !bCall );	// async ( : a keyword
	}
	 /* a word before a name: get size() - the name is styled by the next rule */
	"#"?{JS_WORD}{WS}+[A-Za-z_$#*\[{"'`\x80-\xFF]	{
		int n = 0;
		while( yytext[n]!=' ' && yytext[n]!='\t' ) n++;
		yyless( n );
		styleWord( yytext, false, true );
	}
	"#"?{JS_WORD}			styleWord( yytext, false, false );

	 /* numbers - "n" makes a BigInt */
	0[xX]{HEXS}n?			|
	0[oO][0-7](_?[0-7])*n?	|
	0[bB][01](_?[01])*n?	|
	{DECS}n					|
	{DECS}(\.{DECS}?)?{DEXP}?	|
	\.{DECS}{DEXP}?			SetStyle(STYLE_JS_NUMBER); bValue = false; bDot = false;

	"{"						{
		SetStyle(STYLE_JS_SYMBOL);
		levelIncrease();
		if( SUBST_COUNT > 0 && SUBST_DEPTH(SUBST_COUNT-1) < 7 )
			setDepth( SUBST_COUNT-1, SUBST_DEPTH(SUBST_COUNT-1) + 1 );
		bValue = true; bDot = false;
	}
	"}"						{
		levelDecrease();
		if( SUBST_COUNT > 0 && SUBST_DEPTH(SUBST_COUNT-1) == 0 ) {	// the end of ${ }: the template goes on
			m_stateExt--;
			BEGIN(JS_TEMPLATE);
			SetStyle(STYLE_JS_SUBST);
		} else {
			if( SUBST_COUNT > 0 )
				setDepth( SUBST_COUNT-1, SUBST_DEPTH(SUBST_COUNT-1) - 1 );
			SetStyle(STYLE_JS_SYMBOL);
		}
		bValue = false; bDot = false;
	}
	[(\[]					SetStyle(STYLE_JS_SYMBOL); levelIncrease(); bValue = true; bDot = false;
	[)\]]					SetStyle(STYLE_JS_SYMBOL); levelDecrease(); bValue = false; bDot = false;

	"?."					SetStyle(STYLE_JS_SYMBOL); bDot = true;	/* optional chaining: a?.b */
	"..."					SetStyle(STYLE_JS_SYMBOL); bValue = true; bDot = false;	/* spread */
	"."						SetStyle(STYLE_JS_SYMBOL); bDot = true;
	"++"|"--"				SetStyle(STYLE_JS_SYMBOL);			/* i++ / x - doesn't change, what is expected */
	{JS_SYMB}				SetStyle(STYLE_JS_SYMBOL); bValue = true; bDot = false;

	{WS}+					SetStyle();
}

 /* the runs stop at '{' ({{...}}) and '<' (</script>) */
<JS_SLCOMMENT>{
	[^{<\r\n]+				SetStyle();
	{EOL}					BEGIN(JS); SetStyle(STYLE_JS_COMMENT);
}

<JS_COMMENT>{
	"*/"					SetStyle(); BEGIN(JS); levelDecrease();
	[^*{<\r\n]+				|
	"*"						SetStyle();
}

<JS_DOCCOMMENT>{
	"*/"					SetStyle(); BEGIN(JS); levelDecrease();
	"@"[A-Za-z]+			SetStyle(STYLE_JS_DOCTAG);			/* @param @returns ... */
	\{[^{}\r\n]*\}			SetStyle(STYLE_JS_DOCTAG);			/* {type} */
	[^*@{<\r\n]+			SetStyle();
}

<JS_CHAR>{
	\'						SetStyle(); BEGIN(JS); bValue = false;
	[^'\\{<\r\n]+			SetStyle();
}

<JS_STRING>{
	\"						SetStyle(); BEGIN(JS); bValue = false;
	[^"\\{<\r\n]+			SetStyle();
}

<JS_STRING,JS_CHAR>{
	\\{EOL}					SetStyle();				/* the string goes on at the next line */
	\\.						SetStyle();
	 /* the string is not closed at the end of the line */
	{EOL}					SetStyle(STYLE_JS_UNQ); BEGIN(JS); bValue = false;
}

<JS_TEMPLATE>{
	`						SetStyle(); BEGIN(JS); bValue = false;
	"${"					{
		if( SUBST_COUNT < SUBST_MAX ) {
			setDepth( SUBST_COUNT, 0 );
			m_stateExt++;
			BEGIN(JS);
			SetStyle(STYLE_JS_SUBST);
			levelIncrease();
			bValue = true;
		} else
			SetStyle();				// too deep: stays text of the template
	}
	\\(.|{EOL})				SetStyle();
	[^`$\\{<\r\n]+			|
	"$"						SetStyle();
}

 /* ========================================================================================
 // default rule
 // ========================================================================================*/

 /* the CSS / JS blocks are EOL filled: the line end gets the style of the block */
<CSS,CSS_ATTRSEL,CSS_BLOCK,CSS_PROP,CSS_VALUE,CSS_ATRULE,CSS_COMMENT,JS,JS_COMMENT,JS_DOCCOMMENT,JS_TEMPLATE>{EOL}	SetStyle();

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
		case JS_DOCCOMMENT:	return STYLE_JS_DOCCOMMENT;
		case JS_STRING:		return STYLE_JS_STRING;
		case JS_CHAR:		return STYLE_JS_CHAR;
		case JS_TEMPLATE:	return STYLE_JS_TEMPLATE;
// template
		case TPL:			return STYLE_TPL_TEXT;
		case TPL_COMMENT:	return STYLE_TPL_COMMENT;
		case TPL_STRING:	return STYLE_TPL_STRING;
		case TPL_RAWSTRING:	return STYLE_TPL_RAWSTRING;
		case TPL_CHAR:		return STYLE_TPL_CHAR;
	}
	return 0;
}
