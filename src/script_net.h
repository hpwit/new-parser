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
//   int b = netConnectBegin("example.com", 443, 1);  // the same (1: TLS) made by a
//   while (netConnectStep(b, 50) == 0) { ... }    // task of its own, the script going
//                                                 // on: 1 made, 0 not yet, -1 no (closed)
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

#include <stddef.h>

#define SCRIPT_NET_MAX 8
#define SCRIPT_NET_CONNECT_TIMEOUT_MS 5000
#define SCRIPT_NET_TLS_TIMEOUT_MS 10000
// the stack of the task that makes a connection for netConnectBegin() (in
// the PSRAM where ESP-IDF allows it: script_net.cpp)
#ifndef SCRIPT_NET_CONNECT_STACK
#define SCRIPT_NET_CONNECT_STACK 8192
#endif

// room for a peer's address (a dotted IPv4 address, or a TLS server's name)
#define SCRIPT_NET_PEER_SIZE 48

struct executable;

// What does the network, under the net... functions (which keep each
// script's sockets): lwIP's sockets by default on the ESP32; a host whose
// network is not lwIP's to use (SolarOS's native modules: LiveScript) gives
// its own with scriptSetNetPort(), once, before any script runs. A
// connection is a number >= 0 of the port's; -1 is a failure. NULL for
// listen/accept: no TCP server (netListen() gives -1).
struct ScriptNetPort
{
    // a TCP connection (tls: verified TLS); peer gets the server's address
    int (*connect)(const char *host, int port, int tls, char *peer, int peerSize);
    int (*listen)(int port);
    // the next client within timeoutMs, -1 if none came
    int (*accept)(int server, int timeoutMs, char *peer, int peerSize, int *peerPort);
    int (*udp)(int localPort);
    // all the bytes sent, or -1
    int (*send)(int conn, int tls, const char *data, int len);
    // bytes received, 0 if none came within timeoutMs, -1 when closed; on
    // UDP, the sender in peer and *peerPort
    int (*recv)(int conn, int tls, char *buf, int max, int timeoutMs, char *peer, int peerSize, int *peerPort);
    int (*sendTo)(int conn, const char *host, int port, const char *data, int len);
    void (*close)(int conn);
    // the round trip in ms, -1 if no reply came within timeoutMs
    int (*ping)(const char *host, int timeoutMs);
    int (*ready)(void);
    void (*localIP)(char *out, int size);
    // Optional pair for hosts whose heap cannot hold an atomic lock.
    void (*lockSlots)() = NULL;
    void (*unlockSlots)() = NULL;
    // Optional: a connection made while the script goes on
    // (netConnectBegin(), netConnectStep()). connectBegin starts it and
    // gives a number for it, >= 0, which is not yet a connection's;
    // connectStep waits for it up to timeoutMs: 1 made (the connection in
    // *conn, its peer in peer), 0 not yet, -1 it failed; after 1 or -1 the
    // number is no longer used. connectDrop gives up one that is not made.
    // Without them netConnectBegin() makes the whole connection at once.
    int (*connectBegin)(const char *host, int port, int tls) = NULL;
    int (*connectStep)(int pending, int timeoutMs, int *conn, char *peer, int peerSize) = NULL;
    void (*connectDrop)(int pending) = NULL;
};
void scriptSetNetPort(const ScriptNetPort *port);

// Binds the net... functions, for every script. Nothing on a platform
// without lwIP: there the functions exist and fail (-1).
void registerNetworkBuiltins();
// The same functions, for the scripts that ask for them only, with the line
//    #include "net.h"
// (or <net.h>). A script without it does not have them: netConnect() is not
// found there, and it may name a function of its own so. After
// registerNetworkBuiltins(), before or after this call, every script has
// them and the line is accepted and changes nothing.
#define SCRIPT_NET_HEADER "net.h"
void registerNetworkHeader();

// Closes every socket of the script: main() returned, or the host is
// stopping it.
void scriptNetCloseAll(executable *ex);
// scriptNetCloseAll(), then frees the table: freeExecutable().
void scriptNetFree(executable *ex);

// How the library itself reaches the two functions above (when main()
// returns, when a script is stopped or freed): through these, which are NULL
// until a script asks for its first socket. A direct call would link this
// file's default port, and with it lwIP's sockets, TLS and ping (about
// 300 KB on an ESP32), into every sketch; this way only a sketch that calls
// registerNetworkBuiltins() carries them. A host calls the functions
// themselves.
extern void (*scriptNetCloseAllHook)(executable *ex);
extern void (*scriptNetFreeHook)(executable *ex);

#endif
