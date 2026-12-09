%{
/******************************************************************************
*		JavaScript: *.js *.mjs *.cjs
*
*   keywords, the global objects and functions, function names: name( ,
*   @decorators, numbers (0x 0o 0b, 1_000, 10n, .5e-3), 'strings' "strings",
*   `template ${literals}` - also nested, /regular expressions/flags,
*   // comments, /* comments * /, /** doc comments * / with @tags, #!shebang
*
*   a '/' starts a regular expression where a value is expected: at the start,
*   after an operator, ( , [ , { or a keyword like return - else it divides.
*   after '.' or '?.' a word is a property: obj.get() obj.default obj.Math
*   folding: { } ( ) [ ] and the multi-line comments
*
*   m_stateExt (saved in the line state): the open ${ } of templates, a stack of
*   3 levels - the count in bits 0..1, the brace depth inside each level in 4 bits
*
*   style ids must match styleJS[] in lexerStyles.cpp; comment 2, symbol 3,
*   strings 4 & 5 are used by isJSCode() / isJSSkipStyle() / fillFuncs_int()
******************************************************************************/
#include "LexBase.h"
%}

%option  c++
%option  prefix="js_"
%option  yyclass="CSciLexer<yyFlexLexer>"

%x COMMENT DOCCOMMENT SQ DQ TEMPLATE

SWC		[A-Za-z_$\x80-\xFF]
WWC		[A-Za-z_$0-9\x80-\xFF]
DC		[0-9]
HC		[0-9A-Fa-f]
EOL		(\r?\n)
WS		[ \t]
WORD	{SWC}{WWC}*
DECS	{DC}(_?{DC})*
HEXS	{HC}(_?{HC})*
DEXP	([eE][+-]?{DECS})
SYMB	[-+*/%&|^~<>=!?:;,.]

 /* the first char of a regular expression is not * or / (a comment) */
RECLASS	\[(\\.|[^\]\\\r\n])*\]
REGEXP	\/([^*\/\\\[\r\n]|\\.|{RECLASS})([^\/\\\[\r\n]|\\.|{RECLASS})*\/[dgimsuyv]*

%{

#define STYLE_TEXT			0
#define STYLE_KEYWORD		1
#define STYLE_COMMENT		2
#define STYLE_SYMBOL		3
#define STYLE_STRING		4		// "..."
#define STYLE_CHAR			5		// '...'
#define STYLE_NUMBER		6
#define STYLE_DECORATOR		7
#define STYLE_UNQ			8
#define STYLE_GLOBAL		9		// Math JSON console document ...
#define STYLE_REGEXP		10
#define STYLE_REGEXP_FLAGS	11
#define STYLE_TEMPLATE		12
#define STYLE_SUBST			13		// ${ }
#define STYLE_DOCCOMMENT	14
#define STYLE_DOCTAG		15		// @param in /** */
#define STYLE_FUNCTION		16		// name(

bool isJSKeyword( const char* szKW );	// the objects of js_api.txt

static CKeywords kwJS(
	"await break case catch class const continue debugger default delete do else "
	"export extends false finally for function if import in instanceof let new null "
	"return super switch this throw true try typeof var void while with yield "
	"enum", true );

/* keywords only before a name, * # [ { or a string: get size(), static #x, for( k of arr ), from "x"
   - else names: { get: 1 }, obj.get(), let of = 1 */
static CKeywords kwContext( "async as from get of set static", true );

static CKeywords kwGlobal(
	"Array ArrayBuffer AggregateError Atomics BigInt BigInt64Array BigUint64Array Boolean "
	"DataView Date Error EvalError FinalizationRegistry Float32Array Float64Array Function "
	"Generator Infinity Int8Array Int16Array Int32Array Intl Iterator JSON Map Math NaN "
	"Number Object Promise Proxy RangeError ReferenceError Reflect RegExp Set "
	"SharedArrayBuffer String Symbol SyntaxError TypeError URIError Uint8Array "
	"Uint8ClampedArray Uint16Array Uint32Array WeakMap WeakRef WeakSet "
	"undefined arguments globalThis console document window navigator location history "
	"localStorage sessionStorage process module exports require __dirname __filename "
	"decodeURI decodeURIComponent encodeURI encodeURIComponent eval isFinite isNaN "
	"parseFloat parseInt setTimeout setInterval clearTimeout clearInterval "
	"queueMicrotask structuredClone fetch alert confirm prompt", true );

/* the regular expression is allowed after these keywords - else after a word it divides */
static CKeywords kwBeforeValue(
	"return typeof instanceof in of new delete void throw case do else yield await", true );

/* m_stateExt: the stack of the open ${ } */
#define SUBST_COUNT			(m_stateExt & 3)
#define SUBST_SHIFT(i)		(2 + 4*(i))
#define SUBST_DEPTH(i)		((m_stateExt >> SUBST_SHIFT(i)) & 0xF)
#define SUBST_MAX			3
%}

%%

%{
	bool bValue = true;						// a value is expected: a '/' starts a regular expression
	bool bDot = false;						// after . or ?. : the next word is a property

	auto setDepth = [&]( int i, int depth ) {
		m_stateExt = (m_stateExt & ~(0xF << SUBST_SHIFT(i))) | ((depth & 0xF) << SUBST_SHIFT(i));
	};

	/* style a word; bCall: '(' follows, bBeforeName: a name (or * # [ { string) follows */
	auto styleWord = [&]( const char* word, bool bCall, bool bBeforeName ) {
		bool bProp = bDot;
		bDot = false;
		if( !bProp && kwJS.is(word) ) {
			SetStyle( STYLE_KEYWORD );
			bValue = kwBeforeValue.is(word);
			return;
		}
		bValue = false;
		if( !bProp && kwContext.is(word) && bBeforeName ) {
			SetStyle( STYLE_KEYWORD );
			bValue = kwBeforeValue.is(word);
			return;
		}
		if( bCall )
			SetStyle( STYLE_FUNCTION );
		else if( !bProp && (kwGlobal.is(word) || (*word!='#' && isJSKeyword(word))) )
			SetStyle( STYLE_GLOBAL );
		else
			SetStyle( STYLE_TEXT );
	};
%}

<INITIAL>{
	^"#!"[^\r\n]*			SetStyle( STYLE_COMMENT );			/* #!/usr/bin/env node */

	"//"[^\r\n]*			SetStyle( STYLE_COMMENT );
	"/**"/[^/]				BEGIN( DOCCOMMENT ); SetStyle( STYLE_DOCCOMMENT ); levelIncrease();
	"/*"					BEGIN( COMMENT ); SetStyle( STYLE_COMMENT ); levelIncrease();

	{REGEXP}				{
		if( bValue ) {
			int n = yyleng;							// the flags after the last '/'
			while( yytext[n-1] != '/' ) n--;
			SetStyle2( MatchStart(), STYLE_REGEXP, MatchStart()+n, STYLE_REGEXP_FLAGS, MatchEnd() );
			bValue = false;
		} else {
			yyless( 1 );
			SetStyle( STYLE_SYMBOL );
			bValue = true;
		}
		bDot = false;
	}

	\'						BEGIN( SQ ); SetStyle( STYLE_CHAR ); bDot = false;
	\"						BEGIN( DQ ); SetStyle( STYLE_STRING ); bDot = false;
	`						BEGIN( TEMPLATE ); SetStyle( STYLE_TEMPLATE ); bDot = false;

	"@"{WORD}(\.{WORD})*	SetStyle( STYLE_DECORATOR ); bValue = false;

	 /* a function name: name( or name ( - the ( is styled by the rule below */
	"#"?{WORD}{WS}*"("		{
		int n = 0;
		while( n < yyleng && yytext[n]!=' ' && yytext[n]!='\t' && yytext[n]!='(' ) n++;
		yyless( n );
		// if( for( function( stay keywords, also async () => ...
		bool bCall = !kwJS.is(yytext) && (bDot || strcmp(yytext, "async") != 0);
		styleWord( yytext, bCall, !bCall );	// async ( : a keyword
	}
	 /* a word before a name: get size() - the name is styled by the next rule */
	"#"?{WORD}{WS}+[A-Za-z_$#*\[{"'`\x80-\xFF]	{
		int n = 0;
		while( yytext[n]!=' ' && yytext[n]!='\t' ) n++;
		yyless( n );
		styleWord( yytext, false, true );
	}
	"#"?{WORD}				styleWord( yytext, false, false );

	 /* numbers - "n" makes a BigInt */
	0[xX]{HEXS}n?			|
	0[oO][0-7](_?[0-7])*n?	|
	0[bB][01](_?[01])*n?	|
	{DECS}n					|
	{DECS}(\.{DECS}?)?{DEXP}?	|
	\.{DECS}{DEXP}?			SetStyle( STYLE_NUMBER ); bValue = false; bDot = false;

	"{"						{
		SetStyle( STYLE_SYMBOL );
		levelIncrease();
		if( SUBST_COUNT > 0 )
			setDepth( SUBST_COUNT-1, SUBST_DEPTH(SUBST_COUNT-1) + 1 );
		bValue = true; bDot = false;
	}
	"}"						{
		levelDecrease();
		if( SUBST_COUNT > 0 && SUBST_DEPTH(SUBST_COUNT-1) == 0 ) {	// the end of ${ }: the template goes on
			m_stateExt--;
			BEGIN( TEMPLATE );
			SetStyle( STYLE_SUBST );
		} else {
			if( SUBST_COUNT > 0 )
				setDepth( SUBST_COUNT-1, SUBST_DEPTH(SUBST_COUNT-1) - 1 );
			SetStyle( STYLE_SYMBOL );
		}
		bValue = false; bDot = false;
	}
	[(\[]					SetStyle( STYLE_SYMBOL ); levelIncrease(); bValue = true; bDot = false;
	[)\]]					SetStyle( STYLE_SYMBOL ); levelDecrease(); bValue = false; bDot = false;

	"?."					SetStyle( STYLE_SYMBOL ); bDot = true;	/* optional chaining: a?.b */
	"..."					SetStyle( STYLE_SYMBOL ); bValue = true; bDot = false;	/* spread */
	"."						SetStyle( STYLE_SYMBOL ); bDot = true;
	"++"|"--"				SetStyle( STYLE_SYMBOL );			/* i++ / x - doesn't change, what is expected */
	{SYMB}					SetStyle( STYLE_SYMBOL ); bValue = true; bDot = false;

	{EOL}					SetStyle( CSciStyler::styleEOL );
}

<COMMENT>{
	"*/"					SetStyle(); BEGIN( INITIAL ); levelDecrease();
	[^*\r\n]+				|
	"*"						SetStyle();
}

<DOCCOMMENT>{
	"*/"					SetStyle(); BEGIN( INITIAL ); levelDecrease();
	"@"[A-Za-z]+			SetStyle( STYLE_DOCTAG );			/* @param @returns ... */
	\{[^}\r\n]*\}			SetStyle( STYLE_DOCTAG );			/* {type} */
	[^*@{\r\n]+				|
	.						SetStyle();
}

<SQ>{
	\'						SetStyle(); BEGIN( INITIAL ); bValue = false;
	[^'\\\r\n]+				SetStyle();
}

<DQ>{
	\"						SetStyle(); BEGIN( INITIAL ); bValue = false;
	[^"\\\r\n]+				SetStyle();
}

<SQ,DQ>{
	\\{EOL}					SetStyle();				/* the string goes on at the next line */
	\\.						SetStyle();
	 /* the string is not closed at the end of the line */
	{EOL}					SetStyle( STYLE_UNQ ); BEGIN( INITIAL ); bValue = false;
}

<TEMPLATE>{
	`						SetStyle(); BEGIN( INITIAL ); bValue = false;
	"${"					{
		if( SUBST_COUNT < SUBST_MAX ) {
			setDepth( SUBST_COUNT, 0 );
			m_stateExt++;
			BEGIN( INITIAL );
			SetStyle( STYLE_SUBST );
			levelIncrease();
			bValue = true;
		} else
			SetStyle();				// too deep: stays text of the template
	}
	\\(.|{EOL})				SetStyle();
	[^`$\\\r\n]+			|
	"$"						SetStyle();
	{EOL}					SetStyle( CSciStyler::styleEOL );
}

<*>{
	{EOL}					SetStyle( CSciStyler::styleEOL );
	{WS}+	|
	.						SetStyle();
}

%%

int CSciLexer<yyFlexLexer>::StateToStyle(int nState) {
	switch(nState) {
		case COMMENT:		return STYLE_COMMENT;
		case DOCCOMMENT:	return STYLE_DOCCOMMENT;
		case SQ:			return STYLE_CHAR;
		case DQ:			return STYLE_STRING;
		case TEMPLATE:		return STYLE_TEMPLATE;
	}
	return STYLE_TEXT;
}
