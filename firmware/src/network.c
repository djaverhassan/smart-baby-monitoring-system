/* All lwIP access, including timers and the radio transport, lives in this task. */
#include "main.h"
#include "console.h"
#include "network.h"
#include "rw007.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "lwip/init.h"
#include "lwip/dhcp.h"
#include "lwip/etharp.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"
#include <string.h>

#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

static QueueHandle_t status_queue;
static struct netif station;
static uint8_t mac[6], tx[RW_MAX];
static bool linked, refused;
static uint32_t tx_drops;

const char *network_name(NetState state)
{
    static const char *const names[] = {
        "Probe", "Local", "Setup", "Radio?", "Join", "DHCP", "LAN", "Retry"
    };
    return names[state];
}

static void status(NetState state)
{
    console_printf("wifi=%s stack_words=%u tx_drops=%lu\r\n", network_name(state),
                   (unsigned)uxTaskGetStackHighWaterMark(NULL), (unsigned long)tx_drops);
    xQueueOverwrite(status_queue, &state);
}

bool network_receive(NetState *state)
{
    return xQueueReceive(status_queue, state, 0) == pdPASS;
}

u32_t sys_now(void)
{
    return xTaskGetTickCount();
}

/* Copy outbound packets now, send them after ethernet_input returns. This avoids
 * overwriting a received packet if the stack emits an immediate reply. */
typedef struct { uint8_t bytes[RW_MAX]; uint16_t size; } Outgoing;
static Outgoing outbound[3];
static unsigned head, count;

static err_t enqueue(struct netif *net, struct pbuf *p)
{
    (void)net;
    if (p->tot_len > RW_MAX - 8 || count == 3) {
        ++tx_drops;
        return ERR_MEM;
    }
    Outgoing *q = &outbound[(head + count) % 3];
    memset(q->bytes, 0, sizeof q->bytes);
    q->bytes[0] = (uint8_t)p->tot_len;
    q->bytes[1] = (uint8_t)(p->tot_len >> 8);
    q->bytes[4] = RW_ETH;
    if (pbuf_copy_partial(p, q->bytes + 8, p->tot_len, 0) != p->tot_len) return ERR_BUF;
    q->size = p->tot_len + 8;
    ++count;
    return ERR_OK;
}

static err_t setup_interface(struct netif *net)
{
    net->name[0] = 'w';
    net->name[1] = 'l';
    net->hwaddr_len = 6;
    memcpy(net->hwaddr, mac, sizeof mac);
    net->mtu = 1500;
    net->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
    net->linkoutput = enqueue;
    net->output = etharp_output;
    return ERR_OK;
}

static void event(const Packet *p)
{
    if (p->type != RW_EVENT) return;
    if (p->command == 1) linked = true;
    if (p->command == 2 || p->command == 3) {
        linked = false;
        refused = true;
    }
}

/* Serialize commands. A successful SPI transfer does not imply association. */
static bool command(unsigned id, const uint8_t *payload, uint16_t len, Packet *reply)
{
    uint16_t pending = rw_encode(tx, id, payload, len);
    uint32_t start = sys_now();
    if (!pending) return false;
    while (sys_now() - start < 5000) {
        if (!radio_exchange(tx, &pending, reply)) break;
        event(reply);
        if (!pending && reply->type == RW_REPLY && reply->command == id) {
            memset(tx, 0, sizeof tx);
            return reply->result == 0;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    memset(tx, 0, sizeof tx);
    console_printf("RW007 command %u timed out or failed\r\n", id);
    return false;
}

static bool probe(void)
{
    Packet reply;
    if (!radio_boot() || !command(RW_INIT, NULL, 0, &reply) ||
        !command(RW_VERSION, NULL, 0, &reply) || !reply.length) return false;
    char version[33] = {0};
    for (unsigned i = 0; i < 32 && i < reply.length && reply.data[i]; ++i) {
        version[i] = reply.data[i] >= 32 && reply.data[i] <= 126 ? (char)reply.data[i] : '?';
    }
    console_printf("RW007 firmware=%s\r\n", version);
    return true;
}

static bool join(void)
{
    static const uint8_t mode[] = {1,0,0,0};
    Packet reply;
    uint8_t credentials[RW_JOIN_SIZE];
    linked = refused = false;
    if (!command(RW_MODE, mode, sizeof mode, &reply) ||
        !command(RW_MAC, NULL, 0, &reply) || reply.length < 6) return false;
    memcpy(mac, reply.data, sizeof mac);
    if ((mac[0] & 1U) || !memcmp(mac, (uint8_t[6]){0}, 6)) return false;
    if (!rw_join_data(credentials, WIFI_SSID, WIFI_PASSWORD)) return false;
    bool accepted = command(RW_JOIN, credentials, sizeof credentials, &reply);
    memset(credentials, 0, sizeof credentials);
    if (!accepted) return false;
    uint32_t start = sys_now();
    while (!linked && !refused && sys_now() - start < 15000) {
        uint16_t pending = 0;
        if (!radio_exchange(tx, &pending, &reply)) return false;
        event(&reply);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return linked && !refused;
}

static bool pump(void)
{
    Packet p;
    uint16_t empty = 0;
    Outgoing *item = count ? &outbound[head] : NULL;
    if (!radio_exchange(item ? item->bytes : tx, item ? &item->size : &empty, &p)) return false;
    if (item && !item->size) {
        head = (head + 1) % 3;
        --count;
    }
    event(&p);
    if (p.type == RW_ETH) {
        struct pbuf *b = pbuf_alloc(PBUF_RAW, p.length, PBUF_POOL);
        if (b && (pbuf_take(b, p.data, p.length) != ERR_OK || station.input(b, &station) != ERR_OK)) {
            pbuf_free(b);
        }
    }
    return linked;
}

static void run_lan(void)
{
    head = count = 0;
    if (!netif_add(&station, NULL, NULL, NULL, NULL, setup_interface, ethernet_input)) return;
    netif_set_default(&station);
    netif_set_up(&station);
    netif_set_link_up(&station);
    status(NET_DHCP);
    uint32_t last_ip = sys_now(), last_poll = 0;
    bool bound = false;
    if (dhcp_start(&station) == ERR_OK) {
        while (linked) {
            sys_check_timeouts();
            if (count || radio_pending() || sys_now() - last_poll >= 250) {
                last_poll = sys_now();
                if (!pump()) break;
            }
            bool assigned = dhcp_supplied_address(&station);
            if (assigned && !bound) {
                console_printf("DHCP address=%s\r\n", ip4addr_ntoa(netif_ip4_addr(&station)));
                status(NET_LAN);
            }
            if (!assigned && bound) status(NET_DHCP);
            bound = assigned;
            if (bound) last_ip = sys_now();
            if (sys_now() - last_ip > 30000) break;
            vTaskDelay(pdMS_TO_TICKS(3));
        }
        dhcp_stop(&station);
    }
    dhcp_cleanup(&station);
    netif_set_link_down(&station);
    netif_set_down(&station);
    netif_remove(&station);
}

static void network_task(void *arg)
{
    (void)arg;
    uint32_t backoff = 5;
    lwip_init();
    for (;;) {
        status(NET_START);
        if (!probe()) {
            status(NET_RADIO);
        } else if (!WIFI_SSID[0] && !WIFI_PASSWORD[0]) {
            status(NET_LOCAL);
            for (;;) vTaskDelay(pdMS_TO_TICKS(60000));
        } else if (strlen(WIFI_SSID) < 1 || strlen(WIFI_SSID) > 32 ||
                   strlen(WIFI_PASSWORD) < 8 || strlen(WIFI_PASSWORD) > 31) {
            status(NET_CONFIG);
            for (;;) vTaskDelay(pdMS_TO_TICKS(60000));
        } else {
            status(NET_JOIN);
            if (join()) {
                backoff = 5;
                run_lan();
            }
            status(NET_LOST);
        }
        vTaskDelay(pdMS_TO_TICKS(1000 * backoff));
        if (backoff < 40) backoff *= 2;
    }
}

void network_create(void)
{
    status_queue = xQueueCreate(1, sizeof(NetState));
    if (!status_queue || xTaskCreate(network_task, "network", 1280, NULL, 1, NULL) != pdPASS) {
        Error_Handler();
    }
}
