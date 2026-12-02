// A Forth written as one script: the sketch only gives it the Serial
// Monitor, a clock and the demo programs.
//
//   1 2 + .                          3  ok
//   : square ( n -- n*n ) dup * ;    ok
//   12 square .                      144  ok
//
// WORDS lists what it knows, 1 LOAD to 8 LOAD load the demo programs
// (demos.h). Ctrl-C (or !) stops a program.
// Needs a board with PSRAM (enabled in the Tools menu) to compile the script.
// Serial Monitor: 115200 baud, "New Line" or "Carriage Return".
//
// How it works: mem[] holds everything the programs make. A word is a
// number: below PRIMS one of the operations run() knows, from PRIMS the
// cell where its definition starts, which is a list of such numbers. So
// `: square dup * ;` is three cells: DUP, * and EXIT. Addresses are in bytes,
// cells have 4.
#include "script_executable.h"
#include "binding.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

// ---- what the script calls ----

void emitChar(int c)
{
  Serial.write((uint8_t)c);
}

// the next character typed, waiting for it
int readChar()
{
  while (!Serial.available())
    delay(2);
  return Serial.read();
}

// 1 if Ctrl-C or ! was typed while a program runs
int breakKey()
{
  if (!Serial.available())
    return 0;
  int c = Serial.peek();
  if (c != 3 && c != '!')
    return 0;
  Serial.read();
  return 1;
}

int ticks()
{
  return millis();
}

void waitMs(int ms)
{
  delay(ms > 0 ? ms : 0);
}

#include "demos.h"

// character i of demo program n (from 1), 0 at its end or if there is none
int demoChar(int n, int i)
{
  if (n < 1 || n > demoCount)
    return 0;
  return demos[n - 1][i];
}

// ---- the script ----

const char script[] = R"EOF(
external void emitChar(int c);
external int readChar();
external int breakKey();
external int ticks();
external void waitMs(int ms);
external int demoChar(int n, int i);

const int CELLS = 4096;
const int BYTES = 16384;
const int PRIMS = 160;
const int FIRST = 161;         // the first free cell
const int STRINGS = 3968;      // the last cells: the text of s-quote at the prompt
const int BOTTOM = 8;          // where the stacks start: what is taken from an empty one
const int DEPTH = 120;         // and their end
const int MAX_WORDS = 400;
const int NAMES = 3600;

int mem[CELLS];
int st[128];
int rs[128];
int sp;
int here;                      // the first free byte
int wName[MAX_WORDS];          // each word: its name, in names[], with a 0
int wXt[MAX_WORDS];            // its number
uint32_t wHash[MAX_WORDS];
uint8_t wNow[MAX_WORDS];       // immediate
int nWords;
char names[NAMES];
int nameEnd;
bool hidden;                   // the last word is not finished
bool compiling;
int leaves;                    // the LEAVEs of the loop being compiled, chained
bool failed;
int base;                      // of the numbers
int loadNext;
char line[128];
int lp;                        // where the line is read
char name[32];                 // the last word read
uint32_t hash;
int lastKey;
bool quit;
uint8_t needs[64];             // the stack's size each operation of run() needs

// The operations, in the order of primNames() below. The most frequent
// come first: a switch tests its cases one after the other.
enum Op {
   EXIT, LIT, DUP, DROP, SWAP, OVER, ADD, SUB,
   FETCH, STORE, BRANCH, ZBRANCH, XLOOP, XI, EQ, LT,
   MUL, GT, INC, DEC, TOR, FROMR, ZEQ, AND,
   OR, ROT, CFETCH, CSTORE, XPLOOP, XDO, XQDO, DOVAR,
   DIV, MOD, NEG, ABS, MIN, MAX, TWICE, HALF,
   XOR, INVERT, LSHIFT, RSHIFT, NE, LE, GE, ZLT,
   NIP, TUCK, MROT, DUP2, DROP2, QDUP, PICK, RFETCH,
   PSTORE, XJ, UNLOOP, EXECUTE, DIVMOD, MULDIV, ULT, XOF,
   HALT, DOTQ, SLIT, DOT, UDOT, DOTS, EMIT, CR,
   SPACE, SPACES, TYPE, KEY, COMMA, CCOMMA, HEREOP, ALLOT,
   CELLSOP, ALIGNOP, DEPTHOP, BASEOP, TICKS, MS, WORDS, LOAD,
   COLON, SEMI, CREATE, VARIABLE, CONSTANT, TICK, IMMEDIATE, FORGET,
   IF, ELSE, THEN, BEGIN, UNTIL, AGAIN, WHILE, REPEAT,
   DO, QDO, LOOP, PLOOP, LEAVE, RECURSE, CASE, OF,
   ENDOF, ENDCASE, SAYQ, SQ, PAREN, BACKSLASH, LBRACKET, RBRACKET,
   LITERAL, BTICK, POSTPONE, CHAR, BCHAR, DOES, XDOES, ABORT,
   DOTR, FILL, BYE
};

// ------------------------------------------------------------- output, strings

void print(char *s)
{
   for (int i = 0; s[i] != 0; i++)
      emitChar(s[i]);
}

void newLine()
{
   emitChar(13);
   emitChar(10);
}

void printUnsigned(uint32_t n)
{
   uint32_t b = base;
   if (n >= b)
      printUnsigned(n / b);
   int d = n % b;
   emitChar(d < 10 ? '0' + d : 'A' + d - 10);
}

void printNumber(int n)
{
   if (n < 0 && base == 10)
   {
      emitChar('-');
      n = 0 - n;
   }
   printUnsigned(n);
}

// how many characters printNumber(n) prints
int digits(int n)
{
   int k = 1;
   uint32_t u = n;
   uint32_t b = base;
   if (n < 0 && base == 10)
   {
      u = 0 - n;
      k = 2;
   }
   while (u >= b)
   {
      u = u / b;
      k++;
   }
   return k;
}

// stops everything: the message, and the stacks emptied
void fail(char *message)
{
   if (failed)
      return;
   failed = true;
   print(message);
   newLine();
}

int upper(int c)
{
   if (c >= 'a' && c <= 'z')
      return c - 32;
   return c;
}

// ------------------------------------------------------------- memory, stack

int byteAt(int a)
{
   if (a < 0 || a >= BYTES)
   {
      fail(" bad address");
      return 0;
   }
   return (mem[a >> 2] >> ((a & 3) << 3)) & 255;
}

void setByte(int a, int v)
{
   if (a < FIRST * 4 || a >= BYTES)
   {
      fail(" bad address");
      return;
   }
   int shift = (a & 3) << 3;
   int old = mem[a >> 2];
   mem[a >> 2] = (old & (~(255 << shift))) | ((v & 255) << shift);
}

int cellAt(int a)
{
   if (a < 0 || a >= BYTES)
   {
      fail(" bad address");
      return 0;
   }
   return mem[a >> 2];
}

void setCell(int a, int v)
{
   if (a < FIRST * 4 || a >= BYTES)
      fail(" bad address");
   else
      mem[a >> 2] = v;
}

void align()
{
   here = (here + 3) & (~3);
}

int unsignedShift(uint32_t x, int n)
{
   if (n < 0 || n > 31)
      return 0;
   return x >> n;
}

int below(uint32_t x, uint32_t y)
{
   return x < y ? -1 : 0;
}

void comma(int v)
{
   align();
   if (here >= STRINGS * 4)
   {
      fail(" memory full");
      return;
   }
   mem[here >> 2] = v;
   here += 4;
}

// the next free cell
int cell()
{
   align();
   return here >> 2;
}

void push(int v)
{
   if (sp >= DEPTH)
   {
      fail(" stack full");
      return;
   }
   st[sp] = v;
   sp++;
}

int pop()
{
   if (sp <= BOTTOM)
   {
      fail(" stack empty");
      return 0;
   }
   sp--;
   return st[sp];
}

// ------------------------------------------------------------- reading the line

// the next word of the line, in name[]; false at the end
bool readWord()
{
   while (line[lp] == ' ')
      lp++;
   int n = 0;
   hash = 5381;
   while (line[lp] != 0 && line[lp] != ' ')
   {
      int c = upper(line[lp]);
      if (n < 31)
      {
         name[n] = c;
         n++;
         hash = hash * 33 + c;
      }
      lp++;
   }
   name[n] = 0;
   return n > 0;
}

// past the next c of the line; where the text before it starts
int readTo(int c)
{
   if (line[lp] == ' ')
      lp++;
   int start = lp;
   while (line[lp] != 0 && line[lp] != c)
      lp++;
   return start;
}

void skipEnd()
{
   if (line[lp] != 0)
      lp++;
}

// the word of this name, -1 if there is none
int find()
{
   int i = nWords - 1;
   if (hidden)
      i--;
   while (i >= 0)
   {
      if (wHash[i] == hash)
      {
         int k = 0;
         int n = wName[i];
         while (name[k] != 0 && name[k] == names[n + k])
            k++;
         if (name[k] == names[n + k])
            return i;
      }
      i--;
   }
   return -1;
}

// the word after the one running: -1 if it is missing or unknown
int nextWord()
{
   if (!readWord())
   {
      fail(" a word is missing");
      return -1;
   }
   int w = find();
   if (w < 0)
   {
      print(name);
      fail(" ?");
   }
   return w;
}

void addWord(int xt)
{
   int n = 0;
   while (name[n] != 0)
      n++;
   if (nWords == MAX_WORDS || nameEnd + n + 1 > NAMES)
   {
      fail(" too many words");
      return;
   }
   wName[nWords] = nameEnd;
   for (int i = 0; i <= n; i++)
      names[nameEnd + i] = name[i];
   nameEnd += n + 1;
   wXt[nWords] = xt;
   wHash[nWords] = hash;
   wNow[nWords] = 0;
   nWords++;
}

// a new word, its definition starting at the next free cell
void newWord()
{
   align();
   if (!readWord())
      fail(" a name is missing");
   else
      addWord(here >> 2);
}

// name[] as a number, in `number`
int number;
bool isNumber()
{
   int i = 0;
   int b = base;
   bool minus = false;
   if (name[0] == '-' && name[1] != 0)
   {
      minus = true;
      i = 1;
   }
   if (name[i] == '$' && name[i + 1] != 0)
   {
      b = 16;
      i++;
   }
   int n = 0;
   while (name[i] != 0)
   {
      int d = name[i] - '0';
      if (d > 9)
         d = d < 17 ? 99 : d - 7;
      if (d < 0 || d >= b)
         return false;
      n = n * b + d;
      i++;
   }
   number = minus ? 0 - n : n;
   return true;
}

// ------------------------------------------------------------- the words that compile

// the cell a branch jumps to, filled later: its place goes on the stack
void mark(int op)
{
   comma(op);
   push(cell());
   comma(0);
}

void resolve(int at)
{
   if (at < FIRST || at >= STRINGS)
      fail(" unbalanced");
   else
      mem[at] = cell();
}

// the end of a loop: a branch back, and the LEAVEs come here
void endLoop(int op)
{
   int start = pop();
   int outer = pop();
   comma(op);
   comma(start);
   while (leaves != 0 && !failed)
   {
      int l = leaves;
      leaves = mem[l];
      resolve(l);
   }
   leaves = outer;
}

void startLoop(int op)
{
   push(leaves);
   leaves = 0;
   comma(op);
   if (op == XQDO)
   {
      leaves = cell();
      comma(0);
   }
   push(cell());
}

// text of the line up to the next quote, in memory: its length, then it
void commaText(int op)
{
   int start = readTo(34);
   int n = lp - start;
   if (here + n + 12 >= STRINGS * 4)
   {
      fail(" memory full");
      return;
   }
   comma(op);
   comma(n);
   for (int i = 0; i < n; i++)
   {
      setByte(here, line[start + i]);
      here++;
   }
   align();
   skipEnd();
}

void control(int op)
{
   if (!compiling)
   {
      fail(" only in a definition");
      return;
   }
   int a = 0;
   int b = 0;
   switch (op)
   {
   case IF:
      mark(ZBRANCH);
      break;
   case ELSE:
      a = pop();
      mark(BRANCH);
      resolve(a);
      break;
   case THEN:
      resolve(pop());
      break;
   case BEGIN:
      push(cell());
      break;
   case UNTIL:
      comma(ZBRANCH);
      comma(pop());
      break;
   case AGAIN:
      comma(BRANCH);
      comma(pop());
      break;
   case WHILE:
      a = pop();
      mark(ZBRANCH);
      push(a);
      break;
   case REPEAT:
      a = pop();
      comma(BRANCH);
      comma(a);
      resolve(pop());
      break;
   case DO:
      startLoop(XDO);
      break;
   case QDO:
      startLoop(XQDO);
      break;
   case LOOP:
      endLoop(XLOOP);
      break;
   case PLOOP:
      endLoop(XPLOOP);
      break;
   case LEAVE:
      comma(UNLOOP);
      comma(BRANCH);
      a = cell();
      comma(leaves);
      leaves = a;
      break;
   case RECURSE:
      comma(wXt[nWords - 1]);
      break;
   case CASE:
      push(0);
      break;
   case OF:
      mark(XOF);
      break;
   case ENDOF:
      // the jumps to the end of the case, chained as the LEAVEs are
      a = pop();
      b = pop();
      comma(BRANCH);
      push(cell());
      comma(b);
      resolve(a);
      break;
   default:                    // ENDCASE
      comma(DROP);
      a = pop();
      while (a != 0 && !failed)
      {
         b = a;
         if (a < FIRST || a >= STRINGS)
            fail(" unbalanced");
         else
         {
            a = mem[b];
            resolve(b);
         }
      }
   }
}

// : name
void colon()
{
   newWord();
   if (failed)
      return;
   hidden = true;
   compiling = true;
   leaves = 0;
   mem[1] = sp;                // the stack must be the same at the ;
}

void semicolon()
{
   if (!compiling || !hidden)
   {
      fail(" ; without :");
      return;
   }
   if (sp != mem[1])
   {
      fail(" unbalanced");
      return;
   }
   comma(EXIT);
   hidden = false;
   compiling = false;
}

// forgets a word and all that came after it
void forget()
{
   int w = nextWord();
   if (w < 0)
      return;
   if (wXt[w] < PRIMS)
   {
      fail(" can't be forgotten");
      return;
   }
   here = wXt[w] * 4;
   nameEnd = wName[w];
   nWords = w;
}

// s-quote: the text in the definition, or kept at the end of the memory
void stringWord()
{
   if (compiling)
   {
      commaText(SLIT);
      return;
   }
   int start = readTo(34);
   int n = lp - start;
   for (int i = 0; i < n; i++)
      setByte(STRINGS * 4 + i, line[start + i]);
   skipEnd();
   push(STRINGS * 4);
   push(n);
}

void dots()
{
   emitChar('<');
   printNumber(sp - BOTTOM);
   print("> ");
   for (int i = BOTTOM; i < sp; i++)
   {
      printNumber(st[i]);
      emitChar(' ');
   }
}

void listWords()
{
   int column = 0;
   for (int i = nWords - 1; i >= 0; i--)
   {
      print(&names[wName[i]]);
      emitChar(' ');
      column += 8;
      if (column > 72)
      {
         column = 0;
         newLine();
      }
   }
}

void typeText(int a, int n)
{
   for (int i = 0; i < n && !failed; i++)
      emitChar(byteAt(a + i));
}

void spacesOut(int n)
{
   while (n > 0 && breakKey() == 0)
   {
      emitChar(' ');
      n--;
   }
}

void fill(int a, int n, int c)
{
   for (int i = 0; i < n && !failed; i++)
      setByte(a + i, c);
}

// the operations of two numbers that are not in run() itself
int operation(int op, int x, int y)
{
   switch (op)
   {
   case DIV:
   case MOD:
      if (y == 0)
      {
         fail(" division by zero");
         return 0;
      }
      if (op == DIV)
         return x / y;
      return x % y;
   case MIN:
      return x < y ? x : y;
   case MAX:
      return x > y ? x : y;
   case XOR:
      return (x | y) - (x & y);
   case LSHIFT:
      return y < 0 || y > 31 ? 0 : x << y;
   case NE:
      return x != y ? -1 : 0;
   case LE:
      return x <= y ? -1 : 0;
   case GE:
      return x >= y ? -1 : 0;
   default:                    // RSHIFT: zeros come in
      return unsignedShift(x, y);
   }
}

void literal(int v)
{
   comma(LIT);
   comma(v);
}

// The operations that print, read the line or compile; run() has the
// others. sp is the stack's.
void slow(int op)
{
   int a = 0;
   int b = 0;
   if (op >= IF && op <= ENDCASE)
   {
      control(op);
      return;
   }
   if (op < COLON)
   {
      switch (op)
      {
      case DOT:
         printNumber(pop());
         emitChar(' ');
         break;
      case EMIT:
         emitChar(pop());
         break;
      case CR:
         newLine();
         break;
      case SPACE:
         emitChar(' ');
         break;
      case SPACES:
         spacesOut(pop());
         break;
      case UDOT:
         printUnsigned(pop());
         emitChar(' ');
         break;
      case DOTS:
         dots();
         break;
      case TYPE:
         a = pop();
         typeText(pop(), a);
         break;
      case KEY:
         push(readChar());
         break;
      case COMMA:
         comma(pop());
         break;
      case CCOMMA:
         setByte(here, pop());
         here++;
         break;
      case HEREOP:
         push(here);
         break;
      case ALLOT:
         a = here + pop();
         if (a < FIRST * 4 || a >= STRINGS * 4)
            fail(" memory full");
         else
            here = a;
         break;
      case CELLSOP:
         push(pop() * 4);
         break;
      case ALIGNOP:
         align();
         break;
      case DEPTHOP:
         push(sp - BOTTOM);
         break;
      case BASEOP:
         a = pop();
         if (a < 2 || a > 36)
            fail(" bad base");
         else
            base = a;
         break;
      case TICKS:
         push(ticks());
         break;
      case MS:
         waitMs(pop());
         break;
      case WORDS:
         listWords();
         break;
      case LOAD:
         loadNext = pop();
         break;
      default:
         fail(" only in a definition");
      }
      return;
   }
   switch (op)
   {
   case COLON:
      colon();
      break;
   case SEMI:
      semicolon();
      break;
   case CREATE:
   case VARIABLE:
      newWord();
      comma(DOVAR);
      comma(0);
      if (op == VARIABLE)
         comma(0);
      break;
   case CONSTANT:
      newWord();
      literal(pop());
      comma(EXIT);
      break;
   case TICK:
   case BTICK:
      a = nextWord();
      if (a >= 0)
      {
         if (op == BTICK)
            literal(wXt[a]);
         else
            push(wXt[a]);
      }
      break;
   case IMMEDIATE:
      wNow[nWords - 1] = 1;
      break;
   case FORGET:
      forget();
      break;
   case SAYQ:
      if (compiling)
         commaText(DOTQ);
      else
      {
         a = readTo(34);
         while (a < lp)
         {
            emitChar(line[a]);
            a++;
         }
         skipEnd();
      }
      break;
   case SQ:
      stringWord();
      break;
   case PAREN:
      readTo(')');
      skipEnd();
      break;
   case BACKSLASH:
      while (line[lp] != 0)
         lp++;
      break;
   case LBRACKET:
      compiling = false;
      break;
   case RBRACKET:
      compiling = true;
      break;
   case LITERAL:
      literal(pop());
      break;
   case POSTPONE:
      a = nextWord();
      if (a >= 0)
      {
         if (wNow[a] == 0)
         {
            literal(wXt[a]);
            comma(COMMA);
         }
         else
            comma(wXt[a]);
      }
      break;
   case CHAR:
   case BCHAR:
      if (!readWord())
         fail(" a character is missing");
      else if (op == BCHAR)
         literal(line[lp - 1]);
      else
         push(line[lp - 1]);
      break;
   case DOES:
      comma(XDOES);
      comma(EXIT);
      break;
   case DOTR:
      a = pop();
      b = pop();
      spacesOut(a - digits(b));
      printNumber(b);
      break;
   case FILL:
      a = pop();
      b = pop();
      fill(pop(), b, a);
      break;
   case BYE:
      quit = true;
      break;
   default:                    // ABORT
      fail(" aborted");
   }
}

// ------------------------------------------------------------- the machine

// Runs the word xt. The stack's top is st[s - 1]; s, the return stack's r
// and the place ip of the next operation are locals, which the compiler
// keeps in registers.
void run(int xt)
{
   int s = sp;
   int r = BOTTOM;
   int ip = 4;
   int tick = 0;
   int w = 0;
   int a = 0;
   mem[4] = xt;
   mem[5] = HALT;
   mem[7] = EXIT;
   while (!failed)
   {
      w = mem[ip & 4095];
      ip++;
      if (w >= PRIMS)          // a word of the program: its cells are next
      {
         if (r >= DEPTH)
            fail(" return stack full");
         rs[r] = ip;
         r++;
         ip = w;
         tick++;
      }
      else if (w >= HALT || w < 0)
      {
         sp = s;
         if (w == HALT)
            return;
         if (w == XDOES)       // the last word made does what follows
            mem[wXt[nWords - 1] + 1] = ip + 1;
         else if (w == DOTQ || w == SLIT)
         {
            a = mem[ip & 4095];
            ip++;
            if (w == DOTQ)
               typeText(ip * 4, a);
            else
            {
               push(ip * 4);
               push(a);
            }
            ip += (a + 3) >> 2;
         }
         else
            slow(w);
         s = sp;
      }
      else if (s < needs[w])
         fail(" stack empty");
      else if (s > DEPTH)
         fail(" stack full");
      else if (w < MUL)
      {
         if (w < FETCH)
         {
            switch (w)
            {
            case EXIT:
               r--;
               ip = rs[r];
               if (r < BOTTOM)
                  fail(" return stack empty");
               break;
            case LIT:
               st[s] = mem[ip & 4095];
               s++;
               ip++;
               break;
            case DUP:
               st[s] = st[s - 1];
               s++;
               break;
            case DROP:
               s--;
               break;
            case SWAP:
               a = st[s - 1];
               st[s - 1] = st[s - 2];
               st[s - 2] = a;
               break;
            case OVER:
               st[s] = st[s - 2];
               s++;
               break;
            case ADD:
               s--;
               st[s - 1] += st[s];
               break;
            default:           // SUB
               s--;
               st[s - 1] -= st[s];
            }
         }
         else
         {
            switch (w)
            {
            case FETCH:
               st[s - 1] = cellAt(st[s - 1]);
               break;
            case STORE:
               s -= 2;
               setCell(st[s + 1], st[s]);
               break;
            case BRANCH:
               ip = mem[ip & 4095];
               tick++;
               break;
            case ZBRANCH:
               s--;
               if (st[s] == 0)
               {
                  ip = mem[ip & 4095];
                  tick++;
               }
               else
                  ip++;
               break;
            case XLOOP:
               tick++;
               a = rs[r - 1] + 1;
               rs[r - 1] = a;
               if (a != rs[r - 2])
                  ip = mem[ip & 4095];
               else
               {
                  r -= 2;
                  ip++;
               }
               break;
            case XI:
               st[s] = rs[r - 1];
               s++;
               break;
            case EQ:
               s--;
               st[s - 1] = st[s - 1] == st[s] ? -1 : 0;
               break;
            default:           // LT
               s--;
               st[s - 1] = st[s - 1] < st[s] ? -1 : 0;
            }
         }
      }
      else if (w < DIV)
      {
         if (w < OR)
         {
            switch (w)
            {
            case MUL:
               s--;
               st[s - 1] *= st[s];
               break;
            case GT:
               s--;
               st[s - 1] = st[s - 1] > st[s] ? -1 : 0;
               break;
            case INC:
               st[s - 1]++;
               break;
            case DEC:
               st[s - 1]--;
               break;
            case TOR:
               s--;
               if (r >= DEPTH)
                  fail(" return stack full");
               rs[r] = st[s];
               r++;
               break;
            case FROMR:
               r--;
               if (r < BOTTOM)
                  fail(" return stack empty");
               st[s] = rs[r];
               s++;
               break;
            case ZEQ:
               st[s - 1] = st[s - 1] == 0 ? -1 : 0;
               break;
            default:           // AND
               s--;
               st[s - 1] = st[s - 1] & st[s];
            }
         }
         else
         {
            switch (w)
            {
            case OR:
               s--;
               st[s - 1] = st[s - 1] | st[s];
               break;
            case ROT:
               a = st[s - 3];
               st[s - 3] = st[s - 2];
               st[s - 2] = st[s - 1];
               st[s - 1] = a;
               break;
            case CFETCH:
               st[s - 1] = byteAt(st[s - 1]);
               break;
            case CSTORE:
               s -= 2;
               setByte(st[s + 1], st[s]);
               break;
            case XPLOOP:
            {
               // ends when the index crosses the limit, either way
               tick++;
               s--;
               int before = rs[r - 1] - rs[r - 2];
               int after = before + st[s];
               rs[r - 1] += st[s];
               if ((before < 0) == (after < 0))
                  ip = mem[ip & 4095];
               else
               {
                  r -= 2;
                  ip++;
               }
               break;
            }
            case XDO:
               s -= 2;
               if (r >= DEPTH)
                  fail(" return stack full");
               rs[r] = st[s];
               rs[r + 1] = st[s + 1];
               r += 2;
               break;
            case XQDO:
               s -= 2;
               if (r >= DEPTH)
                  fail(" return stack full");
               if (st[s] == st[s + 1])
                  ip = mem[ip & 4095];
               else
               {
                  rs[r] = st[s];
                  rs[r + 1] = st[s + 1];
                  r += 2;
                  ip++;
               }
               break;
            default:           // DOVAR: the address of the data, then DOES>
               st[s] = ip * 4 + 4;
               s++;
               ip = mem[ip & 4095];
               if (ip == 0)
               {
                  r--;
                  ip = rs[r];
                  if (r < BOTTOM)
                     fail(" return stack empty");
               }
            }
         }
      }
      else if (w < NIP)
      {
         switch (w)
         {
         case NEG:
            st[s - 1] = 0 - st[s - 1];
            break;
         case ABS:
            if (st[s - 1] < 0)
               st[s - 1] = 0 - st[s - 1];
            break;
         case TWICE:
            st[s - 1] = st[s - 1] << 1;
            break;
         case HALF:
            st[s - 1] = st[s - 1] >> 1;
            break;
         case INVERT:
            st[s - 1] = ~st[s - 1];
            break;
         case ZLT:
            st[s - 1] = st[s - 1] < 0 ? -1 : 0;
            break;
         default:
            s--;
            st[s - 1] = operation(w, st[s - 1], st[s]);
         }
      }
      else if (w < RFETCH)
      {
         switch (w)
         {
         case NIP:
            s--;
            st[s - 1] = st[s];
            break;
         case TUCK:
            st[s] = st[s - 1];
            st[s - 1] = st[s - 2];
            st[s - 2] = st[s];
            s++;
            break;
         case MROT:
            a = st[s - 1];
            st[s - 1] = st[s - 2];
            st[s - 2] = st[s - 3];
            st[s - 3] = a;
            break;
         case DUP2:
            st[s] = st[s - 2];
            st[s + 1] = st[s - 1];
            s += 2;
            break;
         case DROP2:
            s -= 2;
            break;
         case QDUP:
            if (st[s - 1] != 0)
            {
               st[s] = st[s - 1];
               s++;
            }
            break;
         default:              // PICK
            a = st[s - 1];
            if (a < 0 || a > s - 2 - BOTTOM)
               fail(" stack empty");
            else
               st[s - 1] = st[s - 2 - a];
         }
      }
      else
      {
         switch (w)
         {
         case RFETCH:
            st[s] = rs[r - 1];
            s++;
            break;
         case PSTORE:
            s -= 2;
            setCell(st[s + 1], cellAt(st[s + 1]) + st[s]);
            break;
         case XJ:
            st[s] = rs[r - 3];
            s++;
            break;
         case UNLOOP:
            r -= 2;
            if (r < BOTTOM)
               fail(" return stack empty");
            break;
         case EXECUTE:
            s--;
            if (r >= DEPTH)
               fail(" return stack full");
            rs[r] = ip;
            r++;
            mem[6] = st[s];
            ip = 6;
            tick++;
            break;
         case DIVMOD:
            a = operation(MOD, st[s - 2], st[s - 1]);
            st[s - 1] = operation(DIV, st[s - 2], st[s - 1]);
            st[s - 2] = a;
            break;
         case MULDIV:
            s -= 2;
            st[s - 1] = operation(DIV, st[s - 1] * st[s], st[s + 1]);
            break;
         case ULT:
            s--;
            st[s - 1] = below(st[s - 1], st[s]);
            break;
         default:              // XOF: in a CASE, whether this one
            s--;
            if (st[s - 1] == st[s])
            {
               s--;
               ip++;
            }
            else
               ip = mem[ip & 4095];
         }
      }
      if (tick > 4000)
      {
         tick = 0;
         if (breakKey() == 1)
            fail(" stopped");
      }
   }
}

// ------------------------------------------------------------- the prompt

// A definition that was not finished goes, the stack is emptied
void recover()
{
   if (hidden)
   {
      nWords--;
      nameEnd = wName[nWords];
      here = wXt[nWords] * 4;
   }
   hidden = false;
   compiling = false;
   leaves = 0;
   base = 10;
   sp = BOTTOM;
}

// the line in line[]; false if it stopped on an error
bool interpret()
{
   failed = false;
   lp = 0;
   while (!failed && readWord())
   {
      int w = find();
      if (w >= 0)
      {
         if (compiling && wNow[w] == 0)
            comma(wXt[w]);
         else
            run(wXt[w]);
      }
      else if (isNumber())
      {
         if (compiling)
            literal(number);
         else
            push(number);
      }
      else
      {
         print(name);
         fail(" ?");
      }
   }
   if (failed)
   {
      recover();
      return false;
   }
   return true;
}

// the lines of a demo program
bool loadDemo(int n)
{
   int at = 0;
   int k = 0;
   int c = demoChar(n, 0);
   if (c == 0)
      print("no such program");
   while (c != 0)
   {
      if (c == 10)
      {
         line[k] = 0;
         k = 0;
         if (!interpret())
            return false;
      }
      else if (k < 126)
      {
         line[k] = c;
         k++;
      }
      at++;
      c = demoChar(n, at);
   }
   return true;
}

void readLine()
{
   int n = 0;
   while (true)
   {
      int c = readChar();
      if (c == 10 && n == 0 && lastKey == 13)
      {
         lastKey = 0;          // the second character of an end of line
         continue;
      }
      lastKey = c;
      if (c == 13 || c == 10)
      {
         line[n] = 0;
         return;
      }
      if ((c == 8 || c == 127) && n > 0)
      {
         n--;
         emitChar(8);
         emitChar(' ');
         emitChar(8);
      }
      if (c >= 32 && c < 127 && n < 126)
      {
         line[n] = c;
         n++;
         emitChar(c);
      }
   }
}

// The names of the operations, in the order of Op. { stands for a quote and
// } for a backslash; the ones in parentheses can't be typed.
void primNames(char *list)
{
   int i = 0;
   int op = nWords;
   while (list[i] != 0)
   {
      int n = 0;
      hash = 5381;
      while (list[i] != ' ')
      {
         int c = list[i];
         if (c == '{')
            c = 34;
         if (c == '}')
            c = 92;
         name[n] = c;
         hash = hash * 33 + c;
         n++;
         i++;
      }
      name[n] = 0;
      i++;
      if (name[0] == '(' && n > 1)
         hash = 0;
      addWord(op);
      op++;
   }
}

// how many values each operation takes from the stack
void primNeeds(char *list)
{
   for (int i = 0; list[i] != 0; i++)
      needs[i] = BOTTOM + list[i] - '0';
}

void prelude(char *text)
{
   int i = 0;
   while (text[i] != 0)
   {
      line[i] = text[i];
      i++;
   }
   line[i] = 0;
   interpret();
}

void start()
{
   nWords = 0;
   nameEnd = 0;
   hidden = false;
   here = FIRST * 4;
   recover();
   primNames("EXIT (LIT) DUP DROP SWAP OVER + - @ ! (BRANCH) (0BRANCH) (LOOP) I = < ");
   primNames("* > 1+ 1- >R R> 0= AND OR ROT C@ C! (+LOOP) (DO) (?DO) (VAR) ");
   primNames("/ MOD NEGATE ABS MIN MAX 2* 2/ XOR INVERT LSHIFT RSHIFT <> <= >= 0< ");
   primNames("NIP TUCK -ROT 2DUP 2DROP ?DUP PICK R@ +! J UNLOOP EXECUTE /MOD */ U< (OF) ");
   primNames("(HALT) (.{) (S{) . U. .S EMIT CR SPACE SPACES TYPE KEY , C, HERE ALLOT ");
   primNames("CELLS ALIGN DEPTH BASE! TICKS MS WORDS LOAD ");
   primNames(": ; CREATE VARIABLE CONSTANT ' IMMEDIATE FORGET ");
   primNames("IF ELSE THEN BEGIN UNTIL AGAIN WHILE REPEAT DO ?DO LOOP +LOOP LEAVE RECURSE CASE OF ");
   primNames("ENDOF ENDCASE .{ S{ ( } [ ] LITERAL ['] POSTPONE CHAR [CHAR] DOES> (DOES) ABORT ");
   primNames(".R FILL BYE ");
   primNeeds("0011222212010022221110122312122022112211212222212232212020012322");
   for (int i = IF; i <= LBRACKET; i++)
      wNow[i] = 1;
   wNow[SEMI] = 1;
   wNow[LITERAL] = 1;
   wNow[BTICK] = 1;
   wNow[POSTPONE] = 1;
   wNow[BCHAR] = 1;
   wNow[DOES] = 1;
   prelude(": 0> 0 > ; : 0<> 0= 0= ; : CELL+ 4 + ; : CHAR+ 1+ ; : CHARS ; : TRUE -1 ; : FALSE 0 ; : BL 32 ;");
   prelude(": 2OVER 3 PICK 3 PICK ; : 2SWAP ROT >R ROT R> ; : HEX 16 BASE! ; : DECIMAL 10 BASE! ;");
   prelude(": ? @ . ; : COUNT DUP 1+ SWAP C@ ; : WITHIN OVER - >R - R> U< ; : ERASE 0 FILL ;");
}

void main()
{
   start();
   print("Forth - WORDS for its words, 1 LOAD to 8 LOAD for the demo programs");
   newLine();
   while (!quit)
   {
      readLine();
      emitChar(' ');
      loadNext = 0;
      bool ok = interpret();
      if (loadNext > 0 && ok)
      {
         newLine();
         ok = loadDemo(loadNext);
      }
      if (ok && !quit)
      {
         if (compiling)
            print(" ...");
         else
            print(" ok");
         newLine();
      }
   }
}
)EOF";

void setup()
{
  Serial.begin(115200);
  delay(1000);
  bindFunction((char *)"void", (char *)"emitChar", (char *)"int c", (void *)emitChar);
  bindFunction((char *)"int", (char *)"readChar", (char *)"", (void *)readChar);
  bindFunction((char *)"int", (char *)"breakKey", (char *)"", (void *)breakKey);
  bindFunction((char *)"int", (char *)"ticks", (char *)"", (void *)ticks);
  bindFunction((char *)"void", (char *)"waitMs", (char *)"int ms", (void *)waitMs);
  bindFunction((char *)"int", (char *)"demoChar", (char *)"int n,int i", (void *)demoChar);

  // compiling a script this long takes more memory than an ESP32 has inside
  if (ESP.getPsramSize() == 0) {
    Serial.println("This example needs a board with PSRAM, enabled in the Tools menu.");
    return;
  }
  Serial.println("Compiling...");
  uint32_t t = millis();
  ScriptExecutable exec = parseScript(script);
  if (!exec.isExeExists())
    return;
  Serial.printf("compiled in %u ms, %u bytes\r\n", (unsigned)(millis() - t), (unsigned)exec.exe.binary_size);
  exec.execute("main");
  Serial.println("bye");
}

void loop()
{
  delay(1000);
}
