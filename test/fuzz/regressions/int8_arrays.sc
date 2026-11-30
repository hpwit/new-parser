// int8_t arrays in loops
external void emit(int v);
int8_t v[40];
int8_t w[40];
uint8_t u[40];
void main()
{
   for (int i = 0;
   i < 40;
   i++) { v[i] = i * 13 - 100;
   }
   for (int i = 0;
   i < 40;
   i++) w[i] = v[i];
   for (int i = 0;
   i < 40;
   i++) u[i] = v[i];
   int s = 0;
   for (int i = 0;
   i < 40;
   i++) s = s * 3 + w[i] + u[i];
   emit(s);
   for (int i = 0;
   i < 40;
   i++) w[i] = v[i] > 0;
   s = 0;
   for (int i = 0;
   i < 40;
   i++) s += w[i];
   emit(s);
}
