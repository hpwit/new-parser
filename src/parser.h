#pragma once
#ifndef __PARSER__
#define __PARSER__
#include "parser_define.h"
#include "nodetoken.h"
#include "compiler_error.h"
#include "binding.h"


#define RETURN_ERROR(x) { Error.error=x;Error.token=current();return;}
#define RETURN_IF_ERROR if(Error.error!=noError) return;
struct ForInAlias;
struct ForInPending;
class Parser
{
public:
    NodeToken root;
    Parser();

    int size();
    Token *getTokenAtPos(int pos);
    Token *current();
    Token *next();
    Token *prev();
    Token *peek(int index);
    bool Match(tokenType tt);
    bool Match(tokenType tt, int index);
    // checkOnly: only the language is checked (reading and parsing, the
    // errors in Error); no code is generated, the parsing reports 0..100%.
    void parse(Script *main_script, Tokens *__tks, bool checkOnly = false);
    void parseProgram();
    void parseType();
    void parseVariableForCreation();
    void parseFactor();
    void parseFunctionCall();
    void rewriteTaskCall();
    void rewriteProperty(bool statement);
    void parseDefFunction();
    void parseExpr();
    void parseExprConditionnal();
    void parseExprAndOr();
    void parseTerm();
    void parseBlockStatement();
    void parseUnbracedBody();
    bool rewriteForIn(vect<Token> *decl, ForInAlias *alias);
    void forInBodyStart(ForInPending *forIn);
    void forInBodyEnd(ForInPending *forIn);
    void parseInitializerValue();
    // noinline: their locals stay out of the frame of parseStatement(),
    // which recurses once per nested statement
    __attribute__((noinline)) bool rewriteCompound();
    __attribute__((noinline)) void parseCompoundValue();
    __attribute__((noinline)) void truthTest();
    __attribute__((noinline)) void parseDoWhile();
    __attribute__((noinline)) bool rewriteInitializer();
    __attribute__((noinline)) bool expandInitializer(int name, int equal, int dims, long size, long last);
    __attribute__((noinline)) void initializerElement(int i, int dataType, vect<Token> *out, vect<Token> *target);
    __attribute__((noinline)) void rewriteConstants(tokenType before);
    bool constantTerm(int *i, int64_t *v, int level);
    bool constantValue(int *i, int64_t *v);
    __attribute__((noinline)) bool sizeofValue(int *i, int64_t *v);
    __attribute__((noinline)) void rewriteSizeof();
    void foldConstant();
    bool parseConstants();
    __attribute__((noinline)) void renameLocalArray();
    void parseEnum();
    void parseCreateArguments();
    void parseStatement();
    void getVariable(bool isStore);
    void lowerPointerMember(NodeToken *nd);
    char *argumentTypeName(NodeToken *arg);
    void parseComparaison();
    void parseArguments();
    void clean();
    Tokens *_tks;
};

char * findForWhile(bool forBreak = false);
NodeToken createNodeLocalVariableForCreation(NodeToken var, NodeToken nd);
void createNodeVariable(Token *_var, bool isStore);
varTypeEnum finduint32_t(NodeToken *nd);
varTypeEnum findfloat(NodeToken *nd);
extern NodeToken program, extra_parser;
// Called with a phase name between the stages of Parser::parse() when set
// (NULL by default): lets a caller watch memory use while compiling.
extern void (*parserPhaseHook)(const char *phase);
extern NodeToken main_context,ext_function_cntx,*sav_current_cntx;
extern NodeToken functions;
extern bool isExtra;

extern bool safeMode;
extern Stack<uint16_t> targetList;
extern error_message_struct Error;
#endif