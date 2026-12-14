#pragma once

#include <string>
#include "sci.h"

void jsGetRootList( string& str );
void jsGetRootParams( const string& sMember, string& sPrm, string& sDesc );
void jsGetObjectList( const string& sObject, string& str );
void jsGetObjectParams( const string& sObject, const string& sMember, string& sPrm, string& sDesc );

bool isJSKeyword( const char* szKW );			// the objects of js_api.txt
bool isJSReserved( const char* sz );
bool isJSContextKeyword( const char* sz );
bool isJSGlobal( const char* sz );
bool isJSBeforeValue( const char* sz );

void jsFix4JQuery( string& sObject, bool bDot );
bool isJSSkipStyle(CSciWrapper& sci, int pos, bool bStringChar=true);

bool isJSCode( CSciWrapper& sci );