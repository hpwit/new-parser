#pragma once
#ifndef __SCRIPT_NET__
#define __SCRIPT_NET__
// The network for scripts: TCP, TLS, UDP, DNS and ping, through lwIP's
// sockets (ESP32: Arduino or ESP-IDF). Opt in: the sketch calls
// registerNetworkBuiltins() once, before compiling a script that uses them
// (each bound function's declaration takes memory during every compile).
// The network itself (Wi-Fi...) is the sketch's or the OS's: scripts only
// use it.
//
//   int s = netConnect("example.com", 80);        // TCP; -1: no
//   int t = netConnectTLS("example.com", 443);    // TLS, the server checked
//   int srv = netListen(23);                      // a TCP server
//   int c = netAccept(srv, 1000);                 // a client, up to 1 s; -1: none
//   int u = netUdp(4210);                         // UDP, on that local port (0: any)
//   netSend(s, buf, n); netPrint(s, "text");      // bytes sent, -1: error
//   int n = netRecv(s, buf, max, 2000);           // bytes, 0: none in 2 s, -1: closed
//   netSendTo(u, "192.168.1.20", 4210, buf, n);   // UDP
//   netRemoteIP(s), netRemotePort(s)              // the peer (UDP: the last sender)
//   netClose(s);
//   int ms = netPing("8.8.8.8", 1000);            // round trip in ms, -1: no reply
//   netReady(), netLocalIP()                      // an address, and which
//
// A socket is a number, like a task. At most SCRIPT_NET_MAX of a script are
// open at once; they are closed when main() returns, when the script is
// killed and before it is freed. The calls that take a socket get the
// script's _handle_ as a hidden last argument (the parser adds it, see
// addHandleFunction()), through which they find the script's sockets.
// Timeouts are in ms; 0 only looks.

#define SCRIPT_NET_MAX 8
#define SCRIPT_NET_CONNECT_TIMEOUT_MS 5000
#define SCRIPT_NET_TLS_TIMEOUT_MS 10000

struct executable;

// Binds the net... functions. Nothing on a platform without lwIP: there the
// functions exist and fail (-1).
void registerNetworkBuiltins();

// Closes every socket of the script: main() returned, or the host is
// stopping it.
void scriptNetCloseAll(executable *ex);
// scriptNetCloseAll(), then frees the table: freeExecutable().
void scriptNetFree(executable *ex);

#endif
