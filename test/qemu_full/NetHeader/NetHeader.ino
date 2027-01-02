// Full-system check, printing START/RESULT for run.sh: with the line
// #define USE_SCRIPT_NET before the library's include, a script that has
// #include "net.h" has the net... functions, and a script without that line
// does not: it does not compile when it calls one, and may give the name to a
// function of its own. The network here is a port of the sketch's own that
// only counts: no Wi-Fi.
#define USE_SCRIPT_NET
#include "script_executable.h"
#include "binding.h"

static int opened = 0, closed = 0;
static bool isOpen[32];
static int result = 0;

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

// with the line: the network
char withLine[] = R"EOF(
#include "net.h"

void main()
{
   int a = netConnect("a", 1);
   int b = netConnect("b", 2);
   result = netReady() * 10 + (a >= 0) + (b >= 0);
}
)EOF";

// the other way of writing it
char withBrackets[] = R"EOF(
#include <net.h>

void main()
{
   result = netReady() + 40;
}
)EOF";

// without the line: netConnect() is not there
char withoutLine[] = R"EOF(
void main()
{
   int a = netConnect("a", 1);
}
)EOF";

// without the line: the name is free for the script
char ownFunction[] = R"EOF(
int netConnect(int a)
{
   return a * 3;
}

void main()
{
   result = netConnect(7);
}
)EOF";

// a header the sketch does not have
char otherHeader[] = R"EOF(
#include "leds.h"

void main()
{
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
   bindVariable((char *)"int", (char *)"result", NULL, &result);

   {
      ScriptExecutable exec = parseScript(withLine);
      check("a script with #include \"net.h\" compiles", exec.isExeExists());
      if (exec.isExeExists())
         exec.execute("main");
      else
         showCompileError();
      printf("with the line: result %d, %d opened, %d closed\n", result, opened, closed);
      check("it used the network: two sockets, closed when main() returned", result == 12 && opened == 2 && closed == 2);
   }
   {
      result = 0;
      ScriptExecutable exec = parseScript(withBrackets);
      check("a script with #include <net.h> compiles", exec.isExeExists());
      if (exec.isExeExists())
         exec.execute("main");
      check("it used the network", result == 41);
   }
   {
      ScriptExecutable exec = parseScript(withoutLine);
      const char *message = lastCompileError().message;
      printf("without the line: %s\n", exec.isExeExists() ? "compiled" : message);
      check("a script without the line does not have netConnect()", !exec.isExeExists());
      check("the error says which line to add", !exec.isExeExists() && strstr(message, "#include \"net.h\"") != NULL);
   }
   {
      result = 0;
      ScriptExecutable exec = parseScript(ownFunction);
      check("without the line, a script's own netConnect() compiles", exec.isExeExists());
      if (exec.isExeExists())
         exec.execute("main");
      else
         showCompileError();
      check("and it is the one called: no socket opened", result == 21 && opened == 2);
   }
   {
      ScriptExecutable exec = parseScript(otherHeader);
      const char *message = lastCompileError().message;
      printf("another header: %s\n", exec.isExeExists() ? "compiled" : message);
      check("a header the sketch does not have is an error that names the ones it has",
            !exec.isExeExists() && strstr(message, "\"net.h\"") != NULL);
   }

   printf("RESULT %s\n", ok ? "PASS" : "FAIL");
}

void loop()
{
   delay(1000);
}
