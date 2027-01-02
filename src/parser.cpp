
#include "parser.h"
#include "asm_riscv.h"
#include "vectorize.h"
#include "shader.h"
#include "preprocessor.h"
#include "compile_progress.h"
#include "nodetoken.h"
#include "compiler_error.h"
#include "string_constants.h"
#include "parser_define.h"
#include "binding.h"
#include "optimize.h"
#include "runtime_functions.h"
//NodeToken *current_node;
NodeToken program = NodeToken(programNode);
NodeToken  extra_parser;
NodeToken main_context,ext_function_cntx,*sav_current_cntx;
NodeToken functions;
Stack<uint16_t> targetList;
vect<uint16_t> sigs;
// The same call signatures with byte arrays (uint8_t *) written char *:
// tried when no function matches, so a uint8_t array goes to a char *
// parameter as it did in v1 (and does in C).
vect<uint16_t> byteSigs;
static void appendSignature(const char *text, const char *byteText)
{
    char *s = string_format(_s_s_, all_text.getText(sigs.back()), text);
    sigs.pop_back();
    sigs.push_back(all_text.addText(s));
    char *b = string_format(_s_s_, all_text.getText(byteSigs.back()), byteText);
    byteSigs.pop_back();
    byteSigs.push_back(all_text.addText(b));
}
vect<int> nb_sav_args;
vect<int> nb_args;
int nb_argument = 0;
char *struct_name;
bool isExternal = false;
int __sav_arg = 0;
bool isPointer = true;
//bool isStructFunction = false;
bool sav_b = false;
bool isASM = false;
bool safeMode = false;
bool saveReg = false;
bool saveRegAbs = false;

bool _asPointer = false;
int for_if_num = 0;
int block_statement_num = 0;
// Ported from v1 (NodeToken.h/ESPLiveScript.h): tracks, across a
// (possibly nested) chain of directly-nested for-loops, how many
// *distinct* external array/pointer variables got stored into anywhere
// within it. _for_num is the current for-loop nesting depth (see the
// TokenKeywordFor case below); nbofextern/extvariablestore only get
// reset once _for_num returns to 0, i.e. once the *outermost* for-loop
// of the chain finishes parsing -- so a store seen in an inner loop
// still counts toward the outer loop's tally. If exactly one distinct
// array was found, an onlyNode marker recording its name gets attached
// to that outermost for-loop, letting visitnode.cpp's _visitforNode()
// hoist resolving that array's base address to once before the loop
// instead of once per iteration (see createNodeVariable()'s two
// extGlobalVariableNode/defExtGlobalVariableNode isStore cases below for
// where nbofextern/extvariablestore actually get updated).
int _for_num = 0;
int nbofextern = 0;
char *extvariablestore = NULL;
char *signature;
bool isExtra;
vect<NodeToken> nodeTokenList;
vect<Token> sav_t;
vect<NodeToken> _node_token_stack;

error_message_struct Error;

Parser::Parser() {}

int Parser::size()
{
    return _tks->size();
}
Token *Parser::getTokenAtPos(int pos)
{
    return _tks->getTokenAtPos(pos);
}
Token *Parser::current()
{
    return _tks->current();
}
// for (p in a) over structs: inside the body p stands for a[__forinN]
// itself, rewritten as the tokens come (see rewriteForIn()), not for a
// copy -- p.x reads and writes the element.
struct ForInAlias
{
    char *name;
    Token tokens[4]; // a [ __forinN ]
};
static vect<ForInAlias> forInAliases;
// a for statement's rewrite, kept until its body is parsed; left behind by
// a compile error, freed by Parser::clean()
struct ForInPending
{
    vect<Token> decl;
    ForInAlias alias;
    int names; // localArrayNames before the loop
};
static vect<ForInPending *> forInPending;
// the current token is an alias rewritten: the original, to put it back
// when the body ends on it (the token after the loop)
static bool forInRewritten = false;
static Token forInRewrittenFrom;

static void rewriteForInAlias(Tokens *tks, tokenType before)
{
    forInRewritten = false;
    Token *t = tks->current();
    if (forInAliases.size() == 0 || t->getType() != TokenIdentifier || before == TokenMember ||
        before == TokenKeywordVarType || before == TokenUserDefinedVariable)
        return;
    for (int k = forInAliases.size() - 1; k >= 0; k--)
    {
        ForInAlias *a = forInAliases.getptr(k);
        if (strcmp(a->name, t->getText()) != 0)
            continue;
        forInRewrittenFrom = *t;
        forInRewritten = true;
        tks->remove(0);
        for (int i = 0; i < 4; i++)
            tks->insert(i, a->tokens[i]);
        return;
    }
}

// A local array is kept with the globals, under its name: the second one
// of a name (in another function, or hiding a global) gets another, which
// replaces it as the tokens come, until its block ends. NULL: the name is
// again a variable's own (an inner `int t` behind an array t).
struct LocalArrayName
{
    char *name;
    char *as;
};
static vect<LocalArrayName> localArrayNames;
// the names taken so far
static vect<char *> localArrays;

static void dropLocalArrayNames(int keep)
{
    while (localArrayNames.size() > keep)
    {
        free(localArrayNames[localArrayNames.size() - 1].name);
        free(localArrayNames[localArrayNames.size() - 1].as);
        localArrayNames.pop_back();
    }
}

static void renameLocalArrayUse(Token *t)
{
    for (int i = localArrayNames.size() - 1; i >= 0; i--)
        if (strcmp(localArrayNames[i].name, t->getText()) == 0)
        {
            if (localArrayNames[i].as != NULL)
                t->addText((const char *)localArrayNames[i].as);
            return;
        }
}

// The names a script gives to numbers, `const int SIZE = 5;` and
// `enum { RED, GREEN };`: read as the number wherever they come (an array's
// size, a case...), as a #define would be, unless a variable hides them.
struct NamedConstant
{
    char *name;
    Token value;
};
static vect<NamedConstant> namedConstants;
// enum types: int
static vect<char *> enumNames;
// the current token had `const` in front
static bool constSeen = false;

static void clearNamedConstants()
{
    for (int i = 0; i < namedConstants.size(); i++)
        free(namedConstants[i].name);
    namedConstants.clear();
    for (int i = 0; i < enumNames.size(); i++)
        free(enumNames[i]);
    enumNames.clear();
    constSeen = false;
    dropLocalArrayNames(0);
    for (int i = 0; i < localArrays.size(); i++)
        free(localArrays[i]);
    localArrays.clear();
}

static int findNamedConstant(const char *name)
{
    for (int i = 0; i < namedConstants.size(); i++)
        if (strcmp(namedConstants[i].name, name) == 0)
            return i;
    return -1;
}

static Token madeToken(Token *at, tokenType type, int vartype, const char *text)
{
    Token t = Token(type, vartype, at->line);
    t.pos = at->pos;
    t.lineref = at->lineref;
    t.addText(text);
    return t;
}

void Parser::rewriteConstants(tokenType before)
{
    if (_tks != &__allTokens) // a binding's declaration
        return;
    while (Match(TokenKeywordConst))
    {
        _tks->remove(0);
        constSeen = true;
    }
    if (Match(TokenKeywordEnum) && Match(TokenIdentifier, 1) && !Match(TokenOpenCurlyBracket, 2))
        _tks->remove(0); // `enum Color c`
    if (!Match(TokenIdentifier) || before == TokenMember || before == TokenKeywordVarType ||
        before == TokenUserDefinedVariable || before == TokenKeywordEnum)
        return;
    const char *name = current()->getText();
    Token with;
    int k = findNamedConstant(name);
    if (k >= 0)
    {
        with = madeToken(current(), TokenNumber, namedConstants[k].value._vartype, namedConstants[k].value.getText());
        if (Match(TokenOpenParenthesis, 1))
            return;
    }
    else
    {
        int e = 0;
        while (e < enumNames.size() && strcmp(enumNames[e], name) != 0)
            e++;
        if (e == enumNames.size())
            return;
        with = madeToken(current(), TokenKeywordVarType, __int__, "int");
    }
    NodeToken *found = search_result;
    findVariable(current_cntx, current()->getText(), false);
    bool hidden = search_result != NULL;
    search_result = found;
    if (hidden)
        return;
    *current() = with;
}

// ---- sizeof ----
static bool isSizeof(Token *t)
{
    return t->getType() == TokenIdentifier && strcmp(t->getText(), "sizeof") == 0;
}

// The size in bytes of a type's token (a built-in type, a structure, an
// enum); -1: the token is not one, or its structure is not finished.
static int typeSize(Token *t)
{
    if (t->getType() == TokenKeywordVarType)
        return t->_vartype == __void__ || t->_vartype == __none__ || t->_vartype == __Args__ ? -1 : _varTypes[t->_vartype]._varSize;
    if (t->getType() == TokenUserDefinedVariable || t->getType() == TokenUserDefinedName)
    {
        int k = findStruct(t->getText());
        return k < 0 ? -1 : _userDefinedTypes[k]._varSize;
    }
    if (t->getType() == TokenIdentifier)
        for (int i = 0; i < enumNames.size(); i++)
            if (strcmp(enumNames[i], t->getText()) == 0)
                return 4;
    return -1;
}

// sizeof(type), sizeof(variable) or sizeof variable in the tokens from *i
// on: a type (`int`, `char *`, `s_int[8]`, `struct pt`), a variable, *p,
// p->x, a[i], a.x, a number or a text. As in C the operand is not computed,
// and an array counts all its elements. The number is an int. False: the
// size is not known.
bool Parser::sizeofValue(int *i, int64_t *v)
{
    int at = *i + 1;
    const bool parenthesis = Match(TokenOpenParenthesis, at);
    if (parenthesis)
        at++;
    int64_t size = -1;
    if (Match(TokenKeywordStruct, at) || Match(TokenKeywordEnum, at))
        at++; // `struct pt`
    const int type = typeSize(peek(at));
    if (type >= 0 || (Match(TokenKeywordVarType, at) && Match(TokenStar, at + 1)))
    {
        if (!parenthesis)
            return false;
        size = type;
        at++;
        for (; Match(TokenStar, at); at++)
            size = 4;
        if (Match(TokenOpenBracket, at))
        {
            do
            {
                int64_t n;
                at++;
                if (!constantValue(&at, &n) || n <= 0)
                    return false;
                size *= n;
            } while (Match(TokenComma, at));
            if (!Match(TokenCloseBracket, at))
                return false;
            at++;
        }
    }
    else if (Match(TokenNumber, at))
    {
        size = 4;
        at++;
    }
    else if (Match(TokenString, at))
    {
        // (its token has the quotes; the 0 at the end counts)
        size = (int64_t)strlen(peek(at)->getText()) - 1;
        at++;
    }
    else
    {
        const bool star = Match(TokenStar, at), address = Match(TokenUppersand, at);
        if (star || address)
            at++;
        if (!Match(TokenIdentifier, at))
            return false;
        Token name = *peek(at); // a copy: not renamed in place
        at++;
        // `for (x in a)`, a an array of structures: x is one of them
        bool element = false;
        for (int k = forInAliases.size() - 1; k >= 0 && !element; k--)
            if (strcmp(forInAliases[k].name, name.getText()) == 0)
            {
                name = forInAliases[k].tokens[0];
                element = true;
            }
        if (!element)
            renameLocalArrayUse(&name);
        NodeToken *before = search_result;
        findVariable(current_cntx, name.getText(), false);
        NodeToken *found = search_result;
        search_result = before;
        if (found == NULL)
        {
            // const int N = 5;
            if (star || address || findNamedConstant(name.getText()) < 0)
                return false;
            size = 4;
        }
        else
        {
            const bool member = found->type == TokenUserDefinedVariableMember; // a structure's function
            varType *vt = found->type == TokenUserDefinedVariable ? _userDefinedTypes.getptr(found->_vartype)
                                                                  : found->getVarTypeObj();
            if (vt == NULL)
                return false;
            // the dimensions, "@2 30 40"; an array whose size is not known
            // has only its "@1"
            const char *t = found->getTargetText();
            const bool array = !member && found->isPointer && t != NULL && t[0] == '@';
            const bool pointer = !member && found->isPointer && !array;
            int dims = 0;
            int64_t sizes[8];
            if (array)
            {
                char *c = (char *)t + 1;
                const int given = (int)strtol(c, &c, 10);
                while (dims < given && dims < 8 && c[0] == ' ' && isIn0_9((unsigned char)c[1]))
                    sizes[dims++] = strtol(c + 1, &c, 10);
                if (dims < given)
                    dims = -1;
            }
            int used = element ? 1 : 0; // how many of them an index took
            if (star)
                used++;
            if (Match(TokenOpenBracket, at))
            {
                used++;
                int depth = 1;
                for (at++; depth > 0; at++)
                {
                    if (Match(TokenEndOfFile, at) || Match(TokenSemicolon, at))
                        return false;
                    if (Match(TokenOpenBracket, at) || Match(TokenOpenParenthesis, at))
                        depth++;
                    else if (Match(TokenCloseBracket, at) || Match(TokenCloseParenthesis, at))
                        depth--;
                    else if (depth == 1 && Match(TokenComma, at))
                        used++;
                }
            }
            if (Match(TokenMember, at))
            {
                const int m = findMember(vt, peek(at + 1)->getText());
                if (m < 0 || member)
                    return false;
                size = (vt->pointerMembers >> m) & 1 ? 4 : _varTypes[vt->types[m]]._varSize;
                at += 2;
            }
            else if (address || (pointer && used == 0))
                size = 4;
            else if (pointer || (!array && used == 0))
                size = used > 1 ? -1 : vt->_varSize;
            else if (array)
            {
                size = vt->_varSize;
                if (dims < 0 && used == 0)
                    size = -1;
                for (int d = used; d < dims; d++)
                    size *= sizes[d];
                if (used > (dims < 0 ? 1 : dims))
                    size = -1;
            }
        }
    }
    if (size <= 0 || size > 0x7fffffff || (parenthesis && !Match(TokenCloseParenthesis, at)))
        return false;
    *i = parenthesis ? at + 1 : at;
    *v = size;
    return true;
}

// The current token is `sizeof`: it and its operand become a number. Left
// as they are when the size is not known: parseFactor() says so.
void Parser::rewriteSizeof()
{
    int n = 0;
    int64_t v;
    if (!sizeofValue(&n, &v))
        return;
    Token here = *current();
    char *text = string_format("%d", (int)v);
    for (int i = 1; i < n; i++)
        _tks->remove(1);
    *current() = madeToken(&here, TokenNumber, __int__, text);
    free(text);
}

// A constant as a number's text. (A long is 32 bits on the chip.)
static char *constantText(int64_t v)
{
    if (v > 0x7fffffff)
        return string_format("%lu", (unsigned long)(uint32_t)v);
    return string_format("%ld", (long)(int32_t)v);
}

// The value of a constant expression in the tokens from *i on (an integer:
// numbers, named constants, + - * / % << >> & | ~ and parentheses, with
// the language's priorities). level 0: a value.
bool Parser::constantTerm(int *i, int64_t *v, int level)
{
    if (level == 0)
    {
        Token *t = peek(*i);
        if (Match(TokenSubstraction, *i) || Match(TokenTilde, *i) || Match(TokenAddition, *i))
        {
            tokenType op = t->getType();
            (*i)++;
            if (!constantTerm(i, v, 0))
                return false;
            *v = op == TokenSubstraction ? -*v : op == TokenTilde ? ~*v : *v;
            return true;
        }
        if (Match(TokenOpenParenthesis, *i))
        {
            (*i)++;
            if (!constantValue(i, v) || !Match(TokenCloseParenthesis, *i))
                return false;
            (*i)++;
            return true;
        }
        const char *text = NULL;
        if (Match(TokenNumber, *i) && t->_vartype == __int__)
            text = t->getText();
        else if (isSizeof(t))
            return sizeofValue(i, v);
        else if (Match(TokenIdentifier, *i))
        {
            int k = findNamedConstant(t->getText());
            if (k >= 0 && namedConstants[k].value._vartype == __int__)
                text = namedConstants[k].value.getText();
        }
        if (text == NULL)
            return false;
        *v = strtoll(text, NULL, strchr(text, 'x') || strchr(text, 'X') ? 16 : 10);
        (*i)++;
        return true;
    }
    if (!constantTerm(i, v, level - 1))
        return false;
    while (level == 1 ? Match(TokenStar, *i) || Match(TokenSlash, *i) || Match(TokenModulo, *i) ||
                            Match(TokenUppersand, *i) || Match(TokenKeywordAnd, *i) || Match(TokenKeywordOr, *i)
                      : Match(TokenAddition, *i) || Match(TokenSubstraction, *i) || Match(TokenShiftLeft, *i) ||
                            Match(TokenShiftRight, *i))
    {
        tokenType op = peek(*i)->getType();
        int64_t w;
        (*i)++;
        if (!constantTerm(i, &w, level - 1))
            return false;
        switch (op)
        {
        case TokenStar:
            *v *= w;
            break;
        case TokenSlash:
        case TokenModulo:
            if (w == 0)
                return false;
            *v = op == TokenSlash ? *v / w : *v % w;
            break;
        case TokenUppersand:
        case TokenKeywordAnd:
            *v &= w;
            break;
        case TokenKeywordOr:
            *v |= w;
            break;
        case TokenAddition:
            *v += w;
            break;
        case TokenSubstraction:
            *v -= w;
            break;
        default:
            if (w < 0 || w > 31)
                return false;
            *v = op == TokenShiftLeft ? *v << w : *v >> w;
            break;
        }
        *v = (int32_t)*v;
    }
    return true;
}

bool Parser::constantValue(int *i, int64_t *v)
{
    return constantTerm(i, v, 2);
}

// On the name of a local being declared: see LocalArrayName.
void Parser::renameLocalArray()
{
    LocalArrayName n;
    n.as = NULL;
    if (!Match(TokenOpenBracket, 1))
    {
        bool renamed = false;
        for (int i = 0; i < localArrayNames.size(); i++)
            renamed = renamed || strcmp(localArrayNames[i].name, current()->getText()) == 0;
        if (!renamed)
            return;
        n.name = strdup(current()->getText());
        localArrayNames.push_back(n);
        return;
    }
    findVariable(current_cntx, current(), true);
    if (search_result != NULL)
        return; // twice in the same block: an error
    n.name = strdup(current()->getText());
    findVariable(&main_context, current(), true);
    bool taken = search_result != NULL;
    for (int i = 0; i < localArrays.size() && !taken; i++)
        taken = strcmp(localArrays[i], n.name) == 0;
    if (!taken)
    {
        localArrays.push_back(n.name);
        return;
    }
    static int number = 0;
    n.as = string_format("%s__%d", n.name, ++number);
    current()->addText((const char *)n.as);
    localArrayNames.push_back(n);
}

// The constant expression at the current token (`W * H`, an array's size),
// made one number.
void Parser::foldConstant()
{
    int n = 0;
    int64_t v;
    if (!constantValue(&n, &v) || n < 2)
        return;
    Token here = *current();
    char *text = constantText(v);
    for (int i = 1; i < n; i++)
        _tks->remove(1);
    *current() = madeToken(&here, TokenNumber, __int__, text);
    free(text);
}

// `const int A = 5, B = A * 2;` at the top level, on its type: kept as
// numbers, no variable (an address can't be taken, nothing can be stored).
// False, nothing read, when a value is not known now or the type is another
// (a string, an ffloat, an array...): an ordinary variable then.
bool Parser::parseConstants()
{
    int type = current()->_vartype;
    if (!Match(TokenKeywordVarType) ||
        !(type == __int__ || type == __uint8_t__ || type == __uint16_t__ || type == __uint32_t__ || type == __s_int__ ||
          type == __int8_t__ || type == __bool__ || type == __float__))
        return false;
    int known = namedConstants.size();
    int i = 1;
    while (true)
    {
        Token name = *peek(i); // a copy: peek() can move the tokens
        bool ok = Match(TokenIdentifier, i) && Match(TokenEqual, i + 1);
        char *text = NULL;
        if (ok)
        {
            NodeToken *found = search_result;
            findVariable(&main_context, name.getText(), false);
            bool twice = search_result != NULL || findNamedConstant(name.getText()) >= 0;
            search_result = found;
            if (twice)
            {
                Error.error = alreadyDeclaredVariableInScope;
                Error.token = peek(i);
                return true;
            }
            i += 2;
            if (type == __float__)
            {
                const char *sign = "";
                if (Match(TokenSubstraction, i))
                {
                    sign = "-";
                    i++;
                }
                ok = Match(TokenNumber, i) && strchr(peek(i)->getText(), 'x') == NULL;
                if (ok)
                    text = string_format("%s%s%s", sign, peek(i)->getText(), strchr(peek(i)->getText(), '.') ? "" : ".0");
                i++;
            }
            else
            {
                int64_t v = 0;
                ok = constantValue(&i, &v);
                // a number in a script is an int
                if (type == __uint32_t__ && (v < 0 || v > 0x7fffffff))
                    ok = false;
                switch (type)
                {
                case __uint8_t__:
                    v = (uint8_t)v;
                    break;
                case __uint16_t__:
                    v = (uint16_t)v;
                    break;
                case __s_int__:
                    v = (int16_t)v;
                    break;
                case __int8_t__:
                    v = (int8_t)v;
                    break;
                case __bool__:
                    v = v != 0;
                    break;
                default:
                    break;
                }
                if (ok)
                    text = constantText(v);
            }
        }
        if (!ok || !(Match(TokenComma, i) || Match(TokenSemicolon, i)))
        {
            free(text);
            while (namedConstants.size() > known)
            {
                free(namedConstants[namedConstants.size() - 1].name);
                namedConstants.pop_back();
            }
            return false;
        }
        NamedConstant c;
        c.name = strdup(name.getText());
        c.value = madeToken(&name, TokenNumber, type == __float__ ? __float__ : __int__, text);
        free(text);
        namedConstants.push_back(c);
        if (Match(TokenSemicolon, i))
            break;
        i++;
    }
    // (_tks->next(): next() makes a sizeof(...) one token, and i counts them all)
    for (; i > 0; i--)
        _tks->next();
    next();
    return true;
}

// `enum Color { RED, GREEN = 5, BLUE };` (the name is optional)
void Parser::parseEnum()
{
    next();
    if (Match(TokenIdentifier))
    {
        enumNames.push_back(strdup(current()->getText()));
        next();
    }
    if (!Match(TokenOpenCurlyBracket))
        RETURN_ERROR(expectingOpenCurlyBracket)
    int64_t value = 0;
    next();
    while (!Match(TokenCloseCurlyBracket))
    {
        if (Match(TokenNumber))
            RETURN_ERROR(alreadyDeclaredVariableInScope) // a constant's name, replaced
        if (!Match(TokenIdentifier))
            RETURN_ERROR(expectingCloseCurlyBracket)
        findVariable(&main_context, current()->getText(), false);
        if (search_result != NULL)
            RETURN_ERROR(alreadyDeclaredVariableInScope)
        NamedConstant c;
        int i = 1;
        if (Match(TokenEqual, 1))
        {
            i = 2;
            if (!constantValue(&i, &value))
                RETURN_ERROR(expectingInteger)
        }
        c.name = strdup(current()->getText());
        char *text = constantText(value);
        c.value = madeToken(current(), TokenNumber, __int__, text);
        free(text);
        value++;
        bool more = Match(TokenComma, i);
        if (!more && !Match(TokenCloseCurlyBracket, i))
            RETURN_ERROR(expectingcomma)
        for (; i > 1; i--)
            _tks->next();
        next();
        namedConstants.push_back(c);
        if (more)
            next();
    }
    next();
    if (!Match(TokenSemicolon))
        RETURN_ERROR(expectingSemicolon)
    next();
}

Token *Parser::next()
{
    // after an error the parser can still read a token or two, which moves
    // the list the error's token is in: a copy is kept
    static Token errorToken;
    if (Error.error && Error.token != NULL && Error.token != &errorToken)
    {
        errorToken = *Error.token;
        Error.token = &errorToken;
    }
    tokenType before = current()->getType();
    _tks->next();
    rewriteForInAlias(_tks, before);
    constSeen = false;
    if (localArrayNames.size() > 0 && Match(TokenIdentifier) && before != TokenMember &&
        before != TokenKeywordVarType && before != TokenUserDefinedVariable)
        renameLocalArrayUse(current());
    if (before != TokenMember && isSizeof(current()) && _tks == &__allTokens)
        rewriteSizeof();
    if (Match(TokenIdentifier) ? namedConstants.size() + enumNames.size() > 0
                               : Match(TokenKeywordConst) || Match(TokenKeywordEnum))
        rewriteConstants(before);
    return current();
}
Token *Parser::prev()
{
    return _tks->prev();
}
Token *Parser::peek(int index)
{
    return _tks->peek(index);
}
bool Parser::Match(tokenType tt)
{
    return _tks->Match(tt);
}
bool Parser::Match(tokenType tt, int index)
{
    return _tks->Match(tt, index);
}

extern bool addfloatdivision, addffloatdivision, addintpower, addfloatpower, addffloatpower; // visitnode.cpp
void (*parserPhaseHook)(const char *phase) = NULL;
// the script being read, for the compile progress
static Script *progressScript = NULL;
#define PARSER_PHASE(name) \
    if (parserPhaseHook != NULL) \
        parserPhaseHook(name);

// the percentage where the parsing ends: PROGRESS_PARSED for a compile,
// 100 for a check (checkScript()), which stops there
static int parsedEnd = PROGRESS_PARSED;

void Parser::parse(Script *main_script, Tokens *__tks, bool checkOnly)
{
    // Always-available built-ins (printf/printfln -- see
    // runtime_functions.h) need to be registered before parseProgram()
    // below has any chance of resolving a call to one of them.
    registerBuiltinRuntimeFunctions();
    error_detail[0] = 0;
    shaderNewScript();

    // safe_mode is a property of the script being compiled, switched on
    // by the keyword in its own text -- not something a previous script
    // compiled in this process should be able to leave behind.
    safeMode = false;
    // nor a script that divided floats and then failed to compile (the
    // division routines are added at the end: see _visitprogramNode() and
    // appendFfloatDivision(), which put these back when they get there)
    addfloatdivision = false;
    addffloatdivision = false;
    addintpower = addfloatpower = addffloatpower = false;
#if ASM_TARGET_RISCV
    riscvExternalFloatsReset();
#endif

    // `_handle_` -- the address of the executable running the script,
    // filled in by asm_execute.cpp's fillHandleWord() on every entry --
    // exists in every script, however it is compiled, so a script can
    // always hand itself to the host (pinInterrupt(_handle_, "fn", pin)).
    // Declared as script text in front of the caller's own, one line,
    // which the line counter starts early to absorb: reported line
    // numbers stay those of the caller's text. A script (or a harness
    // prelude) that declares it again itself is accepted, see
    // parseVariableForCreation().
    static char builtinDeclarations[] = "uint32_t _handle_;\n";
    if (!main_script->startsWith(builtinDeclarations))
        main_script->addContentFront(builtinDeclarations);
    int frontLines = 1;
    // bindStruct() definitions go in front as well
    for (int i = binded_structs.size() - 1; i >= 0; i--)
    {
        main_script->addContentFront(binded_structs[i]);
        for (char *c = binded_structs[i]; *c; c++)
            if (*c == '\n')
                frontLines++;
    }
    main_script->init();
    int startLine = _tokenizer_start_line;
    _tokenizer_start_line = startLine - frontLines;

    _tks = __tks;
    progressScript = main_script;
    parsedEnd = checkOnly ? 100 : PROGRESS_PARSED;
    compileProgress(0, "reading");
    _tks->tokenize(main_script, true, true, 1);
    _tokenizer_start_line = startLine;
    parseProgram();
    {
        // a mistake in a # line or a macro: the tokens after it mean little
        static Token place;
        Token at;
        char why[sizeof(error_detail)];
        if (preprocessorError(&at, why, sizeof(why)) &&
            (!Error.error || Error.token == NULL || Error.token->line == 0 || Error.token->line >= at.line))
        {
            place = at;
            strcpy(error_detail, why);
            Error.error = preprocessorProblem;
            Error.token = &place;
        }
    }
    if (!Error.error)
        shaderRelease(); // what was written for the shaders has been read
    // the script's text may not outlive this compile
    progressScript = NULL;
    parsedEnd = PROGRESS_PARSED;
    if (Error.error || checkOnly)
        return;
    PARSER_PHASE("parsed")
    compileProgress(PROGRESS_PARSED, "generating");
 PARSER_LOG("build parents")
    buildParents(&program);
    PARSER_LOG("visit parents")
    program.visitNode();
    // The syntax tree is not read again once the code is generated, and on
    // a large script it is the biggest thing in memory -- the optimizer and
    // the assembler, which come next, need room of their own. Parser::clean()
    // frees it too, at the start of the next compile; doing it here instead
    // keeps it from being alive at the same time as the assembler's data.
    program.clear();
    functions.clear();
    main_context.clear();
    function_cntx.clear();
    ext_function_cntx.clear();
    for (int i = 0; i < nodeTokenList.size(); i++)
        nodeTokenList[i].clear();
    nodeTokenList.clear();
    nodePoolRelease();
    if (Error.error) // found while generating the code: registersTooFew()
        return;
    PARSER_PHASE("code generated")
    compileProgress(PROGRESS_GENERATED, "optimizing");
    PARSER_LOG("promote frame slots")
    promoteFrameSlots(&content);
    compileProgressRange(PROGRESS_GENERATED, PROGRESS_OPTIMIZE1, "optimizing");
    PARSER_LOG("optimize")
    optimize(&content);
    removeBlankLines(&content);
    // A second optimize() invocation used to run here, on the theory that
    // blanked-out lines from the first pass being physically gone could
    // unlock further folds Pass 1's "is the immediately preceding
    // instruction a reload of this same register"-style checks had no way
    // to see yet. Dropped: Pass 4's register-copy-propagation running a
    // second time, on this already-compacted buffer, is what let it blank
    // a register's only defining line as soon as it folded one later read
    // into a different instruction, without checking whether the
    // register was read again further down (confirmed against a real
    // script: alloc()'s return value stored in a2, silently dropped after
    // printfln() folded the first of several later reads, corrupting
    // every subsequent one). A single optimize() pass never reaches this
    // state, at the cost of leaving a few extra peephole wins on the
    // table that only the second pass could see.
    compileProgressRange(PROGRESS_OPTIMIZE1, PROGRESS_OPTIMIZE2, "optimizing");
    PARSER_LOG("optimize speed")
    optimizeSpeed(&content);
    removeBlankLines(&content);
    appendFfloatDivision(&content); // hand-written: after the optimizer
    appendPowers(&content);
    compileProgressRange(PROGRESS_OPTIMIZE2, PROGRESS_OPTIMIZE3, "optimizing");
    PARSER_LOG("preserve across calls")
    preserveAcrossCalls(&content);
    compileProgressRange(PROGRESS_OPTIMIZE3, PROGRESS_OPTIMIZED, "optimizing");
    PARSER_LOG("loop registers")
    allocateLoopRegisters(&content);
    PARSER_LOG("fold address scales")
    foldAddressScales(&content);
    shareRepeatedValues(&content);
    removeBlankLines(&content);
    lowerSignedByteLoads(&content);
    PARSER_LOG("schedule loads")
    scheduleLoadUse(&content);
#if !ASM_TARGET_RISCV
    // (no loop register on RISC-V: a hardware loop there is a counter and
    // its own branch, more than the compare and branch the loop has)
    PARSER_LOG("zero-overhead loops")
    zeroOverheadLoops(&content);
#endif
    rotateWhileLoops(&content);
    removeBlankLines(&content);
    releaseFlowCache();
    appendAsmFunctions(&content); // hand-written: never optimized
    // Global initializers run as one more function, @__footer.
    compileProgressRange(PROGRESS_OPTIMIZED, PROGRESS_OPTIMIZED, "optimizing");
    preserveAcrossCalls(&footer);
    lowerSignedByteLoads(&footer);
    PARSER_PHASE("optimized")
    compileProgressRange(PROGRESS_OPTIMIZED, PROGRESS_ASM_LINES, "assembling");
}

// C layout for struct members: a member starts at a multiple of its
// alignment (its largest component), and the struct is padded to a
// multiple of its own, so a script struct matches the host's. Padding
// becomes filler components (l8ui/s8i, l16ui/s16i), so the code that
// copies a struct component by component carries it along unchanged.
static int structAlignment(uint8_t *sizes, int n)
{
    int a = 1;
    for (int i = 0; i < n; i++)
        if (sizes[i] > a)
            a = sizes[i];
    return a;
}

static bool padStruct(varType *usded, int *start, int *pos, int align)
{
    while (*start % align)
    {
        int step = (*start % 2) ? 1 : 2;
        if (*pos >= 20)
            return false;
        varType *filler = &_varTypes[step == 1 ? __uint8_t__ : __uint16_t__];
        usded->load[*pos] = filler->load[0];
        usded->store[*pos] = filler->store[0];
        usded->sizes[*pos] = step;
        usded->fillers |= 1u << *pos;
        (*pos)++;
        *start += step;
    }
    return true;
}

static bool alignStructMember(varType *usded, int *start, int *pos, varType *member)
{
    if (!padStruct(usded, start, pos, structAlignment(member->sizes, member->size)))
        return false;
    return *pos + member->size <= 20;
}

static bool sameStruct(varType *a, varType *b, int members)
{
    if (a->total_size != b->total_size || a->size != b->size)
        return false;
    for (int i = 0; i < members; i++)
        if (a->starts[i] != b->starts[i] || a->types[i] != b->types[i] ||
            strcmp(a->membersNames[i], b->membersNames[i]) != 0)
            return false;
    return true;
}

// Whether the sketch bound `name` as a pointer ("CRGB *"): its binding's
// declaration reads "external CRGB * name;".
static bool boundAsPointer(const char *name)
{
    for (int i = 0; i < binded_assets.size(); i++)
    {
        if (binded_assets[i].type != value || !bindingThere(binded_assets[i]) ||
            strcmp(extern_text.getText(binded_assets[i].shortname_ref), name) != 0)
            continue;
        const char *sign = extern_text.getText(binded_assets[i].sign_ref);
        const char *at = strstr(sign, name);
        while (at != NULL && !(at > sign && at[-1] == ' ' && (at[strlen(name)] == ';' || at[strlen(name)] == '[')))
            at = strstr(at + 1, name);
        if (at == NULL)
            return false;
        for (const char *c = sign; c < at; c++)
            if (*c == '*')
                return true;
        return false;
    }
    return false;
}

// `external CRGB leds[96, 128];` with leds bound as a pointer ("CRGB *",
// the address of a CRGB * variable): an array of these dimensions behind
// that pointer. The dimensions get a trailing " *" (their readers stop at
// the numbers), and the variable visitors load the pointer before
// indexing, so leds[y, x] and leds[i] go where it points. The script's
// array declaration used to win: the pointer's own address was taken for
// the pixels, and the first store wrote over memory.
static void markPointerToArray(NodeToken *nd)
{
    if (nd->_nodetype != defExtGlobalVariableNode || !nd->isPointer)
        return;
    const char *t = nd->getTargetText();
    if (t == NULL || t[0] != '@' || !boundAsPointer(nd->getText()))
        return;
    nd->addTargetText(string_format("%s *", t));
}

// `char *names[3]`: an array of pointers, 4-byte elements each holding an
// address (it used to be an array of char, its elements one byte). Its
// elements are uint32_t; the dimensions get " $T", T the pointed-to
// type (their readers stop at the numbers), for `for (s in names)` to
// declare `T *s`. Not for pointers to structures.
static void makePointerArray(NodeToken *type, NodeToken *nd, int elements)
{
    const char *t = nd->getTargetText();
    if (!type->isPointer || t == NULL || t[0] != '@' || type->type != TokenKeywordVarType)
        return;
    int pointee = nd->_vartype;
    nd->_vartype = __uint32_t__;
    nd->_total_size = elements * 4;
    nd->addTargetText(string_format("%s $%d", t, pointee));
}

// The element type of an array of pointers (see makePointerArray()), or -1.
static int pointerArrayTarget(const char *t)
{
    const char *d = t != NULL ? strstr(t, " $") : NULL;
    return d != NULL ? atoi(d + 2) : -1;
}

// An argument that is an element of an array of pointers, names[i]: the
// type it points to (char for char *names[]), else -1. Its elements are
// stored as uint32_t, but it is a char * for the call's signature.
static int pointerArrayElement(NodeToken *arg)
{
    NodeToken *e = arg->children_size() == 1 ? arg->getChildPtr(0) : NULL;
    if (e == NULL || e->target == EOF_TEXTARRAY)
        return -1;
    // a char * member: shop[i].name, one.name
    if (e->type == TokenUserDefinedVariableMember)
        return pointerArrayTarget(e->getTargetText());
    if (!e->isPointer || e->children_size() == 0 ||
        !(e->_nodetype == globalVariableNode || e->_nodetype == extGlobalVariableNode))
        return -1;
    return pointerArrayTarget(e->getTargetText());
}

// Whether an expression is a pointer: p, an array's name, f() returning
// one, p + n.
static bool isPointerExpr(NodeToken *n)
{
    if (n->_nodetype == changeTypeNode && n->children_size() == 1)
        return isPointerExpr(n->getChildPtr(0));
    if (n->_nodetype == binOpNode && (n->type == TokenAddition || n->type == TokenSubstraction) &&
        n->children_size() == 2)
        return isPointerExpr(n->getChildPtr(0)) && !isPointerExpr(n->getChildPtr(1));
    return n->isPointer && !n->asPointer &&
           (n->children_size() == 0 || n->_nodetype == callFunctionNode);
}

// An argument `p - q` between two pointers: a number of elements, an int
// for the call's signature, as in C. A pointer on the right is enough
// (n - p is not a pointer either).
static bool isPointerDifference(NodeToken *arg)
{
    NodeToken *e = arg->children_size() == 1 ? arg->getChildPtr(0) : NULL;
    return e != NULL && e->_nodetype == binOpNode && e->type == TokenSubstraction &&
           e->children_size() == 2 && isPointerExpr(e->getChildPtr(1));
}

// `int a[] = {5, 6, 7};` takes its size from the values (it used to be
// one element long, the other values written over the next globals), and
// `int a[2] = {5, 6, 7};` is an error. nd is the array's declaration node,
// its values in its children; the scope's copy of the variable gets the
// size too, for `for (x in a)`.
static void sizeArrayFromInitializer(NodeToken *nd, Token *at)
{
    varType *vt = nd->getVarTypeObj();
    const char *t = nd->getTargetText();
    if (vt == NULL || vt->_varSize == 0 || t == NULL || t[0] != '@')
        return;
    int count = nd->children_size();
    // `@1`, or `@1 $T` for pointers: no size given
    if (strncmp(t, "@1", 2) == 0 && (t[2] == 0 || (t[2] == ' ' && (t[3] < '0' || t[3] > '9'))))
    {
        nd->_total_size = count * vt->_varSize;
        nd->addTargetText(string_format("@1 %d%s", count, t + 2));
        findVariable(current_cntx, nd->getText(), true);
        if (search_result != NULL)
        {
            search_result->_total_size = nd->_total_size;
            search_result->addTargetText(string_format("%s", nd->getTargetText()));
        }
    }
    else if (count > nd->_total_size / vt->_varSize)
    {
        snprintf(error_detail, sizeof(error_detail), "%s holds %d, %d given",
                 nd->getText(), nd->_total_size / vt->_varSize, count);
        Error.error = tooManyInitializers;
        Error.token = at;
    }
}

// `for (x in a)`, `for (int x in a)` and `for (int x : a)`, a an array of
// one dimension with a known size, run the body once per element of a,
// in x. Called on the `for` token: the header is rewritten in the token
// stream as `for (int __forinN = 0; __forinN < size; __forinN++)` and
// *decl gets `int x = a[__forinN];`, which the caller parses at the top
// of the body; for structs and CRGB, *alias instead names x as a[__forinN]
// in the body (see ForInAlias). Without a type, x is the variable of that name when there
// is one (`x = a[__forinN];`), else declared with a's element type.
// Returns false, leaving the tokens alone, when the header is not of this
// form.
bool Parser::rewriteForIn(vect<Token> *decl, ForInAlias *alias)
{
    alias->name = NULL;
    int name = 2;
    if (Match(TokenKeywordVarType, 2) || Match(TokenUserDefinedVariable, 2))
        name = Match(TokenStar, 3) ? 4 : 3; // for (char *s : names)
    if (!Match(TokenOpenParenthesis, 1) || !Match(TokenIdentifier, name) ||
        !Match(TokenIdentifier, name + 2) || !Match(TokenCloseParenthesis, name + 3))
        return false;
    if (!Match(TokenColon, name + 1) &&
        !(Match(TokenIdentifier, name + 1) && strcmp(peek(name + 1)->getText(), "in") == 0))
        return false;

    Token here = *current(); // a copy: reading or inserting tokens moves them
    Token *at = &here;
    renameLocalArrayUse(peek(name + 2));
    findVariable(current_cntx, peek(name + 2)->getText(), false);
    NodeToken *array = search_result;
    if (array == NULL)
    {
        Error.error = impossibletofindvariabledeclaration;
        Error.token = peek(name + 2);
        return true;
    }
    int dims = 0, count = 0;
    const char *t = array->getTargetText();
    if (!array->isPointer || t == NULL || sscanf(t, "@%d %d", &dims, &count) != 2 || dims != 1 ||
        count <= 0)
    {
        snprintf(error_detail, sizeof(error_detail), "%s", array->getText());
        Error.error = forInNeedsArray;
        Error.token = peek(name + 2);
        return true;
    }

    static int forInNum = 0;
    char *index = string_format("__forin%d", forInNum++);
    // a struct array's _vartype is the struct's index in _userDefinedTypes
    if (array->type == TokenUserDefinedVariable || array->_vartype == __CRGB__ || array->_vartype == __CRGBW__)
    {
        ForInAlias a;
        a.name = strdup(peek(name)->getText());
        a.tokens[0] = madeToken(at, TokenIdentifier, EOF_VARTYPE, array->getText());
        a.tokens[1] = madeToken(at, TokenOpenBracket, EOF_VARTYPE, "[");
        a.tokens[2] = madeToken(at, TokenIdentifier, EOF_VARTYPE, index);
        a.tokens[3] = madeToken(at, TokenCloseBracket, EOF_VARTYPE, "]");
        *alias = a;
    }
    // x = a[__forinN];  with the type in front when x is declared here
    else if (name > 2)
    {
        for (int i = 2; i < name; i++)
            decl->push_back(*peek(i));
    }
    else
    {
        findVariable(current_cntx, peek(name)->getText(), false);
        if (search_result == NULL)
        {
            // char *names[]: s is a char *, not the uint32_t it is stored as
            int pointee = pointerArrayTarget(array->getTargetText());
            int type = pointee >= 0 ? pointee : array->_vartype;
            decl->push_back(madeToken(at, TokenKeywordVarType, type, _varTypes[type].varName));
            if (pointee >= 0)
                decl->push_back(madeToken(at, TokenStar, EOF_VARTYPE, "*"));
        }
    }
    if (alias->name == NULL)
    {
        decl->push_back(madeToken(at, TokenIdentifier, EOF_VARTYPE, peek(name)->getText()));
        decl->push_back(madeToken(at, TokenEqual, EOF_VARTYPE, "="));
        decl->push_back(madeToken(at, TokenIdentifier, EOF_VARTYPE, array->getText()));
        decl->push_back(madeToken(at, TokenOpenBracket, EOF_VARTYPE, "["));
        decl->push_back(madeToken(at, TokenIdentifier, EOF_VARTYPE, index));
        decl->push_back(madeToken(at, TokenCloseBracket, EOF_VARTYPE, "]"));
        decl->push_back(madeToken(at, TokenSemicolon, EOF_VARTYPE, ";"));
    }

    // the header, up to its `)`
    for (int i = 2; i < name + 3; i++)
        _tks->remove(2);
    char *size = string_format("%d", count);
    Token header[] = {
        madeToken(at, TokenKeywordVarType, __int__, "int"),
        madeToken(at, TokenIdentifier, EOF_VARTYPE, index),
        madeToken(at, TokenEqual, EOF_VARTYPE, "="),
        madeToken(at, TokenNumber, __int__, "0"),
        madeToken(at, TokenSemicolon, EOF_VARTYPE, ";"),
        madeToken(at, TokenIdentifier, EOF_VARTYPE, index),
        madeToken(at, TokenLessThan, EOF_VARTYPE, "<"),
        madeToken(at, TokenNumber, __int__, size),
        madeToken(at, TokenSemicolon, EOF_VARTYPE, ";"),
        madeToken(at, TokenIdentifier, EOF_VARTYPE, index),
        madeToken(at, TokenPlusPlus, EOF_VARTYPE, "++"),
    };
    for (int i = 0; i < (int)(sizeof(header) / sizeof(header[0])); i++)
        _tks->insert(2 + i, header[i]);
    free(index);
    free(size);
    return true;
}

// One value of a global array's initializer: a number, or a list of
// them in braces for an element of a struct array (`{1, 2.5}`) or a CRGB
// (`{255, 0, 0}`), its values in the children of one node.
void Parser::parseInitializerValue()
{
    if (!Match(TokenOpenCurlyBracket))
    {
        parseFactor();
        return;
    }
    current_node = current_node->addChild(NodeToken(current(), statementNode));
    next();
    while (!Match(TokenCloseCurlyBracket))
    {
        parseInitializerValue();
        RETURN_IF_ERROR
        if (Match(TokenComma))
            next();
        else if (!Match(TokenCloseCurlyBracket))
            RETURN_ERROR(expectingClosingBracket)
    }
    next();
    current_node = current_node->parent;
}

void Parser::parseProgram()
{
    // for-loop external-store tracking starts afresh with every program
    _for_num = 0;
    nbofextern = 0;
    extvariablestore = NULL;

    int memberpos = 0;
    int _start = 0;
    int _pos = 0;
    isExtra=false;
    // functions.clear();
    // main_context.clear();
    struct_name = NULL;
    //    int _totalsize = 0;

    current_cntx = &main_context;
    function_cntx.parent=&main_context;
    ext_function_cntx.parent=&main_context;
    current_node = &program;
    Error.error = 0;
    clearNamedConstants();
    while (Match(TokenEndOfFile) == false)
    {
        if (progressScript != NULL && compileProgressWanted())
        {
            // one top-level declaration at a time: how far into the text
            uint32_t done, total;
            progressScript->progress(&done, &total);
            compileProgressPart(0, parsedEnd, done, total, "parsing");
        }
        isStructFunction = false;
        current_cntx=&main_context;
        if (Match(TokenUnknown))
            RETURN_ERROR(unknownToken)
        if (Match(TokenShaderError))
        {
            // found while the shader was translated (shader.cpp)
            shaderErrorDetail(error_detail, sizeof(error_detail));
            RETURN_ERROR(shaderError)
        }

        if (Match(TokenKeywordStruct))
        {
            function_cntx.clear();   
            current_cntx =&function_cntx; //current_cntx->addChild(NodeToken());
            current_cntx->type = TokenKeywordStruct;
            next();
            if (Match(TokenUserDefinedName))
            {
                varType usded = varType();
                usded._varType = __userDefined__;
                usded.fillers = 0;
                usded.pointerMembers = 0;
                memberpos = 0;
                _start = 0;
                _pos = 0;

                usded.varName = current()->getText();
                struct_name = usded.varName;
                next(); //{

                next(); // int
                while (!Match(TokenCloseCurlyBracket) and !Match(TokenEndOfFile))
                {
                    // `char *name;`: a pointer field, the 4 bytes of an
                    // address, read and written as a uint32_t (it used to
                    // be refused)
                    if (Match(TokenKeywordVarType) && Match(TokenStar, 1) && Match(TokenIdentifier, 2) &&
                        !Match(TokenOpenParenthesis, 3))
                    {
                        usded.pointerMembers |= 1u << memberpos;
                        usded.pointees[memberpos] = current()->_vartype;
                        current()->_vartype = __uint32_t__;
                        current()->addText("uint32_t");
                        _tks->remove(1);
                    }

                    if (Match(TokenUserDefinedVariable) and Match(TokenOpenParenthesis, 1))
                    {
                        isStructFunction = true;
                        NodeToken _nd = NodeToken(UnknownNode);
                        _nd._nodetype = typeNode;
                        _nd.type = TokenKeywordVarType;
                        _nd._vartype = __void__;
                        _nd.textref = EOF_TEXT;

                        nodeTokenList.push_back(_nd);

                        current()->addText(string_format(_s_dot_underscore_arobase_s, usded.varName, current()->getText()));
                        parseDefFunction();

                        if (Error.error)
                        {
                            return;
                        }
                        isStructFunction = false;
                    }
                    else if (Match(TokenKeywordVarType) and Match(TokenIdentifier, 1) and Match(TokenOpenParenthesis, 2))
                    {
                        isStructFunction = true;
                        parseType();
                        if (Error.error)
                        {

                            return;
                        }

                        current()->addText(string_format(_s_dot_s_, usded.varName, current()->getText()));
                        parseDefFunction();

                        if (Error.error)
                        {
                            return;
                        }
                        isStructFunction = false;
                    }
                    else if (Match(TokenKeywordVarType) and Match(TokenIdentifier, 1) and !Match(TokenOpenParenthesis, 2))
                    {
                        varType *__v = current()->getVarTypeObj();
                        if (!alignStructMember(&usded, &_start, &_pos, __v))
                            RETURN_ERROR(structTooManyFields)
                        usded.starts[memberpos] = _start;

                        usded.types[memberpos] = __v->_varType;
                        usded.memberSize[memberpos] = __v->size;
                        _start += __v->total_size;
                        for (int _var = 0; _var < __v->size; _var++)
                        {
                            usded.load[_pos] = __v->load[_var];
                            usded.store[_pos] = __v->store[_var];
                            usded.sizes[_pos] = __v->sizes[_var];
                            _pos++;
                        }
                        next(); // name
                        NodeToken nd = NodeToken(current(), defLocalVariableNode);
                        nd.type = TokenUserDefinedVariableMember;
                        nd._vartype = __v->_varType;
                        nd.stack_pos = 1000 * (_start - __v->total_size) + _STACK_SIZE;
                        nd._total_size = __v->size;
                        nd.asPointer = true;
                        nd.isPointer = true;
                        current_cntx->addChild(nd);

                        usded.membersNames[memberpos] = current()->getText();
                        // printf(" addinr %s.%s\r\n",usded.varName.c_str(),current()->text.c_str());
                        next(); // ;
                        while (Match(TokenComma))
                        {
                            // next();
                            memberpos++;
                            if (!alignStructMember(&usded, &_start, &_pos, __v))
                                RETURN_ERROR(structTooManyFields)
                            usded.starts[memberpos] = _start;

                            usded.types[memberpos] = __v->_varType;
                            usded.memberSize[memberpos] = __v->size;
                            _start += __v->total_size;
                            for (int _var = 0; _var < __v->size; _var++)
                            {
                                usded.load[_pos] = __v->load[_var];
                                usded.store[_pos] = __v->store[_var];
                                usded.sizes[_pos] = __v->sizes[_var];
                                _pos++;
                            }
                            next(); // name
                            NodeToken nd = NodeToken(current(), defLocalVariableNode);
                            nd.type = TokenUserDefinedVariableMember;
                            nd._vartype = __v->_varType;
                            nd.stack_pos = 1000 * (_start - __v->total_size) + _STACK_SIZE;
                            nd._total_size = __v->size;
                            nd.asPointer = true;
                            nd.isPointer = true;
                            current_cntx->addChild(nd);

                            usded.membersNames[memberpos] = current()->getText();
                            // printf(" addinr %s.%s\r\n",usded.varName.c_str(),current()->text.c_str());
                            next(); // ;
                        }
                        if (!Match(TokenSemicolon))
                            RETURN_ERROR(expectingSemicolon)

                        next();
                        memberpos++;
                    }
                    else
                    {
                        Error.error = 1;
                        Error.token = current();
                        return;
                    }
                }
                // tail padding: sizeof is a multiple of the struct's
                // alignment, as in C, so arrays of it have C's stride
                if (!padStruct(&usded, &_start, &_pos, structAlignment(usded.sizes, _pos)))
                    RETURN_ERROR(structTooManyFields)
                usded.size = _pos;
                usded.total_size = _start;
                usded._varSize = _start;
                // A struct the host bound with bindStruct() is already
                // defined when the script repeats it: accepted if it is
                // the same, an error if it differs.
                int previous = findStruct(usded.varName);
                if (previous > -1)
                {
                    if (!sameStruct(_userDefinedTypes.getptr(previous), &usded, memberpos))
                        RETURN_ERROR(structRedefined)
                }
                else
                {
                    // a variable of a structure keeps its index in a
                    // uint8_t (NodeToken::_vartype): the 257th wrapped to
                    // the first, and its members were looked up there
                    if (_userDefinedTypes.size() >= 256)
                        RETURN_ERROR(tooManyStructs)
                    _userDefinedTypes.push_back(usded);
                }
                next(); // }
                if (!Match(TokenSemicolon))
                    RETURN_ERROR(expectingSemicolon)
                next(); // ;
            }
            // if (!oneFunction)
            //{

            current_cntx = current_cntx->parent;

            isStructFunction = false;
            // struct_name is set above (~line 136) the moment a struct
            // definition starts, so every method call resolved afterward
            // -- for the rest of the *entire* script, not just while
            // still inside this struct's own body -- can find the
            // current struct's methods by qualified name. Nothing reset
            // it back to NULL once this struct's definition ends, so it
            // stayed set to the last-parsed struct's name for everything
            // parsed afterward: every call site of the form
            // `identifier.method(...)` anywhere later in the script,
            // regardless of which struct `identifier` actually is or
            // whether it's local/global/an array element, went through
            // parseArguments()'s `struct_name != NULL` branch instead of
            // its `struct_name == NULL` branch -- hardcoding the self-
            // pointer argument as a local variable at a fixed stack
            // offset (_STACK_SIZE) instead of reusing the self node
            // parseUserDefinedVariableMember() (~line 2830) already
            // built and correctly tagged as local/global based on how
            // `identifier` was actually declared. Confirmed via a direct
            // codegen comparison: `counter c; ... c.increment();` at
            // global scope compiled to `l32i a10,a1,56` (garbage -- reads
            // whatever another function happened to leave on the stack)
            // instead of `l32r a5,@_c` for the exact same script's very
            // next reference to `c.count`, which does go through the
            // correct path. v1 (upstream ESPLiveScript) never has this
            // problem in the first place -- its own struct_name
            // (NodeToken.h) is declared once and never assigned anywhere
            // else, so the equivalent branch there is permanently dead.
            struct_name = NULL;
            // }
        }

        else if (Match(TokenKeywordJson))
        {
            // `json "path.to.value" as int myVar;` -- ported from
            // upstream ESPLiveScript's ESPLiveScript.h. Only records the
            // path/name/type as a jsonBindingNode here; the actual
            // variable declaration (real storage + a @_name label) comes
            // from the ordinary "TYPE IDENTIFIER ;" path at the bottom of
            // this loop running again on the *same* "int myVar;" tokens
            // next iteration -- see the prev() calls below, the same
            // rewind trick upstream's parser uses for this.
            next(); // consume "json"
            char *jsonPath;
            if (Match(TokenString))
            {
                // getText() on a string token includes its enclosing quotes
                // (tokenize.cpp captures the whole "..." span) -- strip them,
                // since this is used as a literal path/key, not displayed
                // script text.
                char *rawJsonPath = current()->getText();
                int rawLen = (int)strlen(rawJsonPath);
                if (rawLen >= 2 && rawJsonPath[0] == '"' && rawJsonPath[rawLen - 1] == '"')
                    jsonPath = strndup(rawJsonPath + 1, rawLen - 2);
                else
                    jsonPath = strdup(rawJsonPath);
                next(); // consume the path string
            }
            else if (Match(TokenIdentifier) || Match(TokenUserDefinedVariable))
            {
                // v1's unquoted form: json dp.value as int g;
                jsonPath = strdup(current()->getText());
                next();
                while (Match(TokenMember) && (Match(TokenIdentifier, 1) || Match(TokenUserDefinedVariable, 1)))
                {
                    next();
                    char *joined = string_format("%s.%s", jsonPath, current()->getText());
                    free(jsonPath);
                    jsonPath = joined;
                    next();
                }
            }
            else
                RETURN_ERROR(expectingJsonPathString)
            if (!Match(TokenKeywordAs))
            {
                free(jsonPath);
                RETURN_ERROR(expectingAs)
            }
            next(); // consume "as"

            parseType();
            if (Error.error)
            {
                free(jsonPath);
                return;
            }
            NodeToken typeNd = nodeTokenList.pop_back();

            if (!Match(TokenIdentifier))
            {
                free(jsonPath);
                RETURN_ERROR(expectingASMorInt)
            }

            NodeToken jnd = NodeToken(jsonBindingNode);
            jnd.setText(jsonPath); // ownership transferred to the Text pool
            jnd.addTargetText(current()->getText());
            jnd._vartype = typeNd._vartype;
            // the variable's size in bytes, `char name[16]` included, so a
            // string or an array is never written past its end
            {
                int elementSize = typeNd.getVarTypeObj() != NULL ? typeNd.getVarTypeObj()->total_size : 4;
                int count = 1;
                if (Match(TokenOpenBracket, 1) && Match(TokenNumber, 2) && Match(TokenCloseBracket, 3))
                    count = atoi(_tks->peek(2)->getText());
                jnd._total_size = typeNd.isPointer ? 4 : elementSize * count;
            }
            program.addChild(jnd);

            prev(); // undo parseType()'s next() past the type name
            if (typeNd.isPointer)
                prev(); // ...and past the '*' too, if there was one
        }
        else if (Match(TokenKeywordEnum))
        {
            parseEnum();
            RETURN_IF_ERROR
        }
        else if (constSeen && parseConstants())
        {
            RETURN_IF_ERROR
        }
        else if (Match(TokenKeywordSafeMode))
        {
            safeMode = true;
            next();
        }
        else if (Match(TokenKeywordSaveReg))
        {
            saveReg = true;
            next();
        }
        else if (Match(TokenKeywordSaveRegAbs))
        {
            saveRegAbs = true;
            next();
        }
        else
        {
            parseType();
            RETURN_IF_ERROR
            if (Match(TokenOpenParenthesis, 1))
            {
                // refused here: calling it ended in the assembler's "label
                // @_stackr not found"
                if (nodeTokenList.backptr()->type == TokenUserDefinedVariable && !nodeTokenList.backptr()->isPointer &&
                    !isExternal && !isASM)
                    RETURN_ERROR(structReturn)

                parseDefFunction();

                if (Error.error)
                {
                    return;
                }
            }
            else
            {
                nodeTokenList.push_back(nodeTokenList.back());
                parseVariableForCreation();
                if (Error.error)
                {

                    return;
                }
                NodeToken nd = nodeTokenList.pop_back();
              
               // PARSER_LOG("gert %s",nd.getText());
                NodeToken _t = nodeTokenList.pop_back();
                if (isExternal)
                {
                    nd._nodetype = (int)defExtGlobalVariableNode;

                    isExternal = false;
                }
                else
                {
                    nd._nodetype = (int)defGlobalVariableNode;
                }
               
               //PARSER_LOG("gert %s %s",nd.getText(),_t.getText());
                // A bare pointer declaration ("TYPE *name;", no brackets)
                // needs 4 bytes of storage (an address, on this 32-bit
                // target) regardless of the pointee type's own size --
                // copyPrty() instead computes pointee-size*1 for this case
                // (right for "TYPE name[N];", which arrives with its real
                // dimension already in nd._total_size, wrong for a bare
                // pointer, which is always left at the untouched default
                // of 1). Checked here, not inside copyPrty() itself, since
                // that function is also used to resolve references to an
                // *existing* pointer/array (createNodeVariable()'s
                // `copyPrty(search_result, &v)`), where the destination
                // node legitimately starts at the same (isPointer=true,
                // _total_size==1) state for a *stride* computation that
                // must not be overridden this way -- confirmed against a
                // struct-array field read (`arr[i].b`) regressing to the
                // wrong stride when this override lived in copyPrty()
                // instead.
                bool wasBarePointerDecl = _t.isPointer && nd._total_size == 1;
                int elements = nd._total_size;
                copyPrty(&_t, &nd);
                if (wasBarePointerDecl)
                    nd._total_size = 4;
                makePointerArray(&_t, &nd, elements);
                markPointerToArray(&nd);
                _t.clear();
             // PARSER_LOG("gert %s %s",nd.getText(),_t.getText());

                current_node = program.addChild(&nd);
               // PARSER_LOG("gert %s %s",current_node->getText(),_t.getText());
                tmp_sav = current_node;
                current_cntx->addChildClear(nd);
               // PARSER_LOG("gert %s %s",nd.getText(),_t.getText());
                if (Match(TokenComma))
                {
                    while (Match(TokenComma))
                    {
                        next();
                        nodeTokenList.push_back(nodeTokenList.back());
                        parseVariableForCreation();
                        if (Error.error)
                        {

                            return;
                        }
                        NodeToken nd = nodeTokenList.pop_back();
                        NodeToken _t = nodeTokenList.pop_back();
                        if (isExternal)
                        {
                            nd._nodetype = (int)defExtGlobalVariableNode;

                            isExternal = false;
                        }
                        else
                        {
                            nd._nodetype = (int)defGlobalVariableNode;
                        }
                        // See the first declarator's identical guard above
                        // for why this is needed and why it's checked here
                        // rather than inside copyPrty() itself.
                        {
                            bool wasBarePointerDecl = _t.isPointer && nd._total_size == 1;
                            int elements = nd._total_size;
                            copyPrty(&_t, &nd);
                            if (wasBarePointerDecl)
                                nd._total_size = 4;
                            makePointerArray(&_t, &nd, elements);
                            markPointerToArray(&nd);
                        }

                        current_node = program.addChild(nd);
                        tmp_sav = current_node;
                        current_cntx->addChildClear(nd);
                    }
                    if (!Match(TokenSemicolon))
                        RETURN_ERROR(expectingSemicolon)

                    else
                    {
                        next();
                       // nodeTokenList.backptr()->clear();
                        nodeTokenList.pop_back();
                        current_node = current_node->parent;
                    }
                }
                else if (Match(TokenSemicolon))
                {
                    //nodeTokenList.backptr()->clear();
                    nodeTokenList.pop_back();

                    if (current_node->type == TokenUserDefinedVariable)
                    {
                        current()->addText(string_format(_s_dot_underscore_arobase_s_openp_closep, current_node->getVarTypeObj()->varName, current_node->getVarTypeObj()->varName));
                        findFunction(&functions, current()->getText());

                        if (search_result != NULL)
                        {
                            NodeToken d = NodeToken(*current_node);
                            d._nodetype = callConstructorNode;
                            current_node = current_node->parent;
                            current_node = current_node->addChild(d);
                        }
                    }

                    current_node = current_node->parent;
                    next();
                }
                else if (Match(TokenEqual) && Match(TokenString, 1))
                {
                   // nodeTokenList.backptr()->clear();
                   
                    nodeTokenList.pop_back();
                    next();
                    current_node->addChild(NodeToken(current(), stringNode));
                    next();
                    if (!Match(TokenSemicolon))
                        RETURN_ERROR(expectingSemicolon)

                    next();
                    Error.error = 0;

                    current_node = current_node->parent;
                }

                else if (Match(TokenEqual) && Match(TokenOpenCurlyBracket, 1))
                {
                    //nodeTokenList.backptr()->clear();
                  PARSER_LOG("size:%s",nodeTokenList.backptr()->getText());
                   //nodeTokenList.pop_back();
                   
                    next();
                    next();
                    parseInitializerValue();
                    if (Error.error)
                    {
                        return;
                    }
                    while (Match(TokenComma))
                    {
                        next();
                        parseInitializerValue();
                        if (Error.error)
                        {
                            return;
                        }
                    }
                    if (!Match(TokenCloseCurlyBracket))
                        RETURN_ERROR(expectingClosingBracket)
                    sizeArrayFromInitializer(current_node, current());
                    RETURN_IF_ERROR
                    next();
                    if (!Match(TokenSemicolon))
                        RETURN_ERROR(expectingSemicolon)
                    next();
                    Error.error = 0;
                    // __sav_pos = _tks->position;

                    // _tks->position = __sav_pos;
                    current_node = current_node->parent;
                    
                }

                else if (Match(TokenEqual) and Match(TokenUserDefinedVariable, 1) and Match(TokenOpenParenthesis, 2) and current_node->type == TokenUserDefinedVariable)
                {

                   // nodeTokenList.backptr()->clear();
                    nodeTokenList.pop_back();
                    next();
                    current()->addText(string_format(_s_dot_underscore_arobase_s, current_node->getVarTypeObj()->varName, current()->getText()));
                    NodeToken nd = NodeToken(*current_node);
                    if (current_node->_nodetype == defGlobalVariableNode)
                        nd._nodetype = globalVariableNode;
                    else
                        nd._nodetype = localVariableNode; // globalVariableNode;
                    nd.type = TokenUserDefinedVariableMemberFunction;
                    nd.isPointer = true;
                    nd._total_size = current_node->getVarTypeObj()->total_size;

                    nodeTokenList.push_back(nd);
                    isStructFunction = true;
                    current_node = current_node->parent;
                    parseFunctionCall();

                    if (Error.error)
                    {
                        return;
                    }
                    if (!Match(TokenSemicolon))
                        RETURN_ERROR(expectingSemicolon)

                    next();
                    //       current_node->getChildAtPos(current_node->children_size() - 1)->getChildAtPos(2)->getChildAtPos(0)->copyChildren(par);
                    isStructFunction = false;
                    Error.error = 0;
                    // current_node = current_node->parent;
                    // return;
                }
                else if (Match(TokenEqual))
                {
                   // nodeTokenList.backptr()->clear();
                    nodeTokenList.pop_back();
                    next();
                    NodeToken nd = NodeToken(*current_node);
                    nd._nodetype = storeGlobalVariableNode;
                    current_node = current_node->parent;
                    current_node = current_node->addChild(NodeToken(assignementNode));
                    current_node->addChild(nd);

                    parseExprAndOr(); // a full expression: comparisons, && ||, ?:
                    if (Error.error)
                    {
                        return;
                    }
                    if (!Match(TokenSemicolon))
                        RETURN_ERROR(expectingSemicolon)

                    next();
                    current_node = current_node->parent;
                    //  current_node=current_node->parent;
                }

                else if (!Match(TokenSemicolon))
                    RETURN_ERROR(expectingSemicolon)
            }
        }
    }
}

void Parser::parseType()
{
#ifdef PARSER_DEBUG
    updateMem();
#endif

    NodeToken _nd = NodeToken(UnknownNode);
    if (Match(TokenExternal))
    {
        isExternal = true;
        next();
    }
    else if (Match(TokenKeywordASM))
    {
        isASM = true;
        next();
    }

    if (Match(TokenKeywordVarType) or Match(TokenUserDefinedVariable))
    {

        _nd._nodetype = typeNode;
        _nd.type = current()->type;
        _nd._vartype = current()->_vartype;
        _nd.textref = current()->textref;
        int k = findStruct(current()->getText());
        if (k > -1)
        {
            _nd._vartype = k;
            _nd._total_size = _userDefinedTypes[k]._varSize;
        }

        next();
        if (Match(TokenStar))
        {
            _nd.isPointer = true;
            next();
        }
        else
        {
            _nd.isPointer = false;
        }
    }
    else if (Match(TokenSemicolon))
    {
        next();
    }
    else
        RETURN_ERROR(expectingASMorInt)
    Error.error = 0;
    nodeTokenList.push_back(_nd);
    return;
}

void Parser::parseVariableForCreation()
{
#ifdef PARSER_DEBUG
    updateMem();
#endif
    findVariable(current_cntx, current(), true);
    // _handle_ is declared for every script (Parser::parse()); a global
    // declaration of it in the script itself, as v1-era scripts and
    // preludes have, is the same variable.
    if (search_result != NULL &&
        !(current_cntx == &main_context && strcmp(current()->getText(), _handle_) == 0))
        RETURN_ERROR(alreadyDeclaredVariableInScope);

    if (Match(TokenOpenBracket, 1))
    {
        // the elements of `pt *a[3]` would be read as structures
        if (nodeTokenList.size() > 0 && nodeTokenList.backptr()->_nodetype == typeNode &&
            nodeTokenList.backptr()->type == TokenUserDefinedVariable && nodeTokenList.backptr()->isPointer && !isExternal)
            RETURN_ERROR(structPointerArray)

        // we are in the case led[];
        char *sizestr = NULL;
        int j = 0;
        NodeToken var = NodeToken(current());
        next();
        next();
        var._total_size = 1;
        foldConstant();
        if (Match(TokenNumber))
        {
            j++;
            if (current()->getVarType() == __int__)
            {
                var._total_size *= stringToInt(current()->getText());
                sizestr = str_concat(_s_space_s_, sizestr, current()->getText());

                next();
            }
            else
                RETURN_ERROR(expectingInteger)

            while (Match(TokenComma))
            {
                next();
                // displaytoken(current());

                foldConstant();
                if (current()->getVarType() == __int__)
                {
                    j++;
                    var._total_size *= stringToInt(current()->getText());
                    sizestr = str_concat(_s_space_s_, sizestr, current()->getText());
                    next();
                }
                else
                    RETURN_ERROR(expectingInteger)
            }
            if (Match(TokenCloseBracket))
            {
                var.isPointer = true;
                var._nodetype = defGlobalVariableNode; // we can't have arrays in the stack
                                                       // var._total_size = stringToInt(num.getText());
                if (sizestr == NULL)
                    sizestr = string_format(_arobase_d, j);
                else
                {
                    char *tmp = string_format(_arobase_d_s, j, sizestr);
                    free(sizestr);
                    sizestr = tmp;
                }

                var.addTargetText(sizestr);
                next();
                // resParse result;
                Error.error = 0;
                nodeTokenList.push_back(var);
                return;
            }
            else
                RETURN_ERROR(expectingClosingBracket)
        }
        else if (Match(TokenCloseBracket))
        {
            var.isPointer = true;
            var._nodetype = defGlobalVariableNode; // we can't have arrays in the stack
                                                   // var._total_size = stringToInt(num->text);
            // `name[]`: an array of one dimension, its size unknown. Without
            // this mark it looked like `T *name`, and since pointers are
            // dereferenced when indexed, a[i] read the array's first bytes
            // as an address (bindVariable("CRGB", "leds", "[]", leds)).
            var.addTargetText(string_format(_arobase_d, 1));
            next();

            Error.error = 0;
            nodeTokenList.push_back(var);
            return;
        }
        else
            RETURN_ERROR(expecitngIntegerorClosingBracket)
    }
    else
    {
        NodeToken nd = NodeToken(current());
        Error.error = 0;
        nodeTokenList.push_back(nd);
        next();
        return;
    }
}

// `?:` has the lowest precedence of the expression operators, as in C:
// `a < b ? x : y` is `(a < b) ? x : y`. parseExprAndOr() builds the
// conditional once the whole &&/|| expression to its left has been
// parsed. parseTerm() still accepts a factor directly followed by `?`
// (`x = flag ? 1 : 2;`, in the contexts that parse with parseExpr() and
// never reach parseExprAndOr()) -- except while parseExprConditionnal()
// is parsing an operand of a comparison, where taking it would bind the
// `?` to that operand alone: `a < b ? x : y` used to compile as
// `a < (b ? x : y)`. ternarySuppressed counts those nested operand
// parses; parseFactor() clears it while parsing what is inside its own
// parentheses, brackets and call arguments, which are expressions of
// their own.
static int ternarySuppressed = 0;
namespace
{
struct TernaryScope
{
    int saved;
    explicit TernaryScope(int value) : saved(ternarySuppressed) { ternarySuppressed = value; }
    ~TernaryScope() { ternarySuppressed = saved; }
};
}

// A variable declared `S *p` (not an array `S p[N]`, not a member).
static bool isStructPointer(NodeToken *nd)
{
    if (!nd->isPointer)
        return false;
    // a CRGB * or CRGBW *: red, green, blue (white) as a structure's members
    if ((nd->_vartype == __CRGB__ || nd->_vartype == __CRGBW__) && nd->type != TokenUserDefinedVariable)
    {
        const char *t = nd->getTargetText();
        return t == NULL || t[0] != '@';
    }
    if (nd->type != TokenUserDefinedVariable || nd->_vartype == EOF_VARTYPE)
        return false;
    const char *t = nd->getTargetText();
    return t == NULL || t[0] != '@';
}

static bool isDecimalNumber(NodeToken *nd)
{
    if (nd == NULL || nd->_nodetype != numberNode || nd->children_size() != 0)
        return false;
    const char *t = nd->getText();
    if (t == NULL || *t == 0)
        return false;
    for (; *t; t++)
        if (*t < '0' || *t > '9')
            return false;
    return true;
}

static NodeToken numberNodeOf(int value)
{
    Token t = Token(TokenNumber, __int__);
    t.addText(string_format("%d", value));
    return NodeToken(&t, numberNode);
}


void Parser::parseFactor()
{
#ifdef PARSER_DEBUG
    updateMem();
#endif

    Error.error = 0;
    TernaryScope ownExpressions(0);

    // *p and &x apply to the variable read below, and to it alone: the
    // flags they used to set stayed on for the rest of the statement
    bool derefRead = false;
    bool addressOf = false;
    if (Match(TokenStar) && Match(TokenIdentifier, 1))
    {
        derefRead = true;
        next();
    }
    if (Match(TokenUppersand) && Match(TokenIdentifier, 1))
    {
        addressOf = true;
        next();
    }
    rewriteProperty(false); // w.value of a widget
    if (isSizeof(current())) // rewriteSizeof() has made a number of the others
        RETURN_ERROR(sizeofUnknown)
    if (current()->getType() == TokenEndOfFile)
    {

        next();
        return;
    }

    else if (Match(TokenNumber))
    {

        // NodeNumber g = NodeNumber(current());
        current_node->addChild(NodeToken(current(), numberNode));
        if (change_type.size() > 0)
        {
            if (change_type.back()->_vartype != __float__)
            {
                // A bare number literal is tokenized as __float__ (has a
                // '.') or __int__ (tokenize.cpp) -- __uint32_t__ was
                // never actually reachable here, so plain integer
                // literals (e.g. a call argument like `fib(10)`) never
                // propagated their type into change_type, leaving it at
                // its __none__ placeholder. That was invisible as long
                // as __none__'s signature marker happened to be the same
                // string as every numeric type's (both "d"); now that
                // they're distinct ("void" vs "num", matching upstream
                // ESPLiveScript's own convention), the mismatch between a
                // declaration's signature and such a call site's
                // surfaced as a real "function not found" error. Fixed
                // by also propagating __int__.
                if (current()->_vartype == __float__ || current()->_vartype == __uint32_t__ || current()->_vartype == __int__)
                {
                    change_type.back()->_vartype = current()->_vartype;
                }
            }
        }
        next();

        Error.error = 0;
        // result._nd = g;
        // printf("exit factor\n");

        return;
    }

    else if (Match(TokenTilde) && Match(TokenNumber, 1) && peek(1)->getVarType() == __int__)
    {
        next();
        char *text = string_format("%d", ~(int)strtoul(current()->getText(), NULL, 0));
        current()->addText(text); // the pool keeps text
        parseFactor();
        return;
    }
    else if (Match(TokenTilde))
    {
        // ~x is -1 - x
        current_node = current_node->addChild(NodeToken(binOpNode));
        current_node->type = TokenSubstraction;
        current_node->addChild(numberNodeOf(-1));
        next();
        parseFactor();
        RETURN_IF_ERROR
        current_node = current_node->parent;
        return;
    }

    else if (Match(TokenNot) || Match(TokenAddition) || Match(TokenSubstraction) || Match(TokenUppersand) || Match(TokenKeywordFabs) || Match(TokenKeywordAbs))
    {

        current_node = current_node->addChild(NodeToken(unitaryOpNode));
        sav_t.push_back(*current());

        next();

        parseFactor();
        RETURN_IF_ERROR
        current_node->type = sav_t.back().type;
        sav_t.pop_back();
        current_node = current_node->parent;
        Error.error = 0;
        return;
    }

    else if (Match(TokenOpenParenthesis) && Match(TokenKeywordVarType, 1) && Match(TokenCloseParenthesis, 2) && Match(TokenOpenParenthesis, 3))
    {

        next();

        current_node = current_node->addChild(NodeToken(current(), changeTypeNode));

        next(); //)
        next(); //(
        next();

        NodeToken nd = NodeToken(changeTypeNode);
        nd._nodetype = changeTypeNode;
        nd.type = TokenKeywordVarType;
        nd._vartype = current_node->_vartype;

        current_node = current_node->addChild(nd);
        change_type.push_back(current_node);

        parseExpr();
        RETURN_IF_ERROR
        if (Match(TokenCloseParenthesis))
        {
            next();
            Error.error = 0;
            // current_node = current_node->parent;

            // Same gap as parseFactor()'s TokenNumber case above (see its
            // comment): this cast's own result type never propagated
            // into the *enclosing* change_type context (e.g. a call
            // argument like `setPixel((int)(2 * xc - i), j, 1)`'s first
            // argument), so an argument that was only a cast expression
            // -- never a bare literal/identifier for the outer branches
            // to have already caught -- left the enclosing signature's
            // type at __none__.
            // The type is the cast's own (its outer node): the inner one
            // has taken the type of the operands inside, float for
            // (int)(a * 64.0), which made the whole of
            // ((int)(a * 64.0)) & 63 a float expression and lost its &.
            uint8_t _castType = current_node->parent->_vartype;
            current_node = current_node->parent;
            current_node = current_node->parent;
            change_type.pop_back();
            if (change_type.size() > 0 && change_type.back()->_vartype != __float__)
            {
                if (_castType == __float__ || _castType == __uint32_t__ || _castType == __int__ ||
                    _castType == __uint8_t__ || _castType == __uint16_t__ || _castType == __s_int__ || _castType == __int8_t__ ||
                    _castType == __bool__ || _castType == __ffloat__)
                {
                    change_type.back()->_vartype = _castType;
                }
            }

            // current_node=current_node->parent;
            return;
        }
        else
            RETURN_ERROR(expectingClosingparenthesis)
    }
    else if (Match(TokenOpenParenthesis))
    {
        next();

        parseExprAndOr();

        RETURN_IF_ERROR

        if (Match(TokenCloseParenthesis))
        {
            next();
            Error.error = 0;
            return;
        }
        else
            RETURN_ERROR(expectingClosingparenthesis)
    }

    else if (Match(TokenIdentifier) && !Match(TokenOpenParenthesis, 1))
    {
        getVariable(false);
        if (Error.error)
        {
            return;
        }
        if (derefRead)
        {
            // *p reads p[0]; it used to give the pointer's own address
            if (!tmp_sav->isPointer || tmp_sav->children_size() > 0 || isStructPointer(tmp_sav))
            {
                RETURN_ERROR(derefNotPointer)
            }
            NodeToken c = NodeToken(changeTypeNode);
            c._nodetype = changeTypeNode;
            c.type = TokenKeywordVarType;
            c._vartype = __int__;
            tmp_sav->addChild(c)->addChild(numberNodeOf(0));
        }
        if (addressOf)
        {
            // the visitors' address mode: globals and bound variables
            // (element, member included), and locals kept in the frame
            // (an element included, not a member)
            bool local = tmp_sav->_nodetype == localVariableNode;
            if (!(tmp_sav->_nodetype == globalVariableNode || tmp_sav->_nodetype == extGlobalVariableNode || local) ||
                (local && (tmp_sav->type == TokenUserDefinedVariableMember || tmp_sav->children_size() > 1)))
            {
                RETURN_ERROR(addressNotPossible)
            }
            tmp_sav->asPointer = true;
            if (change_type.size() > 0)
                change_type.back()->isPointer = true;
        }

        if (change_type.size() > 0)
        {

            if (tmp_sav->children_size() == 0 && !(tmp_sav->asPointer))
                change_type.back()->isPointer = tmp_sav->isPointer;
            if (change_type.back()->_vartype != __float__)
            {
                // Same gap as parseFactor()'s TokenNumber case above (see
                // its comment): only float/uint32_t propagated, so a
                // variable declared e.g. `int`/`uint8_t`/`bool` used as a
                // call argument (like `report(c)` with `int c;`) never
                // updated change_type's inferred type either.
                if (tmp_sav->_vartype == __float__ || tmp_sav->_vartype == __uint32_t__ ||
                    tmp_sav->_vartype == __int__ || tmp_sav->_vartype == __uint8_t__ ||
                    tmp_sav->_vartype == __uint16_t__ || tmp_sav->_vartype == __s_int__ || tmp_sav->_vartype == __int8_t__ ||
                    tmp_sav->_vartype == __bool__ || tmp_sav->_vartype == __ffloat__ ||
                    // A char * (a string) as an argument: without its type
                    // the call's signature said "none*", so no function
                    // taking a char * matched (only a string literal, which
                    // sets the type itself, did).
                    (tmp_sav->_vartype == __char__ && change_type.back()->isPointer) ||
                    // a CRGB array: the signature said "void *", and no
                    // function taking a CRGB * could be called with one
                    ((tmp_sav->_vartype == __CRGB__ || tmp_sav->_vartype == __CRGBW__) && change_type.back()->isPointer))
                {
                    change_type.back()->_vartype = tmp_sav->_vartype;
                }
                // one char, s[i]: a number (its type stayed none, and
                // emit(s[0]) found no function)
                else if (tmp_sav->_vartype == __char__ && !change_type.back()->isPointer &&
                         change_type.back()->_vartype == __none__)
                {
                    change_type.back()->_vartype = __uint8_t__;
                }
            }
        }

        RETURN_IF_ERROR

        return;
    }

    else if (Match(TokenUserDefinedVariable) && Match(TokenOpenParenthesis, 1))
    {
        sav_b = isStructFunction;
        isStructFunction = true;
        NodeToken d = NodeToken(current_node->parent->getChildPtr(0));

        _node_token_stack.push_back(current_node->parent->getChildPtr(0));

        current_node = current_node->parent;

        if (d._nodetype == storeGlobalVariableNode)
            d._nodetype = globalVariableNode;
        else if (d._nodetype == storeLocalVariableNodeAsRegister)
            d._nodetype = localVariableNodeAsRegister;
        else
            d._nodetype = localVariableNode;
        d.type = TokenUserDefinedVariableMemberFunction;
        current_node->children[0]->children_pop();
        current_node->children[0]->children_pop();
        nodeTokenList.push_back(d);

        // current_node->children->clear();
        current()->addText(string_format(_s_dot_underscore_arobase_s, current()->getText(), current()->getText()));
        parseFunctionCall();
        if (Error.error)
        {
            return;
        }
        // current_node->getChildAtPos(current_node->children_size() - 1)->getChildAtPos(2)->getChildAtPos(0)->copyChildren(_node_token_stack.back());
        // 16/03
        nodeTokenList.backptr()->clear();
        _node_token_stack.pop_back();

        isStructFunction = sav_b;
        return;
    }
    else if (Match(TokenIdentifier) && Match(TokenOpenParenthesis, 1))
    {
        sav_b = isStructFunction;
        isStructFunction = false;
        parseFunctionCall();
        if (Error.error)
        {
            return;
        }

        isStructFunction = sav_b;
        return;
    }

    else if (Match(TokenKeywordVarType) && Match(TokenOpenParenthesis, 1))
    {
        // on tente CRGB()
        // token *typeVar = current();
        sav_t.push_back(*current());
        // NodeNumber num = NodeNumber( current());
        current_node = current_node->addChild(NodeToken(current(), numberNode));
        next();
        if (Match(TokenOpenParenthesis))
        {
            for (int i = 0; i < sav_t.back().getVarTypeObj()->size; i++)
            {
                next();
                parseExprAndOr(); // a full expression: comparisons, && ||, ?:
                if (Error.error)
                {
                    next();
                    return;
                }
                // num.addChild(res._nd);
                if (i == sav_t.back().getVarTypeObj()->size - 1)
                {
                    if (!Match(TokenCloseParenthesis))
                        RETURN_ERROR(expectingClosingparenthesis)
                }
                else
                {
                    if (!Match(TokenComma))
                        RETURN_ERROR(expectingcomma)
                }
            }
            next();
            current_node = current_node->parent;
            current_node->_vartype = __CRGB__;
            // resParse result;
            Error.error = 0;

            // result._nd=num;
            sav_t.pop_back();
            return;
        }
        else
            RETURN_ERROR(expectingOpenparenthesis)
    }
    else if (Match(TokenString))
    {
        // printf("in a stirn\n");
        //  NodeToken nd; //=NodeToken();
        NodeToken nd = NodeToken(defGlobalVariableNode);
        nd._nodetype = defGlobalVariableNode;
        nd.type = TokenKeywordVarType;

        nd._vartype = __char__;
        nd.isPointer = true;
        nd.textref = all_text.addText(string_format(_local_string_d, for_if_num));
        for_if_num++;

        current_cntx->addChild(nd);
        program.addChildFront(nd)->addChild(NodeToken(current(), stringNode));

        nd._nodetype = globalVariableNode;

        if (current_node->_nodetype == changeTypeNode)
        {
            current_node->_vartype = __char__;
            current_node->isPointer = true;
        }
        current_node->addChild(nd);
        next();
        // printf("in a stirn end\n");
        return;
    }
    RETURN_ERROR(impossibletofindtoken)
    return;
}
// "setTag(P*|num)" as a person writes it: "setTag(P *, number)".
static void readableSignature(const char *sig, char *out, int size)
{
    int n = 0;
    for (const char *c = sig; *c && n < size - 12; c++)
    {
        if (strncmp(c, "num", 3) == 0 && (c[3] == '|' || c[3] == ')' || c[3] == '*'))
        {
            n += snprintf(out + n, size - n, "number");
            c += 2;
        }
        else if (strncmp(c, "Args", 4) == 0)
        {
            n += snprintf(out + n, size - n, "...");
            c += 3;
        }
        else if (*c == '|')
            n += snprintf(out + n, size - n, ", ");
        else if (*c == '*')
            n += snprintf(out + n, size - n, " *");
        else
            out[n++] = *c;
    }
    out[n] = 0;
}

// For "Function not found": what the call asked for, and the functions
// of that name that do exist (script or bound), in error_detail.
static void describeMissingFunction(const char *wanted)
{
    char text[120];
    // `P a = make();` with a struct P looks for P's method make(): when
    // a plain make() exists, the struct return is what doesn't work
    const char *method = strstr(wanted, "._@");
    if (method != NULL)
    {
        wanted = method + 3;
        findFunction(&functions, (char *)wanted);
        if (search_result != NULL)
        {
            readableSignature(wanted, text, sizeof(text));
            snprintf(error_detail, sizeof(error_detail),
                     "%s can't give a structure: functions can't return one yet", text);
            return;
        }
    }
    readableSignature(wanted, text, sizeof(text));
    int n = snprintf(error_detail, sizeof(error_detail), "%s", text);
    const char *paren = strchr(wanted, '(');
    int len = paren ? (int)(paren - wanted) : (int)strlen(wanted);
    int found = 0;
    const char *header = NULL; // one the script has not included has it
    for (int pass = 0; pass < 2; pass++)
    {
        int count = pass == 0 ? functions.children_size() : binded_assets.size();
        for (int i = 0; i < count && n < (int)sizeof(error_detail) - 1; i++)
        {
            const char *sig;
            if (pass == 0)
                sig = functions.getChildPtr(i)->getText();
            else
            {
                if (binded_assets[i].type != function)
                    continue;
                sig = extern_text.getText(binded_assets[i].sign_ref);
            }
            if (sig == NULL || strncmp(sig, wanted, len) != 0 || sig[len] != '(')
                continue;
            if (pass == 1 && !bindingThere(binded_assets[i]))
            {
                header = scriptHeaderOf(i);
                continue;
            }
            readableSignature(sig, text, sizeof(text));
            n += snprintf(error_detail + n, sizeof(error_detail) - n, "%s%s", found ? ", " : "; there is ", text);
            found++;
        }
    }
    if (found == 0 && header != NULL)
        snprintf(error_detail + n, sizeof(error_detail) - n, "; it is in \"%s\": add the line #include \"%s\"", header,
                 header);
    else if (found == 0)
        snprintf(error_detail + n, sizeof(error_detail) - n, "; no function has that name");
}

void Parser::parseFunctionCall()
{
#ifdef PARSER_DEBUG
    pushToConsole(string_format("functions:%s", __FUNCTION__));
    updateMem();
#endif
    rewriteTaskCall();
    RETURN_IF_ERROR
    // printf("calling  function yves %s\r\n", current()->getText());

    sav_t.push_back(*current());
    next();
    next();

    if (!findCandidate(&functions, sav_t.back().getText()))
    {
        if (struct_name != NULL)
        {
           
            char *v_tmp = string_format(_s_dot_s_, struct_name, sav_t.back().getText());
            if (findCandidate(&functions, v_tmp))
                isStructFunction = true;
               free(v_tmp);
        }
    }
    // printf("calling  function suite\r\n");
    parseArguments();
    //       printf("calling  function suite\r\n");
    if (Error.error)
    {
        return;
    }

    _node_token_stack.push_back(current_node->children_backptr());
    // NodeToken d = current_node->children->back();
    current_node->children_pop();

    char *byteSignature = string_format(_s_s_, sav_t.back().getText(), all_text.getText(byteSigs.back()));
    sav_t.backptr()->addText(string_format(_s_s_, sav_t.back().getText(), all_text.getText(sigs.back())));
    sigs.pop_back();
    byteSigs.pop_back();
    findFunction(&functions, sav_t.back().getText());
    if (search_result == NULL && strcmp(byteSignature, sav_t.back().getText()) != 0)
    {
        // no exact match: with uint8_t arrays as char *, a script or a
        // bound function may take them
        bool bound = false;
        for (int i = 0; i < binded_assets.size() && !bound; i++)
            bound = binded_assets[i].type == function && bindingThere(binded_assets[i]) &&
                    strcmp(extern_text.getText(binded_assets[i].sign_ref), byteSignature) == 0;
        findFunction(&functions, byteSignature);
        if (search_result != NULL || bound)
        {
            sav_t.backptr()->addText(byteSignature); // takes the string
            byteSignature = NULL;
        }
        else
            findFunction(&functions, sav_t.back().getText());
    }
    free(byteSignature);
    // NodeToken *t =search_result;
    if (search_result == NULL)
    {

        if (struct_name != NULL)
        {
            sav_t.push_back(sav_t.back());
            sav_t.backptr()->addText(string_format(_s_dot_s_, struct_name, sav_t.back().getText()));
            findFunction(&functions, sav_t.back().getText());
            isStructFunction = true;
            sav_t.pop_back();
            // sav_t.pop_back();
        }
        if (search_result == NULL)
        {
            
            bool found=false;
            int savestacksize=0;
            for (int i = 0; i < binded_assets.size(); i++)
            {
                // printf("comparing %s ,%s \n\r", external_links[i].signature.c_str(), external_links[i].signature.c_str());
                //   bool
                found = false;
                if (!bindingThere(binded_assets[i]))
                    continue; // in a header the script has not included

                // the varargs marker is in the parameters, not the name
                const char *sig = extern_text.getText(binded_assets[i].sign_ref);
                const char *open = strchr(sig, '(');
                const char *argsMark = open != NULL ? strstr(open, "Args") : NULL;
                if (argsMark != NULL)
                {
                    int l = argsMark - sig;
                    if (l > 0)
                        l--;
                    if (strncmp(extern_text.getText( binded_assets[i].sign_ref), sav_t.back().getText(), l) == 0)
                    {
                        found = true;
                    }
                }
                //else if (external_links[i].signature.compare(string(sav_t.back().getText())) == 0)
                else if (strcmp(extern_text.getText( binded_assets[i].sign_ref),sav_t.back().getText()) == 0)
                {
                    found = true;
                }
                if (found)
                {
                    //   printf("her\n\r");
                    savestacksize = stack_size;
                   // sav_token.push_back(current_node);     
                    sav_current_node=current_node;
                    sav_current_cntx=current_cntx;
                    current_cntx=&ext_function_cntx;
                    isExtra=true;
                    // Auto-declared (bindFunction()-only, no `external` line
                    // in the script) function declarations used to be
                    // parsed into extra_parser -- a scratch NodeToken that
                    // is never a descendant of `program` -- so the
                    // synthesized defExtFunctionNode was registered in the
                    // `functions` lookup table (findFunction() below
                    // succeeds) but program.visitNode() never walked it,
                    // and its jump-table header reservation never got
                    // emitted. Parsing straight into `program` instead
                    // makes it a real part of the tree that gets visited
                    // like any other external declaration.
                    current_node = &program;
                    // string toinsert = external_links[i].name; //"external " + external_links[i].out + " " + external_links[i].name + "("+external_links[i].in + ");";
                   
                    //  main_script.previousChar();
                    // _token_line/pos_in_line/line_ref are globals shared by
                    // every Tokens instance (tokenize.cpp) -- tokenizing this
                    // scratch declaration below (update=true) resets them to
                    // point into extra_script's own buffer (and, worse,
                    // _token_line resets to whatever _tokenizer_start_line
                    // currently is, which during a parseScript() call is a
                    // large negative kPrelude offset, not 1 -- see
                    // script_executable.cpp). extra_script is a local that
                    // gets .clear()'d a few lines down, so without this
                    // save/restore, every token the *real* script tokenizes
                    // after this call returns carries a wrapped-negative
                    // uint16_t line number and a dangling lineref into freed
                    // memory, until the next real newline happens to
                    // resync line_ref -- so any parse error reported before
                    // that point (even one genuinely unrelated to this
                    // function, possibly much later in the script) displays
                    // this declaration's own text/position instead of its
                    // real location.
                    int savedTokenLine = _token_line;
                    int savedPosInLine = pos_in_line;
                    char *savedLineRef = line_ref;
                    Script extra_script;
                    extra_script.clear();

                    extra_script.addContent(  extern_text.getText( binded_assets[i].name_ref));
                    extra_script.init();
                    _tks = &_extra_tks;
                    // extra_script.nextChar();

                    _tks->clear();

                    // next();
                    // prev();
                    pos_in_line = 0;
                    insecond = true;
                    _tks->tokenizelow(&extra_script, true, true, 20);
                    insecond = false;
                    //  printf("%s \n\r",next()->getText());
                    // _for_display=false;

                    // printf("%s \n\r",next()->getText());
                    // printf("%s \n\r",next()->getText());

                    // prev();
                    sav_b = isStructFunction;
                    isStructFunction = false;
                    parseType();

                    if (Error.error)
                    {
                        //         printf("ice\n\r");
                        return;
                    }

                    parseDefFunction();
                    extra_script.clear();
                    _extra_tks.clear();
                    isExtra=false;
                    if (Error.error)
                    {
                        //           printf("cold\n\r");
                        return;
                    }
                    // Restore the real script's own line-tracking state now
                    // that the detour into extra_script is done -- see this
                    // block's opening comment.
                    _token_line = savedTokenLine;
                    pos_in_line = savedPosInLine;
                    line_ref = savedLineRef;
                   // current_node = sav_token.pop_back();
                   // _node_token_stack.pop_back();
                   current_node=sav_current_node;
                    isStructFunction = sav_b;
                    current_cntx=sav_current_cntx;
                    break;
                    // return;

                }

            }
            _tks = &__allTokens;
            
           extra_parser.clear();
            stack_size = savestacksize;
            
            findFunction(&functions, sav_t.back().getText());
            if (search_result == NULL)
            {
                describeMissingFunction(sav_t.back().getText());
                RETURN_ERROR(functionnotfound)
            }
            // current()->type=TokenSemicolon;
            
           
        }
    }

    // NodeToken *res=search_result;

    NodeToken _nd = NodeToken(*search_result);
    if (_nd._nodetype == (int)defExtFunctionNode)
    {

        _nd._nodetype = extCallFunctionNode;
    }
    else // if (_nd._nodetype == (int)defFunctionNode)
    {
        _nd._nodetype = callFunctionNode;
    }

    // NodeExtCallFunction function = NodeExtCallFunction(t);
    _nd.target = search_result_index;
    current_node = current_node->addChild(_nd);
    // current_node->copyChildren(search_result);
    // current_node->addChild(NodeToken(search_result->getChildAtPos(0)));

    // if (search_result->getChildAtPos(0)->_vartype == __float__ and change_type.size() > 0)
    //   change_type.back()->_vartype = __float__;

    if (change_type.size() > 0)
    {
        if (search_result->getChildPtr(0)->children_size() == 0 && !search_result->getChildPtr(0)->asPointer)
            change_type.back()->isPointer = search_result->getChildPtr(0)->isPointer; // n,ew modif here
        if (change_type.back()->_vartype != __float__)
        {
            // Same gap as parseFactor()'s TokenNumber case (see its
            // comment): only float/uint32_t propagated, so a function
            // call returning e.g. int/uint8_t/bool used within another
            // expression never updated change_type's inferred type.
            if (search_result->getChildPtr(0)->_vartype == __float__ || search_result->getChildPtr(0)->_vartype == __uint32_t__ ||
                search_result->getChildPtr(0)->_vartype == __int__ || search_result->getChildPtr(0)->_vartype == __uint8_t__ ||
                search_result->getChildPtr(0)->_vartype == __uint16_t__ || search_result->getChildPtr(0)->_vartype == __s_int__ ||
                search_result->getChildPtr(0)->_vartype == __int8_t__ ||
                search_result->getChildPtr(0)->_vartype == __bool__ || search_result->getChildPtr(0)->_vartype == __ffloat__ ||
                // A function returning char *, as for a char * variable in
                // parseFactor().
                (search_result->getChildPtr(0)->_vartype == __char__ && change_type.back()->isPointer))
            {
                change_type.back()->_vartype = search_result->getChildPtr(0)->_vartype;
            }
        }
    }
    //  NodeToken *o = current_node->addChild(NodeToken(search_result->getChildAtPos(1)));
    //  o->copyChildren(search_result->getChildAtPos(1));

    // sav_nb_arg = function._link->getChildAtPos(1)->children_size();

    nb_sav_args.push_back(search_result->getChildPtr(1)->children_size());
    if (isStructFunction)
    {
        // nb_sav_args.push_back( nb_sav_args.back()-1);
        isStructFunction = false;
    }
    for (int i = 0; i < search_result->getChildPtr(1)->children_size(); i++)
    {
        if (search_result->getChildPtr(1)->getChildPtr(i)->_vartype == __Args__)
        {

            nb_sav_args.pop_back();
            nb_sav_args.push_back(999);
        }
    }

    current_node->_vartype = search_result->getChildPtr(0)->_vartype;

    current_node->addChildClear(_node_token_stack.back());
    _node_token_stack.pop_back();

    if (nb_sav_args.back() != nb_args.back() and nb_sav_args.back() != 999) // if (sav_nb_arg != nb_args.back())
        RETURN_ERROR(wrongnumberofarguments)
    nb_args.pop_back();
    nb_sav_args.pop_back();
    sav_t.pop_back();
    Error.error = 0;
    current_node = current_node->parent;

    return;
}

// The script's own tasks (script_tasks.h). The calls
//   startTask(f, a)                          startTaskOn(f, a, core, priority, stack)
//   waitTask(t)  taskRunning(t)  stopTask(t)  lock(n)  unlock(n)
// become calls of the built-ins
//   __startTaskOn("f", a, 255, 1, 8192, _handle_)   __startTaskOn("f", a, core, priority, stack, _handle_)
//   __taskOp(1, t, _handle_) ...  (the operations: script_tasks.h's SCRIPT_TASK_OP_...)
// with the function by its name (checked here: the script's own void f(int),
// defined before) and the script's _handle_ word, through which the built-in
// finds the executable the script runs in. Left alone when the script or the
// host has a function of that name itself.
__attribute__((noinline)) void Parser::rewriteTaskCall()
{
    // the name, and for the five others __taskOp()'s operation
    static const char *const names[][2] = {
        {"startTask", NULL}, {"startTaskOn", NULL}, {"waitTask", "1"},
        {"taskRunning", "2"}, {"stopTask", "3"},    {"lock", "4"},
        {"unlock", "5"}};
    if (_tks != &__allTokens) // a binding's declaration
        return;
    // a copy: the inserts below can move the tokens
    Token atCopy = *current();
    Token *at = &atCopy;
    const char *text = at->getText();
    int which = -1;
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]) && which < 0; i++)
        if (strcmp(text, names[i][0]) == 0)
            which = (int)i;
    // a bound function that takes the script's _handle_ (addHandleFunction():
    // netConnect()...): only the handle added
    bool handleOnly = which < 0 && isHandleFunction(text);
    // (not one in a header the script has not included: the name is free)
    for (int i = 0; i < binded_assets.size() && handleOnly; i++)
        if (binded_assets[i].type == function && !bindingThere(binded_assets[i]) &&
            strcmp(extern_text.getText(binded_assets[i].shortname_ref), text) == 0)
            handleOnly = false;
    // a bound function one of whose arguments is a function of the script
    // (addCallbackFunction(): uiOnPress(button, onPlus))
    const int callbackAt = which < 0 ? callbackArgument(text) : -1;
    if (which < 0 && !handleOnly && callbackAt < 0)
        return;
    const char *op = which >= 0 ? names[which][1] : NULL;
    // the script's own function of that name (exactly: findCandidate() also
    // takes lockAll() for lock())
    const size_t len = strlen(text);
    for (int i = 0; i < functions.children_size(); i++)
    {
        // not a bound function's declaration (the first call of netClose()
        // declares it): the script's own
        if (functions.getChildPtr(i)->_nodetype == defExtFunctionNode)
            continue;
        const char *own = functions.getChildPtr(i)->getText();
        if (own != NULL && strncmp(own, text, len) == 0 && own[len] == '(')
            return;
    }
    for (int i = 0; i < binded_assets.size() && which >= 0; i++)
    {
        const char *sig = extern_text.getText(binded_assets[i].sign_ref);
        if (binded_assets[i].type == function && bindingThere(binded_assets[i]) && strncmp(sig, text, len) == 0 &&
            sig[len] == '(')
            return;
    }
    const bool start = strcmp(text, "startTask") == 0, startOn = strcmp(text, "startTaskOn") == 0;
    if (_tks->peek(1)->getType() != TokenOpenParenthesis)
        return;
    // the call's closing parenthesis
    int close = -1;
    for (int i = 2, depth = 1; close < 0; i++)
    {
        tokenType t = _tks->peek(i)->getType();
        if (t == TokenEndOfFile)
            return; // the normal parsing reports it
        if (t == TokenOpenParenthesis)
            depth++;
        else if (t == TokenCloseParenthesis && --depth == 0)
            close = i;
    }
    if (callbackAt >= 0)
    {
        // the argument at that position: a function of the script, by name
        int at2 = 2;
        for (int n = 0, depth = 0; n < callbackAt && at2 < close; at2++)
        {
            tokenType t = _tks->peek(at2)->getType();
            if (t == TokenOpenParenthesis)
                depth++;
            else if (t == TokenCloseParenthesis)
                depth--;
            else if (t == TokenComma && depth == 0)
                n++;
        }
        Token *f = _tks->peek(at2);
        tokenType after = _tks->peek(at2 + 1)->getType();
        bool ok = at2 < close && f->getType() == TokenIdentifier &&
                  (after == TokenComma || after == TokenCloseParenthesis);
        char *function = string_format("%s(num)", f->getText());
        if (ok)
        {
            findFunction(&functions, function);
            ok = search_result != NULL && search_result->_nodetype != defExtFunctionNode &&
                 search_result->children_size() > 0 && search_result->getChildPtr(0)->_vartype == __void__;
        }
        free(function);
        if (!ok)
        {
            snprintf(error_detail, sizeof(error_detail), "%s(... %s ...)", text,
                     at2 < close ? f->getText() : "");
            Error.error = taskFunction;
            Error.token = at2 < close ? f : current();
            return;
        }
        char *quoted = string_format("\"%s\"", f->getText());
        Token name = madeToken(f, TokenString, EOF_VARTYPE, quoted);
        free(quoted);
        _tks->remove(at2);
        _tks->insert(at2, name);
        if (!handleOnly)
            return; // the name stays, no handle
    }
    Token *first = _tks->peek(2);
    if (start || startOn)
    {
        // startTask(f, ...): f, a function of the script, void f(int)
        bool ok = first->getType() == TokenIdentifier && _tks->peek(3)->getType() == TokenComma;
        // its key in `functions`: an integer parameter is "num" there
        char *function = string_format("%s(num)", first->getText());
        if (ok)
        {
            findFunction(&functions, function);
            ok = search_result != NULL && search_result->_nodetype != defExtFunctionNode &&
                 search_result->children_size() > 0 && search_result->getChildPtr(0)->_vartype == __void__;
        }
        free(function);
        if (!ok)
        {
            snprintf(error_detail, sizeof(error_detail), "%s(%s, ...)", text, first->getText());
            Error.error = taskFunction;
            Error.token = first;
            return;
        }
        char *quoted = string_format("\"%s\"", first->getText());
        Token name = madeToken(first, TokenString, EOF_VARTYPE, quoted);
        free(quoted);
        _tks->remove(2);
        _tks->insert(2, name);
        if (start)
        {
            // startTask's defaults: any core, priority 1, 8 KB of stack
            static const char *const defaults[] = {"255", "1", "8192"};
            for (int k = 0; k < 3; k++)
            {
                _tks->insert(close++, madeToken(at, TokenComma, EOF_VARTYPE, ","));
                _tks->insert(close++, madeToken(at, TokenNumber, __int__, defaults[k]));
            }
        }
    }
    if (close > 2) // f(): the handle alone
        _tks->insert(close++, madeToken(at, TokenComma, EOF_VARTYPE, ","));
    _tks->insert(close++, madeToken(at, TokenIdentifier, EOF_VARTYPE, _handle_));
    if (handleOnly)
        return; // the name stays
    if (op != NULL)
    {
        // __taskOp(op, value, _handle_): the operation first
        _tks->insert(2, madeToken(at, TokenNumber, __int__, op));
        _tks->insert(3, madeToken(at, TokenComma, EOF_VARTYPE, ","));
    }
    current()->addText(op != NULL ? "__taskOp" : "__startTaskOn");
}

// A property (runtime_functions.h's addProperty(): the widgets' textColor,
// value, text...): for an int variable w, at the start of a statement
//   w.prop = expr;     ->  setter(w, id, expr);
// and in an expression
//   w.prop             ->  getter(w, id)
// w may be an element of an array of int: keys[i].backColor = c. Done on
// the tokens, as rewriteTaskCall() is; an int has no members, so nothing a
// script could write before changes its meaning.
__attribute__((noinline)) void Parser::rewriteProperty(bool statement)
{
    if (_tks != &__allTokens || current()->getType() != TokenIdentifier)
        return;
    // past the variable, and its index if it has one
    int n = 1;
    if (_tks->peek(1)->getType() == TokenOpenBracket)
    {
        int depth = 0;
        for (;; n++)
        {
            tokenType t = _tks->peek(n)->getType();
            if (t == TokenEndOfFile || t == TokenSemicolon)
                return;
            if (t == TokenOpenBracket)
                depth++;
            else if (t == TokenCloseBracket && --depth == 0)
                break;
        }
        n++;
    }
    if (_tks->peek(n)->getType() != TokenMember || _tks->peek(n + 1)->getType() != TokenIdentifier ||
        _tks->peek(n + 2)->getType() == TokenOpenParenthesis)
        return;
    const ScriptProperty *property = scriptProperty(_tks->peek(n + 1)->getText());
    if (property == NULL)
        return;
    const bool set = _tks->peek(n + 2)->getType() == TokenEqual;
    if (set != statement || (!set && property->getter == NULL))
        return;
    // a number, not a structure (whose members are its own)
    findVariable(current_cntx, current(), false);
    // (a structure's variable has its type's number there, which can be
    // __int__'s: its node says which it is)
    if (search_result == NULL || search_result->_vartype != __int__ ||
        search_result->type == TokenUserDefinedVariable)
        return;
    Token atCopy = *current();
    Token *at = &atCopy;
    char id[12];
    snprintf(id, sizeof(id), "%d", property->id);
    if (set)
    {
        // the end of the value: the statement's semicolon
        int end = -1;
        for (int i = n + 3, depth = 0; end < 0; i++)
        {
            tokenType t = _tks->peek(i)->getType();
            if (t == TokenEndOfFile)
                return; // the normal parsing reports it
            if (t == TokenOpenParenthesis || t == TokenOpenBracket)
                depth++;
            else if (t == TokenCloseParenthesis || t == TokenCloseBracket)
                depth--;
            else if (t == TokenSemicolon && depth == 0)
                end = i;
        }
        _tks->insert(end, madeToken(at, TokenCloseParenthesis, EOF_VARTYPE, ")"));
        // ". prop =" becomes ", id," (or "," alone)
        _tks->remove(n + 2);
        _tks->remove(n + 1);
        _tks->remove(n);
        _tks->insert(n, madeToken(at, TokenComma, EOF_VARTYPE, ","));
        if (property->id >= 0)
        {
            _tks->insert(n + 1, madeToken(at, TokenNumber, __int__, id));
            _tks->insert(n + 2, madeToken(at, TokenComma, EOF_VARTYPE, ","));
        }
    }
    else
    {
        // ". prop" becomes ", id)" (or ")" alone)
        _tks->remove(n + 1);
        _tks->remove(n);
        int k = n;
        if (property->id >= 0)
        {
            _tks->insert(k++, madeToken(at, TokenComma, EOF_VARTYPE, ","));
            _tks->insert(k++, madeToken(at, TokenNumber, __int__, id));
        }
        _tks->insert(k, madeToken(at, TokenCloseParenthesis, EOF_VARTYPE, ")"));
    }
    // the variable's name becomes the function's, the name after its "("
    _tks->insert(1, madeToken(at, TokenOpenParenthesis, EOF_VARTYPE, "("));
    _tks->insert(2, madeToken(at, TokenIdentifier, EOF_VARTYPE, at->getText()));
    current()->addText(set ? property->setter : property->getter);
}

// for (x in a), before the body: the body in a block of its own, behind
// x = a[__forinN]; for a number, the alias active for a structure (see
// rewriteForIn()). Out of parseStatement(), whose frame is on the stack
// once per nested statement.
__attribute__((noinline)) void Parser::forInBodyStart(ForInPending *forIn)
{
    if (forIn->decl.size() > 0)
    {
        current_cntx = current_cntx->addChild(NodeToken());
        block_statement_num++;
        current_node = current_node->addChild(NodeToken(current(), blockStatementNode));
        for (int i = 0; i < forIn->decl.size(); i++)
            _tks->insert(i, forIn->decl[i]);
        parseStatement();
        RETURN_IF_ERROR
    }
    if (forIn->alias.name != NULL)
    {
        forInAliases.push_back(forIn->alias);
        rewriteForInAlias(_tks, TokenCloseParenthesis);
    }
}

// after the body: the token after the loop is the variable's own again
__attribute__((noinline)) void Parser::forInBodyEnd(ForInPending *forIn)
{
    if (forIn->alias.name == NULL)
        return;
    if (forInRewritten && strcmp(forInRewrittenFrom.getText(), forIn->alias.name) == 0)
    {
        for (int i = 0; i < 4; i++)
            _tks->remove(0);
        _tks->insert(0, forInRewrittenFrom);
        forInRewritten = false;
    }
    forInAliases.pop_back();
    free(forIn->alias.name);
}

// do { ... } while (condition);
void Parser::parseDoWhile()
{
    current_cntx = current_cntx->addChild(NodeToken());
    targetList.push(all_text.addText(string_format(_label_underscore_d, for_if_num)));
    for_if_num++;
    current_node = current_node->addChild(NodeToken(current(), doWhileNode, targetList.get()));
    next();
    if (Match(TokenOpenCurlyBracket))
        parseBlockStatement();
    else
        parseUnbracedBody();
    RETURN_IF_ERROR
    if (!Match(TokenKeywordWhile))
        RETURN_ERROR(expectingWhile)
    next();
    if (!Match(TokenOpenParenthesis))
        RETURN_ERROR(expectingOpenparenthesis)
    next();
    parseComparaison();
    RETURN_IF_ERROR
    if (!Match(TokenSemicolon))
        RETURN_ERROR(expectingSemicolon)
    Error.error = 0;
    current_cntx = current_cntx->parent;
    current_node = current_node->parent;
    next();
}

static __attribute__((noinline)) void addToken(vect<Token> *out, Token *at, tokenType type, int vartype, const char *text)
{
    out->push_back(madeToken(at, type, vartype, text));
}

// One value of a local's initializer, the tokens from i to its end: the
// assignments `target = value;` it makes, in out. dataType: the element's
// struct (_userDefinedTypes), or -1.
void Parser::initializerElement(int i, int dataType, vect<Token> *out, vect<Token> *target)
{
    Token here = *current(); // a copy: reading or inserting tokens moves them
    Token *at = &here;
    vect<Token> value;
    if (Match(TokenOpenCurlyBracket, i))
    {
        varType *st = dataType >= 0 ? _userDefinedTypes.getptr(dataType) : NULL;
        int member = 0;
        if (st == NULL) // a CRGB
        {
            addToken(&value, at, TokenKeywordVarType, __CRGB__, "CRGB");
            addToken(&value, at, TokenOpenParenthesis, EOF_VARTYPE, "(");
        }
        int depth = 1;
        i++;
        while (depth > 0)
        {
            if (Match(TokenEndOfFile, i) || Match(TokenSemicolon, i))
                RETURN_ERROR(expectingCloseCurlyBracket)
            bool end = depth == 1 && (Match(TokenComma, i) || Match(TokenCloseCurlyBracket, i));
            if (end && st != NULL && value.size() > 0)
            {
                if (member >= 20 || member >= st->size || st->membersNames[member] == NULL)
                {
                    snprintf(error_detail, sizeof(error_detail), "%s", st->varName);
                    Error.error = tooManyInitializers;
                    Error.token = current();
                    return;
                }
                for (int k = 0; k < target->size(); k++)
                    out->push_back((*target)[k]);
                addToken(out, at, TokenMember, EOF_VARTYPE, ".");
                addToken(out, at, TokenIdentifier, EOF_VARTYPE, st->membersNames[member++]);
                addToken(out, at, TokenEqual, EOF_VARTYPE, "=");
                for (int k = 0; k < value.size(); k++)
                    out->push_back(value[k]);
                addToken(out, at, TokenSemicolon, EOF_VARTYPE, ";");
                value.clear();
            }
            else if (!(end && (st != NULL || Match(TokenCloseCurlyBracket, i))))
                value.push_back(*peek(i));
            if (Match(TokenOpenCurlyBracket, i) || Match(TokenOpenParenthesis, i) || Match(TokenOpenBracket, i))
                depth++;
            else if (Match(TokenCloseCurlyBracket, i) || Match(TokenCloseParenthesis, i) || Match(TokenCloseBracket, i))
                depth--;
            i++;
        }
        if (st != NULL)
        {
            // the members left: 0
            for (; member < 20 && member < st->size && st->membersNames[member] != NULL; member++)
            {
                for (int k = 0; k < target->size(); k++)
                    out->push_back((*target)[k]);
                addToken(out, at, TokenMember, EOF_VARTYPE, ".");
                addToken(out, at, TokenIdentifier, EOF_VARTYPE, st->membersNames[member]);
                addToken(out, at, TokenEqual, EOF_VARTYPE, "=");
                addToken(out, at, TokenNumber, __int__, "0");
                addToken(out, at, TokenSemicolon, EOF_VARTYPE, ";");
            }
            return;
        }
        addToken(&value, at, TokenCloseParenthesis, EOF_VARTYPE, ")");
    }
    else
    {
        for (int depth = 0; depth > 0 || !(Match(TokenComma, i) || Match(TokenCloseCurlyBracket, i)); i++)
        {
            if (Match(TokenEndOfFile, i) || Match(TokenSemicolon, i))
                RETURN_ERROR(expectingCloseCurlyBracket)
            if (Match(TokenOpenParenthesis, i) || Match(TokenOpenBracket, i))
                depth++;
            else if (Match(TokenCloseParenthesis, i) || Match(TokenCloseBracket, i))
                depth--;
            value.push_back(*peek(i));
        }
    }
    for (int k = 0; k < target->size(); k++)
        out->push_back((*target)[k]);
    addToken(out, at, TokenEqual, EOF_VARTYPE, "=");
    for (int k = 0; k < value.size(); k++)
        out->push_back(value[k]);
    addToken(out, at, TokenSemicolon, EOF_VARTYPE, ";");
}

// In a function, `int a[3] = {1, x, f()};` (also [] and [2][2], CRGB and
// structures, and `pt p = {1, 2};`): the declaration alone, then one
// assignment per value; what is left is set to 0, as in C. Called on the
// type; the tokens are rewritten, true on an error.
bool Parser::rewriteInitializer()
{
    int name = Match(TokenStar, 1) ? 2 : 1;
    if (!Match(TokenIdentifier, name))
        return false;
    bool array = Match(TokenOpenBracket, name + 1);
    if (!array && !(Match(TokenUserDefinedVariable) && name == 1 && Match(TokenEqual, name + 1) &&
                    Match(TokenOpenCurlyBracket, name + 2)))
        return false;
    int i = name + 1, dims = 0;
    int64_t size = 1, last = 1;
    if (array)
    {
        i++;
        while (!Match(TokenCloseBracket, i))
        {
            if (!constantValue(&i, &last))
                return false;
            dims++;
            size *= last;
            if (Match(TokenComma, i))
                i++;
            else if (!Match(TokenCloseBracket, i))
                return false;
        }
        i++;
        if (!Match(TokenEqual, i) || !Match(TokenOpenCurlyBracket, i + 1))
            return false;
    }
    return expandInitializer(name, i, array ? dims : -1, size, last);
}

// Its work, for the declaration whose `=` is the token `equal`; dims < 0:
// not an array, else its dimensions, size elements, the last one `last`.
bool Parser::expandInitializer(int name, int equal, int dims, long size, long last)
{
    Token here = *current(); // a copy: reading or inserting tokens moves them
    Token *at = &here;
    bool array = dims >= 0;
    int i;
    int dataType = Match(TokenUserDefinedVariable) ? findStruct(current()->getText()) : -1;
    bool aggregate = (dataType >= 0 || current()->_vartype == __CRGB__ || current()->_vartype == __CRGBW__) && name == 1;
    if ((dataType >= 0 && name == 2) || current()->_vartype == __CRGBW__)
        return false;
    char *variable = strdup(peek(name)->getText());
    vect<Token> out;
    int count = 0;
    if (!array)
    {
        vect<Token> target;
        addToken(&target, at, TokenIdentifier, EOF_VARTYPE, variable);
        initializerElement(equal + 1, dataType, &out, &target);
    }
    // the values: in braces row by row when there are several dimensions
    int depth = 1;
    for (i = equal + 2; depth > 0 && Error.error == 0;)
    {
        if (Match(TokenEndOfFile, i) || Match(TokenSemicolon, i))
        {
            free(variable);
            Error.error = expectingCloseCurlyBracket;
            Error.token = peek(i);
            return true;
        }
        if (Match(TokenCloseCurlyBracket, i))
        {
            depth--;
            if (depth > 0 && last > 0 && array) // a row ends: the next starts at its place
                while (count % last != 0)
                {
                    char *index = string_format("%d", count++);
                    addToken(&out, at, TokenIdentifier, EOF_VARTYPE, variable);
                    addToken(&out, at, TokenOpenBracket, EOF_VARTYPE, "[");
                    addToken(&out, at, TokenNumber, __int__, index);
                    addToken(&out, at, TokenCloseBracket, EOF_VARTYPE, "]");
                    addToken(&out, at, TokenEqual, EOF_VARTYPE, "=");
                    addToken(&out, at, TokenNumber, __int__, "0");
                    addToken(&out, at, TokenSemicolon, EOF_VARTYPE, ";");
                    free(index);
                }
            i++;
            continue;
        }
        if (Match(TokenComma, i))
        {
            i++;
            continue;
        }
        bool brace = Match(TokenOpenCurlyBracket, i);
        if (array && brace && !aggregate)
        {
            depth++;
            i++;
            if (depth > dims)
            {
                free(variable);
                Error.error = expectingClosingBracket;
                Error.token = peek(i);
                return true;
            }
            continue;
        }
        if (array)
        {
            char *index = string_format("%d", count++);
            vect<Token> target;
            addToken(&target, at, TokenIdentifier, EOF_VARTYPE, variable);
            addToken(&target, at, TokenOpenBracket, EOF_VARTYPE, "[");
            addToken(&target, at, TokenNumber, __int__, index);
            addToken(&target, at, TokenCloseBracket, EOF_VARTYPE, "]");
            free(index);
            initializerElement(i, dataType, &out, &target);
        }
        // past this value
        int inside = 0;
        while (inside > 0 || !(Match(TokenComma, i) || Match(TokenCloseCurlyBracket, i)))
        {
            if (Match(TokenOpenCurlyBracket, i) || Match(TokenOpenParenthesis, i) || Match(TokenOpenBracket, i))
                inside++;
            else if (Match(TokenCloseCurlyBracket, i) || Match(TokenCloseParenthesis, i) || Match(TokenCloseBracket, i))
                inside--;
            else if (Match(TokenEndOfFile, i) || Match(TokenSemicolon, i))
                break;
            i++;
        }
    }
    if (Error.error == 0 && array && dims > 0 && count > size)
    {
        snprintf(error_detail, sizeof(error_detail), "%s holds %ld, %d given", variable, size, count);
        Error.error = tooManyInitializers;
        Error.token = current();
    }
    if (Error.error)
    {
        free(variable);
        return true;
    }
    for (int k = equal; k < i; k++)
        _tks->remove(equal);
    if (array && dims == 0)
    {
        char *text = string_format("%d", count);
        _tks->insert(equal - 1, madeToken(at, TokenNumber, __int__, text));
        free(text);
        equal++;
        size = count;
    }
    if (!Match(TokenSemicolon, equal))
    {
        free(variable);
        Error.error = expectingSemicolon;
        Error.token = peek(equal);
        return true;
    }
    if (count < size && array && dataType < 0)
    {
        // for (int __zero = count; __zero < size; __zero++) a[__zero] = 0;
        char *from = string_format("%d", count), *to = string_format("%ld", size);
            addToken(&out, at, TokenKeywordFor, EOF_VARTYPE, "for");
            addToken(&out, at, TokenOpenParenthesis, EOF_VARTYPE, "(");
            addToken(&out, at, TokenKeywordVarType, __int__, "int");
            addToken(&out, at, TokenIdentifier, EOF_VARTYPE, "__zero");
            addToken(&out, at, TokenEqual, EOF_VARTYPE, "=");
            addToken(&out, at, TokenNumber, __int__, from);
            addToken(&out, at, TokenSemicolon, EOF_VARTYPE, ";");
            addToken(&out, at, TokenIdentifier, EOF_VARTYPE, "__zero");
            addToken(&out, at, TokenLessThan, EOF_VARTYPE, "<");
            addToken(&out, at, TokenNumber, __int__, to);
            addToken(&out, at, TokenSemicolon, EOF_VARTYPE, ";");
            addToken(&out, at, TokenIdentifier, EOF_VARTYPE, "__zero");
            addToken(&out, at, TokenPlusPlus, EOF_VARTYPE, "++");
            addToken(&out, at, TokenCloseParenthesis, EOF_VARTYPE, ")");
            addToken(&out, at, TokenIdentifier, EOF_VARTYPE, variable);
            addToken(&out, at, TokenOpenBracket, EOF_VARTYPE, "[");
            addToken(&out, at, TokenIdentifier, EOF_VARTYPE, "__zero");
            addToken(&out, at, TokenCloseBracket, EOF_VARTYPE, "]");
            addToken(&out, at, TokenEqual, EOF_VARTYPE, "=");
        free(from);
        free(to);
        if (current()->_vartype == __CRGB__)
        {
            addToken(&out, at, TokenKeywordVarType, __CRGB__, "CRGB");
            addToken(&out, at, TokenOpenParenthesis, EOF_VARTYPE, "(");
            for (int c = 0; c < 3; c++)
            {
                addToken(&out, at, TokenNumber, __int__, "0");
                if (c < 2)
                    addToken(&out, at, TokenComma, EOF_VARTYPE, ",");
            }
            addToken(&out, at, TokenCloseParenthesis, EOF_VARTYPE, ")");
        }
        else
            addToken(&out, at, TokenNumber, __int__, "0");
        addToken(&out, at, TokenSemicolon, EOF_VARTYPE, ";");
    }
    for (; array && dataType >= 0 && count < size; count++)
    {
        // a structure element left out: each of its members
        varType *st = _userDefinedTypes.getptr(dataType);
        char *index = string_format("%d", count);
        for (int m = 0; m < 20 && m < st->size && st->membersNames[m] != NULL; m++)
        {
            addToken(&out, at, TokenIdentifier, EOF_VARTYPE, variable);
            addToken(&out, at, TokenOpenBracket, EOF_VARTYPE, "[");
            addToken(&out, at, TokenNumber, __int__, index);
            addToken(&out, at, TokenCloseBracket, EOF_VARTYPE, "]");
            addToken(&out, at, TokenMember, EOF_VARTYPE, ".");
            addToken(&out, at, TokenIdentifier, EOF_VARTYPE, st->membersNames[m]);
            addToken(&out, at, TokenEqual, EOF_VARTYPE, "=");
            addToken(&out, at, TokenNumber, __int__, "0");
            addToken(&out, at, TokenSemicolon, EOF_VARTYPE, ";");
        }
        free(index);
    }
    for (int k = 0; k < out.size(); k++)
        _tks->insert(equal + 1 + k, out[k]);
    free(variable);
    return false;
}

// `a[i] += x`, `p.n++`, `v &= m`: the variable's tokens are copied behind
// an = and the operator (`a[i] = a[i] + x`), which parseStatement() then
// reads as an assignment, its value with parseCompoundValue() (x is a whole
// expression: a[i] *= b + 1 is a[i] * (b + 1)). Called on the variable's
// name; a plain variable's ++ and +=, read without this, are left alone.
static bool compoundAssignment = false;

bool Parser::rewriteCompound()
{
    compoundAssignment = false;
    int n = 1; // tokens in the variable
    bool called = false;
    while (Match(TokenOpenBracket, n) || (Match(TokenMember, n) && Match(TokenIdentifier, n + 1)))
    {
        if (Match(TokenMember, n))
        {
            n += 2;
            continue;
        }
        int depth = 0;
        do
        {
            if (Match(TokenOpenBracket, n))
                depth++;
            else if (Match(TokenCloseBracket, n))
                depth--;
            else if (Match(TokenSemicolon, n) || Match(TokenEndOfFile, n) || Match(TokenOpenCurlyBracket, n))
                return false; // not closed: the parser says so
            else if (Match(TokenOpenParenthesis, n) && Match(TokenIdentifier, n - 1))
                called = true;
            n++;
        } while (depth > 0);
    }
    int removed = 1;
    tokenType op = peek(n)->getType();
    switch (op)
    {
    case TokenPlusPlus:
    case TokenMinusMinus:
        if (n == 1)
            return false;
        op = op == TokenPlusPlus ? TokenAddition : TokenSubstraction;
        break;
    case TokenPlusEqual:
    case TokenMinusEqual:
    case TokenStarEqual:
    case TokenSlashEqual:
        if (n == 1 && !_asPointer)
            return false;
        op = op == TokenPlusEqual ? TokenAddition : op == TokenMinusEqual ? TokenSubstraction
                                                : op == TokenStarEqual    ? TokenStar
                                                                          : TokenSlash;
        break;
    case TokenModulo:
    case TokenUppersand:
    case TokenKeywordOr:
    case TokenShiftLeft:
    case TokenShiftRight:
        if (!Match(TokenEqual, n + 1))
            return false;
        removed = 2;
        break;
    default:
        return false;
    }
    bool step = removed == 1 && (Match(TokenPlusPlus, n) || Match(TokenMinusMinus, n));
    Token here = *current(); // a copy: reading or inserting tokens moves them
    Token *at = &here;

    if (called)
    {
        // a call in an index would run twice: the indexes first, in
        // variables, `{ int __opN = f(); a[__opN] += x; }`
        int end = n, depth = 0;
        while (!(depth == 0 && Match(TokenSemicolon, end)))
        {
            if (Match(TokenOpenParenthesis, end))
                depth++;
            else if (Match(TokenCloseParenthesis, end) && --depth < 0)
                break;
            if (Match(TokenEndOfFile, end))
                break;
            end++;
        }
        if (!Match(TokenSemicolon, end))
        {
            Error.error = compoundIndexCall;
            Error.token = current();
            return true;
        }
        static int indexNum = 0;
        vect<Token> decl;
        decl.push_back(madeToken(at, TokenOpenCurlyBracket, EOF_VARTYPE, "{"));
        _tks->insert(end + 1, madeToken(at, TokenCloseCurlyBracket, EOF_VARTYPE, "}"));
        int i = 1;
        while (!Match(TokenOpenBracket, i))
            i++;
        i++;
        for (int level = 1; level > 0;)
        {
            char *name = string_format("__op%d", indexNum++);
            decl.push_back(madeToken(at, TokenKeywordVarType, __int__, "int"));
            decl.push_back(madeToken(at, TokenIdentifier, EOF_VARTYPE, name));
            decl.push_back(madeToken(at, TokenEqual, EOF_VARTYPE, "="));
            int paren = 0;
            for (;; _tks->remove(i))
            {
                if (Match(TokenOpenBracket, i))
                    level++;
                else if (Match(TokenCloseBracket, i) && --level == 0)
                    break;
                else if (Match(TokenOpenParenthesis, i))
                    paren++;
                else if (Match(TokenCloseParenthesis, i))
                    paren--;
                else if (Match(TokenComma, i) && level == 1 && paren == 0)
                    break;
                decl.push_back(*peek(i));
            }
            decl.push_back(madeToken(at, TokenSemicolon, EOF_VARTYPE, ";"));
            _tks->insert(i, madeToken(at, TokenIdentifier, EOF_VARTYPE, name));
            free(name);
            i += 2; // past the comma
        }
        for (int k = 0; k < decl.size(); k++)
            _tks->insert(k, decl[k]);
        return true; // a block now
    }

    vect<Token> tokens;
    tokens.push_back(madeToken(at, TokenEqual, EOF_VARTYPE, "="));
    if (_asPointer)
        tokens.push_back(madeToken(at, TokenStar, EOF_VARTYPE, "*"));
    for (int i = 0; i < n; i++)
        tokens.push_back(*peek(i));
    tokens.push_back(madeToken(at, op, EOF_VARTYPE, "op"));
    if (step)
        tokens.push_back(madeToken(at, TokenNumber, __int__, "1"));
    for (int i = 0; i < removed; i++)
        _tks->remove(n);
    for (int i = 0; i < tokens.size(); i++)
        _tks->insert(n + i, tokens[i]);
    compoundAssignment = true;
    return false;
}

// `a[i] + x`, as rewriteCompound() wrote it: x whole, as if in parentheses.
void Parser::parseCompoundValue()
{
    compoundAssignment = false;
    parseFactor();
    RETURN_IF_ERROR
    tokenType op = current()->getType();
    next();
    _node_token_stack.push_back(current_node->children_back());
    current_node->children_pop();
    current_node = current_node->addChild(NodeToken(binOpNode));
    current_node->addChildClear(_node_token_stack.back());
    _node_token_stack.pop_back();
    current_node->type = op == TokenUppersand ? TokenKeywordAnd : op;
    parseExprAndOr();
    RETURN_IF_ERROR
    current_node = current_node->parent;
}

void Parser::parseStatement()
{
    compileIdle();

#ifdef PARSER_DEBUG
    updateMem();
#endif

    isPointer = false;
    sav_token.clear();
    Error.error = 0;
    // the statement's line, for an error found while generating its code
    // (an expression too deep for the registers: visitnode.cpp)
    NodeToken marker(statementNode);
    marker.stack_pos = current()->line;
    current_node->addChild(marker);
    rewriteProperty(true); // w.textColor = c; of a widget
    //  updateMem();
    if (Match(TokenString))
    {
        current_node->addChild(NodeToken(current(), stringNode));
        next();
        return;
    }
    else if (Match(TokenKeywordBreak))
    {
        char *c = findForWhile(true);
        if (c == NULL)
            RETURN_ERROR(noWhileorForFound)
        next();
        if (Match(TokenSemicolon))
        {
            current_node->addChild(NodeToken(c, breakNode));
            next();
            return;
        }
        else
            RETURN_ERROR(expectingSemicolon)
    }
    else if (Match(TokenKeywordContinue))
    {
        char *c = findForWhile();
        if (c == NULL)
            RETURN_ERROR(noWhileorForFound)
        next();
        if (Match(TokenSemicolon))
        {
            current_node->addChild(NodeToken(c, continueNode));
            next();
            return;
        }
        else
            RETURN_ERROR(expectingSemicolon)
    }
    else if (Match(TokenKeywordReturn))
    {
        next();
        if (Match(TokenSemicolon))
        {
            current_node->addChild(NodeToken(returnNode));
            next();
            return;
        }
        else
        {
            current_node = current_node->addChild(NodeToken(returnNode));

            NodeToken nd = NodeToken(changeTypeNode);
            nd._nodetype = changeTypeNode;
            nd.type = TokenKeywordVarType;

            nd._vartype = __none__;
            if (lasttype != NULL)
            {
                nd._vartype = lasttype->_vartype;
            }
            else
                RETURN_ERROR(issuewithReturn)

            current_node = current_node->addChild(nd);
            change_type.push_back(current_node);
            parseExprAndOr(); // a full expression: comparisons, && ||, ?:
            if (Error.error)
            {
                return;
            }
            if (Match(TokenSemicolon))
            {
                Error.error = 0;
                current_node = current_node->parent;
                // res._nd = var;

                current_node = current_node->parent;
                change_type.pop_back();
                next();
                return;
            }
            else
                RETURN_ERROR(expectingSemicolon)
        }
    }

    else if (Match(TokenIdentifier) && Match(TokenOpenParenthesis, 1))
    {
        sav_b = isStructFunction;
        isStructFunction = false;
        parseFunctionCall();

        isStructFunction = sav_b;
        if (Error.error)
        {
            return;
        }
        else
        {
            if (Match(TokenSemicolon))
            {
                Error.error = 0;

                next();
                return;
            }
            else
                RETURN_ERROR(expectingSemicolon)
        }
    }
    if (Match(TokenIdentifier) && (Match(TokenPlusPlus, 1) or Match(TokenMinusMinus, 1)))
    {

        current_node = current_node->addChild(NodeToken(assignementNode));
        getVariable(true);
        if (Error.error)
        {
            return;
        }

        current_node = current_node->addChild(NodeToken(unitaryOpNode));
        prev();
        getVariable(false);
        if (Error.error)
        {
            return;
        }
        current_node->type = current()->type;

        next();
        current_node = current_node->parent;
        current_node = current_node->parent;
        if (!Match(TokenSemicolon) && !Match(TokenCloseParenthesis))
            RETURN_ERROR(expectingsemicolonorcloseparenthesis)
        Error.error = 0;
        next();
        return;
    }
    else if (Match(TokenStar) && Match(TokenIdentifier, 1))
    {
        _asPointer = true;
        next();

        Error.error = 0;
        // return;
    }
    else if (Match(TokenIdentifier))
    {
        // NodeAssignement nd;
        if (rewriteCompound())
        {
            RETURN_IF_ERROR
            parseStatement(); // a block: see rewriteCompound()
            return;
        }

        current_node = current_node->addChild(NodeToken(assignementNode));
        getVariable(true);
        if (Error.error)
        {
            return;
        }
        NodeToken d = NodeToken(*current_node->getChildPtr(0));

        nodeTokenList.push_back(d);
        _asPointer = false;
        isPointer = false;
        if (Error.error)
        {
            return;
        }

        if (Match(TokenSemicolon))
        {
            Error.error = 0;

            current_node = current_node->parent;
            next();
           // nodeTokenList.backptr()->clear();
            nodeTokenList.pop_back();
            return;
        }
        if (Match(TokenEqual))
        {
            
            nodeTokenList.pop_back();

            NodeToken nd = NodeToken(changeTypeNode);
            nd._nodetype = changeTypeNode;
            nd.type = TokenKeywordVarType;
            // nd.addTargetText("yves");
           // PARSER_LOG(" ici  esual %d",tmp_sav->_vartype);
             nd._vartype = tmp_sav->_vartype;

            current_node = current_node->addChild(nd);
            change_type.push_back(current_node);
            next();
            if (compoundAssignment)
                parseCompoundValue();
            else
                parseExprAndOr(); // a full expression: comparisons, && ||, ?:
            if (Error.error)
            {
                return;
            }

            if (!Match(TokenSemicolon) && !Match(TokenCloseParenthesis))
                RETURN_ERROR(expectingSemicolon)

            Error.error = 0;
            // result._nd = nd;
            current_node = current_node->parent;
            current_node = current_node->parent; //  expr

            change_type.pop_back();
            next();
            return;
        }
        else if (Match(TokenPlusEqual) || Match(TokenMinusEqual) || Match(TokenStarEqual) || Match(TokenSlashEqual))
        {
            sav_t.push_back(*current());

            NodeToken nd = NodeToken(changeTypeNode);
            nd._nodetype = changeTypeNode;
            nd.type = TokenKeywordVarType;

            nd._vartype = tmp_sav->_vartype;

            current_node = current_node->addChild(nd);
            change_type.push_back(current_node);
            next();
            current_node = current_node->addChild(NodeToken(binOpNode));
            NodeToken *_d = current_node->addChildClear(nodeTokenList.pop_back());
            switch (_d->_nodetype)
            {
            case storeExtGlocalVariableNode:
                _d->_nodetype = extGlobalVariableNode;
                break;
            case storeGlobalVariableNode:
                _d->_nodetype = globalVariableNode;
                break;
            case storeLocalVariableNode:
                _d->_nodetype = localVariableNode;
                break;
            case storeLocalVariableNodeAsRegister:
                _d->_nodetype = localVariableNodeAsRegister;
                break;
            }
            Token __t = sav_t.back();
            switch (__t.type)
            {
            case TokenPlusEqual:
                __t.type = TokenAddition;
                break;
            case TokenMinusEqual:
                __t.type = TokenSubstraction;
                break;
            case TokenStarEqual:
                __t.type = TokenStar;
                break;
            case TokenSlashEqual:
                __t.type = TokenSlash;
                break;
            }

            current_node->type = __t.type;
            sav_t.pop_back();

            parseExprAndOr(); // a full expression: comparisons, && ||, ?:
            if (Error.error)
            {
                return;
            }
            // `)`: for (...; ...; i += 2)
            if (Match(TokenSemicolon) || Match(TokenCloseParenthesis))
            {
                Error.error = 0;

                current_node = current_node->parent;
                current_node = current_node->parent;
                current_node = current_node->parent;
                change_type.pop_back();
                next();

                return;
            }
            else
                RETURN_ERROR(expectingSemicolon)
        }

        else
            RETURN_ERROR(expectingEqual)
    }

    else if (Match(TokenKeywordElse))
    {

        current_cntx = current_cntx->addChild(NodeToken());
        targetList.push(all_text.addText(string_format(_label_underscore_d, for_if_num)));
        // targetList.push(string_format("label_%d", for_if_num));

        for_if_num++;

        current_node = current_node->addChild(NodeToken(current(), elseNode, targetList.pop()));
        next();

        if (Match(TokenOpenCurlyBracket))
        {
            parseBlockStatement();
            RETURN_IF_ERROR
        }
        else
        {
            // `else if (...) ... else ...` included: see parseUnbracedBody().
            parseUnbracedBody();
            RETURN_IF_ERROR
        }

        Error.error = 0;

        current_cntx = current_cntx->parent;
        current_node = current_node->parent;

        return;
    }
    else if (Match(TokenOpenCurlyBracket))
    {
        // A block on its own, `{ ... }`, as in C -- e.g. a case body with
        // its own local variables: `case 1: { int t = f(); x = t; break; }`.
        parseBlockStatement();
        RETURN_IF_ERROR
        Error.error = 0;
        return;
    }
    else if (Match(TokenKeywordSwitch))
    {
        // switch (value) { case K: ... default: ... } -- as in C: the value
        // is evaluated once, execution jumps to the matching case (or to
        // default, or past the end) and runs on from there through the
        // following cases until a break. See _visitswitchNode().
        sav_t.push_back(*current());
        current_cntx = current_cntx->addChild(NodeToken());
        targetList.push(all_text.addText(string_format(_label_underscore_d, for_if_num)));
        for_if_num++;
        next();
        if (!Match(TokenOpenParenthesis))
            RETURN_ERROR(expectingOpenparenthesis)
        next();
        current_node = current_node->addChild(NodeToken(sav_t.backptr(), switchNode, targetList.get()));

        NodeToken nd = NodeToken(changeTypeNode);
        nd._nodetype = changeTypeNode;
        nd.type = TokenKeywordVarType;
        nd._vartype = __int__;
        current_node = current_node->addChild(nd);
        change_type.push_back(current_node);
        parseExprAndOr(); // a full expression: comparisons, && ||, ?:
        RETURN_IF_ERROR
        change_type.pop_back();
        if (current_node->_vartype == __float__)
            RETURN_ERROR(switchNeedsInteger)
        current_node = current_node->parent;

        if (!Match(TokenCloseParenthesis))
            RETURN_ERROR(expectingClosingparenthesis)
        next();
        if (!Match(TokenOpenCurlyBracket))
            RETURN_ERROR(expectingOpenCurlyBracket)
        parseBlockStatement();
        RETURN_IF_ERROR

        Error.error = 0;
        current_cntx = current_cntx->parent;
        current_node = current_node->parent;
        sav_t.pop_back();
        return;
    }
    else if (Match(TokenKeywordCase) || Match(TokenKeywordDefault))
    {
        // A label in the body of a switch (directly: not inside a nested
        // block). Its value is an integer constant -- a number, possibly
        // negative, which is what a #define'd constant is too.
        bool isDefault = Match(TokenKeywordDefault);
        NodeToken *body = current_node;
        if (body->_nodetype != blockStatementNode || body->parent == NULL || body->parent->_nodetype != switchNode)
            RETURN_ERROR(caseOutsideSwitch)
        NodeToken *sw = body->parent;
        next();

        int cases = 0;
        bool haveDefault = false;
        for (int i = 0; i < body->children_size(); i++)
        {
            NodeToken *c = body->getChildPtr(i);
            if (c->_nodetype != caseNode)
                continue;
            if (c->children_size() == 0)
                haveDefault = true;
            else
                cases++;
        }

        char *label;
        NodeToken value;
        if (isDefault)
        {
            if (haveDefault)
                RETURN_ERROR(duplicateDefault)
            label = string_format("%s_default", sw->getTargetText());
        }
        else
        {
            foldConstant();
            bool negative = false;
            if (Match(TokenSubstraction))
            {
                negative = true;
                next();
            }
            if (!Match(TokenNumber) || strchr(current()->getText(), '.') != NULL)
                RETURN_ERROR(expectingCaseConstant)
            long k = (int32_t)strtoll(current()->getText(), NULL, 0);
            if (negative)
                k = -k;
            for (int i = 0; i < body->children_size(); i++)
            {
                NodeToken *c = body->getChildPtr(i);
                if (c->_nodetype == caseNode && c->children_size() > 0 &&
                    strtol(c->getChildPtr(0)->getText(), NULL, 10) == k)
                    RETURN_ERROR(duplicateCase)
            }
            value = NodeToken(current(), numberNode);
            value._vartype = __int__;
            value.setText(string_format("%ld", k)); // the text pool keeps the string
            label = string_format("%s_case%d", sw->getTargetText(), cases);
            next();
        }
        if (!Match(TokenColon))
            RETURN_ERROR(expectingColon)
        next();
        NodeToken *c = current_node->addChild(NodeToken(label, caseNode)); // keeps label
        if (!isDefault)
            c->addChild(value);
        Error.error = 0;
        return;
    }
    else if (Match(TokenKeywordWhile))
    {
        // on tente le for(){}
        sav_t.push_back(*current());

        current_cntx = current_cntx->addChild(NodeToken());
        targetList.push(all_text.addText(string_format(_label_underscore_d, for_if_num)));
        // targetList.push(string_format("label_%d", for_if_num));

        for_if_num++;
        next();
        if (Match(TokenOpenParenthesis))
        {

            current_node = current_node->addChild(NodeToken(sav_t.backptr(), whileNode, targetList.get()));
            next();

            parseComparaison();

            RETURN_IF_ERROR

            if (Match(TokenOpenCurlyBracket))
            {
                parseBlockStatement();
                RETURN_IF_ERROR
            }
            else
            {

                parseUnbracedBody();
                RETURN_IF_ERROR
            }

            Error.error = 0;

            current_cntx = current_cntx->parent;
            current_node = current_node->parent;
            sav_t.pop_back();

            return;
        }
        else
            RETURN_ERROR(expectingOpenparenthesis)
    }
    else if (Match(TokenKeywordDo))
    {
        parseDoWhile();
        return;
    }
    else if (Match(TokenKeywordIf))
    {

        current_cntx = current_cntx->addChild(NodeToken());

        targetList.push(all_text.addText(string_format(_label_underscore_d, for_if_num)));
        // targetList.push(string_format("label_%d", for_if_num));

        for_if_num++;

        if (Match(TokenOpenParenthesis, 1))
        {

            current_node = current_node->addChild(NodeToken(current(), ifNode, targetList.get()));
            next();
            next();

            parseComparaison();
            if (Error.error)
            {
                return;
            }

            if (Match(TokenOpenCurlyBracket))
            {
                parseBlockStatement();
                if (Error.error)
                {
                    return;
                }
            }
            else
            {

                parseUnbracedBody();
                if (Error.error)
                {
                    return;
                }
            }

            Error.error = 0;

            current_cntx = current_cntx->parent;
            current_node = current_node->parent;

            return;
        }
        else
            RETURN_ERROR(expectingOpenparenthesis)
    }
    else if (Match(TokenKeywordFor))
    {
        // on the heap, not in this frame: parseStatement() recurses once
        // per nested statement, and these took 96 bytes of stack each time
        // (an on-board compile overflowed the 8 KB Arduino loop task)
        ForInPending *forIn = new ForInPending;
        forIn->names = localArrayNames.size();
        forInPending.push_back(forIn);
        if (rewriteForIn(&forIn->decl, &forIn->alias))
            RETURN_IF_ERROR

        current_cntx = current_cntx->addChild(NodeToken());

        targetList.push(all_text.addText(string_format(_label_underscore_d, for_if_num)));
        // targetList.push(string_format("label_%d", for_if_num));;

        for_if_num++;

        if (Match(TokenOpenParenthesis, 1))
        {

            next();

            current_node = current_node->addChild(NodeToken(current(), forNode, targetList.get()));
            next();
            current_node = current_node->addChild(NodeToken(statementNode));

            _is_variable_as_register.set(false);
            _for_num++;

            // Saved so the unconditional _for_depth_reg.decrease() below can
            // restore exactly this value instead of blindly assuming this
            // loop's own init clause incremented it by exactly one. It only
            // does when the init clause is itself a fresh declaration (e.g.
            // `for (int i=0;...)`); `for (i=0;...)` reusing an `i` already
            // declared before the loop doesn't touch _for_depth_reg at all,
            // so the old unconditional decrease() would instead free the
            // *previous* variable's still-live register slot for reuse --
            // confirmed against a real script where this stole back the
            // register a `uint32_t b` declared just before the loop was
            // still using, corrupting it once a later variable was handed
            // that same slot.
            int savedForDepthReg = _for_depth_reg.get();

            if (_for_depth_reg.get() <= _MAX_FOR_DEPTH_REG)
            {
                _is_variable_as_register.set(true);
            }

            parseStatement();

            _is_variable_as_register.set(false);

            if (Error.error)
            {
                return;
            }
            current_node = current_node->parent;
            // printf(" *************** on parse comp/n");
            parseComparaison();
            if (Error.error)
            {
                return;
            }

            current_node = current_node->addChild(NodeToken(statementNode));
            parseStatement();

            if (Error.error)
            {
                return;
            }
            current_node = current_node->parent;
            // for (x in a): the body in a block of its own, behind
            // x = a[__forinN]; (see rewriteForIn())
            forInBodyStart(forIn);
            RETURN_IF_ERROR
            if (Match(TokenOpenCurlyBracket))
                parseBlockStatement();
            else
                parseUnbracedBody();
            forInBodyEnd(forIn);
            RETURN_IF_ERROR
            if (forIn->decl.size() > 0)
            {
                current_cntx = current_cntx->parent;
                current_node = current_node->parent;
            }

            Error.error = 0;

            _for_num--;
            if (_for_num == 0)
            {
                if (nbofextern == 1)
                {
                    NodeToken nd = NodeToken(onlyNode);
                    nd.addTargetText(extvariablestore);
                    current_node->addChild(nd);
                }
                nbofextern = 0;
                extvariablestore = NULL;
            }

            current_cntx = current_cntx->parent;
            current_node = current_node->parent;

            _for_depth_reg.set(savedForDepthReg);
            dropLocalArrayNames(forIn->names);
            forInPending.pop_back();
            delete forIn;
            return;
        }
        else
            RETURN_ERROR(expectingOpenparenthesis)
    }

    else if (Match(TokenKeywordVarType) or Match(TokenUserDefinedVariable))
    {
        if (rewriteInitializer())
            return;

        parseType();
        varTypeEnum d = nodeTokenList.back().getVarTypeObj()->_varType;
        if (Error.error)
        {

            return;
        }
        nodeTokenList.push_back(nodeTokenList.back());
        renameLocalArray();
        parseVariableForCreation();
        if (Error.error)
        {

            return;
        }
        if (_for_depth_reg.get() <= _MAX_FOR_DEPTH_REG_2 and (d == __float__ or d == __int__ or d == __s_int__ or d == __uint8_t__ or d == __uint32_t__ or d == __uint16_t__ or d == __int8_t__))
        {
            _is_variable_as_register.set(true);
        }

        {
            // one pop at a time: the order a call's arguments are evaluated
            // in is the compiler's choice (GCC for x86-64 goes right to
            // left, and swapped the variable and its type)
            NodeToken var = nodeTokenList.pop_back();
            NodeToken type = nodeTokenList.pop_back();
            nodeTokenList.push_back(createNodeLocalVariableForCreation(var, type));
        }

        _is_variable_as_register.set(false);

        current_cntx->addChild(nodeTokenList.back()); // 27/05
        if (Match(TokenComma))
        {
            while (Match(TokenComma))
            {
                next();
                if (nodeTokenList.back()._nodetype == defLocalVariableNodeAsRegister)
                {
                    nodeTokenList.backptr()->_nodetype=defLocalVariableNode;
                }
                nodeTokenList.push_back(nodeTokenList.back());
                parseVariableForCreation();
                if (Error.error)
                {

                    return;
                }
                NodeToken var = nodeTokenList.pop_back(); // one at a time, see above
                NodeToken type = nodeTokenList.pop_back();
                nodeTokenList.push_back(createNodeLocalVariableForCreation(var, type));
                current_cntx->addChildClear(nodeTokenList.back());
            }
            if (!Match(TokenSemicolon))
                RETURN_ERROR(expectingSemicolon)
            else
            {
                next();
                nodeTokenList.pop_back();
                return;
            }
        }

        if (Match(TokenSemicolon))
        {
            Error.error = 0;

            if (nodeTokenList.back().type == TokenUserDefinedVariable)
            {

                current()->addText(string_format(_s_dot_underscore_arobase_s_openp_closep, nodeTokenList.back().getVarTypeObj()->varName, nodeTokenList.back().getVarTypeObj()->varName));
                findFunction(&functions, current()->getText());

                if (search_result != NULL)
                {

                    NodeToken nd = nodeTokenList.back();
                    nd._nodetype = callConstructorNode;
                    current_node->addChild(nodeTokenList.pop_back());
                    current_node->addChildClear(nd);
                    nodeTokenList.backptr()->clear();
                    nodeTokenList.pop_back();
                    next();
                    return;
                }
                else
                {
                    current_node->addChildClear(nodeTokenList.pop_back());
                    nodeTokenList.pop_back();
                    next();
                    return;
                }
            }
            current_node->addChildClear(nodeTokenList.pop_back());
            nodeTokenList.pop_back();

            next();
            return;
        }

        if (Match(TokenEqual))
        {

            tmp_sav = current_node->addChildClear(nodeTokenList.back());
            if (nodeTokenList.back().type == TokenUserDefinedVariable)
            {

                findVariable(current_cntx, nodeTokenList.back().getText(), false);
                if (search_result == NULL)
                    RETURN_ERROR(impossibletofindvariabledeclaration)

                next();
                current()->addText(string_format(_s_dot_underscore_arobase_s, search_result->getVarTypeObj()->varName, current()->getText()));
                NodeToken nd = NodeToken(*search_result);

                if (search_result->_nodetype == defGlobalVariableNode)
                    nd._nodetype = globalVariableNode;
                else
                {
                    if (search_result->_nodetype == defLocalVariableNodeAsRegister)
                    {
                        nd._nodetype = localVariableNodeAsRegister;
                        nd.target = search_result->target;
                    }
                    else
                        nd._nodetype = localVariableNode; // globalVariableNode;
                }
                nd.type = TokenUserDefinedVariableMemberFunction;
                nd.isPointer = true;
                nd._total_size = search_result->getVarTypeObj()->total_size;

                nodeTokenList.push_back(nd);
                isStructFunction = true;

                parseFunctionCall();

                if (Error.error)
                {
                    return;
                }
                if (!Match(TokenSemicolon))
                    RETURN_ERROR(expectingSemicolon)
                next();

                isStructFunction = false;
                Error.error = 0;

                return;
            }
            //PARSER_LOG("chagfe tyuêr type %d",tmp_sav->_vartype);
            current_node = current_node->addChild(NodeToken(assignementNode));
           // PARSER_LOG("chagfe tyuêr type %d",tmp_sav->_vartype);
            next();

            NodeToken _uniquesave = nodeTokenList.pop_back();
            if (_uniquesave.getNodeTokenType() == defLocalVariableNode)
            {
                _uniquesave._nodetype = (int)storeLocalVariableNode;
            }
            else if (_uniquesave.getNodeTokenType() == defLocalVariableNodeAsRegister)
            {
                _uniquesave._nodetype = (int)storeLocalVariableNodeAsRegister;
            }
            else
            {
                _uniquesave._nodetype = (int)storeGlobalVariableNode;
            }

            current_node->addChildClear(_uniquesave);

            NodeToken nd = NodeToken(changeTypeNode);
            nd._nodetype = changeTypeNode;
            nd.type = TokenKeywordVarType;
            nd._vartype = tmp_sav->_vartype;

            current_node = current_node->addChild(nd);
            change_type.push_back(current_node);
            parseExprAndOr(); // a full expression: comparisons, && ||, ?:

            if (Error.error)
            {

                return;
            }

            if (!Match(TokenSemicolon))
                RETURN_ERROR(expectingSemicolon)

            Error.error = 0;

            current_node = current_node->parent;

            current_node = current_node->parent; //  expr
            change_type.pop_back();
            next();
            return;
        }

        else
            RETURN_ERROR(expectingsemicolonorequal)

        return;
    }
    else
    {
        parseExpr();

        RETURN_IF_ERROR
        // a value alone (`5;`, `x + 1;`, `++i;`): asserted
        RETURN_ERROR(invalidStatement)
    }
}

// The body of an if/else/for/while written without braces. If it is
// itself an `if`, any `else` that follows belongs to that inner `if`, as
// in C -- for `if (a) if (b) x; else y;` as much as for an
// `else if (b) x; else y;` chain. parseStatement() alone stops after the
// inner if's body, so the `else` used to be parsed afterwards as a
// sibling of the *enclosing* statement, and _visitelseNode() then tied it
// to whatever came before it there: the outer if's own end label, or the
// end of a loop. Parsing the pair as if it had been written in braces,
// `{ if (b) x; else y; }`, gives the else the right if; a longer
// else-if chain nests the same way through each else's own body.
void Parser::parseUnbracedBody()
{
    if (!Match(TokenKeywordIf))
    {
        parseStatement();
        return;
    }
    current_cntx = current_cntx->addChild(NodeToken());
    block_statement_num++;
    current_node = current_node->addChild(NodeToken(current(), blockStatementNode));
    parseStatement();
    RETURN_IF_ERROR
    if (Match(TokenKeywordElse))
    {
        parseStatement();
        RETURN_IF_ERROR
    }
    current_cntx = current_cntx->parent;
    current_node = current_node->parent;
}

void Parser::parseBlockStatement()
{
#ifdef PARSER_DEBUG
    updateMem();
#endif

    // updateMem();
    current_cntx = current_cntx->addChild(NodeToken());
    block_statement_num++;

    current_node = current_node->addChild(NodeToken(current(), blockStatementNode));
    int names = localArrayNames.size();
    next();
    while (!Match(TokenCloseCurlyBracket) && !Match(TokenEndOfFile))
    {

        parseStatement();

        if (Error.error)
        {
            return;
        }
    }
    if (Match(TokenEndOfFile))
        RETURN_ERROR(expectingCloseCurlyBracket)

    Error.error = 0;
    current_cntx = current_cntx->parent;
    current_node = current_node->parent;
    dropLocalArrayNames(names);
    next();
    return;
}

void Parser::parseDefFunction()
{

#ifdef PARSER_DEBUG
    updateMem();
#endif
if (!isStructFunction and !isExtra)
{
    function_cntx.clear();
    current_cntx=&function_cntx;
}


    _for_depth_reg.push(2);
    _is_variable_as_register.push(false);
    if (isStructFunction)
        _for_depth_reg.increase();
    Error.error = 0;
    bool ext_function = false;
    bool is_asm = false;

    if (isExternal)
    {
        ext_function = true;
        isExternal = false;
    }
    if (isASM)
    {
        isASM = false;
        is_asm = true;
    };
    NodeToken nd;

    if (ext_function)
    {

        nd = NodeToken(current(), defExtFunctionNode);
       // PARSER_LOG("heres %s",nodeTypeNames[ current_node->_nodetype]);
        current_node = current_node->addChild(nd);
       // PARSER_LOG("heres %s",nodeTypeNames[ current_node->_nodetype]);
        lasttype = current_node->addChildClear(nodeTokenList.pop_back());
       // PARSER_LOG("heres %s",nodeTypeNames[ current_node->_nodetype]);
    }
    else if (is_asm)
    {
        nd = NodeToken(current(), defAsmFunctionNode);

        current_node = current_node->addChild(nd);
        lasttype = current_node->addChildClear(nodeTokenList.pop_back());
    }
    else
    {
        nd = NodeToken(current(), defFunctionNode);

        current_node = current_node->addChild(nd);
        lasttype = current_node->addChildClear(nodeTokenList.pop_back());
    }
    // on ajoute un nouveau contexte

    current_cntx = current_cntx->addChild(NodeToken());
    // current_cntx = k;
    if (isStructFunction)
    {
        stack_size = _STACK_SIZE + 4;
        current_node->type = TokenUserDefinedVariableMemberFunction;
    }
    else
    {
        stack_size = _STACK_SIZE;
    }
    block_statement_num = 0;
    next();
    next();
    parseCreateArguments();
    if (Error.error)
    {
        return;
    }

    current_node->setText(string_format(_s_s_, current_node->getText(), signature));
    free(signature);
    signature=NULL;
    findFunction(&functions, current_node->getText());
    bool isdeclaration = false;
    if (search_result != NULL) // if (current_cntx->findFunction(current()) != NULL)
    {

        if (search_result->_nodetype != declarationFunctionNode)
            RETURN_ERROR(functionAlreadyDeclared)

        else
        {
            isdeclaration = true;
        }
    }
    if (!isdeclaration)
    {
        functions.addChild(*current_node);
    }

    if (!Match(TokenCloseParenthesis))
        RETURN_ERROR(expectingClosingparenthesis)
    next();
    if (ext_function)
    {
        if (Match(TokenSemicolon))
        {

            Error.error = 0;
            current_cntx = current_cntx->parent;
            current_node->clear();
            current_node = current_node->parent;
            //current_node->children_pop();
            next();
            _is_variable_as_register.pop();
            _for_depth_reg.pop();
            return;
        }
        else
            RETURN_ERROR(impossibletoredefineexternal)
    }
    else if (Match(TokenSemicolon))
    {
        functions.children_backptr()->_nodetype = declarationFunctionNode;
        Error.error = 0;
        current_cntx = current_cntx->parent;
        current_node = current_node->parent;
        current_node->children_pop();
        next();
        _is_variable_as_register.pop();
        _for_depth_reg.pop();
        return;
    }
    else
    {
        if (Match(TokenOpenCurlyBracket))
        {

            parseBlockStatement();
            if (Error.error)
            {
                return;
            }

            // current_node->addChild(blocsmt._nd);
            // current_node = current_node->parent;
            current_node->stack_pos = stack_size;
            // result._nd = function;
            Error.error = 0;

           

#ifndef __MEM_PARSER
            buildParents(current_node);

            current_node->visitNode();
            current_node->clear();
            current_cntx->clear();
            _node_token_stack.clear();
            sav_token.clear();
            change_type.clear();
            // printf("after clean function %s\n",current_node->getTokenText());
           // updateMem();
#endif

            /*
            #ifndef __MEM_PARSER
                           printf("on compile %s\r\n",current_node->text.c_str());
                            __sav_pos = _tks->position;
                            buildParents(current_node);

                            current_node->visitNode(current_node);
                            clearContext(tobedeted);
                            _tks->position = __sav_pos;
            #endif
            */
            // printf("on a visité\r\n");
            current_cntx = current_cntx->parent;
            current_node = current_node->parent;
            _is_variable_as_register.pop();
            _for_depth_reg.pop();
            return;
        }
        else
            RETURN_ERROR(expectingOpenCurlyBracket)
    }
    _is_variable_as_register.pop();
    _for_depth_reg.pop();
    return;
}

// Whether an expression can only be 0 or 1: a comparison, !x, a bool, and
// those joined by && || & |.
static bool isTruthValue(NodeToken *nd)
{
    if (nd->_nodetype == testNode)
        return true;
    if (nd->_nodetype == unitaryOpNode)
        return nd->type == TokenNot;
    if (nd->_nodetype == binOpNode && (nd->type == TokenKeywordAnd || nd->type == TokenKeywordOr))
        return isTruthValue(nd->getChildPtr(0)) && isTruthValue(nd->getChildPtr(1));
    if (nd->_nodetype == numberNode && nd->children_size() == 0)
        return strcmp(nd->getText(), "0") == 0 || strcmp(nd->getText(), "1") == 0;
    if (nd->_nodetype == callFunctionNode || nd->_nodetype == extCallFunctionNode)
        return nd->children_size() > 0 && nd->getChildPtr(0)->getVarType() == __bool__;
    if (nd->type == TokenUserDefinedVariable)
        return false;
    return nd->_vartype == __bool__ && !(nd->isPointer && nd->children_size() == 0);
}

// Turns the last value parsed, x, into x != 0 unless it is already 0 or 1:
// && and || give 0 or 1 whatever their operands, but are computed as & and
// | (4 && 2 was 0).
void Parser::truthTest()
{
    if (isTruthValue(current_node->children_backptr()))
        return;
    _node_token_stack.push_back(current_node->children_back());
    current_node->children_pop();
    NodeToken *test = current_node->addChild(NodeToken(testNode));
    test->type = TokenNotEqual;
    test->target = all_text.addText(string_format(_label_underscore_d, for_if_num));
    for_if_num++;
    NodeToken nd = NodeToken(changeTypeNode);
    nd.type = TokenKeywordVarType;
    nd._vartype = findfloat(_node_token_stack.backptr());
    if (nd._vartype != __float__)
        nd._vartype = finduint32_t(_node_token_stack.backptr());
    test->addChild(nd)->addChildClear(_node_token_stack.back());
    _node_token_stack.pop_back();
    test->addChild(nd)->addChild(numberNodeOf(0));
}

// the expression being parsed is the condition of an if, while or for
static bool conditionExpr = false;

// A CRGB or CRGBW value (a variable, an element, CRGB(...), a function
// giving one), not a pointer to one: a comparison of two compared only
// their last byte, the blue.
static bool isLedValue(NodeToken *nd)
{
    while (nd != NULL && nd->_nodetype == changeTypeNode && strlen(nd->getText()) == 0 && nd->children_size() == 1)
        nd = nd->getChildPtr(0);
    if (nd == NULL)
        return false;
    if (nd->_nodetype == callFunctionNode || nd->_nodetype == extCallFunctionNode)
        return nd->children_size() > 0 && (nd->getChildPtr(0)->getVarType() == __CRGB__ || nd->getChildPtr(0)->getVarType() == __CRGBW__);
    if (nd->_vartype != __CRGB__ && nd->_vartype != __CRGBW__)
        return false;
    // CRGB(r, g, b)
    if (nd->_nodetype == numberNode)
        return nd->children_size() > 0;
    // a variable or an element, not a pointer (&leds[1] is an operator)
    if (nd->_nodetype != globalVariableNode && nd->_nodetype != localVariableNode &&
        nd->_nodetype != localVariableNodeAsRegister && nd->_nodetype != extGlobalVariableNode)
        return false;
    if (nd->asPointer) // &leds[1]: an address
        return false;
    return !(nd->isPointer && nd->children_size() == 0);
}

void Parser::parseExprAndOr()
{
    bool condition = conditionExpr;
    conditionExpr = false;
#ifdef PARSER_DEBUG
    updateMem();
#endif

    sav_token.push_back(current_node);

    parseExprConditionnal();

    RETURN_IF_ERROR
    while (Match(TokenDoubleUppersand) || Match(TokenDoubleOr))
    {
        bool isAnd = Match(TokenDoubleUppersand);
        if (isAnd)
            truthTest();

        sav_t.push_back(*current());
        next();

        _node_token_stack.push_back(*current_node->children_backptr());
       // //current_node->children_backptr()->clear();
        current_node->children_pop();

        current_node = current_node->addChild(NodeToken(binOpNode));
        current_node->addChildClear(_node_token_stack.back());
        _node_token_stack.pop_back();

        if ((sav_t.backptr())->type == TokenDoubleUppersand)
            (sav_t.backptr())->type = TokenKeywordAnd;
        else
            (sav_t.backptr())->type = TokenKeywordOr;
        current_node->type = sav_t.back().type;
        sav_t.pop_back();
        parseExprConditionnal();
        RETURN_IF_ERROR
        if (isAnd)
            truthTest();
        current_node = current_node->parent;
        // a || b: any value but 0 is enough for a condition
        if (!isAnd && !condition && !Match(TokenDoubleOr))
            truthTest();
    }

    // Lowest precedence: the condition is everything parsed so far.
    // Both branches are full expressions themselves, so a nested
    // conditional in the second one groups to the right, as in C
    // (`c1 ? a : c2 ? b : d`).
    if (Match(TokenQuestionMark))
    {
        next();
        _node_token_stack.push_back(current_node->children_back());
        current_node->children_pop();
        current_node = current_node->addChild(NodeToken(ternaryIfNode));
        current_node->addChildClear(_node_token_stack.back());
        _node_token_stack.pop_back();
        current_node->addTargetText(string_format(_label_tern_d, for_if_num));
        for_if_num++;
        {
            TernaryScope branch(0);
            parseExprAndOr();
        }
        RETURN_IF_ERROR
        if (!Match(TokenColon))
            RETURN_ERROR(expectingSemicolon)
        next();
        {
            TernaryScope branch(0);
            parseExprAndOr();
        }
        RETURN_IF_ERROR
        current_node = current_node->parent;
    }

    current_node = sav_token.back();
    sav_token.pop_back();

    Error.error = 0;
    return;
}
void Parser::parseExprConditionnal()
{
#ifdef PARSER_DEBUG
    updateMem();
#endif
    sav_token.push_back(current_node);
    TernaryScope operands(ternarySuppressed + 1);
    parseExpr();
    RETURN_IF_ERROR
    // TokenNotEqual ("!=") was missing here even though visitnode.cpp's
    // codegen has always fully handled it (see its TokenDoubleEqual/
    // TokenNotEqual/TokenMoreThan switch cases) -- meaning "!=" has never
    // actually worked in any script: without this, "!=" is left
    // unconsumed after parseExpr() returns, desyncing the token cursor
    // for everything that follows and eventually crashing deep inside an
    // unrelated statement (an assert(_size > 0) in vect::pop_back(),
    // change_type popped once too often) rather than failing cleanly at
    // the actual "!=" site.
    while (Match(TokenDoubleEqual) || Match(TokenNotEqual) || Match(TokenLessOrEqualThan) || Match(TokenLessThan) || Match(TokenMoreOrEqualThan) || Match(TokenMoreThan))
    {

        // token *op = current();
        targetList.push(all_text.addText(string_format(_label_underscore_d, for_if_num)));
        // targetList.push(string_format("label_%d", for_if_num));

        //=target;
        for_if_num++;
        sav_t.push_back(*current());
        next();
        _node_token_stack.push_back(current_node->children_back());
       // //current_node->children_backptr()->clear();
        current_node->children_pop();
        current_node = current_node->addChild(NodeToken(testNode));
        // current_node->addChild(NodeToken(&sav_t.back(), operatorNode));
        current_node->type = sav_t.back().type;
        current_node->target = targetList.pop();
        // NodeToken nd;
        NodeToken nd = NodeToken(changeTypeNode);
        // nd._nodetype = changeTypeNode;
        nd.type = TokenKeywordVarType;
        nd._vartype = findfloat(_node_token_stack.backptr());
        if (nd._vartype != __float__)
        {
            nd._vartype = finduint32_t(_node_token_stack.backptr());
        }
        current_node = current_node->addChild(nd);
        change_type.push_back(current_node);
        current_node->addChildClear(_node_token_stack.back());
        _node_token_stack.pop_back();
        current_node = current_node->parent;
        // Was missing this pop_back() to match the push_back() above --
        // change_type was left with an orphaned entry (from this comparator
        // node, which nothing further keeps alive) after every comparison
        // operator, until eventually the node it pointed to got freed
        // elsewhere while the stale entry was still sitting there. Found via
        // a use-after-free parser.cpp's own change_type.back() read
        // (parseFactor()'s TokenNumber case) would intermittently hit,
        // 100% reproducible under AddressSanitizer once isolated to this
        // function -- see "float type + ternary"'s test script for the
        // simplest repro (any comparison works, e.g. `a < 2.0`).
        change_type.pop_back();
        NodeToken nd2 = NodeToken(changeTypeNode);
        // nd._nodetype = changeTypeNode;
        nd2.type = TokenKeywordVarType;
        nd2._vartype = __none__;
        current_node = current_node->addChild(nd);
        // current_node->type=sav_t.back().type;
        change_type.push_back(current_node);
        sav_t.pop_back();
        parseExpr();
        RETURN_IF_ERROR
        {
            NodeToken *test = current_node->parent;
            if (test->children_size() == 2 && (isLedValue(test->getChildPtr(0)) || isLedValue(test->getChildPtr(1))))
                RETURN_ERROR(crgbCompare)
        }

        current_node = current_node->parent;
        current_node = current_node->parent;
        change_type.pop_back();
    }

    current_node = sav_token.back();
    sav_token.pop_back();

    Error.error = 0;
    return;
}
void Parser::parseExpr()
{
#ifdef PARSER_DEBUG
    updateMem();
#endif
    sav_token.push_back(current_node);

    parseTerm();
    RETURN_IF_ERROR
    while (Match(TokenAddition) || Match(TokenSubstraction) || Match(TokenShiftLeft) || Match(TokenShiftRight))
    {

       
      //  sav_t.push_back(*current());
       
        _node_token_stack.push_back(current_node->children_back());
     // //current_node->children_backptr()->clear();
        current_node->children_pop();
        current_node = current_node->addChild(NodeToken(binOpNode,current()->getType()));
        current_node->addChildClear(_node_token_stack.pop_back());
        //_node_token_stack.pop_back();
        // current_node->addChild(NodeToken(&sav_t.back(), operatorNode));
       // current_node->type = sav_t.back().type;
        //sav_t.pop_back();
        next();
        parseTerm();
        RETURN_IF_ERROR
        current_node = current_node->parent;
    }

    current_node = sav_token.back();
    sav_token.pop_back();

    Error.error = 0;
    return;
}

void Parser::parseTerm()
{
    
#ifdef PARSER_DEBUG
    updateMem();
#endif
    sav_token.push_back(current_node);
    parseFactor();
    RETURN_IF_ERROR
    if (ternarySuppressed == 0 && Match(TokenQuestionMark))
    {
        next();
        _node_token_stack.push_back(current_node->children_back());
       // //current_node->children_backptr()->clear();
        current_node->children_pop();
        current_node = current_node->addChild(NodeToken(ternaryIfNode));
        current_node->addChildClear(_node_token_stack.back());
        _node_token_stack.pop_back();
        current_node->addTargetText(string_format(_label_tern_d, for_if_num));
        for_if_num++;
        parseExpr();
        if (Error.error)
        {
            return;
        }
        if (Match(TokenColon))
        {
            next();

            parseExpr();
            if (Error.error)
            {
                return;
            }
        }
        else
            RETURN_ERROR(expectingSemicolon)

        current_node = current_node->parent;
    }

    while (Match(TokenStar) || Match(TokenSlash) || Match(TokenModulo) || Match(TokenKeywordOr) || Match(TokenKeywordAnd) || Match(TokenPower) || Match(TokenUppersand))
    {
        sav_t.push_back(*current());
        // after an operand, & is the bitwise and, not the address of
        if (sav_t.backptr()->type == TokenUppersand)
            sav_t.backptr()->type = TokenKeywordAnd;
        next();
        _node_token_stack.push_back(current_node->children_back());
        current_node->children_pop();
        current_node = current_node->addChild(NodeToken(binOpNode));
        current_node->addChildClear(_node_token_stack.back());
        _node_token_stack.pop_back();
        current_node->type = sav_t.back().type;
        sav_t.pop_back();
        parseFactor();
        
        RETURN_IF_ERROR
        current_node = current_node->parent;
    }

    current_node = sav_token.back();
    sav_token.pop_back();
   
    return;
}
void Parser::parseCreateArguments()
{
      
#ifdef PARSER_DEBUG
    updateMem();
#endif
    Error.error = 0;
    // printf("heres\n");
    signature = NULL;
    signature = str_concat(_s_s_, signature, _openparenthesis_);

    current_node = current_node->addChild(NodeToken(defInputArgumentsNode));
    if (isStructFunction)
    {
        NodeToken nd = NodeToken();
        nd.addTargetText(_pointer_);
        nd.isPointer = true;
        nd.type = TokenUserDefinedVariable;
        nd._nodetype = defLocalVariableNode;
        nd.stack_pos = _STACK_SIZE;
        current_node->addChild(nd);
        current_cntx->addChild(nd);
    }
    if (Match(TokenCloseParenthesis))
    {
        // resParse result;
        Error.error = 0;
        // result._nd = arg;
        current_node = current_node->parent;

        signature = str_concat(_s_s_, signature, _closeparenthesis_);

        return;
    }
    // arguments before the one being read (a struct's method has its
    // `this` first)
    int nbArgs = isStructFunction ? 1 : 0;
    parseType();
    if (Error.error)
    {
        return;
    }

    if (nodeTokenList.back().getVarTypeObj() == NULL) // `int f(;`: no type
        RETURN_ERROR(expectingASMorInt)
    signature = str_concat(_s_s_, signature, nodeTokenList.back().getVarTypeObj()->varName);

    if (nodeTokenList.back().isPointer)
        signature = str_concat(_s_s_, signature, _star_);

    parseVariableForCreation();
    if (Error.error)
    {
        return;
    }
    NodeToken _nd = nodeTokenList.pop_back();
    NodeToken _t = nodeTokenList.pop_back();

    copyPrty(&_t, &_nd);

    _is_variable_as_register.set(false);

    // a pointer stays in a frame slot: register variables have no code
    // for p[i] or *p, a store to either overwrote the pointer itself
    // (promoteFrameSlots() still moves it to a register when it can)
    if (_for_depth_reg.get() <= _MAX_FOR_DEPTH_REG_2 && !_nd.isPointer && _nd.type != TokenUserDefinedVariable)
    {
        _is_variable_as_register.set(true);
    }
    if (_is_variable_as_register.get())
    {
        _nd = NodeToken(_nd, defLocalVariableNodeAsRegister);
        _nd.target = _for_depth_reg.get();
        _for_depth_reg.increase();
    }
    else
        _nd = NodeToken(_nd, defLocalVariableNode);

    _is_variable_as_register.set(false);
    current_node->addChild(_nd);
    current_cntx->addChildClear(_nd);
    nbArgs++;
    while (Match(TokenComma))
    {
        next();
        // by value, a struct comes as its address in a2..a7, which the
        // copy at entry reads (_visitdefInputArgumentsNode())
        if (findStruct(current()->getText()) > -1 && !Match(TokenStar, 1) && nbArgs >= 6)
            RETURN_ERROR(structArgument)
        parseType();
        if (Error.error)
        {
            return;
        }
        if (nodeTokenList.back().getVarTypeObj() == NULL)
            RETURN_ERROR(expectingASMorInt)
        signature = str_concat(_s_s_s_, signature, "|", nodeTokenList.back().getVarTypeObj()->varName);
        if (nodeTokenList.back().isPointer)
            signature = str_concat(_s_s_, signature, _star_);
        parseVariableForCreation();
        if (Error.error)
        {
            return;
        }
        NodeToken _nd = nodeTokenList.pop_back();

        NodeToken _t = nodeTokenList.pop_back();

        copyPrty(&_t, &_nd);
        if (_is_variable_as_register.get())
        {
            _nd = NodeToken(_nd, defLocalVariableNodeAsRegister);
            _nd.target = _for_depth_reg.get();
        }
        else
            _nd = NodeToken(_nd, defLocalVariableNode);

        current_node->addChild(_nd);
        current_cntx->addChild(_nd);
        nbArgs++;
    }

    Error.error = 0;
    signature = str_concat(_s_s_, signature, _closeparenthesis_);
    current_node = current_node->parent;
       
    return;
}

// The label of the loop -- or, for a break, the switch -- that a break or
// continue at the current position belongs to: the innermost one.
char *findForWhile(bool forBreak)
{

    NodeToken *p = current_node;
    while (p->_nodetype != forNode and p->_nodetype != whileNode and p->_nodetype != doWhileNode and !(forBreak and p->_nodetype == switchNode))
    {
        p = p->parent;
        if (p == NULL)
            break;
    }
    if (p != NULL)
    {
        // //printf("jkd\n");
        return p->getTargetText();
    }
    return NULL;
}

// p[i].field, field of type T at offset o in a struct of size S, is the
// T at ((T *)p)[(i * S + o) / sizeof(T)]: C's alignment makes both
// divisions exact. The node becomes that T * access, which the pointer
// codegen (frame slot, global, external) already handles for loads,
// stores and compound assignments. current() is the field's name.
void Parser::lowerPointerMember(NodeToken *nd)
{
    bool led = nd->_vartype == __CRGB__ || nd->_vartype == __CRGBW__;
    varType *st = led ? &_varTypes[nd->_vartype] : _userDefinedTypes.getptr(nd->_vartype);
    int i = led ? findMember(st, current()->getText()) : findMember(nd->_vartype, current()->getText());
    if (i < 0)
        RETURN_ERROR(memberdoesnotexist)
    varType *field = &_varTypes[st->types[i]];
    int sz = field->total_size;
    if (st->types[i] == __userDefined__ || field->size != 1 || sz < 1 || st->_varSize % sz != 0 ||
        st->starts[i] % sz != 0 || nd->children_size() > 1)
        RETURN_ERROR(pointerMemberType)
    int stride = st->_varSize / sz;
    int offset = st->starts[i] / sz;
    if (nd->children_size() == 0)
    {
        NodeToken c = NodeToken(changeTypeNode);
        c._nodetype = changeTypeNode;
        c.type = TokenKeywordVarType;
        c._vartype = __int__;
        nd->addChild(c)->addChild(numberNodeOf(offset));
    }
    else if (isDecimalNumber(nd->getChildPtr(0)->getChildPtr(0)))
    {
        // p[2].x: the element index worked out now, which the codegen
        // then puts in the instruction's offset
        NodeToken *c = nd->getChildPtr(0);
        int k = atoi(c->getChildPtr(0)->getText());
        c->addChild(numberNodeOf(k * stride + offset)); // before the erase: never 0 children
        c->erase(0);
    }
    else
    {
        NodeToken *c = nd->getChildPtr(0);
        NodeToken *index = c->getChildPtr(0);
        if (stride != 1)
        {
            NodeToken mul = NodeToken(binOpNode);
            mul.type = TokenStar;
            NodeToken *m = c->addChild(mul);
            m->addChild(index);
            m->addChild(numberNodeOf(stride));
            c->erase(0);
            index = c->getChildPtr(0);
        }
        if (offset != 0)
        {
            NodeToken add = NodeToken(binOpNode);
            add.type = TokenAddition;
            NodeToken *a = c->addChild(add);
            a->addChild(index);
            a->addChild(numberNodeOf(offset));
            c->erase(0);
        }
    }
    nd->type = TokenIdentifier;
    nd->_vartype = st->types[i];
}

void Parser::getVariable(bool isStore)
{

    //PARSER_LOG("trtyioen dto find %s",current()->getText());
    findVariable(current_cntx, current(), false); // false
    // NodeToken *nd = search_result;
    // printf("found %s\n",search_result->getTargetText());
    if (search_result == NULL)
    {

        bool found = false;
        
        for (int i = 0; i < binded_assets.size(); i++)
        {
            if (bindingThere(binded_assets[i]) &&
                strcmp(current()->getText(),  extern_text.getText( binded_assets[i].name_ref)) == 0)
            {
                sav_t.push_back(*current());
                found = true;
              //  _node_token_stack.push_back(current_node);
                sav_current_node=current_node;
                extra_parser.clear();
                current_node = &extra_parser;
               // current_node = &program;
                // string toinsert = external_links[i].name;
                // Same save/restore as parseFunctionCall()'s auto-declare
                // path -- see its comment for why _token_line/pos_in_line/
                // line_ref (globals shared across every Tokens instance)
                // need saving before this scratch tokenization and
                // restoring once it's done.
                int savedTokenLine = _token_line;
                int savedPosInLine = pos_in_line;
                char *savedLineRef = line_ref;
                Script extra_script;
                extra_script.clear();
                _extra_tks.clear();
                // printf("on iserset %s\n", external_links[i].signature.c_str());
                extra_script.addContent(  extern_text.getText( binded_assets[i].sign_ref));
                extra_script.init();
               // __isBlockComment = false;
                _tks = &_extra_tks;
                
                //07/04
                /*
                for (int i = 0; i < 20; i++)
                {
                    _tks->push(Token());
                }
                */
                insecond = true;
                _tks->tokenizelow(&extra_script, true, true, 20);
                insecond = false;

                parseType();
                if (Error.error)
                {

                    return;
                }
                parseVariableForCreation();
                if (Error.error)
                {

                    return;
                }
               
                NodeToken nd = nodeTokenList.pop_back();
               
                NodeToken _t = nodeTokenList.pop_back();
                if (isExternal)
                {
                    nd._nodetype = (int)defExtGlobalVariableNode;

                    isExternal = false;
                }
                else
                {
                    nd._nodetype = (int)defGlobalVariableNode;
                }
                copyPrty(&_t, &nd);

                // Same gap as parseFunctionCall()'s auto-declare path above
                // (bindVariable()-only, no `external` line in the script):
                // main_context.addChild(nd) alone registers the synthesized
                // declaration for name lookup, but program.visitNode()
                // never sees it unless it's also attached to `program`, so
                // its jump-table header reservation never got emitted.
                program.addChild(nd);

                main_context.addChild(nd);
               // current_node = _node_token_stack.back();
               
                current_node=sav_current_node;
               // _node_token_stack.pop_back();

                _tks = &__allTokens;
                extra_parser.clear();
                extra_script.clear();
                _extra_tks.clear();
                _token_line = savedTokenLine;
                pos_in_line = savedPosInLine;
                line_ref = savedLineRef;
              // current_cntx->findVariable(&sav_t.back(), false);
            //PARSER_LOG("looking for %s",sav_t.backptr()->getText());
                findVariable(current_cntx,sav_t.backptr(), false);
                if(search_result==NULL)
                RETURN_ERROR(impossibletofindvariabledeclaration)
                sav_t.pop_back();
                
                break;
            }
        }
        
        if (!found)
        {
            // in a header the script has not included
            for (int i = 0; i < binded_assets.size(); i++)
                if (!bindingThere(binded_assets[i]) && scriptHeaderOf(i) != NULL &&
                    strcmp(current()->getText(), extern_text.getText(binded_assets[i].shortname_ref)) == 0)
                    snprintf(error_detail, sizeof(error_detail), "%s is in \"%s\": add the line #include \"%s\"",
                             current()->getText(), scriptHeaderOf(i), scriptHeaderOf(i));
            RETURN_ERROR(impossibletofindvariabledeclaration)
        }
        
    }
//PARSER_LOG("hjhh %s",current()->getText());
    // token *vartoken = current();
    // auto var =
    // current_node = current_node->addChild(
    createNodeVariable(current(), isStore);
// PARSER_LOG("hjhh %s",current()->getText());
    next();
    if (Match(TokenOpenBracket))
    {
        // a single value can't be indexed: leds[i] on `external CRGB leds;`
        // (a binding with size "" or NULL) used to write leds itself,
        // whatever i
        if (!current_node->isPointer)
        {
            snprintf(error_detail, sizeof(error_detail),
                     "%s is a single %s: declare it as an array (%s[] or %s[96, 128]) or bind it with \"[]\"",
                     current_node->getText(), current_node->getVarTypeObj() ? current_node->getVarTypeObj()->varName : "value",
                     current_node->getText(), current_node->getText());
            RETURN_ERROR(notIndexable)
        }
        // on parse
        next();

        // NodeToken nd;
        NodeToken nd = NodeToken(changeTypeNode);
        nd._nodetype = changeTypeNode;
        nd.type = TokenKeywordVarType;
        nd._vartype = __none__;
        current_node = current_node->addChild(nd);
        change_type.push_back(current_node);
        parseExprAndOr(); // a full expression: comparisons, && ||, ?:
        if (Error.error)
        {
            next();
            return;
        }
        current_node = current_node->parent;
        change_type.pop_back();
        if (Match(TokenCloseBracket))
        {

            // Error.error = 0;
            // current_node = current_node->parent;

            next();
            // return;
        }
        else if (Match(TokenComma))
        {

            while (Match(TokenComma))
            {

                next();

                // nb_argument++;
                // NodeToken nd;
                NodeToken nd = NodeToken(changeTypeNode);
                nd._nodetype = changeTypeNode;
                nd.type = TokenKeywordVarType;
                nd._vartype = __none__;
                current_node = current_node->addChild(nd);
                change_type.push_back(current_node);
                parseExprAndOr(); // a full expression: comparisons, && ||, ?:
                if (Error.error)
                {
                    return;
                }
                current_node = current_node->parent;
                change_type.pop_back();
                // arg.addChild(res._nd);
            }
            if (Match(TokenCloseBracket))
            {

                next();
                vect<char *> tile;
                int _s = current_node->children_size();
                int nb = 0;
                char *sd = current_node->getTargetText();

                if (strncmp(sd, (char *)"@", 1) == 0)
                {
                    str_split(&tile, sd, (char *)" ");
                    sscanf(tile.get(0), _arobase_d, &nb);
                }
                tile.empty();
                tile.clear();
                if (nb < _s)
                {
                    if (nb <= 1)
                        snprintf(error_detail, sizeof(error_detail),
                                 "%s has one dimension: for %s[y, x], declare its dimensions (external %s %s[96, 128];)",
                                 current_node->getText(), current_node->getText(),
                                 current_node->getVarTypeObj() ? current_node->getVarTypeObj()->varName : "CRGB",
                                 current_node->getText());
                    RETURN_ERROR(toomanyarguments)
                }
            }
            else
                RETURN_ERROR(expectingClosingBracketorcomma)
        }
        else
            RETURN_ERROR(expectingClosingBracketorcomma)
    }
    // else
    // {

    if (Match(TokenMember) && Match(TokenIdentifier, 1) && !Match(TokenOpenParenthesis, 2) &&
        isStructPointer(current_node))
    {
        // p->field, p.field or p[i].field through a struct pointer
        next();
        lowerPointerMember(current_node);
        if (Error.error)
            return;
        next();
    }
    else if (Match(TokenMember) && Match(TokenIdentifier, 1) && !Match(TokenOpenParenthesis, 2))
    {
        next();
        int i = 0;
        varType *v = NULL;

        if (current_node->_vartype == __CRGB__ or current_node->_vartype == __CRGBW__)
        {
            // red, green, blue (and white): bytes 0 to 3, as a structure's members
            v = &_varTypes[current_node->_vartype];
            i = findMember(v, current()->getText());
            if (i < 0)
                RETURN_ERROR(memberdoesnotexist)
        }
        else
        {
            // a number has no member (n.text of an int): its type's number
            // is not a structure's, and reading the table there asserted
            if (current_node->type != TokenUserDefinedVariable)
                RETURN_ERROR(memberdoesnotexist)
            i = findMember(current_node->_vartype, current()->getText());
            if (i < 0)
                RETURN_ERROR(memberdoesnotexist)
            v = _userDefinedTypes.getptr(current_node->_vartype); //  &_userDefinedTypes[current_node->_vartype];
        }
        // next();
        // current_node->addTargetText(string(current()->getText()));
        current_node->type = TokenUserDefinedVariableMember;
        current_node->_vartype = v->types[i];
        // a char * member: marked as for an array of pointers (see
        // makePointerArray()), for the call signatures
        if (i < 20 && (v->pointerMembers >> i) & 1)
            current_node->addTargetText(string_format("%s $%d",
                                                      current_node->target == EOF_TEXTARRAY ? "" : current_node->getTargetText(),
                                                      v->pointees[i]));
        if (!_asPointer)
            current_node->stack_pos = current_node->stack_pos + v->starts[i];
        else
            current_node->stack_pos = current_node->stack_pos + 1000 * v->starts[i];
        if (current_node->isPointer)
        {
            // v1 leaves _total_size untouched here (its equivalent line,
            // ESPLiveScript.h:584, is dead/commented-out code) -- it stays
            // whatever the preceding array-index step already set it to
            // (the struct's real per-element byte size). The 1000x-encoded
            // form this used to compute instead collided with the *other*,
            // legitimate use of that same "1000 * X + Y" packing scheme
            // (stack_pos's offset encoding, decoded via "- (n/1000)*1000"
            // elsewhere in this file and in visitnode.cpp) but had no
            // corresponding decode step of its own: visitnode.cpp's
            // indexed-member codegen (~line 678/2246) uses _total_size
            // directly as a `movi`/`mull` stride, so for e.g. a 7-field
            // (28-byte) struct this produced 1000*28+4=28004 -- not only
            // wrong (multiplying the index by a garbage stride computes a
            // wrong address, silent memory corruption at runtime) but also
            // outside `movi`'s 12-bit (-2048..2047) immediate range, which
            // is what actually surfaced this as an assembler error.
        }
        else
        {
            // sizes[] has one entry per component, padding included:
            // member i's first component is the one at its offset
            int c = 0;
            for (int off = 0; off < v->starts[i]; c++)
                off += v->sizes[c];
            current_node->_total_size = v->sizes[c];
        }
        next();
    }
    else if (Match(TokenMember, 0) && Match(TokenIdentifier, 1) && Match(TokenOpenParenthesis, 2))
    {

        findVariable(current_cntx, current_node->getText(), false);
        if (search_result == NULL)
            RETURN_ERROR(impossibletofindvariabledeclaration)
        // next();
        next();

        current()->addText(string_format(_s_dot_s_, search_result->getVarTypeObj()->varName, current()->getText()));
        // nd = *search_result; //30/12
        NodeToken nd = NodeToken(*search_result);
        // nd.copyChildren(search_result);
        if (search_result->_nodetype == defGlobalVariableNode)
            nd._nodetype = globalVariableNode;
        else if (search_result->_nodetype == defLocalVariableNodeAsRegister)
        {
            nd._nodetype = localVariableNodeAsRegister;
            nd.target = search_result->target;
        }
        else
            nd._nodetype = localVariableNode;

        // through a pointer, p->f() or p[i].f(): `this` is the address it
        // holds (plus i structures), not its own address
        if (isStructPointer(current_node))
        {
            nd.type = TokenUserDefinedVariable;
            nd.asPointer = current_node->children_size() > 0;
        }
        else
            nd.type = TokenUserDefinedVariableMemberFunction;
        nd.isPointer = true;
        nd._total_size = search_result->getVarTypeObj()->total_size;
        // nd is built fresh from search_result (the bare declaration --
        // e.g. `arr`'s declaration, always element 0), which drops
        // whatever index expression current_node already accumulated
        // while parsing `arr[i]` above (added as current_node's own
        // child by the `[` handling ~60 lines up). Without this, every
        // `arr[i].method()` call's self-pointer silently resolves to
        // arr[0] regardless of i -- both _visitglobalVariableNode's and
        // _visitlocalVariableNode's `isPointer && children_size() > 0`
        // branches (visitnode.cpp) already have the correct index-scaled
        // addressing codegen for TokenUserDefinedVariableMemberFunction
        // specifically, but neither is ever reached without this, since
        // nd.children_size() is otherwise always 0. This exact loop used
        // to be here (see git history), just commented out -- restored,
        // minus its neighboring `current_node->parent->children->
        // pop_back(); current_node = par;` lines, which would double up
        // with the (already-active) UnknownNode/_node_token_stack
        // handling directly below that already detaches current_node
        // from further processing.
        for (int i = 0; i < current_node->children_size(); i++)
        {
            nd.addChild(*current_node->getChildPtr(i));
        }
        current_node->_nodetype = UnknownNode;
        NodeToken *placeholder = current_node;
        _node_token_stack.push_back(current_node);
        current_node = current_node->parent;

        nodeTokenList.push_back(nd);
        isStructFunction = true;
        // printf("her\n");
        parseFunctionCall();

        if (Error.error)
        {
            return;
        }
        // current_node->getChildAtPos(current_node->children_size() - 1)->getChildAtPos(0)->getChildAtPos(0)->copyChildren(_node_token_stack.back());
        // to put again 16/03
       // _node_token_stack.backptr()->clear();
        // In an expression the call takes the place of the variable: left in
        // front of it, the variable's empty node was read as the value
        // (`int r = p.f(2);` gave whatever its register held).
        if (!isStore)
            current_node->erase(placeholder);
        _node_token_stack.pop_back();
        isStructFunction = false;
        Error.error = 0;
        return;
    }
    Error.error = 0;
    tmp_sav = current_node;
    current_node = current_node->parent;

    return;

    //}
}

void Parser::parseComparaison()
{

#ifdef PARSER_DEBUG
    updateMem();
#endif

    Error.error = 0;

    current_node = current_node->addChild(NodeToken(current(), comparatorNode));

    current_node->target = targetList.pop();
    conditionExpr = true;
    parseExprAndOr();
    //  parseExprConditionnal();
    if (Error.error)
    {
        return;
    }

    next();
    Error.error = 0;
    current_node = current_node->parent;

    return;
}

NodeToken createNodeLocalVariableForCreation(NodeToken var, NodeToken nd)

{
    switch (var._nodetype)
    {
    case defGlobalVariableNode:
    {
        NodeToken v = NodeToken(var, defGlobalVariableNode);
        int elements = v._total_size;
        copyPrty(&nd, &v);
        makePointerArray(&nd, &v, elements); // char *names[2], as for a global
        return v;
    }
    break;
    case defLocalVariableNode:
    {

        NodeToken v = NodeToken(var, defLocalVariableNode);
        // pointers stay in a frame slot, see parseCreateArguments()
        if (_is_variable_as_register.get() && !nd.isPointer && !var.isPointer)
        {
            v._nodetype = defLocalVariableNodeAsRegister;
            v.target = _for_depth_reg.get();
            _for_depth_reg.increase();
            _is_variable_as_register.set(false);
        }
        copyPrty(&nd, &v);
        return v;
    }
    break;
        break;
    default:
    {

        copyPrty(&nd, &var);
        NodeToken v = NodeToken(var, defLocalVariableNode);
        // pointers stay in a frame slot, see parseCreateArguments()
        if (_is_variable_as_register.get() && !nd.isPointer && !var.isPointer)
        {
            v._nodetype = defLocalVariableNodeAsRegister;
            v.target = _for_depth_reg.get();
            _for_depth_reg.increase();
            _is_variable_as_register.set(false);
        }
        // copyPrty(&nd, &v);
        //  NodeDefLocalVariable v = NodeDefLocalVariable(var);

        return v;
    }
    break;
    }
}

void createNodeVariable(Token *_var, bool isStore)

{
    // //printf("***************create cariavbla %d %s\n", isStore ,nd->_token->text.c_str());
    // NodeToken var = NodeToken(_var);
    // //printf("%s %d\n",_var->text.c_str(),_asPointer);

    NodeToken v = NodeToken(_var);
    switch (search_result->getNodeTokenType())
    {
    case extGlobalVariableNode:
    {
        if (isStore)
        {
            // NodeStoreExtGlobalVariable v = NodeStoreExtGlobalVariable(var);
            // NodeStoreExtGlobalVariable v = NodeStoreExtGlobalVariable(_var);
            v._nodetype = (int)storeExtGlocalVariableNode;
            // See the _for_num/nbofextern/extvariablestore comment near
            // this file's top -- ported from v1's identical tracking.
            // only inside a for-loop: a store anywhere else used to be
            // counted too and never reset, so the next for-loop -- even
            // in the next script compiled -- hoisted a stale (freed) name
            if (_for_num > 0)
            {
                if (extvariablestore != NULL)
                {
                    if (strcmp(extvariablestore, v.getText()) != 0)
                        nbofextern++;
                }
                else
                {
                    extvariablestore = v.getText();
                    nbofextern++;
                }
            }
            // current_node->asPointer=asPointer;
            //  return;
        }
        else
        {
            // NodeExtGlobalVariable v = NodeExtGlobalVariable(_var);
            v._nodetype = (int)extGlobalVariableNode;

            // current_node->asPointer=asPointer;
            // return;
        }
    }
    break;
    case defExtGlobalVariableNode:
    {
        if (isStore)
        {
            // NodeStoreExtGlobalVariable v = NodeStoreExtGlobalVariable(_var);
            v._nodetype = (int)storeExtGlocalVariableNode;
            // only inside a for-loop: a store anywhere else used to be
            // counted too and never reset, so the next for-loop -- even
            // in the next script compiled -- hoisted a stale (freed) name
            if (_for_num > 0)
            {
                if (extvariablestore != NULL)
                {
                    if (strcmp(extvariablestore, v.getText()) != 0)
                        nbofextern++;
                }
                else
                {
                    extvariablestore = v.getText();
                    nbofextern++;
                }
            }
            // current_node->asPointer=asPointer;
            // return;
        }
        else
        {
            // NodeExtGlobalVariable v = NodeExtGlobalVariable(_var);
            v._nodetype = (int)extGlobalVariableNode;
            // current_node->asPointer=asPointer;
            // return;
        }
    }
    break;
    case defLocalVariableNodeAsRegister:
    {
        if (isStore == true)
        {
            // NodeStoreLocalVariable v = NodeStoreLocalVariable(_var);
            v._nodetype = storeLocalVariableNodeAsRegister;
            v.target = search_result->target;
            //  asPointer=false;
            //  return;
        }
        else
        {
            // NodeLocalVariable v = NodeLocalVariable(_var);
            v._nodetype = (int)localVariableNodeAsRegister;
            v.target = search_result->target;
            // current_node->asPointer=asPointer;
            //  return;
        }
    }
    break;
    case localVariableNodeAsRegister:
    {
        if (isStore == true)
        {
            // NodeStoreLocalVariable v = NodeStoreLocalVariable(_var);
            v._nodetype = storeLocalVariableNodeAsRegister;
            v.target = search_result->target;
            // current_node->asPointer=asPointer;
            //  asPointer=false;
            //  return;
        }
        else
        {
            // NodeLocalVariable v = NodeLocalVariable(_var);
            v._nodetype = (int)localVariableNodeAsRegister;
            v.target = search_result->target;
            // current_node->asPointer=asPointer;
            //  return;
        }
    }
    break;
    case defLocalVariableNode:
    {
        if (isStore == true)
        {
            // NodeStoreLocalVariable v = NodeStoreLocalVariable(_var);
            v._nodetype = (int)storeLocalVariableNode;
            // current_node->asPointer=asPointer;
            //  asPointer=false;
            //  return;
        }
        else
        {
            // NodeLocalVariable v = NodeLocalVariable(_var);
            v._nodetype = localVariableNode;
            // current_node->asPointer=asPointer;
            //  return;
        }
    }
    break;
    case localVariableNode:
    {
        if (isStore == true)
        {
            //  NodeStoreLocalVariable v = NodeStoreLocalVariable(_var);

            v._nodetype = storeLocalVariableNode;
            // current_node->asPointer=asPointer;
            //            return;
        }
        else
        {
            // NodeLocalVariable v = NodeLocalVariable(_var);
            v._nodetype = (int)localVariableNode;
            // current_node->asPointer=asPointer;
            // §            return;
        }
    }
    break;
    case defGlobalVariableNode:
    {

        if (isStore)
        {
            // NodeStoreGlobalVariable v = NodeStoreGlobalVariable(_var);
            v._nodetype = (int)storeGlobalVariableNode;
            // v.addTargetText(search_result->getTargetText());
            // current_node->asPointer=asPointer;
            //  return;
        }
        else
        {
            // NodeGlobalVariable v = NodeGlobalVariable(_var);
            v._nodetype = (int)globalVariableNode;
            // current_node->asPointer=asPointer;
            //            return;
        }
    }
    break;
    case globalVariableNode:
    {
        if (isStore)
        {
            // NodeStoreGlobalVariable v = NodeStoreGlobalVariable(_var);
            v._nodetype = (int)storeGlobalVariableNode;
            // v.addTargetText(search_result->getTargetText());
            //  current_node->asPointer=asPointer;
            //   return;
        }
        else
        {
            // NodeGlobalVariable v = NodeGlobalVariable(_var);
            v._nodetype = (int)globalVariableNode;
            // current_node->asPointer=asPointer;
            //            return;
        }
    }
    break;
    default:
    {
        if (isStore == true)
        {
            //  NodeStoreLocalVariable v = NodeStoreLocalVariable(_var);
            v._nodetype = storeLocalVariableNode;
            // current_node->asPointer=asPointer;
            //            return;
        }
        else
        {
            // NodeLocalVariable v = NodeLocalVariable(_var);
            v._nodetype = localVariableNode;
            // current_node->asPointer=asPointer;
            // §            return;
        }
    }
    break;
    }
    if (search_result->getTargetText()[0] == '@')
    {

        v.target = search_result->target;
    }
    copyPrty(search_result, &v);
    v.asPointer = _asPointer;
    if (search_result->asPointer)
    {
        v.asPointer = true;
    }
    if (isPointer)
        v.isPointer = isPointer;
    current_node = current_node->addChild(v);
}

varTypeEnum findfloat(NodeToken *nd)
{
    if (nd->_vartype == __float__)
    {
        return __float__;
    }
    else if (nd->_nodetype == globalVariableNode)
    {
        return __none__;
    }
    else
    {
        if (nd->children_size() > 0)
        {
            for (int i = 0; i < nd->children_size(); i++)
            {
                NodeToken *child = nd->getChildPtr(i);
                if (findfloat(child) == __float__)
                {
                    return __float__;
                }
            }
            return __none__;
        }
        else
        {
            return __none__;
        }
    }
}
varTypeEnum finduint32_t(NodeToken *nd)
{
    if (nd->_vartype == __uint32_t__)
    {
        return __uint32_t__;
    }
    else
    {
        if (nd->children_size() > 0)
        {
            for (int i = 0; i < nd->children_size(); i++)
            {
                NodeToken *child = nd->getChildPtr(i);
                if (findfloat(child) == __uint32_t__)
                {
                    return __uint32_t__;
                }
            }
            return __none__;
        }
        else
        {
            return __none__;
        }
    }
}

// The type an argument adds to the call's signature. A struct variable
// (`g`, `arr[i]`, `&g`, an array or pointer `arr`/`p`) gives the struct's
// name, as its declaration does, where it used to give "void". Passed by
// value, it goes as its address: the function copies it (see
// _visitdefInputArgumentsNode()).
char *Parser::argumentTypeName(NodeToken *arg)
{
    NodeToken *e = arg->children_size() == 1 ? arg->getChildPtr(0) : NULL;
    if (e == NULL || e->type != TokenUserDefinedVariable || e->_vartype == EOF_VARTYPE ||
        !(e->_nodetype == globalVariableNode || e->_nodetype == localVariableNode ||
          e->_nodetype == extGlobalVariableNode))
        return arg->getVarTypeObj()->varName;
    bool pointer = e->asPointer || (e->isPointer && e->children_size() == 0);
    arg->isPointer = pointer;
    // by value: a struct variable, or an element of an array or pointer
    if (!pointer)
        e->asPointer = true;
    return _userDefinedTypes[e->_vartype].varName;
}

void Parser::parseArguments()
{
#ifdef PARSER_DEBUG
    updateMem();
#endif
    // resParse result;
    // signature="(";
    sigs.push_back(all_text.addText(_openparenthesis_));
    byteSigs.push_back(all_text.addText(_openparenthesis_));
    nb_argument = 0;
    nb_args.push_back(0);
    // NodeInputArguments arg;
    current_node = current_node->addChild(NodeToken(inputArgumentsNode));
    if (isStructFunction)
    {

        if (struct_name == NULL)
        {
            current_node->addChildClear(nodeTokenList.pop_back());
            nb_args.pop_back();
            nb_args.push_back(1);
        }
        else
        {
            NodeToken nd = NodeToken();
            nd.addTargetText(_pointer_);
            nd.isPointer = true;
            nd.type = TokenUserDefinedVariable;
            nd._nodetype = localVariableNode;
            nd.stack_pos = _STACK_SIZE;
            current_node->addChild(nd);
            nb_args.pop_back();
            nb_args.push_back(1);
        }
    }
    if (Match(TokenCloseParenthesis))
    {
        // resParse result;
        Error.error = 0;
        // result._nd = arg;
        // printf("on retourne with argh ide\n");
        current_node = current_node->parent;
        appendSignature(_closeparenthesis_, _closeparenthesis_);
        next();
        return;
    }
    nb_args.pop_back();
    if (isStructFunction)
    {
        nb_args.push_back(2);
    }
    else
    {
        nb_args.push_back(1);
    }
    // nb_argument = 1;
    // Serial.printf("lkklqdqsdksmdkqsd\r\n");
    // NodeToken nd;
    NodeToken nd = NodeToken(changeTypeNode);
    nd._nodetype = changeTypeNode;
    nd.type = TokenKeywordVarType;
    nd._vartype = __none__;
    current_node = current_node->addChild(nd);
    change_type.push_back(current_node);
    // printf("lkklqdqsdksm excut dkqsd\r\n");
    parseExprAndOr(); // a full expression: comparisons, && ||, ?:
    // printf("lkklqdqsdksm excut dkqsd\r\n");
    if (Error.error)
    {
        return;
    }
    {
        const char *typeName = argumentTypeName(current_node);
        RETURN_IF_ERROR
        int pointee = pointerArrayElement(current_node);
        if (pointee >= 0)
            typeName = _varTypes[pointee].varName;
        bool difference = isPointerDifference(current_node);
        if (difference)
            typeName = _varTypes[__int__].varName;
        bool asPointerArg = (current_node->isPointer || pointee >= 0) && !difference;
        bool bytes = asPointerArg && (pointee >= 0 ? pointee : current_node->_vartype) == __uint8_t__;
        appendSignature(typeName, bytes ? "char" : typeName);
        if (asPointerArg)
            appendSignature(_star_, _star_);
    }
    current_node = current_node->parent;
    change_type.pop_back();
    // arg.addChild(res._nd);
    while (Match(TokenComma))
    {
        next();
        __sav_arg = nb_args.back();
        nb_args.pop_back();
        nb_args.push_back(__sav_arg + 1);
        // nb_argument++;
        // NodeToken nd;
        NodeToken nd = NodeToken(changeTypeNode);
        nd._nodetype = changeTypeNode;
        nd.type = TokenKeywordVarType;
        nd._vartype = __none__;
        current_node = current_node->addChild(nd);
        change_type.push_back(current_node);
        parseExprAndOr(); // a full expression: comparisons, && ||, ?:
        if (Error.error)
        {
            return;
        }

        // string _signature = sigs.back() + "|" + current_node->getVarType()->varName;
        {
            const char *typeName = argumentTypeName(current_node);
            RETURN_IF_ERROR
            int pointee = pointerArrayElement(current_node);
            if (pointee >= 0)
                typeName = _varTypes[pointee].varName;
            bool difference = isPointerDifference(current_node);
            if (difference)
                typeName = _varTypes[__int__].varName;
            bool asPointerArg = (current_node->isPointer || pointee >= 0) && !difference;
            bool bytes = asPointerArg && (pointee >= 0 ? pointee : current_node->_vartype) == __uint8_t__;
            appendSignature(_separ_, _separ_);
            appendSignature(typeName, bytes ? "char" : typeName);
            if (asPointerArg)
                appendSignature(_star_, _star_);
        }
        current_node = current_node->parent;
        change_type.pop_back();
        // arg.addChild(res._nd);
    }
    if (!Match(TokenCloseParenthesis))
        RETURN_ERROR(expectingClosingparenthesis)

    next();
    Error.error = 0;
    // result._nd = arg;
    appendSignature(_closeparenthesis_, _closeparenthesis_);
    current_node = current_node->parent;
    return;
}

void Parser::clean()
{
    asmFunctions.clear(); // a failed compile's __ASM__ bodies
    resetLoopVectorize();
    shaderReset();
    clearNamedConstants();
    for (int i = 0; i < forInPending.size(); i++)
        delete forInPending[i];
    forInPending.clear();
    // after a failed parse the working stack shares nodes with the tree:
    // free each subtree once (see nodeClearGuardBegin())
    nodeClearGuardBegin();
   // printf("1\n");
    //all_text.clear();
   // printf("2\n");
    program.clear();
   // printf("3\n");
    main_context.clear();

    function_cntx.clear();
   // printf("4\n");
    functions.clear();
   // printf("5\n");
    targetList.clear();
  // printf("6\n");
    sigs.clear();
    byteSigs.clear();
   // printf("7\n");
    nb_sav_args.clear();
   // printf("8\n");
    nb_args.clear();
   // printf("9\n");
    sav_t.clear();
   // printf("10\n");
   for(int i=0;i<nodeTokenList.size();i++)
   {
    nodeTokenList[i].clear();
   }
    nodeTokenList.clear();
    nodeClearGuardEnd();
    ext_function_cntx.clear();
    function_cntx.clear();
   // printf("11\n");
    sav_token.clear();
   //printf("12\n");
    change_type.clear();
   //printf("13\n");
    __allTokens.clear();
   // printf("14\n");
    userDefinedVarTypeNames.clear();
   // printf("15\n");
    _userDefinedTypes.clear();
   // printf("16\n");
   define_list.clear();
   definesCleared();
   preprocessorNewScript();
    //printf("13\n");
    _for_depth_reg.clear();
   // printf("17\n");
 _is_variable_as_register.clear();
 //printf("18\n");
 for(int i=0;i<_node_token_stack.size();i++)
 {
    _node_token_stack[i].clear();
 }
 _node_token_stack.clear();
 //printf("19\n");
 all_text.clear();
  //printf("20\n");
    // a failed parse's orphan nodes: the pool goes back to the heap
    nodePoolReset();
}