// The network for scripts: see script_net.h.
#include "script_net.h"
#include "asm_types.h"
#include "binding.h"
#include "runtime_functions.h"
#include <string.h>
#include <stdio.h>
#include <stdint.h>

#if (defined(ESP32) || defined(ARDUINO_ARCH_ESP32) || defined(ESP_PLATFORM)) && __has_include("lwip/sockets.h")
#define SCRIPT_NET_LWIP 1
#include "lwip/sockets.h"
#include "lwip/netdb.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#if __has_include("esp_tls.h")
#define SCRIPT_NET_TLS 1
#include "esp_tls.h"
#if __has_include("esp_crt_bundle.h")
#include "esp_crt_bundle.h"
#define SCRIPT_NET_CRT_BUNDLE 1
#endif
#endif
#if __has_include("ping/ping_sock.h")
#define SCRIPT_NET_PING 1
#include "ping/ping_sock.h"
#endif
#if __has_include("esp_netif.h")
#define SCRIPT_NET_NETIF 1
#include "esp_netif.h"
#endif
#endif

// _handle_ is the executable's address, or its ScriptExecutable's, whose
// only data member is the executable (asm_execute.cpp's fillHandleWord()).
static executable *executableOf(uint32_t handle) { return (executable *)(uintptr_t)handle; }

#ifdef SCRIPT_NET_LWIP

namespace
{
enum NetKind : uint8_t
{
    netFree,
    netTcp,
    netServer,
    netUdp,
    netTls,
};

struct NetSlot
{
    int fd = -1;
#ifdef SCRIPT_NET_TLS
    esp_tls_t *tls = NULL;
#endif
    NetKind kind = netFree;
    // a socket's number is generation * SCRIPT_NET_MAX + slot: a number of
    // a closed socket names no later one
    uint16_t generation = 0;
    // the peer: the TCP one, or the last UDP sender
    char peer[16] = "";
    int peerPort = 0;
};

struct ScriptNet
{
    portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
    NetSlot slots[SCRIPT_NET_MAX];
};
} // namespace

static ScriptNet *netOf(executable *ex, bool create)
{
    if (ex == NULL)
        return NULL;
    if (ex->net == NULL && create)
        ex->net = new ScriptNet();
    return (ScriptNet *)ex->net;
}

// A free slot, taken; its number in *id. NULL: all taken.
static NetSlot *takeSlot(ScriptNet *n, NetKind kind, int *id)
{
    NetSlot *s = NULL;
    portENTER_CRITICAL(&n->lock);
    for (int i = 0; i < SCRIPT_NET_MAX && s == NULL; i++)
        if (n->slots[i].kind == netFree)
        {
            s = &n->slots[i];
            s->kind = kind;
            s->generation++;
            s->fd = -1;
            s->peer[0] = 0;
            s->peerPort = 0;
            *id = s->generation * SCRIPT_NET_MAX + i;
        }
    portEXIT_CRITICAL(&n->lock);
    if (s == NULL)
        printf("net: %d sockets are open already\r\n", SCRIPT_NET_MAX);
    return s;
}

static NetSlot *slotOf(uint32_t handle, int id)
{
    ScriptNet *n = netOf(executableOf(handle), false);
    if (n == NULL || id < 0)
        return NULL;
    NetSlot *s = &n->slots[id % SCRIPT_NET_MAX];
    return s->kind != netFree && s->generation == (uint16_t)(id / SCRIPT_NET_MAX) ? s : NULL;
}

static void closeSlot(NetSlot *s)
{
#ifdef SCRIPT_NET_TLS
    if (s->tls != NULL)
    {
        esp_tls_conn_destroy(s->tls); // closes its socket too
        s->tls = NULL;
        s->fd = -1;
    }
#endif
    if (s->fd >= 0)
        close(s->fd);
    s->fd = -1;
    s->kind = netFree;
}

void scriptNetCloseAll(executable *ex)
{
    ScriptNet *n = netOf(ex, false);
    if (n == NULL)
        return;
    for (int i = 0; i < SCRIPT_NET_MAX; i++)
        if (n->slots[i].kind != netFree)
            closeSlot(&n->slots[i]);
}

void scriptNetFree(executable *ex)
{
    ScriptNet *n = netOf(ex, false);
    if (n == NULL)
        return;
    scriptNetCloseAll(ex);
    delete n;
    ex->net = NULL;
}

// host's IPv4 address (a name through DNS, or a dotted address)
static bool resolve(const char *host, struct in_addr *out)
{
    if (host == NULL || *host == 0)
        return false;
    if (inet_aton(host, out))
        return true;
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    struct addrinfo *res = NULL;
    int rc = getaddrinfo(host, NULL, &hints, &res);
    if (rc != 0 || res == NULL)
    {
        printf("net: %s: no such host\r\n", host);
        return false;
    }
    *out = ((struct sockaddr_in *)res->ai_addr)->sin_addr;
    freeaddrinfo(res);
    return true;
}

static void notePeer(NetSlot *s, const struct sockaddr_in *a)
{
    inet_ntoa_r(a->sin_addr, s->peer, sizeof(s->peer));
    s->peerPort = ntohs(a->sin_port);
}

// fd readable within timeoutMs (0: only looks)
static bool readable(int fd, int timeoutMs)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval tv;
    if (timeoutMs < 0)
        timeoutMs = 0;
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    return select(fd + 1, &set, NULL, NULL, &tv) > 0;
}

// netConnect(host, port): a TCP connection, -1 if none within 5 s
static int32_t artiNetConnect(char *host, int32_t port, uint32_t handle)
{
    ScriptNet *n = netOf(executableOf(handle), true);
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    if (n == NULL || !resolve(host, &a.sin_addr))
        return -1;
    int id = -1;
    NetSlot *s = takeSlot(n, netTcp, &id);
    if (s == NULL)
        return -1;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    bool ok = fd >= 0;
    if (ok)
    {
        // a connect that does not answer: given up after 5 s
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        int r = connect(fd, (struct sockaddr *)&a, sizeof(a));
        // in progress (or failed at once): the socket's own error says
        if (r != 0)
        {
            fd_set w;
            FD_ZERO(&w);
            FD_SET(fd, &w);
            struct timeval tv = {SCRIPT_NET_CONNECT_TIMEOUT_MS / 1000, 0};
            int err = 0;
            socklen_t len = sizeof(err);
            r = select(fd + 1, NULL, &w, NULL, &tv) > 0 && getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 &&
                        err == 0
                    ? 0
                    : -1;
        }
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) & ~O_NONBLOCK);
        ok = r == 0;
    }
    if (!ok)
    {
        printf("net: %s:%d: no connection\r\n", host, (int)port);
        if (fd >= 0)
            close(fd);
        s->kind = netFree;
        return -1;
    }
    s->fd = fd;
    notePeer(s, &a);
    return id;
}

// netConnectTLS(host, port): a TLS connection, the server's certificate
// checked against ESP-IDF's bundle of root certificates
static int32_t artiNetConnectTLS(char *host, int32_t port, uint32_t handle)
{
#ifdef SCRIPT_NET_TLS
    ScriptNet *n = netOf(executableOf(handle), true);
    if (n == NULL || host == NULL)
        return -1;
    int id = -1;
    NetSlot *s = takeSlot(n, netTls, &id);
    if (s == NULL)
        return -1;
    esp_tls_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.timeout_ms = SCRIPT_NET_TLS_TIMEOUT_MS;
#ifdef SCRIPT_NET_CRT_BUNDLE
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
#endif
    esp_tls_t *tls = esp_tls_init();
    if (tls == NULL || esp_tls_conn_new_sync(host, strlen(host), (int)port, &cfg, tls) != 1)
    {
        int code = 0, flags = 0; // flags: the certificate's, unused
        esp_tls_error_handle_t eh = NULL;
        if (tls != NULL && esp_tls_get_error_handle(tls, &eh) == ESP_OK && eh != NULL)
            esp_tls_get_and_clear_last_error(eh, &code, &flags);
        // the TLS layer's own error: -0x3000 (or -0x2700) is a certificate
        // the bundle does not trust, or one out of date
        printf("net: %s:%d: no TLS connection (error -0x%x)\r\n", host, (int)port,
               (unsigned)(code < 0 ? -code : code));
        if (tls != NULL)
            esp_tls_conn_destroy(tls);
        s->kind = netFree;
        return -1;
    }
    s->tls = tls;
    int fd = -1;
    esp_tls_get_conn_sockfd(tls, &fd);
    s->fd = fd;
    strncpy(s->peer, host, sizeof(s->peer) - 1);
    s->peer[sizeof(s->peer) - 1] = 0;
    s->peerPort = port;
    return id;
#else
    (void)host, (void)port, (void)handle;
    printf("net: no TLS in this build\r\n");
    return -1;
#endif
}

// netListen(port): a TCP server on every address
static int32_t artiNetListen(int32_t port, uint32_t handle)
{
    ScriptNet *n = netOf(executableOf(handle), true);
    int id = -1;
    NetSlot *s = n != NULL ? takeSlot(n, netServer, &id) : NULL;
    if (s == NULL)
        return -1;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    int yes = 1;
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (fd < 0 || setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) != 0 ||
        bind(fd, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(fd, 4) != 0)
    {
        printf("net: cannot listen on port %d\r\n", (int)port);
        if (fd >= 0)
            close(fd);
        s->kind = netFree;
        return -1;
    }
    s->fd = fd;
    return id;
}

// netAccept(server, timeoutMs): the next client, -1 if none came
static int32_t artiNetAccept(int32_t server, int32_t timeoutMs, uint32_t handle)
{
    NetSlot *srv = slotOf(handle, server);
    if (srv == NULL || srv->kind != netServer || !readable(srv->fd, timeoutMs))
        return -1;
    struct sockaddr_in a;
    socklen_t len = sizeof(a);
    int fd = accept(srv->fd, (struct sockaddr *)&a, &len);
    if (fd < 0)
        return -1;
    int id = -1;
    NetSlot *s = takeSlot(netOf(executableOf(handle), false), netTcp, &id);
    if (s == NULL)
    {
        close(fd);
        return -1;
    }
    s->fd = fd;
    notePeer(s, &a);
    return id;
}

// netUdp(localPort): a UDP socket (port 0: any)
static int32_t artiNetUdp(int32_t localPort, uint32_t handle)
{
    ScriptNet *n = netOf(executableOf(handle), true);
    int id = -1;
    NetSlot *s = n != NULL ? takeSlot(n, netUdp, &id) : NULL;
    if (s == NULL)
        return -1;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    int yes = 1;
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)localPort);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (fd < 0 || setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes)) != 0 ||
        bind(fd, (struct sockaddr *)&a, sizeof(a)) != 0)
    {
        printf("net: cannot open UDP port %d\r\n", (int)localPort);
        if (fd >= 0)
            close(fd);
        s->kind = netFree;
        return -1;
    }
    s->fd = fd;
    return id;
}

// netSend(s, data, len): bytes sent (all of them), -1 on an error
static int32_t artiNetSend(int32_t id, char *data, int32_t len, uint32_t handle)
{
    NetSlot *s = slotOf(handle, id);
    if (s == NULL || data == NULL || len < 0 || s->kind == netServer || s->kind == netUdp)
        return -1;
    int32_t done = 0;
    while (done < len)
    {
        int r;
#ifdef SCRIPT_NET_TLS
        if (s->kind == netTls)
            r = (int)esp_tls_conn_write(s->tls, data + done, (size_t)(len - done));
        else
#endif
            r = send(s->fd, data + done, (size_t)(len - done), 0);
        if (r <= 0)
            return -1;
        done += r;
    }
    return done;
}

static int32_t artiNetPrint(int32_t id, char *text, uint32_t handle)
{
    return text != NULL ? artiNetSend(id, text, (int32_t)strlen(text), handle) : -1;
}

// netRecv(s, buf, max, timeoutMs): bytes received, 0 if none came in time,
// -1 when the connection is closed (or an error)
static int32_t artiNetRecv(int32_t id, char *buf, int32_t max, int32_t timeoutMs, uint32_t handle)
{
    NetSlot *s = slotOf(handle, id);
    if (s == NULL || buf == NULL || max <= 0 || s->kind == netServer)
        return -1;
#ifdef SCRIPT_NET_TLS
    if (s->kind == netTls)
    {
        // what TLS has decrypted already, or the socket
        if (esp_tls_get_bytes_avail(s->tls) <= 0 && !readable(s->fd, timeoutMs))
            return 0;
        int r = (int)esp_tls_conn_read(s->tls, buf, (size_t)max);
        if (r == ESP_TLS_ERR_SSL_WANT_READ || r == ESP_TLS_ERR_SSL_WANT_WRITE)
            return 0;
        return r > 0 ? r : -1;
    }
#endif
    if (!readable(s->fd, timeoutMs))
        return 0;
    if (s->kind == netUdp)
    {
        struct sockaddr_in a;
        socklen_t len = sizeof(a);
        int r = recvfrom(s->fd, buf, (size_t)max, 0, (struct sockaddr *)&a, &len);
        if (r >= 0)
            notePeer(s, &a);
        return r >= 0 ? r : -1;
    }
    int r = recv(s->fd, buf, (size_t)max, 0);
    return r > 0 ? r : -1; // 0: the peer closed
}

// netSendTo(u, host, port, data, len): a UDP datagram
static int32_t artiNetSendTo(int32_t id, char *host, int32_t port, char *data, int32_t len, uint32_t handle)
{
    NetSlot *s = slotOf(handle, id);
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    if (s == NULL || s->kind != netUdp || data == NULL || len < 0 || !resolve(host, &a.sin_addr))
        return -1;
    int r = sendto(s->fd, data, (size_t)len, 0, (struct sockaddr *)&a, sizeof(a));
    return r >= 0 ? r : -1;
}

static char *artiNetRemoteIP(int32_t id, uint32_t handle)
{
    NetSlot *s = slotOf(handle, id);
    return s != NULL ? s->peer : (char *)"";
}

static int32_t artiNetRemotePort(int32_t id, uint32_t handle)
{
    NetSlot *s = slotOf(handle, id);
    return s != NULL ? s->peerPort : -1;
}

static void artiNetClose(int32_t id, uint32_t handle)
{
    NetSlot *s = slotOf(handle, id);
    if (s != NULL)
        closeSlot(s);
}

#ifdef SCRIPT_NET_PING
namespace
{
struct PingWait
{
    SemaphoreHandle_t done;
    volatile int32_t ms;
};
} // namespace

static void pingSuccess(esp_ping_handle_t hdl, void *arg)
{
    uint32_t t = 0;
    esp_ping_get_profile(hdl, ESP_PING_PROF_TIMEGAP, &t, sizeof(t));
    ((PingWait *)arg)->ms = (int32_t)t;
}

static void pingEnd(esp_ping_handle_t hdl, void *arg)
{
    (void)hdl;
    xSemaphoreGive(((PingWait *)arg)->done);
}
#endif

// netPing(host, timeoutMs): one echo request; the round trip in ms, -1 if
// no reply came in time
static int32_t artiNetPing(char *host, int32_t timeoutMs)
{
#ifdef SCRIPT_NET_PING
    struct in_addr in;
    if (!resolve(host, &in))
        return -1;
    PingWait wait = {xSemaphoreCreateBinary(), -1};
    if (wait.done == NULL)
        return -1;
    esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
    config.count = 1;
    config.timeout_ms = timeoutMs > 0 ? (uint32_t)timeoutMs : 1000;
    config.target_addr.type = IPADDR_TYPE_V4;
    inet_addr_to_ip4addr(ip_2_ip4(&config.target_addr), &in);
    esp_ping_callbacks_t cbs;
    memset(&cbs, 0, sizeof(cbs));
    cbs.cb_args = &wait;
    cbs.on_ping_success = pingSuccess;
    cbs.on_ping_end = pingEnd;
    esp_ping_handle_t ping = NULL;
    if (esp_ping_new_session(&config, &cbs, &ping) == ESP_OK && esp_ping_start(ping) == ESP_OK)
        xSemaphoreTake(wait.done, pdMS_TO_TICKS(config.timeout_ms + 2000));
    if (ping != NULL)
    {
        esp_ping_stop(ping);
        esp_ping_delete_session(ping);
    }
    vSemaphoreDelete(wait.done);
    return wait.ms;
#else
    (void)host, (void)timeoutMs;
    printf("net: no ping in this build\r\n");
    return -1;
#endif
}

#ifdef SCRIPT_NET_NETIF
// the first interface with an address: Wi-Fi station, Ethernet, access point
static bool localAddress(esp_netif_ip_info_t *ip)
{
    static const char *const keys[] = {"WIFI_STA_DEF", "ETH_DEF", "WIFI_AP_DEF"};
    for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
    {
        esp_netif_t *netif = esp_netif_get_handle_from_ifkey(keys[i]);
        if (netif != NULL && esp_netif_get_ip_info(netif, ip) == ESP_OK && ip->ip.addr != 0)
            return true;
    }
    return false;
}
#endif

// netReady(): 1 once the board has an address
static int32_t artiNetReady()
{
#ifdef SCRIPT_NET_NETIF
    esp_netif_ip_info_t ip;
    return localAddress(&ip) ? 1 : 0;
#else
    return 0;
#endif
}

// netLocalIP(): the board's address, "" without one
static char *artiNetLocalIP()
{
    static char text[16];
    text[0] = 0;
#ifdef SCRIPT_NET_NETIF
    esp_netif_ip_info_t ip;
    if (localAddress(&ip))
        esp_ip4addr_ntoa(&ip.ip, text, sizeof(text));
#endif
    return text;
}

#else // no lwIP: the functions exist and fail

void scriptNetCloseAll(executable *ex) { (void)ex; }
void scriptNetFree(executable *ex) { (void)ex; }
static int32_t noNet()
{
    printf("net: no network on this platform\r\n");
    return -1;
}
static int32_t artiNetConnect(char *host, int32_t port, uint32_t handle) { return (void)host, (void)port, (void)handle, noNet(); }
static int32_t artiNetConnectTLS(char *host, int32_t port, uint32_t handle) { return (void)host, (void)port, (void)handle, noNet(); }
static int32_t artiNetListen(int32_t port, uint32_t handle) { return (void)port, (void)handle, noNet(); }
static int32_t artiNetAccept(int32_t server, int32_t timeoutMs, uint32_t handle) { return (void)server, (void)timeoutMs, (void)handle, -1; }
static int32_t artiNetUdp(int32_t localPort, uint32_t handle) { return (void)localPort, (void)handle, noNet(); }
static int32_t artiNetSend(int32_t id, char *data, int32_t len, uint32_t handle) { return (void)id, (void)data, (void)len, (void)handle, -1; }
static int32_t artiNetPrint(int32_t id, char *text, uint32_t handle) { return (void)id, (void)text, (void)handle, -1; }
static int32_t artiNetRecv(int32_t id, char *buf, int32_t max, int32_t timeoutMs, uint32_t handle) { return (void)id, (void)buf, (void)max, (void)timeoutMs, (void)handle, -1; }
static int32_t artiNetSendTo(int32_t id, char *host, int32_t port, char *data, int32_t len, uint32_t handle) { return (void)id, (void)host, (void)port, (void)data, (void)len, (void)handle, -1; }
static char *artiNetRemoteIP(int32_t id, uint32_t handle) { return (void)id, (void)handle, (char *)""; }
static int32_t artiNetRemotePort(int32_t id, uint32_t handle) { return (void)id, (void)handle, -1; }
static void artiNetClose(int32_t id, uint32_t handle) { (void)id, (void)handle; }
static int32_t artiNetPing(char *host, int32_t timeoutMs) { return (void)host, (void)timeoutMs, noNet(); }
static int32_t artiNetReady() { return 0; }
static char *artiNetLocalIP() { return (char *)""; }

#endif

void registerNetworkBuiltins()
{
    registerBuiltinRuntimeFunctions(); // first: printf and the others keep their places
    struct Builtin
    {
        const char *out, *name, *in;
        void *fn;
        bool handle; // takes the script's _handle_, added by the parser
    };
    static const Builtin builtins[] = {
        {"int", "netConnect", "char*,int,uint32_t", (void *)artiNetConnect, true},
        {"int", "netConnectTLS", "char*,int,uint32_t", (void *)artiNetConnectTLS, true},
        {"int", "netListen", "int,uint32_t", (void *)artiNetListen, true},
        {"int", "netAccept", "int,int,uint32_t", (void *)artiNetAccept, true},
        {"int", "netUdp", "int,uint32_t", (void *)artiNetUdp, true},
        {"int", "netSend", "int,char*,int,uint32_t", (void *)artiNetSend, true},
        {"int", "netPrint", "int,char*,uint32_t", (void *)artiNetPrint, true},
        {"int", "netRecv", "int,char*,int,int,uint32_t", (void *)artiNetRecv, true},
        {"int", "netSendTo", "int,char*,int,char*,int,uint32_t", (void *)artiNetSendTo, true},
        {"char *", "netRemoteIP", "int,uint32_t", (void *)artiNetRemoteIP, true},
        {"int", "netRemotePort", "int,uint32_t", (void *)artiNetRemotePort, true},
        {"void", "netClose", "int,uint32_t", (void *)artiNetClose, true},
        {"int", "netPing", "char*,int", (void *)artiNetPing, false},
        {"int", "netReady", NULL, (void *)artiNetReady, false},
        {"char *", "netLocalIP", NULL, (void *)artiNetLocalIP, false},
    };
    for (unsigned i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++)
    {
        const Builtin &b = builtins[i];
        if (findLink((char *)b.name, function) >= 0)
            continue; // the sketch's own
        bindFunction((char *)b.out, (char *)b.name, (char *)b.in, b.fn);
        if (b.handle)
            addHandleFunction(b.name);
    }
}
