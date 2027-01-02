// The network for scripts: see script_net.h.
//
// Two layers: the net... built-ins keep each script's table of sockets (its
// numbers, their kinds, their peers; closed at the end), and a ScriptNetPort
// does the network: lwIP's sockets by default on the ESP32, or the host's
// own (scriptSetNetPort(): SolarOS's net service for LiveScript).
#include "script_net.h"
#include <new>
#include "asm_types.h"
#include "binding.h"
#include "runtime_functions.h"
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>

#if (defined(ESP32) || defined(ARDUINO_ARCH_ESP32) || defined(ESP_PLATFORM)) && __has_include("lwip/sockets.h")
#define SCRIPT_NET_LWIP 1
#include "lwip/sockets.h"
#include "lwip/netdb.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#if __has_include("esp_idf_version.h")
#include "esp_idf_version.h"
#endif
// The stack of the task that makes a connection (netConnectBegin()): in the
// PSRAM where ESP-IDF lets a task have its stack there and end by itself
// (5.4 on), so that it takes nothing from the internal RAM, which a TLS
// handshake already needs.
#if defined(CONFIG_SPIRAM) && defined(CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM) && defined(ESP_IDF_VERSION) &&        \
    __has_include("freertos/idf_additions.h") && __has_include("esp_heap_caps.h")
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 4, 0)
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#define SCRIPT_NET_TASK_IN_PSRAM 1
#endif
#endif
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
extern const ScriptNetPort lwipNetPort;
static const ScriptNetPort *g_net = &lwipNetPort;
#else
static const ScriptNetPort *g_net = NULL;
#endif

void scriptSetNetPort(const ScriptNetPort *port) { g_net = port; }

// ---- each script's sockets ----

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
    int conn = -1; // the port's
    NetKind kind = netFree;
    // a socket's number is generation * SCRIPT_NET_MAX + slot: a number of
    // a closed socket names no later one
    uint16_t generation = 0;
    // the peer: the TCP one, or the last UDP sender
    char peer[SCRIPT_NET_PEER_SIZE] = "";
    int peerPort = 0;
    // netConnectBegin(): the connection is still being made, conn is the
    // port's number for that
    bool pending = false;
};

struct ScriptNet
{
    int spin = 0; // atomic: the table's lock
    NetSlot slots[SCRIPT_NET_MAX];
};
} // namespace

static ScriptNet *netOf(executable *ex, bool create)
{
    if (ex == NULL)
        return NULL;
    // Publish the lazily allocated table under the host's lock when tasks
    // can open sockets from different cores.
    const bool hostLock = g_net != NULL && g_net->lockSlots != NULL;
    if (hostLock)
        g_net->lockSlots();
    if (ex->net == NULL && create)
    {
        ex->net = new (std::nothrow_t{}) ScriptNet();
        // from now on the library has sockets to close (script_net.h)
        scriptNetCloseAllHook = scriptNetCloseAll;
        scriptNetFreeHook = scriptNetFree;
    }
    ScriptNet *table = (ScriptNet *)ex->net;
    if (hostLock)
        g_net->unlockSlots();
    return table;
}

static void spinLock(ScriptNet *n)
{
    if (g_net != NULL && g_net->lockSlots != NULL)
    {
        g_net->lockSlots();
        return;
    }
    while (__atomic_exchange_n(&n->spin, 1, __ATOMIC_ACQUIRE) != 0)
    {
    }
}

static void spinUnlock(ScriptNet *n)
{
    if (g_net != NULL && g_net->unlockSlots != NULL)
        g_net->unlockSlots();
    else
        __atomic_store_n(&n->spin, 0, __ATOMIC_RELEASE);
}

// A free slot, taken (its connection still to make); its number in *id.
// NULL: all taken, or no network.
static NetSlot *takeSlot(uint32_t handle, NetKind kind, int *id)
{
    if (g_net == NULL)
    {
        printf("net: no network on this platform\r\n");
        return NULL;
    }
    ScriptNet *n = netOf(executableOf(handle), true);
    if (n == NULL)
        return NULL;
    NetSlot *s = NULL;
    spinLock(n);
    for (int i = 0; i < SCRIPT_NET_MAX && s == NULL; i++)
        if (n->slots[i].kind == netFree)
        {
            s = &n->slots[i];
            s->kind = kind;
            s->generation++;
            s->conn = -1;
            s->peer[0] = 0;
            s->peerPort = 0;
            s->pending = false;
            *id = s->generation * SCRIPT_NET_MAX + i;
        }
    spinUnlock(n);
    if (s == NULL)
        printf("net: %d sockets are open already\r\n", SCRIPT_NET_MAX);
    return s;
}

// Return a slot to the pool under the same lock used to reserve it.
static void dropSlot(ScriptNet *n, NetSlot *s)
{
    spinLock(n);
    s->conn = -1;
    s->pending = false;
    s->kind = netFree;
    spinUnlock(n);
}

static NetSlot *slotOf(uint32_t handle, int id)
{
    ScriptNet *n = netOf(executableOf(handle), false);
    if (n == NULL || id < 0)
        return NULL;
    NetSlot *s = &n->slots[id % SCRIPT_NET_MAX];
    return s->kind != netFree && s->generation == (uint16_t)(id / SCRIPT_NET_MAX) ? s : NULL;
}

static void closeSlot(ScriptNet *n, NetSlot *s)
{
    if (s->conn >= 0 && g_net != NULL)
    {
        // (one still being made is given up)
        if (!s->pending)
            g_net->close(s->conn);
        else if (g_net->connectDrop != NULL)
            g_net->connectDrop(s->conn);
    }
    dropSlot(n, s);
}

void scriptNetCloseAll(executable *ex)
{
    ScriptNet *n = netOf(ex, false);
    if (n == NULL)
        return;
    for (int i = 0; i < SCRIPT_NET_MAX; i++)
        if (n->slots[i].kind != netFree)
            closeSlot(n, &n->slots[i]);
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

// ---- the built-ins ----

// netConnect(host, port) / netConnectTLS(host, port)
static int32_t connectAs(char *host, int32_t port, NetKind kind, uint32_t handle)
{
    int id = -1;
    NetSlot *s = host != NULL ? takeSlot(handle, kind, &id) : NULL;
    if (s == NULL)
        return -1;
    s->conn = g_net->connect(host, (int)port, kind == netTls, s->peer, sizeof(s->peer));
    if (s->conn < 0)
    {
        dropSlot(netOf(executableOf(handle), false), s);
        return -1;
    }
    s->peerPort = port;
    return id;
}

static int32_t artiNetConnect(char *host, int32_t port, uint32_t handle) { return connectAs(host, port, netTcp, handle); }

static int32_t artiNetConnectTLS(char *host, int32_t port, uint32_t handle)
{
    return connectAs(host, port, netTls, handle);
}

// netConnectBegin(host, port, tls): the connection started, made while the
// script goes on; netConnectStep() says when it is. Its number, -1: no. A
// port that cannot do that makes it whole here.
static int32_t artiNetConnectBegin(char *host, int32_t port, int32_t tls, uint32_t handle)
{
    const NetKind kind = tls != 0 ? netTls : netTcp;
    if (g_net == NULL || g_net->connectBegin == NULL || g_net->connectStep == NULL)
        return connectAs(host, port, kind, handle);
    int id = -1;
    NetSlot *s = host != NULL ? takeSlot(handle, kind, &id) : NULL;
    if (s == NULL)
        return -1;
    s->conn = g_net->connectBegin(host, (int)port, kind == netTls);
    if (s->conn < 0)
    {
        dropSlot(netOf(executableOf(handle), false), s);
        return -1;
    }
    s->peerPort = port;
    s->pending = true;
    return id;
}

// netConnectStep(connection, timeoutMs): 1 it is made, 0 not yet (waited
// up to timeoutMs), -1 it failed: the socket is closed
static int32_t artiNetConnectStep(int32_t id, int32_t timeoutMs, uint32_t handle)
{
    NetSlot *s = slotOf(handle, id);
    if (s == NULL || (s->kind != netTcp && s->kind != netTls))
        return -1;
    if (!s->pending)
        return 1;
    int conn = -1;
    const int r = g_net->connectStep(s->conn, timeoutMs < 0 ? 0 : (int)timeoutMs, &conn, s->peer, sizeof(s->peer));
    if (r == 0)
        return 0;
    // (the port's number for the connection being made is no longer one)
    s->pending = false;
    s->conn = r > 0 ? conn : -1;
    if (s->conn < 0)
    {
        dropSlot(netOf(executableOf(handle), false), s);
        return -1;
    }
    return 1;
}

static int32_t artiNetListen(int32_t port, uint32_t handle)
{
    int id = -1;
    NetSlot *s = takeSlot(handle, netServer, &id);
    if (s == NULL)
        return -1;
    s->conn = g_net->listen != NULL ? g_net->listen((int)port) : -1;
    if (s->conn < 0)
    {
        if (g_net->listen == NULL)
            printf("net: no TCP server on this platform\r\n");
        dropSlot(netOf(executableOf(handle), false), s);
        return -1;
    }
    return id;
}

static int32_t artiNetAccept(int32_t server, int32_t timeoutMs, uint32_t handle)
{
    NetSlot *srv = slotOf(handle, server);
    if (srv == NULL || srv->kind != netServer || g_net->accept == NULL)
        return -1;
    char peer[SCRIPT_NET_PEER_SIZE] = "";
    int peerPort = 0;
    int conn = g_net->accept(srv->conn, timeoutMs < 0 ? 0 : (int)timeoutMs, peer, sizeof(peer), &peerPort);
    if (conn < 0)
        return -1;
    int id = -1;
    NetSlot *s = takeSlot(handle, netTcp, &id);
    if (s == NULL)
    {
        g_net->close(conn);
        return -1;
    }
    s->conn = conn;
    memcpy(s->peer, peer, sizeof(s->peer));
    s->peerPort = peerPort;
    return id;
}

static int32_t artiNetUdp(int32_t localPort, uint32_t handle)
{
    int id = -1;
    NetSlot *s = takeSlot(handle, netUdp, &id);
    if (s == NULL)
        return -1;
    s->conn = g_net->udp((int)localPort);
    if (s->conn < 0)
    {
        dropSlot(netOf(executableOf(handle), false), s);
        return -1;
    }
    return id;
}

static int32_t artiNetSend(int32_t id, char *data, int32_t len, uint32_t handle)
{
    NetSlot *s = slotOf(handle, id);
    if (s == NULL || data == NULL || len < 0 || s->kind == netServer || s->kind == netUdp || s->pending)
        return -1;
    return g_net->send(s->conn, s->kind == netTls, data, (int)len);
}

static int32_t artiNetPrint(int32_t id, char *text, uint32_t handle)
{
    return text != NULL ? artiNetSend(id, text, (int32_t)strlen(text), handle) : -1;
}

static int32_t artiNetRecv(int32_t id, char *buf, int32_t max, int32_t timeoutMs, uint32_t handle)
{
    NetSlot *s = slotOf(handle, id);
    if (s == NULL || buf == NULL || max <= 0 || s->kind == netServer || s->pending)
        return -1;
    char peer[SCRIPT_NET_PEER_SIZE] = "";
    int peerPort = 0;
    int r = g_net->recv(s->conn, s->kind == netTls, buf, (int)max, timeoutMs < 0 ? 0 : (int)timeoutMs, peer,
                        sizeof(peer), &peerPort);
    if (r >= 0 && s->kind == netUdp && peer[0] != 0)
    {
        memcpy(s->peer, peer, sizeof(s->peer));
        s->peerPort = peerPort;
    }
    return r;
}

static int32_t artiNetSendTo(int32_t id, char *host, int32_t port, char *data, int32_t len, uint32_t handle)
{
    NetSlot *s = slotOf(handle, id);
    if (s == NULL || s->kind != netUdp || host == NULL || data == NULL || len < 0)
        return -1;
    return g_net->sendTo(s->conn, host, (int)port, data, (int)len);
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
        closeSlot(netOf(executableOf(handle), false), s);
}

static int32_t artiNetPing(char *host, int32_t timeoutMs)
{
    if (g_net == NULL || host == NULL)
        return -1;
    return g_net->ping(host, timeoutMs > 0 ? (int)timeoutMs : 1000);
}

static int32_t artiNetReady() { return g_net != NULL && g_net->ready() ? 1 : 0; }

static char *artiNetLocalIP()
{
    static char text[SCRIPT_NET_PEER_SIZE];
    text[0] = 0;
    if (g_net != NULL)
        g_net->localIP(text, sizeof(text));
    return text;
}

// ---- the lwIP port: ESP32's sockets ----

#ifdef SCRIPT_NET_LWIP

#ifdef SCRIPT_NET_TLS
// a TLS connection's esp_tls_t, by its socket
static struct
{
    int fd;
    esp_tls_t *tls;
} tlsConns[SCRIPT_NET_MAX * 2];

static esp_tls_t *tlsOf(int fd)
{
    for (unsigned i = 0; i < sizeof(tlsConns) / sizeof(tlsConns[0]); i++)
        if (tlsConns[i].tls != NULL && tlsConns[i].fd == fd)
            return tlsConns[i].tls;
    return NULL;
}
#endif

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
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || res == NULL)
    {
        printf("net: %s: no such host\r\n", host);
        return false;
    }
    *out = ((struct sockaddr_in *)res->ai_addr)->sin_addr;
    freeaddrinfo(res);
    return true;
}

static void addressText(const struct sockaddr_in *a, char *peer, int peerSize, int *peerPort)
{
    inet_ntoa_r(a->sin_addr, peer, peerSize);
    if (peerPort != NULL)
        *peerPort = ntohs(a->sin_port);
}

// fd readable within timeoutMs (0: only looks)
static bool readable(int fd, int timeoutMs)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval tv;
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    return select(fd + 1, &set, NULL, NULL, &tv) > 0;
}

// A connection opened: its socket, -1: no. TLS: its esp_tls_t in *conn, not
// yet among tlsConns[] (tlsKeep()).
static int openConnection(const char *host, int port, int tls, void **conn, char *peer, int peerSize)
{
    *conn = NULL;
    if (tls)
    {
#ifdef SCRIPT_NET_TLS
        esp_tls_cfg_t cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.timeout_ms = SCRIPT_NET_TLS_TIMEOUT_MS;
#ifdef SCRIPT_NET_CRT_BUNDLE
        cfg.crt_bundle_attach = esp_crt_bundle_attach;
#endif
        esp_tls_t *t = esp_tls_init();
        if (t == NULL || esp_tls_conn_new_sync(host, strlen(host), port, &cfg, t) != 1)
        {
            int code = 0, flags = 0; // flags: the certificate's, unused
            esp_tls_error_handle_t eh = NULL;
            if (t != NULL && esp_tls_get_error_handle(t, &eh) == ESP_OK && eh != NULL)
                esp_tls_get_and_clear_last_error(eh, &code, &flags);
            // the TLS layer's own error: -0x3000 (or -0x2700) is a certificate
            // the bundle does not trust, or one out of date
            printf("net: %s:%d: no TLS connection (error -0x%x)\r\n", host, port,
                   (unsigned)(code < 0 ? -code : code));
            if (t != NULL)
                esp_tls_conn_destroy(t);
            return -1;
        }
        int fd = -1;
        esp_tls_get_conn_sockfd(t, &fd);
        if (fd < 0)
        {
            esp_tls_conn_destroy(t);
            return -1;
        }
        *conn = t;
        strncpy(peer, host, peerSize - 1);
        peer[peerSize - 1] = 0;
        return fd;
#else
        printf("net: no TLS in this build\r\n");
        return -1;
#endif
    }
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    if (!resolve(host, &a.sin_addr))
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
        printf("net: %s:%d: no connection\r\n", host, port);
        if (fd >= 0)
            close(fd);
        return -1;
    }
    addressText(&a, peer, peerSize, NULL);
    return fd;
}

// a TLS connection opened, among those sockets name: its socket, -1 when
// the table is full (it is closed)
static int tlsKeep(void *conn, int fd)
{
#ifdef SCRIPT_NET_TLS
    for (unsigned i = 0; i < sizeof(tlsConns) / sizeof(tlsConns[0]); i++)
        if (tlsConns[i].tls == NULL)
        {
            tlsConns[i].fd = fd;
            tlsConns[i].tls = (esp_tls_t *)conn;
            return fd;
        }
    esp_tls_conn_destroy((esp_tls_t *)conn);
#else
    (void)conn, (void)fd;
#endif
    return -1;
}

static int lwipConnect(const char *host, int port, int tls, char *peer, int peerSize)
{
    void *conn = NULL;
    const int fd = openConnection(host, port, tls, &conn, peer, peerSize);
    return fd >= 0 && conn != NULL ? tlsKeep(conn, fd) : fd;
}

// ---- a connection made by a task of its own: netConnectBegin() ----
//
// The task opens it as lwipConnect() does (the name looked up, the TLS
// handshake: seconds, most of them the chip's own work) while the script's
// task goes on; netConnectStep() looks at where it is. One given up
// (netClose(), the script ended) is closed by its task when that is done.
// One such task at a time: a connection asked for while another is still
// being made (one given up, which goes on to its end) waits for its turn,
// so that two handshakes never share the memory and the processor.

namespace
{
enum
{
    jobRunning,
    jobDone,    // made or not: the script's side takes it from here
    jobDropped, // given up meanwhile: the task ends it
    jobWaiting, // its task not started yet: another one is at work
};

struct ConnectJob
{
    int state; // atomic
    int port;
    int tls;
    int fd;     // the connection opened, -1: none
    void *conn; // its esp_tls_t
    char peer[SCRIPT_NET_PEER_SIZE];
    char host[1]; // the name, as long as it is
};
} // namespace

static ConnectJob *connectJobs[SCRIPT_NET_MAX * 2];
static int connectTasks = 0; // atomic: the tasks at work (0 or 1)

static void connectEnd(ConnectJob *job)
{
#ifdef SCRIPT_NET_TLS
    if (job->conn != NULL)
        esp_tls_conn_destroy((esp_tls_t *)job->conn); // closes its socket too
    else
#endif
        if (job->fd >= 0)
        close(job->fd);
    free(job);
}

static void connectTask(void *arg)
{
    ConnectJob *job = (ConnectJob *)arg;
    job->fd = openConnection(job->host, job->port, job->tls, &job->conn, job->peer, sizeof(job->peer));
    int expected = jobRunning;
    if (!__atomic_compare_exchange_n(&job->state, &expected, jobDone, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        connectEnd(job); // nobody waits for it any more
    __atomic_fetch_sub(&connectTasks, 1, __ATOMIC_ACQ_REL);
#ifdef SCRIPT_NET_TASK_IN_PSRAM
    vTaskDeleteWithCaps(NULL);
#else
    vTaskDelete(NULL);
#endif
}

// the job's task started; false: no memory for it
static bool connectStart(ConnectJob *job)
{
    job->state = jobRunning;
    __atomic_fetch_add(&connectTasks, 1, __ATOMIC_ACQ_REL);
    // as pressing as the script's task and on its core (the host chose it:
    // the other one may be the screen's), which the script leaves to it
    // each time it waits in netConnectStep()
#ifdef SCRIPT_NET_TASK_IN_PSRAM
    const BaseType_t made = xTaskCreatePinnedToCoreWithCaps(connectTask, "netconnect", SCRIPT_NET_CONNECT_STACK, job,
                                                            uxTaskPriorityGet(NULL), NULL, xPortGetCoreID(),
                                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    const BaseType_t made = xTaskCreatePinnedToCore(connectTask, "netconnect", SCRIPT_NET_CONNECT_STACK, job,
                                                    uxTaskPriorityGet(NULL), NULL, xPortGetCoreID());
#endif
    if (made == pdPASS)
        return true;
    __atomic_fetch_sub(&connectTasks, 1, __ATOMIC_ACQ_REL);
    printf("net: %s:%d: no memory for the task that connects\r\n", job->host, job->port);
    return false;
}

static int lwipConnectBegin(const char *host, int port, int tls)
{
    int id = -1;
    for (unsigned i = 0; i < sizeof(connectJobs) / sizeof(connectJobs[0]) && id < 0; i++)
        if (connectJobs[i] == NULL)
            id = (int)i;
    const size_t length = strlen(host);
    ConnectJob *job = id >= 0 ? (ConnectJob *)calloc(1, sizeof(ConnectJob) + length) : NULL;
    if (job == NULL)
        return -1;
    memcpy(job->host, host, length + 1);
    job->port = port;
    job->tls = tls;
    job->fd = -1;
    job->state = jobWaiting;
    // (another one at work: this one starts at a later step)
    if (__atomic_load_n(&connectTasks, __ATOMIC_ACQUIRE) == 0 && !connectStart(job))
    {
        free(job);
        return -1;
    }
    connectJobs[id] = job;
    return id;
}

static int lwipConnectStep(int pending, int timeoutMs, int *conn, char *peer, int peerSize)
{
    ConnectJob *job = pending >= 0 && pending < (int)(sizeof(connectJobs) / sizeof(connectJobs[0]))
                          ? connectJobs[pending]
                          : NULL;
    if (job == NULL)
        return -1;
    const TickType_t start = xTaskGetTickCount();
    for (;;)
    {
        const int state = __atomic_load_n(&job->state, __ATOMIC_ACQUIRE);
        // its turn has come
        if (state == jobWaiting && __atomic_load_n(&connectTasks, __ATOMIC_ACQUIRE) == 0 && !connectStart(job))
        {
            connectJobs[pending] = NULL;
            free(job);
            return -1;
        }
        if (state == jobDone)
            break;
        if ((TickType_t)(xTaskGetTickCount() - start) >= pdMS_TO_TICKS(timeoutMs))
            return 0;
        vTaskDelay(1);
    }
    connectJobs[pending] = NULL;
    int fd = job->fd;
    if (fd >= 0 && job->conn != NULL)
        fd = tlsKeep(job->conn, fd);
    if (fd >= 0)
    {
        strncpy(peer, job->peer, peerSize - 1);
        peer[peerSize - 1] = 0;
    }
    free(job);
    *conn = fd;
    return fd >= 0 ? 1 : -1;
}

static void lwipConnectDrop(int pending)
{
    ConnectJob *job = pending >= 0 && pending < (int)(sizeof(connectJobs) / sizeof(connectJobs[0]))
                          ? connectJobs[pending]
                          : NULL;
    if (job == NULL)
        return;
    connectJobs[pending] = NULL;
    int expected = jobRunning;
    if (!__atomic_compare_exchange_n(&job->state, &expected, jobDropped, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        connectEnd(job); // it was done already, or not started
}

static int lwipListen(int port)
{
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
        printf("net: cannot listen on port %d\r\n", port);
        if (fd >= 0)
            close(fd);
        return -1;
    }
    return fd;
}

static int lwipAccept(int server, int timeoutMs, char *peer, int peerSize, int *peerPort)
{
    if (!readable(server, timeoutMs))
        return -1;
    struct sockaddr_in a;
    socklen_t len = sizeof(a);
    int fd = accept(server, (struct sockaddr *)&a, &len);
    if (fd >= 0)
        addressText(&a, peer, peerSize, peerPort);
    return fd;
}

static int lwipUdp(int localPort)
{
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
        printf("net: cannot open UDP port %d\r\n", localPort);
        if (fd >= 0)
            close(fd);
        return -1;
    }
    return fd;
}

static int lwipSend(int conn, int tls, const char *data, int len)
{
    int done = 0;
    while (done < len)
    {
        int r;
#ifdef SCRIPT_NET_TLS
        if (tls)
            r = (int)esp_tls_conn_write(tlsOf(conn), data + done, (size_t)(len - done));
        else
#endif
            r = send(conn, data + done, (size_t)(len - done), 0);
        if (r <= 0)
            return -1;
        done += r;
    }
    (void)tls;
    return done;
}

static int lwipRecv(int conn, int tls, char *buf, int max, int timeoutMs, char *peer, int peerSize, int *peerPort)
{
#ifdef SCRIPT_NET_TLS
    if (tls)
    {
        esp_tls_t *t = tlsOf(conn);
        // what TLS has decrypted already, or the socket
        if (esp_tls_get_bytes_avail(t) <= 0 && !readable(conn, timeoutMs))
            return 0;
        int r = (int)esp_tls_conn_read(t, buf, (size_t)max);
        if (r == ESP_TLS_ERR_SSL_WANT_READ || r == ESP_TLS_ERR_SSL_WANT_WRITE)
            return 0;
        return r > 0 ? r : -1;
    }
#endif
    (void)tls;
    if (!readable(conn, timeoutMs))
        return 0;
    int type = 0;
    socklen_t typeLen = sizeof(type);
    getsockopt(conn, SOL_SOCKET, SO_TYPE, &type, &typeLen);
    if (type == SOCK_DGRAM)
    {
        struct sockaddr_in a;
        socklen_t len = sizeof(a);
        int r = recvfrom(conn, buf, (size_t)max, 0, (struct sockaddr *)&a, &len);
        if (r >= 0)
            addressText(&a, peer, peerSize, peerPort); // the sender
        return r >= 0 ? r : -1;
    }
    int r = recv(conn, buf, (size_t)max, 0);
    return r > 0 ? r : -1; // 0: the peer closed
}

static int lwipSendTo(int conn, const char *host, int port, const char *data, int len)
{
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    if (!resolve(host, &a.sin_addr))
        return -1;
    int r = sendto(conn, data, (size_t)len, 0, (struct sockaddr *)&a, sizeof(a));
    return r >= 0 ? r : -1;
}

static void lwipClose(int conn)
{
#ifdef SCRIPT_NET_TLS
    for (unsigned i = 0; i < sizeof(tlsConns) / sizeof(tlsConns[0]); i++)
        if (tlsConns[i].tls != NULL && tlsConns[i].fd == conn)
        {
            esp_tls_conn_destroy(tlsConns[i].tls); // closes its socket too
            tlsConns[i].tls = NULL;
            return;
        }
#endif
    close(conn);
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

// one echo request: the round trip in ms, -1 if no reply came in time
static int lwipPing(const char *host, int timeoutMs)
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
    config.timeout_ms = (uint32_t)timeoutMs;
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

static int lwipReady()
{
#ifdef SCRIPT_NET_NETIF
    esp_netif_ip_info_t ip;
    return localAddress(&ip) ? 1 : 0;
#else
    return 0;
#endif
}

static void lwipLocalIP(char *out, int size)
{
    out[0] = 0;
#ifdef SCRIPT_NET_NETIF
    esp_netif_ip_info_t ip;
    if (localAddress(&ip))
        esp_ip4addr_ntoa(&ip.ip, out, size);
#else
    (void)size;
#endif
}

const ScriptNetPort lwipNetPort = {
    lwipConnect, lwipListen,  lwipAccept, lwipUdp, lwipSend,         lwipRecv,        lwipSendTo,     lwipClose,
    lwipPing,    lwipReady,   lwipLocalIP, NULL,   NULL,             lwipConnectBegin, lwipConnectStep, lwipConnectDrop,
};

#endif // SCRIPT_NET_LWIP

// asHeader: for the scripts that have the line #include "net.h" only.
static void bindNetwork(bool asHeader)
{
    registerBuiltinRuntimeFunctions(); // first: printf and the others keep their places
    // the name is known either way, so a script with the line compiles in a
    // sketch that gives the network to every script too
    scriptHeaderBegin(SCRIPT_NET_HEADER);
    if (!asHeader)
        scriptHeaderEnd();
    struct Builtin
    {
        const char *out, *name, *in;
        void *fn;
        bool handle; // takes the script's _handle_, added by the parser
    };
    static const Builtin builtins[] = {
        {"int", "netConnect", "char* host,int port,uint32_t handle", (void *)artiNetConnect, true},
        {"int", "netConnectTLS", "char* host,int port,uint32_t handle", (void *)artiNetConnectTLS, true},
        {"int", "netConnectBegin", "char* host,int port,int tls,uint32_t handle", (void *)artiNetConnectBegin, true},
        {"int", "netConnectStep", "int connection,int timeoutMs,uint32_t handle", (void *)artiNetConnectStep, true},
        {"int", "netListen", "int port,uint32_t handle", (void *)artiNetListen, true},
        {"int", "netAccept", "int server,int timeoutMs,uint32_t handle", (void *)artiNetAccept, true},
        {"int", "netUdp", "int localPort,uint32_t handle", (void *)artiNetUdp, true},
        {"int", "netSend", "int connection,char* data,int length,uint32_t handle", (void *)artiNetSend, true},
        {"int", "netPrint", "int connection,char* text,uint32_t handle", (void *)artiNetPrint, true},
        {"int", "netRecv", "int connection,char* buffer,int most,int timeoutMs,uint32_t handle", (void *)artiNetRecv, true},
        {"int", "netSendTo", "int connection,char* host,int port,char* data,int length,uint32_t handle", (void *)artiNetSendTo, true},
        {"char *", "netRemoteIP", "int connection,uint32_t handle", (void *)artiNetRemoteIP, true},
        {"int", "netRemotePort", "int connection,uint32_t handle", (void *)artiNetRemotePort, true},
        {"void", "netClose", "int connection,uint32_t handle", (void *)artiNetClose, true},
        {"int", "netPing", "char* host,int timeoutMs", (void *)artiNetPing, false},
        {"int", "netReady", NULL, (void *)artiNetReady, false},
        {"char *", "netLocalIP", NULL, (void *)artiNetLocalIP, false},
    };
    for (unsigned i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++)
    {
        const Builtin &b = builtins[i];
        const int at = findLink((char *)b.name, function);
        if (at >= 0)
        {
            // the sketch's own, or bound by an earlier call: then one for
            // every script wins over one for the header
            const char *header = scriptHeaderOf(at);
            if (!asHeader && header != NULL && strcmp(header, SCRIPT_NET_HEADER) == 0)
                binded_assets.getptr(at)->header = 0;
            continue;
        }
        bindFunction((char *)b.out, (char *)b.name, (char *)b.in, b.fn);
        if (b.handle)
            addHandleFunction(b.name);
    }
    scriptHeaderEnd();
}

void registerNetworkBuiltins() { bindNetwork(false); }

void registerNetworkHeader() { bindNetwork(true); }
