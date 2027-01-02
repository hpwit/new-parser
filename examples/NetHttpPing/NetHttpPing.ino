// A web page over HTTP and over HTTPS, and a ping, from a script.
//
// netConnect() then netPrint() of the request and netRecv() of the answer
// until the server closes; netConnectTLS() does the same over TLS, the
// server's certificate checked against ESP-IDF's bundle of root
// certificates; netPing() gives the round trip in ms (script_net.h).
// The sketch switches the network on with #define USE_SCRIPT_NET before the
// library's include; the script asks for it with #include "net.h".
// ESP32 only. Wi-Fi and the compiler take more than the default 1.3 MB app
// partition: Tools > Partition Scheme > Huge APP (or any of 3 MB).
#include <WiFi.h>
#define USE_SCRIPT_NET // the network, for the scripts with #include "net.h"
#include "script_executable.h"
#include "binding.h"

const char *ssid = "your-ssid";
const char *password = "your-password";

char script[] = R"EOF(
#include "net.h"

uint8_t buf[257];

// the answer to GET / on socket s, its first 256 bytes printed
int get(int s, char *host)
{
   if (s < 0)
      return -1;
   netPrint(s, "GET / HTTP/1.1\nHost: ");
   netPrint(s, host);
   netPrint(s, "\nConnection: close\n\n");
   int total = 0;
   int n = netRecv(s, buf, 256, 5000);
   while (n > 0)
   {
      if (total == 0)
      {
         buf[n] = 0;
         printfln("%s", buf);
      }
      total = total + n;
      n = netRecv(s, buf, 256, 5000);
   }
   netClose(s);
   return total;
}

int main()
{
   printfln("address %s", netLocalIP());
   printfln("ping 8.8.8.8: %d ms", netPing("8.8.8.8", 1000));
   printfln("ping example.com: %d ms", netPing("example.com", 1000));
   printfln("http: %d bytes", get(netConnect("example.com", 80), "example.com"));
   printfln("https: %d bytes", get(netConnectTLS("example.com", 443), "example.com"));
   return 0;
}
)EOF";

void setup()
{
   Serial.begin(115200);
   WiFi.begin(ssid, password);
   while (WiFi.status() != WL_CONNECTED)
      delay(200);

   ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
      exec.execute("main");
}

void loop() { delay(1000); }
