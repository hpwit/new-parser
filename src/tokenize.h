#pragma once
#ifndef __TOKENIZER__
#define __TOKENIZER__
#include "string_functions.h"
#include "parser_enum.h"
#include "stackfunctions.h"
#include "parser_define.h"

struct varType
{
    varTypeEnum _varType;
    char *varName;
    uint8_t _varSize;
    asmInstruction load[20];
    asmInstruction store[20];
    char *membersNames[20];
    uint8_t starts[20];
    uint8_t memberSize[20];
    varTypeEnum types[20];
    uint8_t sizes[20];
    uint8_t size;
    uint8_t total_size;
    // bit i set: component i is padding (C alignment) and holds nothing
    uint32_t fillers;
    // bit i set: member i is a pointer (`char *name;`), stored as a
    // uint32_t; pointees[i] is the type it points to
    uint32_t pointerMembers;
    uint8_t pointees[20];
};

/*
typedef struct
{
    tokenType type;
    varType *_vartype;
    char *text_ref;
    char *start_line;
    uint16_t line;
    uint8_t pos;
} token;
*/
typedef struct
{
    uint16_t name;
    uint16_t content;
    // a macro with parameters: their number and 1, MACRO_VARIADIC when the
    // last is `...`; its text has marks where they go (preprocessor.cpp).
    // 0: a name for a text
    uint8_t params;
} _define;
#define MACRO_VARIADIC 0x80




class Script
{
public:
    Script();
    void init();
    void addContent(char *str);
    // Puts str in front of everything added so far (Parser::parse()'s
    // built-in declarations). Call init() again afterwards.
    void addContentFront(char *str);
    // True if str is the first piece of text.
    bool startsWith(const char *str);
    void clear();
    char *currentCharPtr();
    char *firstCharPtr();
    char nextChar();

    char currentChar();

    char previousChar();


    void insert(char *toInsert);
    void insertAtEnd(char *toInsert);
    // How far the tokenizer has read into the script's own text (the last
    // piece at init(): what comes in front is a line or two of
    // declarations), for the compile progress. Text inserted while reading
    // (a #define's value) doesn't count: the furthest point reached stays.
    void progress(uint32_t *done, uint32_t *total);

private:
    // string * script;
    int position;
    char *mainText = NULL;
    uint32_t mainLength = 0;
    uint32_t mainRead = 0;

    vect<char *> script;
    char **it;
};

class Token
{

public:
    Token();

    Token(tokenType h);
    Token(tokenType _type, int __vartype, int _line);
    Token(tokenType _type, int __vartype);
    tokenType getType();
    void setType(tokenType _type);
    void clean();
    void addText(const char *t);
    void addText(char *t);
    void addText(char *t, char *e);
    char *getText();
    varType *getVarTypeObj();
     varTypeEnum getVarType();
    char *lineref;
    uint16_t line;
    uint16_t textref;
    uint8_t type;
    uint8_t _vartype;
    uint8_t pos;
};



class Tokens
{
public:
    void init();
    Tokens();

    void clear();
    int size();
    void tokenizelow(Script *script, bool update, bool increae_line, int nbToken);
    void tokenize(Script *script, bool update, bool increae_line, int nbToken);
    void push(Token t);
    void pop_back();
    Token *getTokenAtPos(int pos);
    Token *current();
    Token *next();
    Token *prev();
    Token *peek(int index);
    Token back();
    // the parser's rewrites (for (x in a)): index counts from the current
    // token, as for peek()
    void insert(int index, Token t);
    void remove(int index);
    bool Match(tokenType tt);
    bool Match(tokenType tt, int index);
private:
    vect<Token> _tokens;
    // the current token's place in _tokens is _head + __DEPTH: the ones
    // before _head are read and waiting to be dropped (see next())
    int _head = 0;
    Token end_token = Token(TokenEndOfFile);
    Script *_script;
#ifdef __FULL_TOKEN
    int position;
#endif
};

int tokenizer(Script *script, bool update, bool increae_line,
              int nbMaxTokenToRead,Tokens *_tks);
bool isIna_zA_Z_(unsigned char c);
int isKeyword(char *str, char *end);

bool isIna_zA_Z_0_9(unsigned char c);

bool isIn0_9(unsigned char c);

bool isIn0_9_x_b(unsigned char c);


void displaytoken(Token *t);
// the text a name stands for; NULL when there is none (or it has parameters)
char *getDefine(char *deb, char *end);
void defineSet(const char *name, int length, const char *content, uint8_t params);
// (with every define_list.clear())
void definesCleared();
Token transNumber(char *str, char *end,Tokens *tks);

int isUserDefined(char *s, char *end);
  void displayLine(Token *t);

int findStruct(char *structName);

int findMember(varType *v, char * member);
int findMember(uint8_t _v, char * member);
extern Tokens __allTokens;

extern Tokens _extra_tks ;
extern Text all_text;
extern const char * tokenNames[];
extern vect<uint16_t> userDefinedVarTypeNames; 
extern vect<varType> _userDefinedTypes;
extern varType _varTypes[];
extern const char * varTypeEnumNames[]; 
extern vect<_define> define_list;
extern int pos_in_line;
// See tokenize.cpp's own comment: normally 1 (line numbers start at the
// buffer's own first line); a caller that prepends boilerplate text
// before the user's real script can set this to 1 minus that
// boilerplate's line count so reported error lines stay relative to the
// user's own text (see script_executable.cpp's parseScript()).
extern int _tokenizer_start_line;
extern char *line_ref;
extern int _token_line;
extern bool isStructFunction;
extern bool insecond;
#endif