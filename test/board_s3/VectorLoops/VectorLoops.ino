// Board check on an ESP32-S3 of the loops the compiler vectorizes
// (vectorize.cpp), printing START/RESULT: one script compiled twice, with
// and without the vector code (setLoopVectorize()), run both ways; the
// checksums must agree, and the times are printed. Covers the 16-bit
// copies (aligned and unaligned sources), byte loops with variable bounds
// and bodies without braces.
#include "script_executable.h"
#include "binding.h"
#include "vectorize.h"
#include "esp_timer.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static uint32_t sums[2][8];
static int64_t times[2][8];
static int pass = 0;

static int64_t t0;
static void startTimer() { t0 = esp_timer_get_time(); }
static void stopTimer(int k) { times[pass][k] = esp_timer_get_time() - t0; }
static void keep(int k, int sum) { sums[pass][k] = (uint32_t)sum; }

char script[] = R"EOF(
#define W 400
#define H 240
uint16_t pic[96000];
uint16_t sprite[4096];
uint8_t img[4, 400];
uint8_t out[400];
uint8_t mask[400];

// a 64x64 sprite drawn row by row at x, y
void blit(int x, int y)
{
   for (int j = 0; j < 64; j++)
   {
      int o = (y + j) * W + x;
      int p = j * 64;
      for (int i = 0; i < 64; i++)
         pic[o + i] = sprite[p + i];
   }
}

// a picture's rows copied one line down, the first and last columns kept
void scroll(int x0, int x1)
{
   for (int y = H - 1; y > 0; y--)
   {
      int o = y * W;
      int p = o - W;
      for (int x = x0; x < x1; x++)
         pic[o + x] = pic[p + x];
   }
}

void blur(int y, int x0, int x1)
{
   for (int x = x0; x < x1; x++)
      out[x] = (img[y, x - 1] & 63) + (img[y, x] & 63) + (img[y, x + 1] & 63);
}

void threshold(int n)
{
   for (int i = 0; i < n; i++)
      mask[i] = out[i] > 90;
}

int sumPic()
{
   int s = 0;
   for (int h = 0; h < W * H; h = h + 7)
      s = s + pic[h] * (h % 31 + 1);
   return s;
}

int sumBytes()
{
   int s = 0;
   for (int h = 0; h < 400; h++)
      s = s + (out[h] + 3 * mask[h]) * (h + 1);
   return s;
}

void main()
{
   for (int h = 0; h < 64 * 64; h++)
      sprite[h] = h * 977 + 3;
   for (int h = 0; h < 1600; h++)
      img[h] = (h * 37 + 11) % 251;
   for (int h = 0; h < W * H; h++)
      pic[h] = h;

   startTimer();
   for (int k = 0; k < 100; k++)
      blit((k * 13) % 300, (k * 7) % 170);
   stopTimer(0);
   keep(0, sumPic());

   startTimer();
   for (int k = 0; k < 100; k++)
      blit((k * 13) % 300 * 2 % 300 + 1, (k * 7) % 170);
   stopTimer(1);
   keep(1, sumPic());

   startTimer();
   for (int k = 0; k < 5; k++)
      scroll(1, W - 1);
   stopTimer(2);
   keep(2, sumPic());

   startTimer();
   for (int k = 0; k < 1000; k++)
   {
      blur(k % 4, 1 + k % 9, 399 - k % 5);
      threshold(400 - k % 7);
   }
   stopTimer(3);
   keep(3, sumBytes());
}
)EOF";

static const char *what[] = {
  "blit 64x64 x100, sprite rows on 16 bytes",
  "blit 64x64 x100, odd x (unaligned)",
  "scroll 400x240 x5",
  "blur + threshold 400 bytes x1000",
};

void setup()
{
  Serial.begin(115200);
  delay(1500);
  printf("START VectorLoops\n");
  bindFunction((char *)"void", (char *)"startTimer", NULL, (void *)startTimer);
  bindFunction((char *)"void", (char *)"stopTimer", (char *)"int k", (void *)stopTimer);
  bindFunction((char *)"void", (char *)"keep", (char *)"int k,int sum", (void *)keep);
  int bad = 0;
  for (pass = 0; pass < 2; pass++) {
    setLoopVectorize(pass == 1);
    ScriptExecutable exec = parseScript(script);
    if (!exec.isExeExists()) {
      printf("the script does not compile\n");
      bad++;
      break;
    }
    printf("%s: %u bytes of code\n", pass ? "vectorized" : "plain", (unsigned)exec.exe.binary_size);
    exec.execute("main");
  }
  for (int k = 0; k < 4; k++) {
    bool same = sums[0][k] == sums[1][k];
    bad += !same;
    printf("%-42s plain %7d us  vectorized %7d us  %s\n", what[k], (int)times[0][k], (int)times[1][k],
           same ? "same" : "DIFFERENT");
  }
  printf("RESULT %s\n", bad ? "FAIL" : "PASS");
}

void loop()
{
  delay(1000);
}
