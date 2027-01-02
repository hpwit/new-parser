// A telnet chat server written as a script: `telnet <board's address>` from
// up to 4 computers, and what one types, the others see.
//
// The script uses the network functions of script_net.h: netListen(),
// netAccept(), netRecv(), netPrint(), netRemoteIP(), netClose(). The sketch
// connects the Wi-Fi and has the line #define USE_SCRIPT_NET before the
// library's include: the network is only in the sketches that ask for it.
// The script asks for it too, with #include "net.h".
// ESP32 only. Wi-Fi and the compiler take more than the default 1.3 MB app
// partition: Tools > Partition Scheme > Huge APP (or any of 3 MB).
#include <WiFi.h>
#define USE_SCRIPT_NET // the network, for the scripts with #include "net.h"
#include "script_executable.h"
#include "binding.h"

const char *ssid = "your-ssid";
const char *password = "your-password";

void scriptDelay(uint32_t ms) { delay(ms); }

char script[] = R"EOF(
#include "net.h"

external void delay(uint32_t ms);

int clients[4];
uint8_t line[128];

// what client `sender` typed, to every other client
void share(int sender, int n)
{
   line[n] = 0;
   for (int i = 0; i < 4; i++)
   {
      if (clients[i] >= 0 && i != sender)
      {
         netPrint(clients[i], netRemoteIP(clients[sender]));
         netPrint(clients[i], "> ");
         netSend(clients[i], line, n);
      }
   }
}

void main()
{
   for (int i = 0; i < 4; i++)
      clients[i] = -1;
   int server = netListen(23);
   printfln("chat: telnet %s", netLocalIP());
   while (true)
   {
      // a newcomer, if one is there
      int c = netAccept(server, 0);
      if (c >= 0)
      {
         int placed = 0;
         for (int i = 0; i < 4; i++)
         {
            if (placed == 0 && clients[i] < 0)
            {
               clients[i] = c;
               placed = 1;
               netPrint(c, "welcome to the chat\n");
               printfln("chat: %s joined", netRemoteIP(c));
            }
         }
         if (placed == 0)
         {
            netPrint(c, "the chat is full\n");
            netClose(c);
         }
      }
      // what each one typed
      for (int i = 0; i < 4; i++)
      {
         if (clients[i] >= 0)
         {
            int n = netRecv(clients[i], line, 127, 0);
            if (n > 0)
               share(i, n);
            if (n < 0)
            {
               printfln("chat: %s left", netRemoteIP(clients[i]));
               netClose(clients[i]);
               clients[i] = -1;
            }
         }
      }
      delay(20);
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

   bindFunction((char *)"void", (char *)"delay", (char *)"uint32_t", (void *)scriptDelay);
   static ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
      exec.executeAsTask("main");
}

void loop() { delay(1000); }
