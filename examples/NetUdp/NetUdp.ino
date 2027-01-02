// UDP from a script: every second the script broadcasts a numbered
// "hello" on port 4210 of the local network, and prints any datagram it
// receives on that port with its sender (two boards running this sketch
// see each other's). From a computer: `nc -u <board's address> 4210`.
//
// Network functions: netUdp(), netSendTo(), netRecv(), netRemoteIP(),
// netRemotePort() (script_net.h). The sketch switches the network on with
// #define USE_SCRIPT_NET before the library's include; the script asks for
// it with #include "net.h". ESP32 only. Wi-Fi and the compiler take
// more than the default 1.3 MB app partition: Tools > Partition Scheme >
// Huge APP (or any of 3 MB).
#include <WiFi.h>
#define USE_SCRIPT_NET // the network, for the scripts with #include "net.h"
#include "script_executable.h"
#include "binding.h"

const char *ssid = "your-ssid";
const char *password = "your-password";

char script[] = R"EOF(
#include "net.h"

uint8_t buf[128];
char hello[32];

void main()
{
   int u = netUdp(4210);
   int count = 0;
   while (true)
   {
      count++;
      int n = 0;
      hello[0] = 'h'; hello[1] = 'e'; hello[2] = 'l'; hello[3] = 'l'; hello[4] = 'o';
      hello[5] = ' '; hello[6] = '0' + count % 10; hello[7] = 0;
      netSendTo(u, "255.255.255.255", 4210, hello, 7);
      // a second of listening: what came, from whom
      n = netRecv(u, buf, 127, 1000);
      while (n > 0)
      {
         buf[n] = 0;
         printfln("%s:%d says %s", netRemoteIP(u), netRemotePort(u), buf);
         n = netRecv(u, buf, 127, 0);
      }
   }
}
)EOF";

void setup()
{
   Serial.begin(115200);
   WiFi.begin(ssid, password);
   while (WiFi.status() != WL_CONNECTED)
      delay(200);
   printf("Wi-Fi: %s\n", WiFi.localIP().toString().c_str());

   static ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
      exec.executeAsTask("main");
}

void loop() { delay(1000); }
