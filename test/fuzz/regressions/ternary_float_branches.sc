// a branch of ?: that is an int in a float expression, or the other way
external void emit(int v);

int a_0=13;
void t0()
{
   float f = a_0 > 5 ? a_0 : 2;
   emit((int)(f));
}

int a_1=13;
void t1()
{
   float f = a_1 > 5 ? a_1 >> 1 : 2;
   emit((int)(f)); 
}

int a_2=13;
void t2()
{
   float f = a_2 > 5 ? a_2 + 1 : 2;
   emit((int)(f)); f = a_2 > 50 ? a_2 + 1 : a_2 * 2;
   emit((int)(f));
}

int a_3=13;
float x_3=2.5;
void t3()
{
   float f = x_3 > 2.0 ? a_3 + 1 : 2;
   emit((int)(f)); int i = x_3 > 2.0 ? a_3 >> 1 : 3;
   emit(i); f = a_3 > 5 ? x_3 : a_3;
   emit((int)(f*10.0)); f = a_3 < 5 ? x_3 : a_3;
   emit((int)(f*10.0));
}

void main()
{
   t0();
   t1();
   t2();
   t3();
}
