// a bytecode interpreter: switch dispatch, a stack in an array
external void emit(int v);
enum Op { PUSH, LOAD, STORE, ADD, SUB, MUL, LESS, JZ, JMP, PRINT, HALT, MOD };
int code[] = {
   PUSH, 0, STORE, 0,               // s = 0
   PUSH, 0, STORE, 1,               // i = 0
   LOAD, 1, PUSH, 2000, LESS, JZ, 38,   // while (i < 2000)
   LOAD, 0, LOAD, 1, LOAD, 1, MUL, PUSH, 97, MOD, ADD, STORE, 0,  // s += i*i % 97
   LOAD, 1, PUSH, 1, ADD, STORE, 1, // i += 1
   JMP, 8, HALT,
   LOAD, 0, PRINT, HALT};
int stack[32];
int vars[8];
void run()
{
   int pc = 0;
   int sp = 0;
   while (true)
   {
      int op = code[pc];
      pc++;
      switch (op)
      {
      case PUSH:
         stack[sp] = code[pc];
         sp++;
         pc++;
         break;
      case LOAD:
         stack[sp] = vars[code[pc]];
         sp++;
         pc++;
         break;
      case STORE:
         sp--;
         vars[code[pc]] = stack[sp];
         pc++;
         break;
      case ADD:
         sp--;
         stack[sp - 1] += stack[sp];
         break;
      case SUB:
         sp--;
         stack[sp - 1] -= stack[sp];
         break;
      case MUL:
         sp--;
         stack[sp - 1] *= stack[sp];
         break;
      case MOD:
         sp--;
         stack[sp - 1] %= stack[sp];
         break;
      case LESS:
         sp--;
         stack[sp - 1] = stack[sp - 1] < stack[sp];
         break;
      case JZ:
         sp--;
         if (stack[sp] == 0)
            pc = code[pc];
         else
            pc++;
         break;
      case JMP:
         pc = code[pc];
         break;
      case PRINT:
         sp--;
         emit(stack[sp]);
         break;
      default:
         return;
      }
   }
}
void main()
{
   run();
}
