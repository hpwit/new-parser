// sizeof: types, variables, arrays and their elements, structures and their members, pointers, in constants, array sizes and #define.
// (the same text as the script)
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>
static void emit(int v) { printf("EMIT %d\n", v); }
typedef int16_t s_int;
#define main scriptMain
typedef struct small small;
struct small
{
   uint8_t a;
   int b;
};
typedef struct mixed mixed;
struct mixed
{
   uint8_t kind;
   s_int x, y;
   float f;
   uint32_t name;
   uint8_t end;
};
#define COUNT(t) (sizeof(t) / sizeof((t)[0]))
#define LENGTH(t) (sizeof(t) / sizeof(t[0]))
#define SIZE sizeof(struct small)
int numbers[7];
uint8_t bytes[5];
s_int table[3][4];
small things[6];
mixed one;
uint32_t names[3];
uint8_t copy[sizeof(small) * 2 + 1];
enum { WORDS = sizeof(numbers) / 4, HALF = WORDS / 2 };
enum Kind { FIRST = sizeof(table), SECOND };
int global = sizeof(table);

int inFunction(int *p, uint8_t *q, s_int k, small *s)
{
   s_int numbers[9];
   emit(sizeof(numbers));
   emit(4 + sizeof(*p) * 10 + sizeof(*q) * 100 + sizeof(k) * 1000);
   emit(sizeof(q[3]) + sizeof(p[k]) * 10);
   emit(sizeof(s->b) + sizeof(s->a) * 10 + sizeof(*s) * 100);
   return sizeof(numbers) / sizeof(numbers[0]);
}

void scriptMain()
{
   emit(sizeof(int) + sizeof(uint8_t) * 10 + sizeof(s_int) * 100 + sizeof(float) * 1000);
   emit(sizeof(uint16_t) + sizeof(int8_t) * 10 + sizeof(char) * 100 + sizeof(uint32_t) * 1000);
   emit(44);
   emit(sizeof(int[10]));
   emit(sizeof(small));
   emit(sizeof(struct mixed));
   emit(SIZE);
   emit(sizeof(numbers));
   emit(sizeof(bytes));
   emit(sizeof(table));
   emit(sizeof(table[0]));
   emit(sizeof(table[1][2]));
   emit(sizeof(things));
   emit(sizeof(things[2]));
   emit(sizeof(things[2].a) + sizeof(one.y) * 10 + sizeof(one.name) * 100);
   emit(sizeof(names));
   emit(sizeof(names[0]));
   emit(sizeof(copy));
   emit(WORDS * 100 + HALF * 10 + SECOND);
   emit(sizeof(WORDS) + sizeof(enum Kind) * 10);
   emit(global);
   emit(LENGTH(numbers) * 10 + LENGTH(names));
   emit(sizeof numbers / sizeof numbers[0]);
   int i = 2;
   emit(sizeof i + 1);
   emit(-sizeof(i) + i);
   emit(sizeof("hello"));
   for (int k = 0; k < sizeof(bytes); k++)
      bytes[k] = k;
   emit(bytes[sizeof(bytes) - 1]);
   switch (i * 2)
   {
   case sizeof(int):
      emit(77);
      break;
   default:
      emit(78);
   }
   emit(inFunction(numbers, bytes, 3, &things[0]));
}
#undef main
int main()
{
   scriptMain();
   printf("DONE\n");
   return 0;
}
