// << >> & | between integers in a float expression: the shift was dropped, & and | were done after the conversion
external void emit(int v);

float A_0(int i, int j) { return 1.0 / (float)((((i + j) * (i + j + 1)) >> 1) + i + 1); }
void t0()
{
   emit((int)(A_0(2,3)*100000.0));
}

float A_1(int i, int j) { return (float)((((i + j) * (i + j + 1)) >> 1)); }
void t1()
{
   emit((int)(A_1(2,3)*100.0));
}

float A_2(int i, int j) { return (float)((i*j) >> 1); }
void t2()
{
   emit((int)(A_2(5,3)*100.0));
}

void t3()
{
   int a=13; float f = a >> 1;
   emit((int)(f*10.0)); f = a << 1;
   emit((int)(f*10.0)); f = (a & 6);
   emit((int)(f*10.0)); f = a | 2;
   emit((int)(f)); f = a % 4;
   emit((int)(f)); f = ~a;
   emit((int)(f));
}

void t4()
{
   int a=13;
   emit((int)((float)(a >> 1)*10.0));
   emit((int)((float)(a << 1)*10.0));
}

void t5()
{
   int a=13;
   emit((int)((float)(a & 6)*10.0));
   emit((int)((float)(a | 2)*10.0));
   emit((int)((float)(a % 4)*10.0));
}

void t6()
{
   int a=13; float g=0.5; float f = g * (a >> 1);
   emit((int)(f*100.0)); f = g + (a>>2);
   emit((int)(f*10.0));
}

uint32_t u_7=0xF0000000;
int s_7=-8;
void t7()
{
   emit((int)(u_7) >> 4);
   emit((uint32_t)(s_7) >> 28);
   emit((u_7 >> 4) >> 2);
   emit((s_7 << (u_7 >> 28)) >> 2);
   emit((u_7 + s_7) >> 28);
   emit((u_7 & s_7) >> 28);
   emit((s_7 | 1) >> 1); float f = u_7 >> 28;
   emit((int)(f)); f = (int)(u_7) >> 28;
   emit((int)(f));
   emit((int)((float)(s_7 >> 1))); f = s_7 >> 1;
   emit((int)(f)); f = 2.0 * (s_7 >> 1) + (s_7 & 12);
   emit((int)(f)); if (f > (s_7 >> 2)) emit(1); else emit(0);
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
}
