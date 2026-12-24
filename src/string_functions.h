#pragma once

#ifndef __STRING_FUNC__
#define __STRING_FUNC__
#include <stdlib.h>
#include "string.h"
#include "parser_enum.h"
#include "vect.h"
//vect<char *>str_split(char* a_str, char *delim);
void str_split( vect<char *> *result,char* a_str, char *delim);

// The text is written once, into a buffer on the stack, and copied to its
// own memory: nearly every line of assembly is made here, and formatting it
// twice (once for its length, once for good) was half of that time. Only a
// text longer than the buffer is formatted a second time.
template<typename ... Args>
char * string_format( const char *format, Args ... args )

{
	char small[128];
	int length = snprintf( small, sizeof(small), format, args ... );
	if( length < 0 ) {
		return (char *)"";
	}

	char * str=(char *)malloc((size_t)length + 1);
	if( length < (int)sizeof(small) )
		memcpy( str, small, (size_t)length + 1 );
	else
		snprintf( str, (size_t)length + 1, format, args ... );
	return str;

}


template<typename ... Args>
char * string_format( asmInstruction instr, Args ... args )

{
	char small[128];
	int length = snprintf( small, sizeof(small), asmInstructionsName[instr], args ... );
	if( length < 0 ) {
		return (char *)"";
	}

	char * str=(char *)malloc((size_t)length + 1);
	if( length < (int)sizeof(small) )
		memcpy( str, small, (size_t)length + 1 );
	else
		snprintf( str, (size_t)length + 1, asmInstructionsName[instr], args ... );
	return str;

}


template<typename ... Args>
char * str_concat( const char *format,char * _str, Args ... args )

{
   
    int size_s;
    if(_str==NULL)
    size_s = snprintf( nullptr, 0, format,"", args ... ) + 1; // Extra space for '\0'
    else
	 size_s = snprintf( nullptr, 0, format,_str, args ... ) + 1; // Extra space for '\0'
	if( size_s <= 0 ) {
		return (char *)"";
	}

	char * str=(char *)malloc(size_s);
    if(_str==NULL)
    snprintf( str, size_s, format, "",args ... );
   else
	snprintf( str, size_s, format, _str,args ... );
    if(_str!=NULL)
    free(_str);
	return str;

}

uint32_t compute_hash(char* s);
#endif