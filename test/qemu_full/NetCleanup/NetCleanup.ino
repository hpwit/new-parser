// Full-system check, printing START/RESULT for run.sh: the library closes a
// script's sockets when main() returns, when the script's task is killed and
// when the script is freed -- through scriptNetCloseAllHook and
// scriptNetFreeHook (script_net.h), which are empty until a script asks for
// its first socket, so that a sketch without the network links none of it.
// The network here is a port of the sketch's own that only counts: no Wi-Fi.
#include "script_executable.h"
#include "script_net.h"
#include "binding.h"

static int opened = 0, closed = 0;
static bool isOpen[32];

static int fakeConnect(const char *host, int port, int tls, char *peer, int peerSize)
{
   if (opened >= 32)
      return -1;
   snprintf(peer, peerSize, "10.0.0.%d", opened);
   isOpen[opened] = true;
   return opened++;
}
static void fakeClose(int conn)
{
   if (conn >= 0 && conn < 32 && isOpen[conn])
   {
      isOpen[conn] = false;
      closed++;
   }
}
static int fakeUdp(int localPort) { return -1; }
static int fakeSend(int conn, int tls, const char *data, int len) { return len; }
static int fakeRecv(int conn, int tls, char *buf, int max, int timeoutMs, char *peer, int peerSize, int *peerPort) { return 0; }
static int fakeSendTo(int conn, const char *host, int port, const char *data, int len) { return len; }
static int fakePing(const char *host, int timeoutMs) { return -1; }
static int fakeReady() { return 1; }
static void fakeLocalIP(char *out, int size) { snprintf(out, size, "10.0.0.1"); }

static ScriptNetPort fakePort;

void scriptDelay(uint32_t ms) { delay(ms); }

char script[] = R"EOF(
external void delay(uint32_t ms);

// three opened, one closed by the script: two are left to the library
void main()
{
   int a = netConnect("a", 1);
   int b = netConnect("b", 2);
   int c = netConnect("c", 3);
   netClose(b);
}

// not main(): what it opens stays open after it returns
void leave()
{
   int a = netConnect("d", 4);
   int b = netConnect("e", 5);
}

void forever()
{
   int a = netConnect("f", 6);
   while (1)
      delay(10);
}
)EOF";

static bool ok = true;
static void check(const char *what, bool good)
{
   printf("%s: %s\n", good ? "ok" : "FAIL", what);
   if (!good)
      ok = false;
}

void setup()
{
   Serial.begin(115200);
   delay(1000);
   printf("START\n");

   fakePort.connect = fakeConnect;
   fakePort.udp = fakeUdp;
   fakePort.send = fakeSend;
   fakePort.recv = fakeRecv;
   fakePort.sendTo = fakeSendTo;
   fakePort.close = fakeClose;
   fakePort.ping = fakePing;
   fakePort.ready = fakeReady;
   fakePort.localIP = fakeLocalIP;
   scriptSetNetPort(&fakePort);
   registerNetworkBuiltins();
   bindFunction((char *)"void", (char *)"delay", (char *)"uint32_t ms", (void *)scriptDelay);

   {
      ScriptExecutable exec = parseScript(script);
      if (!exec.isExeExists())
      {
         showCompileError();
         printf("RESULT FAIL\n");
         return;
      }
      check("no socket yet: the two hooks are empty", scriptNetCloseAllHook == NULL && scriptNetFreeHook == NULL);

      exec.execute("main");
      printf("after main(): %d opened, %d closed\n", opened, closed);
      check("main() returned: its three sockets are closed", opened == 3 && closed == 3);
      check("a first socket set the two hooks", scriptNetCloseAllHook != NULL && scriptNetFreeHook != NULL);

      exec.executeOnly("leave");
      check("another function returned: its two sockets stay open", opened == 5 && closed == 3);

      exec.executeAsTask("forever");
      for (int i = 0; i < 200 && opened < 6; i++)
         delay(10);
      check("the task opened its socket", opened == 6 && closed == 3);
      exec.kill();
      printf("after kill(): %d opened, %d closed\n", opened, closed);
      check("the task was killed: every socket of the script is closed", closed == 6);

      exec.executeOnly("leave");
      check("two more opened", opened == 8 && closed == 6);
      exec.free();
      printf("after free(): %d opened, %d closed\n", opened, closed);
      check("the script was freed: its sockets are closed", closed == 8);
   }

   printf("RESULT %s\n", ok ? "PASS" : "FAIL");
}

void loop()
{
   delay(1000);
}
