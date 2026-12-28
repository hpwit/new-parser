#include <string.h>
#include "tokenize.h"
#include "shader.h"
#include "vect.h"
#include "parser_define.h"
#define EOF_TEXT 0
#define EOF_TEXTARRAY 9999
#define EOF_VARTYPE 14
#define __DEPTH 5

bool isStructFunction;
tokenType __keywordTypes[] = {
    TokenKeywordVarType,
    TokenKeywordVarType,
    TokenKeywordVarType,
    TokenKeywordVarType,
    TokenKeywordVarType,
    TokenKeywordVarType,
    TokenKeywordVarType,
    TokenKeywordVarType,
    TokenKeywordVarType,
    TokenKeywordVarType,
    TokenKeywordVarType,
    TokenKeywordVarType,
    TokenKeywordVarType,
    TokenKeywordExternalVar,
    TokenKeywordFor,
    TokenKeywordIf,
    TokenKeywordThen,
    TokenKeywordElse,
    TokenKeywordWhile,
    TokenKeywordReturn,
    TokenKeywordImport,
    TokenKeywordFrom,
    TokenKeywordASM,
    TokenKeywordDefine,
    TokenKeywordSafeMode,
    TokenKeywordHeader,
    TokenKeywordContent,
    TokenKeywordAnd,
    TokenKeywordOr,
    TokenKeywordContinue,
    TokenKeywordBreak,
    TokenKeywordFabs,
    TokenKeywordAbs,
    TokenKeywordSaveReg,
    TokenKeywordSaveRegAbs,
    TokenKeywordStruct,
    TokenOverride,
    TokenKeywordJson,
    TokenKeywordAs,
    TokenKeywordSwitch,
    TokenKeywordCase,
    TokenKeywordDefault,
    TokenKeywordDo,
    TokenKeywordConst,
    TokenKeywordEnum,
    TokenKeywordVarType, // int8_t: as ffloat
    TokenKeywordVarType // ffloat: a type, but after the others (see __ffloat__)

};
const char* keywordTypeNames[] = {
#ifdef __TEST_DEBUG
    "KeywordVarType",
    "KeywordVarType",
    "KeywordVarType",
    "KeywordVarType",
    "KeywordVarType",
    "KeywordVarType",
    "KeywordVarType",
    "KeywordVarType",
    "KeywordVarType",
    "KeywordVarType",
    "KeywordVarType",
    "KeywordVarType",
    "KeywordExternalVar",
    "KeywordFor",
    "KeywordIf",
    "KeywordThen",
    "KeywordElse",
    "KeywordWhile",
    "KeywordReturn",
    "KeywordImport",
    "KeywordFrom",
    "KeywordASM",
    "KeywordDefine",
    "KeywordSafeMode",
    "KeywordHeader",
    "KeywordContent",
#endif
};

const char * tokenNames[] = {
#ifdef __TEST_DEBUG
    "TokenNumber",
    "TokenAddition",
    "TokenStar",
    "TokenSubstraction",
    "TokenOpenParenthesis",
    "TokenCloseParenthesis",
    "TokenOpenBracket",
    "TokenCloseBracket",
    "TokenOpenCurlyBracket",
    "TokenCloseCurlyBracket",
    "TokenEqual",
    "TokenDoubleEqual",
    "TokenIdentifier",
    "TokenSemicolon",
    "TokenUnknown",
    "TokenSpace",
    "TokenNewline",
    "TokenEndOfFile",
    "TokenSlash",
    "TokenKeyword",
    "TokenString",
    "TokenExternal",
    "TokenComma",
    "TokenLessThan",
    "TokenPlusPlus",
    "TokenMinusMinus",
    "TokenModulo",
    "TokenLessOrEqualThan",
    "TokenMoreThan",
    "TokenMoreOrEqualThan",
    "TokenNotEqual",
    "TokenNot",
    "TokenFunction",
    "TokenUppersand",
    "TokenDiese",
    "TokenLineComment",
    "TokenStartBlockComment",
    "TokenEndBlockComment",
    "TokenNegation",
    "TokenShiftLeft",
    "TokenShiftRight",
    "TokenKeywordVarType",
    "TokenKeywordExternalVar",
    "TokenKeywordFor",
    "TokenKeywordIf",
    "TokenKeywordThen",
    "TokenKeywordElse",
    "TokenKeywordWhile",
    "TokenKeywordReturn",
    "TokenKeywordImport",
    "TokenKeywordFrom",
    "TokenKeywordASM",
    "TokenKeywordDefine",
    "TokenKeywordSafeMode",
    "TokenKeywordHeader",
    "TokenKeywordContent",
    "TokenKeywordAnd",
    "TokenKeywordOr",
    "TokenPower",
    "TokenKeywordContinue",
    "TokenKeywordBreak",
    "TokenKeywordFabs",
    "TokenKeywordAbs",
    "TokenKeywordSaveReg",
    "TokenKeywordSaveRegAbs",
    "TokenKeywordStruct",
    "TokenUserDefinedName",
    "TokenUserDefinedVariable",
    "TokenMember",
    "TokenUserDefinedVariableMember",
    "TokenUserDefinedVariableMemberFunction",
    "TokenDoubleUppersand",
    "TokenDoubleOr",
    "TokenQuestionMark",
    "TokenColon",
    "TokenPlusEqual",
    "TokenMinusEqual",
    "TokenStarEqual",
    "TokenSlashEqual",
    "TokenOverride",
    "TokenKeywordJson",
    "TokenKeywordAs",
    "TokenKeywordSwitch",
    "TokenKeywordCase",
    "TokenKeywordDefault",
    "TokenKeywordDo",
    "TokenKeywordConst",
    "TokenKeywordEnum",
    "TokenTilde",
    "TokenShaderError"

#endif
};
const char * varTypeEnumNames[] = {
#ifdef __TEST_DEBUG
    "__none__",
    "__unit8_t__",
    "__unit16_t__",
    "__unit32_t__",
    "__int__",
    "__s_int__",
    "__float__",
    "__void__",
    "__CRGB__",
    "__CRGBW__",
    "__char__",
    "__Args__",
    "__bool__",
    "__userDefined__",
    "__unknown__",
    "__ffloat__",
    "__int8_t__"
#endif

};

const char * keyword_array[] =
    {"none", "uint8_t", "uint16_t", "uint32_t", "int", "s_int", "float", "void", "CRGB",
     "CRGBW", "char", "Args", "bool", "external", "for", "if", "then", "else", "while", "return",
     "import", "from", "__ASM__",
     "define", "safe_mode", "_header_", "_content_", "and", "or", "continue",
     "break", "fabs", "abs", "save_reg",
     "save_reg_abs", "struct","override","json","as","switch","case","default","do","const","enum","int8_t","ffloat"};

bool _for_display = false;

int _token_line;
// What _token_line resets to at the start of a top-level tokenize()
// pass (see tokenizer()'s `if (update)` block below). Defaults to 1 --
// the normal case, matching every caller that hands Parser::parse() a
// script buffer with nothing prepended to it. A caller that needs to
// prepend boilerplate text before the user's own script (script_
// executable.cpp's parseScript(), for its kPrelude) can set this to
// 1 minus the prepended text's own line count instead, so _token_line
// only reaches 1 once tokenizing crosses into the user's actual script
// text -- keeping reported error line numbers relative to what the
// user actually wrote, not an internal implementation detail like how
// much boilerplate happens to precede it.
int _tokenizer_start_line = 1;
int _sav_token_line = 0;
int pos_in_line = 0;
char *line_ref = NULL;
bool insecond = false;
vect<uint16_t> userDefinedVarTypeNames;
vect<varType> _userDefinedTypes;
Tokens __allTokens = Tokens();
Tokens _extra_tks = Tokens();
Text all_text;
//Tokens *_tks;
vect<_define> define_list;

// The built-in types. The table is constant (in flash on a board) and copied
// at the start into _varTypes, which starts zeroed: a board may then keep it
// in its external RAM (zeroed data can go there, initialized data cannot).
static const varType varTypesInit[] = {
    {._varType = __none__,
     .varName = (char *)"void",
     ._varSize = 0,
     .load = {},
     .store = {},
     .membersNames = {},
     .starts = {},
     .memberSize = {},
     .types = {},
     .sizes = {},
     .size = 0,
     .total_size = 0},

    {._varType = __uint8_t__,
     .varName = (char *)"num",
     ._varSize = 1,
     .load = {l8ui},
     .store = {s8i},
     .membersNames = {},
     .starts = {},
     .memberSize = {},
     .types = {},
     .sizes = {1},
     .size = 1,
     .total_size = 1},
    {
        ._varType = __uint16_t__,
        .varName = (char *)"num",
        ._varSize = 2,
        .load = {l16ui},
        .store = {s16i},
        .membersNames = {},
        .starts = {},
        .memberSize = {},
        .types = {},
        .sizes = {2},
        .size = 1,
        .total_size = 2,
    },
    {
        ._varType = __uint32_t__,
        .varName = (char *)"num",
        ._varSize = 4,
        .load = {l32i},
        .store = {s32i},
        .membersNames = {},
        .starts = {},
        .memberSize = {},
        .types = {},
        .sizes = {4},
        .size = 1,
        .total_size = 4,
    },
    {
        ._varType = __int__,
        .varName = (char *)"num",
        ._varSize = 4,
        .load = {l32i},
        .store = {s32i},
        .membersNames = {},
        .starts = {},
        .memberSize = {},
        .types = {},
        .sizes = {4},
        .size = 1,
        .total_size = 4,
    },
    {
        ._varType = __s_int__,
        .varName = (char *)"num",
        ._varSize = 2,
        .load = {l16si},
        .store = {s16i},
        .membersNames = {},
        .starts = {},
        .memberSize = {},
        .types = {},
        .sizes = {2},
        .size = 1,
        .total_size = 2,
    },
    {
        ._varType = __float__,
        .varName = (char *)"num",
        ._varSize = 4,
        .load = {lsi},
        .store = {ssi},
        .membersNames = {},
        .starts = {},
        .memberSize = {},
        .types = {},
        .sizes = {4},
        .size = 1,
        .total_size = 4,
    },
    {
        ._varType = __void__,
        .varName = (char *)"void",
        ._varSize = 0,
        .load = {},
        .store = {},
        .membersNames = {},
        .starts = {},
        .memberSize = {},
        .types = {},
        .sizes = {0},
        .size = 0,
        .total_size = 0,
    },
    {
        ._varType = __CRGB__,
        .varName = (char *)"CRGB",
        ._varSize = 3,
        .load = {l8ui, l8ui, l8ui},
        .store = {s8i, s8i, s8i},
        .membersNames = {(char *)"red", (char *)"green", (char *)"blue"},
        .starts = {0, 1, 2},
        .memberSize = {1, 1, 1},
        .types = {__uint8_t__, __uint8_t__, __uint8_t__},
        .sizes = {1, 1, 1},
        .size = 3,
        .total_size = 3,
    },
    {
        ._varType = __CRGBW__,
        .varName = (char *)"CRGBW",
        ._varSize = 4,
        .load = {l8ui, l8ui, l8ui, l8ui},
        .store = {s8i, s8i, s8i, s8i},
        .membersNames = {(char *)"red", (char *)"green", (char *)"blue",(char *) "white"},
        .starts = {0, 1, 2, 3},
        .memberSize = {1, 1, 1, 1},
        .types = {__uint8_t__, __uint8_t__, __uint8_t__, __uint8_t__},
        .sizes = {1, 1, 1, 1},
        .size = 4,
        .total_size = 4,
    },
    {
        ._varType = __char__,
        .varName = (char *)"char",
        ._varSize = 1,
        .load = {l8ui},
        .store = {s8i},
        .membersNames = {},
        .starts = {},
        .memberSize = {},
        .types = {},
        .sizes = {1},
        .size = 1,
        .total_size = 1,
    },
    {
        ._varType = __Args__,
        .varName = (char *)"Args",
        ._varSize = 1,
        .load = {},
        .store = {},
        .membersNames = {},
        .starts = {},
        .memberSize = {},
        .types = {},
        .sizes = {1},
        .size = 1,
        .total_size = 1,

    },
    {._varType = __bool__,
     .varName = (char *)"num",
     ._varSize = 1,
     .load = {l8ui},
     .store = {s8i},
     .membersNames = {},
     .starts = {},
     .memberSize = {},
     .types = {},
     .sizes = {1},
     .size = 1,
     .total_size = 1},
    // __userDefined__ and __unknown__ have no entry of their own (user
    // types live in _userDefinedTypes); these two only keep the table
    // indexed by varTypeEnum up to __ffloat__.
    {._varType = __none__, .varName = (char *)"void", ._varSize = 0, .load = {}, .store = {}, .membersNames = {},
     .starts = {}, .memberSize = {}, .types = {}, .sizes = {}, .size = 0, .total_size = 0},
    {._varType = __none__, .varName = (char *)"void", ._varSize = 0, .load = {}, .store = {}, .membersNames = {},
     .starts = {}, .memberSize = {}, .types = {}, .sizes = {}, .size = 0, .total_size = 0},
    // Held like an int: same loads, stores and registers; only the
    // arithmetic and the conversions differ (visitnode.cpp).
    {._varType = __ffloat__,
     .varName = (char *)"num",
     ._varSize = 4,
     .load = {l32i},
     .store = {s32i},
     .membersNames = {},
     .starts = {},
     .memberSize = {},
     .types = {},
     .sizes = {4},
     .size = 1,
     .total_size = 4},
    {._varType = __int8_t__,
     .varName = (char *)"num",
     ._varSize = 1,
     .load = {l8si},
     .store = {s8i},
     .membersNames = {},
     .starts = {},
     .memberSize = {},
     .types = {},
     .sizes = {1},
     .size = 1,
     .total_size = 1},
};
varType _varTypes[sizeof(varTypesInit) / sizeof(varTypesInit[0])];
namespace
{
struct VarTypesCopy
{
    VarTypesCopy() { memcpy(_varTypes, varTypesInit, sizeof(varTypesInit)); }
} varTypesCopy;
} // namespace

 Script::Script()
    {

        position = -1;
    }
    void  Script::init()
    {
        it = script.begin();
        position = -1;
        mainText = script.size() > 0 ? *(script.end() - 1) : NULL;
        mainLength = mainText != NULL ? strlen(mainText) : 0;
        mainRead = 0;
    }
    void Script::progress(uint32_t *done, uint32_t *total)
    {
        *total = mainLength;
        if (mainText != NULL && it != NULL && position >= 0)
        {
            char *at = &((*it)[position]);
            if (at >= mainText && at < mainText + mainLength && (uint32_t)(at - mainText) > mainRead)
                mainRead = (uint32_t)(at - mainText);
        }
        *done = mainRead;
    }
    void Script::addContent(char *str)
    {
        script.push_back(str);
    }
    void Script::addContentFront(char *str)
    {
        script.push_front(str);
    }
    bool Script::startsWith(const char *str)
    {
        return script.size() > 0 && *script.begin() == str;
    }
    void Script::clear()
    {
        script.clear();
        script.shrink_to_fit();
        position = -1;
    }
    char *Script::currentCharPtr()
    {
        return &((*it)[position]);
    }
    char *Script::firstCharPtr()
    {
        return &(*it)[0];
    }
    char Script::nextChar()
    {

        if ((*it)[position + 1] != 0)
        {
            position++;
            return (*it)[position];
        }
        else
        {
            char **d = it;
            d++;
            if (d == script.end())
            {

                position++;
                return EOF_TEXT;
            }
            else
            {

                // it = next(it);
                it++;
                position = 0;
                return (*it)[position];
            }
        }
    }

    char Script::currentChar()
    {

        if ((*it)[position] != 0)
        {

            return (*it)[position];
        }
        else
        {

            return EOF_TEXT;
        }
    }

    char Script::previousChar()
    {

        if ((position - 1) >= 0)
        {
            position--;
            return (*it)[position];
        }
        else
        {
            if (it != script.begin())
            {

                it--;
                position = 0;
                while ((*it)[position] != 0)
                {
                    position++;
                }
                position--;
                return (*it)[position];
            }
            else
            {
                
                position = -1;

                return 0; // (*it)[0];
            }
        }
    }

    void Script::insert(char *toInsert)
    {

        char *_cur = &(*it)[position];
        char *_next = &(*it)[position + 1];
        it++;
        if (*_next != 0 and *_cur != 0)
            it = script.insertBefore(it, _next);
        it = script.insertBefore(it, toInsert);
        position = -1;
    }
    void Script::insertAtEnd(char *toInsert)
    {
        int i = 0;
        int res = -1;
        for (char **_it = script.begin(); _it != script.end(); _it++)
        {
            if (it == _it)
            {
                res = i;
            }
            else
            {
                i++;
            }
        }
        script.insertBefore(script.end(), toInsert);
        it = script.begin();
        while (res > 0)
        {
            it++;
            res--;
        }
    }

    Token::Token()
    {
        type = (int)TokenUnknown;
        _vartype = EOF_VARTYPE;
        textref = EOF_TEXTARRAY;
        pos = 0;
        line = 0;
        lineref = NULL;
    }

    Token::Token(tokenType h)
    {
        type = (int)h;
        _vartype = EOF_VARTYPE;
        textref = EOF_TEXTARRAY;
        pos = 0;
        line = 0;
        lineref = NULL;
    }
    Token::Token(tokenType _type, int __vartype, int _line)
    {
        type = (int)_type;
        _vartype = __vartype;
        line = _line;
        textref = EOF_TEXTARRAY;
        pos = 0;
        lineref = NULL;
    }
    Token::Token(tokenType _type, int __vartype)
    {
        type = (int)_type;
        _vartype = __vartype;

        textref = EOF_TEXTARRAY;
        pos = 0;
        line = 0;
        lineref = NULL;
    }
    tokenType Token::getType()
    {
        return (tokenType)type;
    }
    void Token::setType(tokenType _type)
    {
        type = (int)_type;
    }
    void Token::clean()
    {
        line = 0;
        type = 0;
        pos = 0;
        _vartype = EOF_VARTYPE;

        textref = EOF_TEXTARRAY;
        lineref = NULL;
    }
    void Token::addText(const char *t)
    {
        textref = all_text.addText(t);
    }
    void Token::addText(char *t)
    {
        textref = all_text.addText(t);
    }
    void Token::addText(char *t, char *e)
    {
        textref = all_text.addText(t, e);
    }
    char *Token::getText()
    {
        return all_text.getText(textref);
    }

    varTypeEnum Token::getVarType()
    {
        return (varTypeEnum)_vartype;
    }
    varType *Token::getVarTypeObj()
    {
        if (_vartype == EOF_VARTYPE)

            return NULL;

        return &_varTypes[_vartype];
    }


    void Tokens::init()
    {
#ifdef __FULL_TOKEN

        position = 0;
#endif
    }
    Tokens::Tokens()
    {
        // _tokens = &_list_of_tokens;
        clear();
        init();
    }

    void Tokens::clear()
    {
        _tokens.clear();
        _head = 0;

        _tokens.shrink_to_fit();

#ifdef __FULL_TOKEN
        position = 0;
#endif
    }
    int Tokens::size()
    {
        return _tokens.size() - _head;
    }
    void Tokens::tokenizelow(Script *script, bool update, bool increae_line, int nbToken)
    {
        _script = script;
        clear();
        tokenizer(script, true, increae_line, nbToken,this);
        // list_of_token.push_back(token());
        // Serial.printf("token read %d\n", tokenizer(script, true, increae_line, nbToken));
    }
    void Tokens::tokenize(Script *script, bool update, bool increae_line, int nbToken)
    {
        _script = script;
        clear();

        tokenizer(script, update, increae_line, nbToken,this);
        // list_of_token.push_back(token());
        // Serial.printf("token read %d\n", tokenizer(script, true, increae_line, nbToken));
    }
    void Tokens::push(Token t)
    {
        _tokens.push_back(t);
    }
    void Tokens::pop_back()
    {
        if (size() > 0)
        {
            //	Token t = _tokens.back ();

            _tokens.pop_back();

            //	return t;
        }
        //	else
        //	  return end_token;
    }
    Token *Tokens::getTokenAtPos(int pos)
    {
        if (pos >= 0 and pos < size())
        {
            // printf("%s at %d %d\n",_tokens[pos].line,_tokens[pos].pos);
            return _tokens.getptr(_head + pos);
        }
        else
            return &end_token;
    }
    Token *Tokens::current()
    {
#ifdef __FULL_TOKEN
        return getTokenAtPos(position);
#else
        return getTokenAtPos(__DEPTH);
#endif
    }
    Token *Tokens::next()
    {
#ifdef __FULL_TOKEN

        // position++;
        tokenizer(_script, false, true, 1);
        position++;

        return getTokenAtPos(position);
#else

        // The tokens read stay in place, behind _head: erasing the first
        // moved all the others, and the list grows through a script (each
        // operator read is not counted as one, so a read often adds two),
        // to ~6000 tokens by the end of a 2700-line one: 1.25 GB of memmove,
        // a minute in PSRAM. They go in one move once they are at least
        // as many as the tokens still ahead.
        _head++;
        if (_head >= 8 && _head * 2 >= _tokens.size())
        {
            _tokens.eraseFront(_head);
            _tokens.shrink_to_fit();
            _head = 0;
        }

        tokenizer(_script, false, true, 1,this);
        return getTokenAtPos(__DEPTH);
#endif
    }
    Token *Tokens::prev()
    {
#ifdef __FULL_TOKEN
        position--;
        return getTokenAtPos(position);
#else
        _tokens.insertAfter(_tokens.getptr(_head), Token());
        return getTokenAtPos(__DEPTH);
#endif
    }
    Token *Tokens::peek(int index)
    {

#ifdef __FULL_TOKEN
        if (index + position < _tokens.size() && index + position >= 0)
        {
            return getTokenAtPos(index + position);
        }
        else
        {
            tokenizer(_script, false, true,
                      -_tokens.size() + index + position + 1);

            return getTokenAtPos(index + position);
        }
#else
        if (index + __DEPTH < size() && index + __DEPTH >= 0)
        {
            return getTokenAtPos(index + __DEPTH);
        }
        else
        {
            tokenizer(_script, false, true,
                      -size() + index + __DEPTH + 1,this);

            return getTokenAtPos(index + __DEPTH);
        }
#endif
    }
    void Tokens::insert(int index, Token t)
    {
        peek(index);
#ifdef __FULL_TOKEN
        int at = position + index;
#else
        int at = __DEPTH + index;
#endif
        if (at >= size())
            _tokens.push_back(t);
        else
            _tokens.insertBefore(_tokens.getptr(_head + at), t);
    }
    void Tokens::remove(int index)
    {
        peek(index);
#ifdef __FULL_TOKEN
        _tokens.erase(position + index);
#else
        _tokens.erase(_head + __DEPTH + index);
#endif
    }
    Token Tokens::back()
    {
        if (size() > 0)
            return _tokens.back();
        else
            return Token();
    }

    bool Tokens::Match(tokenType tt)
    {
        Token *g = current();
        if (g->getType() == tt)
        {
            return true;
        }
        else
        {
            return false;
        }
    }

    bool Tokens::Match(tokenType tt, int index)
    {
        Token *g = peek(index);
        if (g->getType() == tt)
        {
            return true;
        }
        else
        {
            return false;
        }
    }




bool isIna_zA_Z_(unsigned char c)
{
    if (c >= 97 && c <= 122)
    {
        return true;
    }
    if (c >= 65 && c <= 90)
    {
        return true;
    }
    if (c == '_')
    {
        return true;
    }
    return false;
}
int isKeyword(char *str, char *end)
{
    // (every word of a script comes here: a keyword that does not start
    // with the word's first character is not compared with it)
    const size_t length = (size_t)(end - str) + 1;
    const char first = str[0];
    for (int i = 0; i < nb_keywords; i++)
    {
        if (keyword_array[i][0] == first && strncmp(keyword_array[i], str, length) == 0 && keyword_array[i][length] == 0)
        {
            return i;
        }
    }

    return -1;
}
bool isIna_zA_Z_0_9(unsigned char c)
{
    if (c >= 97 && c <= 122)
    {
        return true;
    }
    if (c >= 65 && c <= 90)
    {
        return true;
    }
    if (c == '_')
    {
        return true;
    }
    if (c >= 48 && c <= 57)
    {
        return true;
    }
    return false;
}
bool isIn0_9(unsigned char c)
{
    if (c >= 48 && c <= 57)
    {
        return true;
    }
    return false;
}

bool isIn0_9_x_b(unsigned char c)
{
    if (c >= 48 && c <= 57)
    {
        return true;
    }
    if (c == 'b')
    {
        return true;
    }
    if (c >= 'A' && c <= 'F')
    {
        return true;
    }
    if (c >= 'a' && c <= 'f')
    {
        return true;
    }
    if (c == 'x')
    {
        return true;
    }
    if (c == '.')
    {
        return true;
    }
    return false;
}
void displaytoken(Token *t)
{
    printf("%30s\t%20s\ttype:%15d\tline:%3d\tpos:%4d\n", tokenNames[t->type], t->getText(), t->_vartype, t->line, t->pos);
}
// The first characters of the #defines' names: a word that starts with none
// of them is not one, and is not compared with each (every word of a script
// comes here).
static uint32_t defineFirstChars[8];

void definesCleared()
{
    memset(defineFirstChars, 0, sizeof(defineFirstChars));
}

static void defineAdded(const char *name)
{
    const unsigned char c = (unsigned char)name[0];
    defineFirstChars[c >> 5] |= 1u << (c & 31);
}

char *getDefine(char *deb, char *end)
{
    const unsigned char c = (unsigned char)deb[0];
    if ((defineFirstChars[c >> 5] & (1u << (c & 31))) == 0)
        return NULL;
    const size_t length = (size_t)(end - deb) + 1;
    for (_define *it = define_list.begin();
         it != define_list.end(); ++it)
    {
        // the same text, of the same length
        const char *name = all_text.getText((*it).name);
        if (name[0] == deb[0] && strncmp(name, deb, length) == 0 && name[length] == 0)
            return all_text.getText((*it).content);
    }
    return NULL;
}
Token transNumber(char *str, char *end,Tokens *_tks)
{
    // t;
    // t.float_value=0;
    // t.int_value=0;
    bool todelete = false;
    if (_tks->size() > 1)
    {
        if (_tks->back().type == TokenSubstraction)
        {
            tokenType subtype = (tokenType)_tks->getTokenAtPos(_tks->size() - 2)->type;
            if (subtype == TokenComma || subtype == TokenEqual || subtype == TokenDoubleEqual || subtype == TokenLessOrEqualThan || subtype == TokenDoubleEqual || subtype == TokenMoreThan || subtype == TokenMoreOrEqualThan || subtype == TokenNotEqual || subtype == TokenStarEqual || subtype == TokenPlusEqual || subtype == TokenOpenParenthesis)
            {
                // str=strdup(str);
                char *m = (char *)malloc(end - str + 3);
                memcpy(m + 1, str, end - str + 1);
                m[end - str + 2] = 0;
                m[0] = '-';
                str = m;
                todelete = true;
                end = str + strlen(m) - 1;
                _tks->pop_back();
            }
        }
    }
    // 0b101: kept as its decimal value (it used to read as 0)
    char *digits = *str == '-' ? str + 1 : str;
    if (end - digits >= 2 && digits[0] == '0' && (digits[1] == 'b' || digits[1] == 'B'))
    {
        uint32_t v = 0;
        bool binary = true;
        for (char *c = digits + 2; c <= end; c++)
        {
            binary = binary && (*c == '0' || *c == '1');
            v = v * 2 + (*c == '1');
        }
        if (binary)
        {
            Token b = Token(TokenNumber, (int)__int__);
            char *text = string_format("%d", digits == str ? (int)v : -(int)v);
            b.addText(text); // the pool keeps text
            if (todelete)
                free(str);
            return b;
        }
    }
    // a '.' among the number's own characters (before its last one).
    // strchr() looked for it from the number to the end of the whole
    // script and then compared the place found: each number of a script
    // without many '.' read the rest of the source (a seventh of a large
    // script's compile time on the ESP32, the text being in the PSRAM)
    char *p = end > str ? (char *)memchr(str, '.', (size_t)(end - str)) : NULL;
    Token t;
    if (p != NULL and p < end)
    {

        t = Token(TokenNumber, (int)__float__);
        // t.addText(str, end);
        // return t;
    }
    else
    {

        t = Token(TokenNumber, (int)__int__);
    }
    t.addText(str, end);
    if (todelete)
        free(str);
    return t;
}
int isUserDefined(char *s, char *end)
{
    for (int i = 0; i < userDefinedVarTypeNames.size(); i++)
    {
        if (strncmp(all_text.getText(userDefinedVarTypeNames[i]), s, end - s + 1) == 0 and strlen(all_text.getText(userDefinedVarTypeNames[i]))==end - s + 1)
        {
            return i;
        }
    }
    return -1;
}



int tokenizer(Script *script, bool update, bool increae_line,
              int nbMaxTokenToRead,Tokens *_tks)
{

    // list<token> list_of_token;
    // int line = 1;
    Token t;
    // int pos = 0;
    char c;
    char c2;
    _define newdef;
    // vchar.clear();
    char *vchar;
    char *endchar;

    if (update)
    {
        _tks->clear();
        for (int i = 0; i < __DEPTH; i++)
        {
            _tks->push(Token());
        }
        _token_line = _tokenizer_start_line;
        pos_in_line = 0;

        if (!insecond)
        {
            userDefinedVarTypeNames.clear();

            // all_text.clear();

            define_list.clear();
            definesCleared();
        }
        line_ref = script->firstCharPtr();
    }
    // _for_display= true;

    else
    {
        script->previousChar();
    }
    int nbReadToken = 0;
    while (script->nextChar() != EOF_TEXT and nbReadToken < nbMaxTokenToRead)
    {

        //  printf(" nb read :%c:\n",script->currentChar());
        t.clean();
        vchar = script->currentCharPtr();
        endchar = vchar;
        pos_in_line++;

        c = script->currentChar();
        // printf("line : %d pos:%d char:%c token size:%d %d\n",line,pos,c,list_of_token.size(),heap_caps_get_free_size(MALLOC_CAP_8BIT));
        if (c == '=')
        {
            c2 = script->nextChar();
            if (c2 == '=')
            {
                t = Token(TokenDoubleEqual, EOF_VARTYPE);
                // t._vartype = NULL;
                // t.type = TokenDoubleEqual;
                if (_for_display)
                    t.addText("==");
                t.line = _token_line;
                t.pos = pos_in_line;

                t.lineref = line_ref;
                pos_in_line++;
                _tks->push(t);
                // nbReadToken++;

                continue;
            }
            else
            {
                script->previousChar();
                // token t;
                //  t._vartype = NULL;
                //  t.type = TokenEqual;
                //  t.line = _token_line;
                t = Token(TokenEqual, EOF_VARTYPE, _token_line);
                t.pos = pos_in_line;
                t.lineref = line_ref;
                if (_for_display)
                    t.addText("=");
                _tks->push(t);
                // nbReadToken++;
                continue;
            }
        }
        if (c == '<')
        {
            c2 = script->nextChar();
            if (c2 == '=')
            {
                // token t;
                // t._vartype = NULL;
                // t.type = TokenLessOrEqualThan;

                t = Token(TokenLessOrEqualThan, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("<=");
                // t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                pos_in_line++;
                _tks->push(t);
                // nbReadToken++;
                continue;
            }
            else if (c2 == '<')
            {
                // token t;
                // t._vartype = NULL;
                //  t.type = TokenShiftLeft;
                t = Token(TokenShiftLeft, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("<<");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                pos_in_line++;
                //  _tks->push(t);
                _tks->push(t);
                nbReadToken++;
                continue;
            }
            else
            {
                script->previousChar();
                // token t;
                // t._vartype = NULL;
                // t.type = TokenLessThan;
                // t.line = _token_line;//
                // TokenLessThan
                t = Token(TokenLessThan, EOF_VARTYPE, _token_line);
                t.pos = pos_in_line;
                t.lineref = line_ref;
                if (_for_display)
                    t.addText("<");
                _tks->push(t);
                nbReadToken++;
                continue;
            }
        }
        if (c == '>')
        {
            c2 = script->nextChar();
            if (c2 == '=')
            {
                //  token t;
                //  t._vartype = NULL;
                // t.type = TokenMoreOrEqualThan;
                t = Token(TokenMoreOrEqualThan, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText(">=");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                pos_in_line++;
                //_tks->push(t);
                _tks->push(t);
                // nbReadToken++;
                continue;
            }
            else if (c2 == '>')
            {
                // token t;
                // t._vartype = NULL;
                // t.type = TokenShiftRight;
                t = Token(TokenShiftRight, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText(">>");
                // t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                // _tks->push(t);
                _tks->push(t);
                nbReadToken++;
                continue;
            }
            else
            {
                script->previousChar();
                // token t;
                // t._vartype = NULL;
                // t.type = TokenMoreThan;
                // t.line = _token_line;
                t = Token(TokenMoreThan, EOF_VARTYPE, _token_line);
                t.pos = pos_in_line;
                t.lineref = line_ref;
                if (_for_display)
                    t.addText(">");
                // _tks->push(t);
                _tks->push(t);
                // nbReadToken++;
                continue;
            }
        }
        if (c == '!')
        {
            c2 = script->nextChar();
            if (c2 == '=')
            {
                // token t;
                // t._vartype = NULL;
                // t.type = TokenNotEqual;
                t = Token(TokenNotEqual, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("!=");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                pos_in_line++;
                //_tks->push(t);
                _tks->push(t);
                /// nbReadToken++;
                continue;
            }
            else
            {
                script->previousChar();
                //  token t;
                //  t._vartype = NULL;
                // t.type = TokenNot;
                // t.line = _token_line;
                t = Token(TokenNot, EOF_VARTYPE, _token_line);
                t.pos = pos_in_line;
                t.lineref = line_ref;
                if (_for_display)
                    t.addText("!");
                // _tks->push(t);
                _tks->push(t);
                nbReadToken++;
                continue;
            }
        }
        if (c == '+')
        {
            c2 = script->nextChar();
            if (c2 == '+')
            {
                // token t;
                // t._vartype = NULL;
                // t.type = TokenPlusPlus;
                t = Token(TokenPlusPlus, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("++");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                pos_in_line++;
                // _tks->push(t);
                // nbReadToken++;
                _tks->push(t);
                continue;
            }
            else if (c2 == '=')
            {
                t = Token(TokenPlusEqual, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("+=");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                pos_in_line++;
                // _tks->push(t);
                // nbReadToken++;
                _tks->push(t);
                continue;
            }
            else
            {
                script->previousChar();
                // token t;
                //  t._vartype = NULL;
                // t.type = TokenAddition;
                t = Token(TokenAddition, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("+");
                // t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                // _tks->push(t);
                _tks->push(t);
                nbReadToken++;
                continue;
            }
        }

        if (isIna_zA_Z_(c))
        {

            int newpos = pos_in_line;

            while (isIna_zA_Z_0_9(c))
            {
                endchar++;
                newpos++;
                c = script->nextChar();
            }
            script->previousChar();
            endchar--; // on revient un caractere en arriere
            // token t;
            // Token t;
            //  t._vartype=NULL;
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            // `define` is a keyword after a # only: elsewhere a name, as in
            // C (`int define = 3;` was "Impossible to find token")
            int keyword = isKeyword(vchar, endchar);
            if (keyword > -1 && __keywordTypes[keyword] == TokenKeywordDefine && !_for_display &&
                (_tks->size() == 0 || (_tks->back()).getType() != TokenDiese))
                keyword = -1;
            if (keyword > -1)
            {
                // printf("keyword;%s\n",v.c_str());
                // t.type = TokenKeyword;
                t.type = (int)__keywordTypes[keyword];
                if (keyword < nb_typeVariables)
                    t._vartype = keyword;
                if (keyword == nb_keywords - 1) // "ffloat"
                    t._vartype = __ffloat__;
                if (keyword == nb_keywords - 2) // "int8_t"
                    t._vartype = __int8_t__;
                if (t.getType() == TokenKeywordExternalVar)
                {
                    t.type = (int)TokenExternal;
                    //  printf("ereeeeeeee\n");
                }
                if (t.getType() == TokenKeywordDefine)
                {
                    // printf("on est ici\n");
                    if (!_for_display)
                    {
                        if ((_tks->back()).getType() == TokenDiese)
                        {
                            // printf("on est ici");
                            _tks->pop_back();
                        }
                        else
                        {
                            t.type = TokenUnknown;
                        }
                    }
                }
                if ((t.getType() == TokenKeywordImport or t.getType() == TokenKeywordDefine) && !_for_display)
                {

                    nbReadToken--;
                }
            }
            else if (isUserDefined(vchar, endchar) > -1 && _tks->size() >= __DEPTH &&
                     _tks->back().getType() == TokenKeywordStruct && !_for_display)
            {
                // `struct Name` again: a bindStruct() definition the
                // script repeats, compared with the first by the parser
                t.type = (int)TokenUserDefinedName;
            }
            else if (isUserDefined(vchar, endchar) > -1)
            {
                t.type = (int)TokenUserDefinedVariable;
                t._vartype = (int)__userDefined__;
            }
            else
            {
                t.type = (int)TokenIdentifier;

                if (_tks->size() >= __DEPTH)
                {

                    Token prev = _tks->back();
                    /*
                    if (prev.getType() == TokenKeywordImport && !_for_display)
                    {

                        // script->insert(import);

                        _sav_token_line = _token_line;
                        nbReadToken--;
                        if (findLibFunction(vchar,endchar) > -1)
                        {

                            _tks->pop_back();

                            all_text.pop();

                            // list_of_token.pop_back();
                            //  add_on.push_back(findLibFunction(v));
                            script->insert((char *)((*_stdlib[findLibFunction(vchar,endchar)]).c_str()));

                            // script->previousChar ();

                            continue;
                        }
                    }
                    else if (prev.getType() == TokenDiese && !_for_display)
                    {
                        nbReadToken--;
                        if (findLibFunction(vchar,endchar) > -1)
                        {

                            _tks->pop_back();
                            // printf("token %d\n",_tks->back().type);
                            all_text.pop();

                            // list_of_token.pop_back();
                            //  add_on.push_back(findLibFunction(v));
                            script->insertAtEnd((char *)((*_stdlib[findLibFunction(vchar,endcahr)]).c_str()));
                            // printf("ll%d %s\n",findLibFunction(v),(*_stdlib[findLibFunction(v)]).c_str());
                            script->nextChar();
                            // script->previousChar ();
                            continue;
                        }
                    }*/
                    if (prev.getType() == TokenKeywordDefine && !_for_display)
                    {
                        _tks->pop_back();
                        all_text.pop();
                        // nbReadToken--;

                        newdef.name = all_text.addText(vchar, endchar);
                        // newdef.content = "";

                        c2 = script->nextChar();
                        vchar = script->currentCharPtr();
                        endchar = vchar - 1;
                        // c2 = script->nextChar();
                        while (c2 != '\n' and c2 != EOF_TEXT)
                        {
                            endchar++;
                            // newdef.content = newdef.content + c2;
                            c2 = script->nextChar();
                           
                        }
                        // a comment after the value is not part of it, as in C:
                        // "#define W 10 // cells" defines W as 10 (a /* */
                        // that ends on this line too); then no trailing blanks
                        {
                            bool inString = false;
                            for (char *q = vchar; q < endchar; q++)
                            {
                                if (*q == '"' && (q == vchar || q[-1] != '\\'))
                                    inString = !inString;
                                if (inString || *q != '/')
                                    continue;
                                if (q[1] == '/')
                                {
                                    endchar = q - 1;
                                    break;
                                }
                                if (q[1] == '*')
                                {
                                    char *close = q + 2;
                                    while (close < endchar && !(close[0] == '*' && close[1] == '/'))
                                        close++;
                                    if (close < endchar)
                                    {
                                        endchar = q - 1;
                                        break;
                                    }
                                }
                            }
                            while (endchar >= vchar && (*endchar == ' ' || *endchar == '\t' || *endchar == '\r'))
                                endchar--;
                        }
                        // printf("on push |%s|\n",newdef.content.c_str());
                        newdef.content = all_text.addText(vchar, endchar);
                        define_list.push_back(newdef);
                        defineAdded(all_text.getText(newdef.name));
                         line_ref = script->currentCharPtr()+1;
                         pos_in_line=0;
                        if (increae_line)
                            _token_line++;
                        // script->previousChar();
                        continue;
                    }

                    else if (prev.getType() == TokenKeywordStruct && !_for_display)
                    {
                        userDefinedVarTypeNames.push_back(all_text.addText(vchar, endchar));
                        t.type = (int)TokenUserDefinedName;
                        // continue;
                    }
                }
                if (!_for_display) // on ne remplace pas lorsque l'on display
                {
                    // a shader function, or a call of shade() with one: what
                    // shader.cpp writes in their place is read next
                    int wordLength = (int)(endchar - vchar) + 1;
                    bool vectorWord = wordLength == 6 && strncmp(vchar, "vector", 6) == 0;
                    if (vectorWord || (wordLength == 6 && strncmp(vchar, "shader", 6) == 0))
                    {
                        Token shaderError;
                        int found = shaderDefinition(script, _token_line, &shaderError, vectorWord);
                        if (found == 1)
                            continue;
                        if (found == 2)
                        {
                            _tks->push(shaderError);
                            nbReadToken++;
                            continue;
                        }
                    }
                    else if ((wordLength == 5 && strncmp(vchar, "shade", 5) == 0) ||
                             (wordLength == 9 && strncmp(vchar, "shadeRows", 9) == 0))
                    {
                        if (shaderCall(script, wordLength == 9))
                            continue;
                    }
                    else if (wordLength == 5 && strncmp(vchar, "vloop", 5) == 0)
                    {
                        if (vectorLoopCall(script))
                            continue;
                    }

                    char *defined = getDefine(vchar, endchar);
                    if (defined != NULL)
                    {

                        script->insert(defined);
                        script->nextChar();
                        // nbReadToken--;
                        continue;
                    }
                }
            }
            pos_in_line = newpos - 1;

            t.addText(vchar, endchar);
            //_tks->push(t);
            _tks->push(t);
            nbReadToken++;
            continue;
        }

        if (isIn0_9(c))
        {
            // //printf("on a %c\n",c);
            vchar = script->currentCharPtr();
            endchar = vchar;
            int newpos = pos_in_line;
            while (isIn0_9_x_b(c))
            {
                endchar++;
                c = script->nextChar();
                newpos++;
            }
            script->previousChar(); // on revient un caractere en arriere
            endchar--;
            t = transNumber(vchar, endchar,_tks);
            //  t._vartype=NULL;
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            //_tks->push(t);

            _tks->push(t);
            nbReadToken++;
            pos_in_line = newpos - 1;
            continue;
        }
        if (c == ';')
        {
            // token t;
            // t.type = TokenSemicolon;
            // t._vartype = NULL;
            t = Token(TokenSemicolon, EOF_VARTYPE, _token_line);
            if (_for_display)
                t.addText(";");
            // t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            // _tks->push(t);
            _tks->push(t);
            nbReadToken++;
            continue;
        }
        if (c == '\t')
        {
            // token t;
            // t.type = TokenSpace;
            // t._vartype = NULL;
            t = Token(TokenSpace, EOF_VARTYPE, _token_line);
            if (_for_display)
                t.addText("\t");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            if (_for_display)
            {
                //_tks->push(t);
                // nbReadToken++;
                _tks->push(t);
            }
            continue;
        }
        if (c == '&')
        {
            c2 = script->nextChar();
            if (c2 == '&')
            {
                t = Token(TokenDoubleUppersand, EOF_VARTYPE);
                // t._vartype = NULL;
                // t.type = TokenDoubleEqual;
                if (_for_display)
                    t.addText("&&");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                pos_in_line++;
                _tks->push(t);
                // nbReadToken++;

                continue;
            }
            else
            {
                script->previousChar();
                // token t;
                //  t._vartype = NULL;
                //  t.type = TokenEqual;
                t.line = _token_line;
                t = Token(TokenUppersand, EOF_VARTYPE, _token_line);
                t.pos = pos_in_line;
                t.lineref = line_ref;
                if (_for_display)
                    t.addText("&");
                _tks->push(t);
                nbReadToken++;
                continue;
            }
        }
        if (c == SHADER_LINE_MARK)
        {
            // in what shader.cpp wrote: the number of the script's line this
            // one stands for, between two of these characters
            int number = 0;
            while ((c2 = script->nextChar()) >= '0' && c2 <= '9')
                number = number * 10 + (c2 - '0');
            if (increae_line)
                _token_line = number;
            pos_in_line = 0;
            continue;
        }
        if (c == '#')
        {
            // token t;
            // t.type = TokenDiese;
            // t._vartype = NULL;
            t = Token(TokenDiese, EOF_VARTYPE, _token_line);
            if (_for_display)
            {
                t.addText("#");
                // _tks->push(t);
            }
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            _tks->push(t);
            // nbReadToken++;
            continue;
        }
        if (c == '(')
        {
            // token t;
            // t.type = TokenOpenParenthesis;
            // t._vartype = NULL;
            t = Token(TokenOpenParenthesis, EOF_VARTYPE, _token_line);
            if (_for_display)
                t.addText("(");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            //_tks->push(t);
            _tks->push(t);
            // nbReadToken++;
            continue;
        }
        if (c == '%')
        {
            // token t;
            //  t.type = TokenModulo;
            // t._vartype = NULL;
            t = Token(TokenModulo, EOF_VARTYPE, _token_line);
            if (_for_display)
                t.addText("%");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            //_tks->push(t);
            _tks->push(t);
            nbReadToken++;
            continue;
        }
        if (c == ')')
        {
            //  token t;
            // t.type = TokenCloseParenthesis;
            // t._vartype = NULL;
            t = Token(TokenCloseParenthesis, EOF_VARTYPE, _token_line);
            if (_for_display)
                t.addText(")");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            //_tks->push(t);
            _tks->push(t);
            nbReadToken++;
            continue;
        }
        if (c == '{')
        {
            // token t;
            // t.type = TokenOpenCurlyBracket;
            // t._vartype = NULL;
            t = Token(TokenOpenCurlyBracket, EOF_VARTYPE, _token_line);
            if (_for_display)
                t.addText("{");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            //_tks->push(t);
            _tks->push(t);
            nbReadToken++;
            continue;
        }
        if (c == '}')
        {
            // token t;
            // t.type = TokenCloseCurlyBracket;
            // t._vartype = NULL;
            t = Token(TokenCloseCurlyBracket, EOF_VARTYPE, _token_line);
            if (_for_display)
                t.addText("}");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            // _tks->push(t);
            _tks->push(t);
            nbReadToken++;
            continue;
        }
        if (c == '[')
        {
            //  token t;
            // t.type = TokenOpenBracket;
            // t._vartype = NULL;
            t = Token(TokenOpenBracket, EOF_VARTYPE, _token_line);
            if (_for_display)
                t.addText("[");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            //_tks->push(t);
            _tks->push(t);
            nbReadToken++;
            continue;
        }
        if (c == ']')
        {
            // token t;
            // t.type = TokenCloseBracket;
            // t._vartype = NULL;
            c2 = script->nextChar();
            if (c2 == '[')
            {
                t = Token(TokenComma, EOF_VARTYPE);
                // t._vartype = NULL;
                // t.type = TokenDoubleEqual;
                if (_for_display)
                    t.addText("][");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                _tks->push(t);
                nbReadToken++;

                continue;
            }
            else
            {
                script->previousChar();
                // token t;
                //  t._vartype = NULL;
                //  t.type = TokenEqual;
                t.line = _token_line;
                t = Token(TokenCloseBracket, EOF_VARTYPE, _token_line);
                t.pos = pos_in_line;
                t.lineref = line_ref;
                if (_for_display)
                    t.addText("]");
                _tks->push(t);
                nbReadToken++;
                continue;
            }
        }
        if (c == '/')
        {
            char c2 = script->nextChar();
            if (c2 == '/')
            {
                // Token t;
                t._vartype = EOF_VARTYPE;
                t.type = (int)TokenLineComment;
                vchar = script->currentCharPtr() - 1;
                endchar = vchar + 1;
                c2 = script->nextChar();
                while (c2 != '\n' and c2 != EOF_TEXT)
                {
                    endchar++; // string_format("%s%c", t.getText(), c2);
                    c2 = script->nextChar();
                    
                }
                // str = str + '\0';
                //  c2 = script->previousChar();
                if (_for_display)
                {
                    c2 = script->previousChar();
                    // endchar--;
                    t.addText(vchar, endchar);
                }
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                line_ref = script->currentCharPtr()+1;
                pos_in_line = 0;
                if (increae_line)
                    _token_line++;
                if (_for_display)
                {
                    // script->previousChar();
                    _tks->push(t);
                    nbReadToken++;
                }
                continue;
            }
            else if (c2 == '=')
            {
                t = Token(TokenSlashEqual, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("/=");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                pos_in_line++;
                // _tks->push(t);
                // nbReadToken++;
                _tks->push(t);
                continue;
            }
            else if (c2 == '*')
            {
                // Token t;
                t._vartype = EOF_VARTYPE;
                t.type = (int)TokenLineComment;

                vchar = script->currentCharPtr() - 1;
                endchar = vchar + 2;
                c = script->nextChar();
                c2 = script->nextChar();
                while ((c != '*' or c2 != '/') and c2 != EOF_TEXT and c != EOF_TEXT) // stop when (c=* and c2=/) or c=0 or c2=0
                {
                    if (c == '\n')
                    {
                        _token_line++;
                        // Every other newline-crossing path in this
                        // tokenizer (the plain '\n' token handler above,
                        // the '//' line-comment case just above this one)
                        // re-syncs line_ref/pos_in_line here too --
                        // this block-comment case used to only bump
                        // _token_line, leaving line_ref pointing at
                        // wherever the *comment itself* started. Harmless
                        // for tokens on a later, later-newline-crossed
                        // line (that later '\n' re-syncs it), but any
                        // token on the *same* line the comment ends on
                        // got displayLine()'s quoted source text/caret
                        // from the comment's start line instead -- e.g. a
                        // syntax error right after `*/` reported the
                        // right line number with the wrong quoted line,
                        // making the number itself look wrong. c2 (just
                        // fetched below) is exactly the character after
                        // this '\n', at script->currentCharPtr().
                        line_ref = script->currentCharPtr();
                        pos_in_line = 0;
                    }

                    if (_for_display)
                        endchar++;
                    c = c2;
                    c2 = script->nextChar();
                }
                if (_for_display)
                {
                    endchar++;
                    t.addText(vchar, endchar);
                }
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                if (_for_display)
                {
                    _tks->push(t);
                    nbReadToken++;
                }
                continue;
            }
            else
            {
                script->previousChar();
                // Token t;
                t.type = (int)TokenSlash;
                t._vartype = EOF_VARTYPE;
                if (_for_display)
                    t.addText("/");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                _tks->push(t);
                nbReadToken++;
                continue;
            }
        }
        if (c == '-')
        {
            c2 = script->nextChar();
            if (c2 == '>')
            {
                // p->field: the same token as '.', the parser reads a
                // member through a struct pointer either way
                t = Token(TokenMember, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("->");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                pos_in_line++;
                _tks->push(t);
                continue;
            }
            if (c2 == '-')
            {
                // token t;
                // t._vartype = NULL;
                // t.type = TokenPlusPlus;
                t = Token(TokenMinusMinus, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("--");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                pos_in_line++;
                // _tks->push(t);
                // nbReadToken++;
                _tks->push(t);
                continue;
            }
            if (c2 == '=')
            {
                // token t;
                // t._vartype = NULL;
                // t.type = TokenPlusPlus;
                t = Token(TokenMinusEqual, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("-=");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                pos_in_line++;
                // _tks->push(t);
                // nbReadToken++;
                _tks->push(t);
                continue;
            }
            else
            {
                script->previousChar();
                // token t;
                //  t._vartype = NULL;
                // t.type = TokenAddition;
                t = Token(TokenSubstraction, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("-");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                // _tks->push(t);
                _tks->push(t);
                // nbReadToken++;
                continue;
            }
            // Token t;
        }
        if (c == ' ')
        {
            // Token t;
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            vchar = script->currentCharPtr();
            endchar = vchar;
            while (c == ' ')
            {
                c = script->nextChar();
                pos_in_line++;
                endchar++;
            }
            script->previousChar(); // on revient un caractere en arriere
            endchar--;
            if (_for_display)
                t.addText(vchar, endchar);

            pos_in_line--;
            t.type = TokenSpace;
            // t.addText(" ";
            if (_for_display)
            {
                _tks->push(t);
                nbReadToken++;
            }
            continue;
        }
        if (c == '"')
        {
            vchar = script->currentCharPtr();
            // Token t;
            t._vartype = EOF_VARTYPE;
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            vchar = script->currentCharPtr();
            endchar = vchar;
            c = script->nextChar();
            pos_in_line++;
            while (c != '"' && c != EOF_TEXT)
            {
                // a backslash takes the next character with it: `\"` does
                // not end the string
                if (c == '\\')
                {
                    endchar++;
                    c = script->nextChar();
                    pos_in_line++;
                    if (c == EOF_TEXT)
                        break;
                }
                endchar++;
                c = script->nextChar();
                pos_in_line++;
            }
            // script->previousChar(); //on revient un caractere en arriere
            // pos--;
            endchar++;
            t.type = (int)TokenString;
            if (_for_display)
            {
                t.addText(vchar, endchar);
            }
            else
            {
                // Substitute "\n" (the two literal source characters
                // '\' and 'n') with real \x0d\x0a bytes, matching v1's
                // tokenizer.h (same substitution, same CRLF choice).
                // vchar/endchar are raw pointers into the original
                // script text -- unlike v1's std::string-based vchar,
                // which appended the already-substituted bytes as it
                // scanned, addText(vchar,endchar) here just memcpy()s
                // whatever's between them, so escape decoding has to
                // happen into a separate heap buffer first. Output is
                // never longer than the raw span (each "\n" pair
                // collapses to 2 real bytes -- the same count), so
                // endchar-vchar+2 bytes always fits it plus the NUL.
                // The other escapes as in C and as in a character
                // literal: \" \\ \t \r \e; one that is not known stays
                // as it is written (both characters). The quotes around
                // the text (vchar and endchar) are kept.
                char *decoded = (char *)malloc((endchar - vchar) + 2);
                int di = 0;
                for (char *p = vchar; p <= endchar; p++)
                {
                    if (*p == '\\' && p + 1 < endchar)
                    {
                        char e = p[1];
                        if (e == 'n')
                        {
                            decoded[di++] = '\x0d';
                            decoded[di++] = '\x0a';
                            p++;
                            continue;
                        }
                        char v = e == '"' ? '"' : e == '\\' ? '\\' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'e' ? 27 : 0;
                        if (v != 0)
                        {
                            decoded[di++] = v;
                            p++;
                            continue;
                        }
                    }
                    decoded[di++] = *p;
                }
                decoded[di] = 0;
                t.addText(decoded);
            }
            _tks->push(t);
            nbReadToken++;
            continue;
        }
        if (c == '\n')
        {
            // Token t;
            t.type = (int)TokenNewline;
            if (_for_display)
                t.addText("\r\n");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            line_ref = script->currentCharPtr()+1;
            if (increae_line)
                _token_line++;
            pos_in_line = 0;
            if (_for_display)
                _tks->push(t);
#ifdef PARSER_DEBUG
            if (!_for_display)
            {

                printf("line;%d\n\r", _token_line);
            }
#endif
            continue;
        }
        if (c == '?')
        {
            // Token t;
            t = Token(TokenQuestionMark, EOF_VARTYPE, _token_line);
            if (_for_display)
                t.addText("?");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            //_token_line++;
            //  pos = 0;
            // if (_for_display)
            _tks->push(t);
            continue;
        }
        if (c == '.')
        {
            // Token t;
            t.type = (int)TokenMember;
            if (_for_display)
                t.addText(".");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            //_token_line++;
            //  pos = 0;
            // if (_for_display)
            _tks->push(t);
            // nbReadToken++;
            continue;
        }
        if (c == '^')
        {
            // Token t;
            t.type = (int)TokenPower;
            if (_for_display)
                t.addText("^");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            //_token_line++;
            //  pos = 0;
            // if (_for_display)
            _tks->push(t);
            // nbReadToken++;
            continue;
        }
        if (c == '@')
        {
            // Token t;
            t.type = (int)TokenUnknown;
            if (_for_display)
                t.addText("@");
            _token_line = _sav_token_line;
            if (_for_display)
                _tks->push(t);
            continue;
        }
        if (c == '\'' && !_for_display)
        {
            // 'a', '\n': the character's code, an int
            int value = (unsigned char)script->nextChar();
            int width = 2;
            if (value == '\\')
            {
                value = (unsigned char)script->nextChar();
                width++;
                switch (value)
                {
                case 'n':
                    value = '\n';
                    break;
                case 'r':
                    value = '\r';
                    break;
                case 't':
                    value = '\t';
                    break;
                case 'b':
                    value = '\b';
                    break;
                case 'e':
                    value = 27;
                    break;
                case '0':
                    value = 0;
                    break;
                default: // \\ \' \"
                    break;
                }
            }
            if (value == '\n' && width == 2)
                script->previousChar(); // a quote alone at the end of a line
            else if (script->nextChar() == '\'')
            {
                char *text = string_format("%d", value);
                t = Token(TokenNumber, (int)__int__);
                t.addText(text); // the pool keeps text
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                pos_in_line += width;
                _tks->push(t);
                nbReadToken++;
                continue;
            }
            else
                script->previousChar();
            t = Token(TokenUnknown, EOF_VARTYPE, _token_line);
            t.pos = pos_in_line;
            t.lineref = line_ref;
            _tks->push(t);
            nbReadToken++;
            continue;
        }
        if (c == '~')
        {
            t = Token(TokenTilde, EOF_VARTYPE, _token_line);
            if (_for_display)
                t.addText("~");
            t.pos = pos_in_line;
            t.lineref = line_ref;
            _tks->push(t);
            continue;
        }
        if (c == '\'')
        {
            // Token t;
            t.type = (int)TokenUnknown;
            if (_for_display)
                t.addText("\'");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            //  _token_line++;
            //  pos = 0;
            if (_for_display)
                _tks->push(t);
            continue;
        }
        if (c == ':')
        {
            // Token t;
            t = Token(TokenColon, EOF_VARTYPE, _token_line);
            if (_for_display)
                t.addText(":");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            //_token_line++;
            //  pos = 0;
            // if (_for_display)
            _tks->push(t);
            continue;
        }
        if (c == '*')
        {
            c2 = script->nextChar();
            if (c2 == '=')
            {
                // token t;
                // t._vartype = NULL;
                // t.type = TokenPlusPlus;
                t = Token(TokenStarEqual, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("*=");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                // _tks->push(t);
                // nbReadToken++;
                _tks->push(t);
                continue;
            }
            else
            {
                script->previousChar();
                // token t;
                //  t._vartype = NULL;
                // t.type = TokenAddition;
                t = Token(TokenStar, EOF_VARTYPE, _token_line);
                if (_for_display)
                    t.addText("*");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                // _tks->push(t);
                _tks->push(t);
                nbReadToken++;
                continue;
            }
            // Token t;
        }
        if (c == '|')
        {
            c2 = script->nextChar();
            if (c2 == '|')
            {
                t = Token(TokenDoubleOr, EOF_VARTYPE);
                // t._vartype = NULL;
                // t.type = TokenDoubleEqual;
                if (_for_display)
                    t.addText("||");
                t.line = _token_line;
                t.pos = pos_in_line;
                t.lineref = line_ref;
                _tks->push(t);
                nbReadToken++;

                continue;
            }
            else
            {
                script->previousChar();
                // token t;
                //  t._vartype = NULL;
                //  t.type = TokenEqual;
                t.line = _token_line;
                t = Token(TokenKeywordOr, EOF_VARTYPE, _token_line);
                t.pos = pos_in_line;
                t.lineref = line_ref;
                if (_for_display)
                    t.addText("|");
                _tks->push(t);
                nbReadToken++;
                continue;
            }
        }
        if (c == ',')
        {
            // Token t;
            t._vartype = EOF_VARTYPE;
            t.type = (int)TokenComma;
            if (_for_display)
                t.addText(",");
            t.line = _token_line;
            t.pos = pos_in_line;
            t.lineref = line_ref;
            _tks->push(t);
            // nbReadToken++;
            continue;
        }
        if (c == 27)
        {
            c2 = script->nextChar();
            continue;
        }
        if (!_for_display)
            printf("Error invalid character |%d| line :%d pos: %d\n", c, _token_line, pos_in_line);
    }

    if (script->currentChar() == EOF_TEXT)
    {
        if (_tks->back().getType() != TokenEndOfFile)
        {
            t = Token(TokenEndOfFile, EOF_VARTYPE, _token_line);

            _tks->push(t);
        }
    }
    // return list_of_token;
    return nbReadToken - 1;
}


    void displayLine(Token *t)
    {
        if (t->lineref != NULL)
        {
            printf("line:%3d position:%3d \"",t->line,t->pos);
            char *r = t->lineref;
            bool mark = false; // a line number written by shader.cpp is not text
            while (*r != '\n' and *r!=0)
            {
                if (*r == SHADER_LINE_MARK)
                    mark = !mark;
                else if (!mark)
                    printf("%c", *r);
                r++;
            }
            printf("\"\n");
            for (int i = 1; i < t->pos+23; i++)
            {
                printf(" ");
            }
            printf("^\n");
        }
    }

    int findStruct(char *structName)
{
    for (int i = 0; i < _userDefinedTypes.size(); i++)
    {
        if (strcmp(_userDefinedTypes[i].varName, structName) == 0)
        {
            return i;
        }
    }
    return -1;
}

int findMember(varType *v, char * member)
{
    //  printf("zerk %d %s\n", v->size, v->varName.c_str());
    for (int i = 0; i < v->size; i++)
    {
        //    printf("look for %s %s\n", member.c_str(), v->membersNames[i].c_str());
        // fewer members than components when there is padding
        if (v->membersNames[i] == NULL)
            break;
        if (strcmp(v->membersNames[i],member) == 0)
        {
            return i;
        }
    }
    return -1;
}
int findMember(uint8_t _v, char * member)
{
    // not a script structure (a CRGB, say): no member. Reading past the
    // table asserted, and rebooted the board on `leds[3].red`
    if (_v >= _userDefinedTypes.size())
        return -1;
    varType *v = _userDefinedTypes.getptr(_v);
    // printf("zerk dfin %d %s\n",v->size,v->varName.c_str());
   return findMember(v,member);
}
