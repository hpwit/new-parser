// the value of a comparison of floats (bool b = x > 2.0), and of && || over them, (x > 1.0) == 1
external void emit(int v);

float x_0=1.5;
float y_0=2.5;
uint32_t u_0=0xF0000000;
void t0()
{
   bool b = x_0 > 2.0;
   emit(b); b = x_0 < y_0;
   emit(b); b = x_0 >= 1.5;
   emit(b); b = x_0 <= 1.0;
   emit(b); b = x_0 == 1.5;
   emit(b); b = x_0 != 1.5;
   emit(b); int k = (x_0 < y_0) + 3;
   emit(k);
   emit(x_0 < y_0);
   emit((x_0 > y_0) | (y_0 > x_0)); b = x_0 > 1.0 && y_0 > 3.0;
   emit(b); b = x_0 > 1.0 || y_0 > 3.0;
   emit(b); b = !(x_0 > 2.0);
   emit(b); b = u_0 > 5;
   emit(b); float f = x_0 < y_0;
   emit((int)(f*10.0)); f = 2.0 * (x_0 < y_0) + 1.0;
   emit((int)(f*10.0)); f = (y_0 < x_0) ? 1.5 : 2.5;
   emit((int)(f*10.0)); int i = 3; b = i > 2.5;
   emit(b); b = i < x_0;
   emit(b);
}

int g_1(bool a, int b) { return a*10+b; }
bool le_1(float a, float b) { return a <= b; }
float x_1=1.5;
void t1()
{
   emit(g_1(x_1 > 1.0, x_1 < 1.0));
   emit(g_1(le_1(1.0, 2.0), le_1(2.0, 1.0))); bool a[3]; a[1] = x_1 > 1.0; a[2] = x_1 < 1.0;
   emit(a[1]);
   emit(a[2]); if ((x_1 > 1.0) == 1) emit(7); while (le_1(x_1, 3.0)) x_1 += 1.0;
   emit((int)(x_1*10.0));
}

struct S2 {float x; bool t; bool in(float a) { t = a < x; return a < x && a > 0.0; } };
S2 g_2;
void t2()
{
   g_2.x=2.0;
   emit(g_2.in(1.0));
   emit(g_2.t);
   emit(g_2.in(3.0));
   emit(g_2.t);
   emit(g_2.in(-1.0));
   emit(g_2.t);
}

bool big_3(float x) { return x > 2.0; }
void t3()
{
   if (big_3(1.5)) emit(1); else emit(0); if (big_3(2.5)) emit(1); else emit(0); if (!big_3(1.5)) emit(5); bool b = big_3(1.5);
   emit(b);
}

struct S4 {float x; bool big() { return x > 2.0; } };
S4 g_4;
void t4()
{
   g_4.x=1.5; if (g_4.big()) emit(2); else emit(3); g_4.x=3.0; if (g_4.big()) emit(2); else emit(3);
}

struct S5 {int x; bool big() { return x > 2; } };
S5 g_5;
void t5()
{
   g_5.x=1; if (g_5.big()) emit(2); else emit(3); g_5.x=3; if (g_5.big()) emit(2); else emit(3); if (!g_5.big()) emit(7); else emit(8); bool b=g_5.big();
   emit(b);
}

float x_6;
bool big_6() { return x_6 > 2.0; }
void t6()
{
   x_6=1.5; if (big_6()) emit(1); else emit(0); x_6=2.5; if (big_6()) emit(1); else emit(0);
}

struct S7 {float x; bool big() { if (x > 2.0) return true; return false; } };
S7 g_7;
void t7()
{
   g_7.x=1.5; if (g_7.big()) emit(2); else emit(3); g_7.x=3.0; if (g_7.big()) emit(2); else emit(3);
}

struct S8 {float x; bool big() { bool b = x > 2.0; return b; } float y() { return x*2.0; } };
S8 g_8;
void t8()
{
   g_8.x=1.5; if (g_8.big()) emit(2); else emit(3); g_8.x=3.0; if (g_8.big()) emit(2); else emit(3); if (g_8.y() > 5.0) emit(7); if (g_8.x > 2.0) emit(4);bool b = g_8.x > 2.0;
   emit(b); b = g_8.x > 9.0;
   emit(b);
}

float x_9=1.5;
float y_9=2.5;
void t9()
{
   bool b = x_9 > 1.0 && y_9 > 3.0;
   emit(b);
}

float x_10=1.5;
float y_10=2.5;
void t10()
{
   bool b = x_10 > 1.0 || y_10 > 3.0;
   emit(b); b = x_10 > 2.0 || y_10 > 3.0;
   emit(b);
}

float x_11=1.5;
float y_11=2.5;
void t11()
{
   int k = (x_11 > y_11) | (y_11 > x_11);
   emit(k);
}

float x_12=1.5;
float y_12=2.5;
void t12()
{
   if ((x_12 > 1.0) == 1) emit(7); else emit(8);
}

float x_13=1.5;
float y_13=2.5;
void t13()
{
   int k = (x_13 < y_13)+(x_13 < y_13)*2;
   emit(k); k = 5 - (x_13<y_13);
   emit(k);
}

float x_14=1.5;
float y_14=2.5;
int i_14=3;
void t14()
{
   bool b = x_14 > 1.0 && i_14 > 3;
   emit(b); b = i_14 > 2 && x_14 > 2.0;
   emit(b); b = i_14 > 2 && x_14 > 1.0;
   emit(b); if (x_14 > 1.0 && y_14 > 3.0) emit(1); else emit(0);
}

void main()
{
   t0();
   t1();
   t2();
   t3();
   t4();
   t5();
   t6();
   t7();
   t8();
   t9();
   t10();
   t11();
   t12();
   t13();
   t14();
}
