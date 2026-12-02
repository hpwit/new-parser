// byte array, strided stores, nested while
external void emit(int v);
uint8_t composite[8192];
int sieve()
{
   int count = 0;
   for (int i = 0; i < 8192; i++)
      composite[i] = 0;
   for (int i = 2; i < 8192; i++)
   {
      if (composite[i] == 0)
      {
         count++;
         for (int j = i + i; j < 8192; j += i)
            composite[j] = 1;
      }
   }
   return count;
}
void main()
{
   for (int k = 0; k < 4; k++)
      emit(sieve());
}
