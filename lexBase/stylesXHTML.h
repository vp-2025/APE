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

// JS
#define STYLE_JS			40
#define STYLE_JS_KW			41
#define STYLE_JS_COMMENT	42
#define STYLE_JS_SYMBOL		43
#define STYLE_JS_STRING		44
#define STYLE_JS_CHAR		45
#define STYLE_JS_REGEXP		46
#define STYLE_JS_REGEXP_BOLD	47
#define STYLE_JS_UNQ		48
#define STYLE_JS_NUMBER		49

// PHP
#define STYLE_PHP			70
#define STYLE_PHP_KW		71
#define STYLE_PHP_COMMENT	72
#define STYLE_PHP_SYMBOL	73
#define STYLE_PHP_STRING	74
#define STYLE_PHP_CHAR		75
#define STYLE_PHP_UNQ		76
#define STYLE_PHP_NUMBER	77

// CSS
#define STYLE_CSS				50
#define STYLE_CSS_COMMENT		51
#define STYLE_CSS_SYMBOL		52
#define STYLE_CSS_NUMBER		53
#define STYLE_CSS_STRING		54
#define STYLE_CSS_CHAR			55
#define STYLE_CSS_UNQ			56
#define STYLE_CSS_SELECTOR		57
#define STYLE_CSS_ATTR			58
#define STYLE_CSS_ATTR_KW		59
#define STYLE_CSS_VAL			60
#define STYLE_CSS_VAL_KW		61
#define STYLE_CSS_ATRULE		62	// @media @import @keyframes ...
#define STYLE_CSS_CLASS			63	// .class
#define STYLE_CSS_ID			64	// #id
#define STYLE_CSS_PSEUDO		65	// :hover ::before
#define STYLE_CSS_FUNCTION		66	// rgb( var( calc( url(
#define STYLE_CSS_IMPORTANT		67	// !important
#define STYLE_CSS_VAR			68	// --custom-property
#define STYLE_CSS_URL			69	// unquoted url(...)