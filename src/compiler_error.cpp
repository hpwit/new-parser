
#include "compiler_error.h"
#include "tokenize.h"
#include "string_functions.h"
#include "parser_define.h"



const char *error_messages[]=
{
    "",
    "Expecting external, __ASM__  or variable type",
    "Variable already declared in current scope",
    "Expecting ;",
    "Expecting an integer",
    "Expecting ]",
    "Expecting an integer or ]",
    "Unknown token",
    "Invalid Statement",
    "Expecting }",
    "Function already declared",
    "Expecting {",
"Impossible to redifine external function expected ;",
"Expecting )",
"no For or while found for break instruction",
"Issue with return",
"Expecting =",
"Expecting (",
"Impossible to find variable declaration " ,
"Expecting ; or =",
"Too many arguments",
"expecting ]  or ,",
"Member does not exist",
"Expecting comma",
"Impossible to find token",
"Function not found",
"Wrong number of arguments",
"Expecting ; or )",
"Expecting a string literal json path after json",
"Expecting as",
"case or default outside a switch",
"Expecting an integer constant after case",
"Duplicate case value",
"More than one default in a switch",
"Expecting :",
"switch needs an integer value",
"A structure passed by value must be one of the first 6 arguments",
"Too many fields in the structure",
"Structure already defined differently (bindStruct)",
"This member can't be used through a pointer (only plain numbers and char)",
"* needs a pointer variable",
"Can't take the address of this variable",
"Not an array or a pointer: it can't be indexed",
"Too many values in the initializer",
"for (x in a) needs an array of one dimension with a known size",
    "A call in the index: not possible here, put the index in a variable first",
    "Expecting while",
    "No arrays of pointers to structures: use an array of structures",
    "A function can't return a structure: give it a pointer to fill",
    "Shader",
    "Expression too deep for the registers: put part of it in a variable first",
    "Too many structures: 256 at most, the host's included",
    "Two CRGB can't be compared yet: compare their members (a.red == b.red && a.green == b.green && a.blue == b.blue)",
    "A task or a callback is a function of the script: void f(int), defined before the call",
    "The power of ^ must be a whole number: put it in an int first (x ^ (int)(y))",
    "In a # line or a macro",
    "sizeof takes a type or a variable whose size is known"

};
char error_detail[240] = "";

void display_error(error_message_struct *err){
    if (error_detail[0] != 0)
        printf("%s: %s \n", error_messages[err->error], error_detail);
    else
        printf("%s \n",error_messages[err->error]);
    if (err->token != NULL && err->token->lineref == NULL && err->token->line != 0)
        printf("line:%3d\n", err->token->line); // found while generating the code
    else if(err->token!=NULL)
       displayLine (err->token);
}