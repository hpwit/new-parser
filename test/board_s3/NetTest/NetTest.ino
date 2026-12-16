// The network for scripts (script_net.h) on a board with Wi-Fi. The Wi-Fi
// network is asked for on the serial port at start-up -- two lines, its
// name then its password -- so that it is in no file.
//
// Needs the internet for the ping, DNS, HTTP and HTTPS checks; the TCP and
// UDP checks talk to the board itself. Prints one "ok"/"FAIL" line per
// check, then "RESULT PASS" or "RESULT FAIL". Partition scheme: one with a
// 3 MB app.
#include <WiFi.h>
#include "esp_netif.h"
#include "lwip/inet.h"
#include "script_executable.h"
#include "script_net.h"
#include "binding.h"

void scriptDelay(uint32_t ms) { delay(ms); }

char netScript[] = R"EOF(
external void delay(uint32_t ms);
uint8_t buf[300];
int many[9];

// 1 when the first bytes of buf are those of text
int startsWith(char *text, int n)
{
   int i = 0;
   while (text[i] != 0)
   {
      if (i >= n)
         return 0;
      if (buf[i] != text[i])
         return 0;
      i++;
   }
   return 1;
}

int ready()
{
   return netReady();
}

int pingInternet()
{
   return netPing("8.8.8.8", 2000);
}

int pingNobody()
{
   return netPing("192.0.2.1", 500);   // TEST-NET-1: never answers
}

// GET / on s; 1 if the answer starts with HTTP/1.
int get(int s)
{
   if (s < 0)
      return -1;
   netPrint(s, "GET / HTTP/1.1\r\nHost: example.com\r\nConnection: close\r\n\r\n");
   int n = netRecv(s, buf, 64, 8000);
   int ok = startsWith("HTTP/1.", n);
   netClose(s);
   return ok;
}

int http()
{
   return get(netConnect("example.com", 80));
}

int https()
{
   return get(netConnectTLS("example.com", 443));
}

int badCertificate()
{
   return netConnectTLS("expired.badssl.com", 443);
}

int noHost()
{
   return netConnect("no-such-host.invalid", 80);
}

// a client and a server on the board (127.0.0.1: lwIP does not bring the
// board's own Wi-Fi address back to it), both ways, then the client closes
int tcpLoopback()
{
   int srv = netListen(5000);
   int c = netConnect("127.0.0.1", 5000);
   int a = netAccept(srv, 2000);
   if (srv < 0 || c < 0 || a < 0)
   {
      netClose(srv);
      netClose(c);
      netClose(a);
      return -1;
   }
   netPrint(c, "ping");
   int n = netRecv(a, buf, 64, 2000);
   if (n != 4 || startsWith("ping", n) == 0)
      return -2;
   netPrint(a, "pong!");
   n = netRecv(c, buf, 64, 2000);
   if (n != 5 || startsWith("pong!", n) == 0)
      return -3;
   netClose(c);
   n = netRecv(a, buf, 64, 2000);
   netClose(a);
   netClose(srv);
   if (n != -1)
      return -4;
   return 1;
}

// a datagram to the board itself (127.0.0.1); its sender is the board
int udpLoopback()
{
   int u = netUdp(5001);
   if (u < 0)
      return -1;
   netSendTo(u, "127.0.0.1", 5001, "udp!", 4);
   int n = netRecv(u, buf, 64, 2000);
   int ok = 1;
   if (netRemotePort(u) != 5001)
      ok = -3;
   if (n != 4 || startsWith("udp!", n) == 0)
      ok = -2;
   netClose(u);
   return ok;
}

// netRecv() with nothing coming: 0, after the timeout
int recvTimeout()
{
   int u = netUdp(0);
   int n = netRecv(u, buf, 64, 300);
   netClose(u);
   return n;
}

// 8 sockets at once, the ninth refused; and a closed socket is closed
int eightSockets()
{
   int opened = 0;
   for (int i = 0; i < 9; i++)
   {
      many[i] = netUdp(0);
      if (many[i] >= 0)
         opened++;
   }
   for (int i = 0; i < 9; i++)
      netClose(many[i]);
   if (netSendTo(many[0], "127.0.0.1", 9, "x", 1) != -1)
      return -1;
   return opened;
}

// main() leaves 3 sockets open: closed when it returns
int main()
{
   netUdp(0);
   netUdp(0);
   netListen(5002);
   return 3;
}
)EOF";

static int g_failed = 0;

static void check(bool ok, const char *what)
{
   printf("%s %s\n", ok ? "ok  " : "FAIL", what);
   if (!ok)
      g_failed++;
}

static String readLine(const char *prompt)
{
   printf("%s\n", prompt);
   String s;
   while (true)
   {
      while (!Serial.available())
         delay(10);
      char c = Serial.read();
      if (c == '\n')
         break;
      if (c != '\r')
         s += c;
   }
   return s;
}

void setup()
{
   Serial.begin(115200);
   delay(300);
   printf("START network test\n");
   String ssid = readLine("SSID?");
   String pass = readLine("PASSWORD?");
   WiFi.begin(ssid.c_str(), pass.c_str());
   for (int i = 0; i < 300 && WiFi.status() != WL_CONNECTED; i++)
      delay(100);
   pass = "";
   check(WiFi.status() == WL_CONNECTED, "Wi-Fi connected");

   bindFunction((char *)"void", (char *)"delay", (char *)"uint32_t", (void *)scriptDelay);
   registerNetworkBuiltins();
   static ScriptExecutable s = parseScript(netScript);
   check(s.isExeExists(), "the network script compiles and loads");
   if (!s.isExeExists())
   {
      printf("RESULT FAIL\n");
      return;
   }
   int32_t r = 0;
   // a network whose DNS server does not answer the board: 8.8.8.8 instead
   IPAddress probe;
   if (WiFi.hostByName("example.com", probe) != 1)
   {
      esp_netif_dns_info_t dns;
      memset(&dns, 0, sizeof(dns));
      dns.ip.type = ESP_IPADDR_TYPE_V4;
      dns.ip.u_addr.ip4.addr = ipaddr_addr("8.8.8.8");
      esp_netif_set_dns_info(esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"), ESP_NETIF_DNS_MAIN, &dns);
      printf("     the network's DNS server (%s) does not answer: 8.8.8.8 instead\n",
             WiFi.dnsIP(0).toString().c_str());
   }
   s.execute("ready", &r);
   check(r == 1, "netReady(): the board has an address");

   s.execute("pingInternet", &r);
   check(r >= 0, "netPing(8.8.8.8) answers");
   printf("     ping 8.8.8.8: %d ms\n", (int)r);
   uint32_t t0 = millis();
   s.execute("pingNobody", &r);
   check(r == -1 && millis() - t0 < 4000, "netPing() of an address that never answers: -1, in time");

   s.execute("http", &r);
   check(r == 1, "HTTP: DNS, netConnect(), GET, the answer starts with HTTP/1.");
   s.execute("https", &r);
   check(r == 1, "HTTPS: netConnectTLS(), GET, the answer starts with HTTP/1.");
   s.execute("badCertificate", &r);
   check(r == -1, "netConnectTLS() to a server whose certificate has expired: -1");
   s.execute("noHost", &r);
   check(r == -1, "netConnect() to a name that does not exist: -1");

   s.execute("tcpLoopback", &r);
   check(r == 1, "TCP on the board: listen, connect, accept, both ways, close seen as -1");
   if (r != 1)
      printf("     tcpLoopback %d\n", (int)r);
   s.execute("udpLoopback", &r);
   check(r == 1, "UDP to the board itself, the sender's port known");
   if (r != 1)
      printf("     udpLoopback %d\n", (int)r);
   t0 = millis();
   s.execute("recvTimeout", &r);
   uint32_t waited = millis() - t0;
   check(r == 0 && waited >= 250 && waited < 1500, "netRecv() with nothing coming: 0 after the timeout");

   s.execute("eightSockets", &r);
   check(r == 8, "8 sockets at once, the ninth refused, a closed one refused");

   s.execute("main", &r);
   check(r == 3, "main() opened 3 sockets...");
   s.execute("eightSockets", &r);
   check(r == 8, "...closed when it returned: 8 can be opened again");

   printf("RESULT %s\n", g_failed == 0 ? "PASS" : "FAIL");
}

void loop() { delay(1000); }
