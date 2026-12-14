#pragma once

#define STYLE_TEXT				0
#define STYLE_KW				1
#define	STYLE_SYMBOL			2	// <>&=;\/
#define STYLE_COMMENT			3	// <!--...-->
#define STYLE_TAG_NAME			4
#define STYLE_TAG_ATTR			5
#define STYLE_TAG_STRING		6	// "..."
#define STYLE_TAG_STRING2		13	// "..."
#define STYLE_TAG_HTMX			14	// hx-get, hx-on:click, data-hx-vals ...
#define STYLE_TAG_NUMBER		7	// "..."
#define STYLE_TAG_TEXT			8
#define STYLE_UNDEF				9
#define STYLE_STRING_UNQ		12

// CSS
#define STYLE_CSS				40
#define STYLE_CSS_COMMENT		41
#define STYLE_CSS_SYMBOL		42
#define STYLE_CSS_NUMBER		43
#define STYLE_CSS_STRING		44
#define STYLE_CSS_CHAR			45
#define STYLE_CSS_UNQ			46
#define STYLE_CSS_SELECTOR		47
#define STYLE_CSS_ATTR			48
#define STYLE_CSS_ATTR_KW		49
#define STYLE_CSS_VAL			50
#define STYLE_CSS_VAL_KW		51
#define STYLE_CSS_ATRULE		52	// @media @import @keyframes ...
#define STYLE_CSS_CLASS			53	// .class
#define STYLE_CSS_ID			54	// #id
#define STYLE_CSS_PSEUDO		55	// :hover ::before
#define STYLE_CSS_FUNCTION		56	// rgb( var( calc( url(
#define STYLE_CSS_IMPORTANT		57	// !important
#define STYLE_CSS_VAR			58	// --custom-property
#define STYLE_CSS_URL			59	// unquoted url(...)

// JS
#define STYLE_JS			    60
#define STYLE_JS_KW			    61
#define STYLE_JS_COMMENT	    62
#define STYLE_JS_SYMBOL		    63
#define STYLE_JS_STRING		    64
#define STYLE_JS_CHAR		    65
#define STYLE_JS_REGEXP		    66
#define STYLE_JS_REGEXP_BOLD    67
#define STYLE_JS_UNQ		    68
#define STYLE_JS_NUMBER		    69
#define STYLE_JS_DECORATOR	    70	// @name
#define STYLE_JS_GLOBAL		    71	// Math JSON console document ...
#define STYLE_JS_TEMPLATE	    72	// `...`
#define STYLE_JS_SUBST		    73	// ${ }
#define STYLE_JS_DOCCOMMENT	    74	// /** */
#define STYLE_JS_DOCTAG		    75	// @param in /** */
#define STYLE_JS_FUNCTION	    76	// name(

inline bool isHtmlJSStyle( int style ) {
    return (style>=STYLE_JS && style<=STYLE_JS_FUNCTION);
}