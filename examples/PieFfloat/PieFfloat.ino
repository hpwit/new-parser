// Numbers with a point in the ESP32-S3's vector instructions (PIE).
//
// vffloat is 8 numbers with a point, written like a float: the compiler
// does the scaling. Each is 16 bits, 256 for 1: from -128 to 127.996 in
// steps of 1/256 (an ffloat, the script's own number with a point, is 32
// bits: about 32768 either way, in steps of 1/65536). A vffloat parameter
// is 8 numbers of an s_int array that holds 256 times each value; an ffloat
// parameter is a plain number, the same for the 8.
//
// Three computations in a script, each also written as a plain loop on
// ffloat arrays: the results are compared and timed. They differ by the
// precision only.
//
// For an ESP32-S3 (the other chips do not have these instructions).
//
// What the script printed on an ESP32-S3 (the times change from board to
// board):
//
//   v * v / 2 - v / 4 + 2: plain ffloat   87 us, vffloat   9 us; largest difference 0.002502
//   a fade between two:    plain ffloat  112 us, vffloat   8 us; largest difference 0.006836
//   the highest:           plain ffloat   31 us, vffloat   6 us; largest difference 0.000000
//      v = -4.000000: ffloat 11.000000, vffloat 11.000000
//      v = -2.414062: ffloat 5.517365, vffloat 5.515625
//      v = -0.832031: ffloat 2.554138, vffloat 2.554688
//      v = 0.750000: ffloat 2.093750, vffloat 2.093750
//      v = 2.332031: ffloat 4.136169, vffloat 4.136719
//      v = 3.914062: ffloat 8.681427, vffloat 8.679688

#include "script_executable.h"
#include "binding.h"

// what the script asks of the sketch: the time
uint32_t scriptMicros()
{
   return micros();
}

char script[] = R"EOF(
#define N 1024

s_int x[N];              // for the vector functions: 256 times each value
s_int y[N];
s_int out[N];
ffloat px[N];            // the same numbers for the plain loops
ffloat py[N];
ffloat pout[N];

// ------------------------------------------------- with vffloat, 8 at a time
// a curve: v * v / 2 - v / 4 + 2
vector void curve(vffloat v, vffloat result)
{
   result = v * v * 0.5 - v * 0.25 + 2;
}

// from q (k = 0) to p (k = 1)
vector void fade(vffloat p, vffloat q, vffloat result, ffloat k)
{
   result = p * k + q * (1 - k);
}

// the highest
vector ffloat highest(vffloat v)
{
   static vffloat best = -128;
   best = vmax(best, v);
   return hmax(best);
}

// ------------------------------------------- the same with ffloat, one by one
void curvePlain()
{
   for (int i = 0; i < N; i++)
   {
      ffloat v = px[i];
      pout[i] = v * v * 0.5 - v * 0.25 + 2;
   }
}

void fadePlain(ffloat k)
{
   ffloat rest = 1 - k;
   for (int i = 0; i < N; i++)
   {
      pout[i] = px[i] * k + py[i] * rest;
   }
}

ffloat highestPlain()
{
   ffloat best = -128;
   for (int i = 0; i < N; i++)
   {
      if (px[i] > best)
      {
         best = px[i];
      }
   }
   return best;
}

// a number with a point as the s_int arrays hold it: 256 times its value
int toArray(ffloat v)
{
   ffloat scaled = v * 256;
   int whole = scaled;
   return whole;
}

// and back
ffloat fromArray(int held)
{
   ffloat v = held;
   return v / 256;
}

// the largest difference between out (vffloat) and pout (ffloat)
ffloat furthest()
{
   ffloat worst = 0;
   for (int i = 0; i < N; i++)
   {
      ffloat d = fromArray(out[i]) - pout[i];
      if (d < 0)
      {
         d = 0 - d;
      }
      if (d > worst)
      {
         worst = d;
      }
   }
   return worst;
}

void show(char *what, uint32_t plain, uint32_t pie, ffloat difference)
{
   float d = difference;
   printfln("%s plain ffloat %4d us, vffloat %3d us; largest difference %f", what, plain / 100, pie / 100, d);
}

int main()
{
   // numbers from -4 to 4, and from -1 to 1: the s_int arrays keep them to
   // 1/256, and the plain loops start from the same
   for (int i = 0; i < N; i++)
   {
      ffloat v = i % 97;
      v = v / 12 - 4;
      ffloat w = (i * 7) % 53;
      w = w / 26 - 1;
      x[i] = toArray(v);
      y[i] = toArray(w);
      px[i] = fromArray(x[i]);
      py[i] = fromArray(y[i]);
   }

   uint32_t t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      curvePlain();
   }
   uint32_t t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      vloop(N, curve, x, out);
   }
   uint32_t t2 = micros();
   show("v * v / 2 - v / 4 + 2:", t1 - t0, t2 - t1, furthest());

   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      fadePlain(0.375);
   }
   t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      vloop(N, fade, x, y, out, 0.375);
   }
   t2 = micros();
   show("a fade between two:   ", t1 - t0, t2 - t1, furthest());

   ffloat h1 = 0;
   ffloat h2 = 0;
   t0 = micros();
   for (int r = 0; r < 100; r++)
   {
      h1 = highestPlain();
   }
   t1 = micros();
   for (int r = 0; r < 100; r++)
   {
      h2 = vloop(N, highest, x);
   }
   t2 = micros();
   show("the highest:          ", t1 - t0, t2 - t1, h1 - h2);

   // a few values of the curve, both ways
   vloop(N, curve, x, out);
   curvePlain();
   for (int i = 0; i < 97; i = i + 19)
   {
      float v = px[i];
      float one = pout[i];
      float two = fromArray(out[i]);
      printfln("   v = %f: ffloat %f, vffloat %f", v, one, two);
   }
   return 0;
}
)EOF";

void setup()
{
   Serial.begin(115200);
#if !CONFIG_IDF_TARGET_ESP32S3
   Serial.println("This example is for an ESP32-S3: its script uses that chip's vector instructions (PIE).");
   return;
#endif

   bindFunction((char *)"uint32_t", (char *)"micros", NULL, (void *)scriptMicros);

   static ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
   {
      exec.execute("main");
   }
   else
   {
      showCompileError();
   }
}

void loop()
{
}
