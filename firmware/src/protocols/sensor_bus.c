#include "sensor_bus.h"
#include "sc16is752.h"

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/sys/printk.h>
#include <string.h>
#include <errno.h>

static const struct device *i2c_dev = DEVICE_DT_GET(DT_ALIAS(sensor_i2c));

/* UART natifs du nRF, par voie (NULL = voie via le SC16IS752 ou absente) */
static const struct device *const native_dev[SENSOR_N_UART_PORTS] = {
    [SENSOR_BUS_RS232] = DEVICE_DT_GET(DT_ALIAS(sensor_rs232)),
#if DT_NODE_EXISTS(DT_ALIAS(sensor_gpio_uart))
    [SENSOR_BUS_GPIO_UART] = DEVICE_DT_GET(DT_ALIAS(sensor_gpio_uart)),
#endif
};

static const char *const port_name[SENSOR_N_UART_PORTS] = {
    [SENSOR_BUS_RS232] = "RS232",
    [SENSOR_BUS_UART_A] = "UART_A",
    [SENSOR_BUS_UART_B] = "UART_B",
    [SENSOR_BUS_GPIO_UART] = "GPIO_UART",
};

static inline bool is_bridge(int bus)
{
    return bus == SENSOR_BUS_UART_A || bus == SENSOR_BUS_UART_B;
}

/* ------------------------------------------------------------------ */
/* Ports série : RS232 et GPIO_UART (UART du nRF), UART_A et UART_B    */
/* (SC16IS752).                                                        */
/* Chaque port a son ring buffer de réception.                         */
/* ------------------------------------------------------------------ */

#define RX_RING_SIZE    512
#define BRIDGE_POLL_MS  5      /* FIFO 64 o : pleine en ~11 ms à 57600 bauds */
#define TX_TIMEOUT_MS   200

struct uart_port {
    struct ring_buf ring;
    uint8_t ring_buf[RX_RING_SIZE];
    struct k_sem rx_sem;        /* signale l'arrivée d'octets */
    struct k_spinlock lock;     /* producteur (IRQ / scrutation) vs reset */
    uint32_t baud;              /* 0 = port inutilisé */
    bool ready;
    int err;                    /* erreur d'initialisation (commande status) */
};

static struct uart_port ports[SENSOR_N_UART_PORTS];
static int bridge_err = 1;      /* 1 = pont non utilisé, 0 = OK, < 0 = erreur */
static bool i2c_ok;

/* Pour chaque capteur : -1, ou l'index du capteur qui occupe déjà sa voie
 * (même port série, ou même adresse I2C). Rempli par find_conflicts(). */
static int8_t conflict_with[N_SENSORS];

/* Résultat de la dernière requête de chaque capteur :
 * PRESENCE_UNKNOWN = jamais interrogé, 0 = a répondu, < 0 = erreur.
 * q_lock : une seule requête à la fois par capteur (acquisition, test de
 * présence et calibration peuvent venir de threads différents). */
#define PRESENCE_UNKNOWN 1
static int last_rc[N_SENSORS];
static struct k_mutex q_lock[N_SENSORS];

static void find_conflicts(void)
{
    for (int i = 0; i < N_SENSORS; i++) {
        const struct sensor_profile *p = sensors[i];

        conflict_with[i] = -1;
        for (int j = 0; j < i && conflict_with[i] < 0; j++) {
            const struct sensor_profile *q = sensors[j];

            if (conflict_with[j] >= 0 || q->bus != p->bus) {
                continue;
            }
            if (p->bus != SENSOR_BUS_I2C || q->i2c_addr == p->i2c_addr) {
                conflict_with[i] = j;
            }
        }
        if (conflict_with[i] >= 0) {
            const struct sensor_profile *q = sensors[conflict_with[i]];

            if (p->bus == SENSOR_BUS_I2C) {
                printk("! %s: adresse I2C 0x%02x deja utilisee par %s, capteur ignore\n",
                       p->name, p->i2c_addr, q->name);
            } else {
                printk("! %s: voie %s deja utilisee par %s, capteur ignore\n",
                       p->name, sensor_bus_name(p->bus), q->name);
            }
        }
    }
}

static int index_of(const struct sensor_profile *p)
{
    for (int i = 0; i < N_SENSORS; i++) {
        if (sensors[i] == p) {
            return i;
        }
    }
    return -1;
}

int sensor_bus_check(int idx)
{
    if (idx < 0 || idx >= N_SENSORS) {
        return -EINVAL;
    }
    return (conflict_with[idx] >= 0) ? -EADDRINUSE : 0;
}

/* -EADDRINUSE pour un capteur ignoré (voie déjà prise) : on ne parle pas
 * sur le port d'un autre capteur. Un profil hors de sensors[] est accepté. */
static int guard(const struct sensor_profile *p)
{
    int i = index_of(p);

    return (i >= 0) ? sensor_bus_check(i) : 0;
}

static void port_put(struct uart_port *pt, const uint8_t *buf, size_t n)
{
    k_spinlock_key_t key = k_spin_lock(&pt->lock);

    ring_buf_put(&pt->ring, buf, n);   /* octets perdus si le buffer est plein */
    k_spin_unlock(&pt->lock, key);
    k_sem_give(&pt->rx_sem);
}

static void port_flush(struct uart_port *pt)
{
    k_spinlock_key_t key = k_spin_lock(&pt->lock);

    ring_buf_reset(&pt->ring);
    k_spin_unlock(&pt->lock, key);
    k_sem_reset(&pt->rx_sem);
}

static int port_get(struct uart_port *pt, uint8_t *b)
{
    k_spinlock_key_t key = k_spin_lock(&pt->lock);
    int n = ring_buf_get(&pt->ring, b, 1);

    k_spin_unlock(&pt->lock, key);
    return n;
}

/* UART natif : réception par IRQ */
static void native_cb(const struct device *dev, void *user_data)
{
    struct uart_port *pt = user_data;
    uint8_t buf[32];

    if (!uart_irq_update(dev)) {
        return;
    }
    while (uart_irq_rx_ready(dev)) {
        int n = uart_fifo_read(dev, buf, sizeof(buf));

        if (n <= 0) {
            break;
        }
        port_put(pt, buf, n);
    }
}

/* UART_A / UART_B : IRQ du SC16IS752 non câblée -> scrutation */
static void bridge_poll_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    uint8_t buf[64];

    while (1) {
        for (int i = SENSOR_BUS_UART_A; i <= SENSOR_BUS_UART_B; i++) {
            struct uart_port *pt = &ports[i];

            if (!pt->ready) {
                continue;
            }
            int n = sc16is752_read(i - SENSOR_BUS_UART_A, buf, sizeof(buf));

            if (n > 0) {
                port_put(pt, buf, n);
            }
        }
        k_msleep(BRIDGE_POLL_MS);
    }
}

K_THREAD_DEFINE(bridge_tid, 1024, bridge_poll_thread, NULL, NULL, NULL, 4, 0, SYS_FOREVER_MS);

static int native_init(const struct device *dev, struct uart_port *pt)
{
    struct uart_config cfg;

    if (dev == NULL || !device_is_ready(dev)) {
        return -ENODEV;
    }
    if (uart_config_get(dev, &cfg) == 0 && cfg.baudrate != pt->baud) {
        cfg.baudrate = pt->baud;
        int rc = uart_configure(dev, &cfg);

        if (rc) {
            return rc;
        }
    }
    uart_irq_callback_user_data_set(dev, native_cb, pt);
    uart_irq_rx_enable(dev);
    return 0;
}

int sensor_bus_init(void)
{
    bool need_bridge = false;
    int ret = 0;

    find_conflicts();
    for (int i = 0; i < N_SENSORS; i++) {
        last_rc[i] = PRESENCE_UNKNOWN;
        k_mutex_init(&q_lock[i]);
    }

    i2c_ok = device_is_ready(i2c_dev);
    if (!i2c_ok) {
        return -ENODEV;
    }

    /* Vitesse de chaque port : celle du capteur qui l'utilise (un seul par port) */
    for (int i = 0; i < N_SENSORS; i++) {
        const struct sensor_profile *p = sensors[i];

        if (p->bus == SENSOR_BUS_I2C || conflict_with[i] >= 0) {
            continue;
        }
        struct uart_port *pt = &ports[p->bus];

        pt->baud = p->baud;
        need_bridge |= is_bridge(p->bus);
    }

    for (int i = 0; i < SENSOR_N_UART_PORTS; i++) {
        ring_buf_init(&ports[i].ring, sizeof(ports[i].ring_buf), ports[i].ring_buf);
        k_sem_init(&ports[i].rx_sem, 0, 1);
    }

    for (int i = 0; i < SENSOR_N_UART_PORTS; i++) {
        if (!ports[i].baud || is_bridge(i)) {
            continue;
        }
        int rc = native_init(native_dev[i], &ports[i]);

        ports[i].ready = (rc == 0);
        ports[i].err = rc;
        if (rc) {
            printk("! %s: erreur %d\n", port_name[i], rc);
            ret = rc;
        }
    }

    if (need_bridge) {
        bool any_ready = false;

        bridge_err = sc16is752_init();
        for (int i = SENSOR_BUS_UART_A; i <= SENSOR_BUS_UART_B; i++) {
            if (!ports[i].baud) {
                continue;
            }
            ports[i].err = bridge_err ? bridge_err
                                      : sc16is752_configure(i - SENSOR_BUS_UART_A,
                                                            ports[i].baud);
            ports[i].ready = (ports[i].err == 0);
            any_ready |= ports[i].ready;
            if (ports[i].err) {
                printk("! SC16IS752 %s: erreur %d\n", port_name[i], ports[i].err);
                ret = ports[i].err;
            }
        }
        if (any_ready) {
            k_thread_start(bridge_tid);
        }
    }
    return ret;
}

static int port_send(enum sensor_bus bus, const uint8_t *buf, size_t n)
{
    if (bus >= SENSOR_N_UART_PORTS || !ports[bus].ready) {
        return -ENODEV;
    }
    if (!is_bridge(bus)) {
        for (size_t i = 0; i < n; i++) {
            uart_poll_out(native_dev[bus], buf[i]);
        }
        return 0;
    }
    return sc16is752_write(bus - SENSOR_BUS_UART_A, buf, n, K_MSEC(TX_TIMEOUT_MS));
}

/* Un octet reçu, -ETIMEDOUT si rien avant 'end' */
static int uart_get_byte(struct uart_port *pt, uint8_t *b, k_timepoint_t end)
{
    while (port_get(pt, b) == 0) {
        if (k_sem_take(&pt->rx_sem, sys_timepoint_timeout(end)) != 0) {
            return -ETIMEDOUT;
        }
    }
    return 0;
}

static int uart_query(const struct sensor_profile *p, const char *cmd, char *resp,
                      size_t size, k_timeout_t timeout)
{
    k_timepoint_t end = sys_timepoint_calc(timeout);
    struct uart_port *pt = &ports[p->bus];
    char frame[SENSOR_LINE_MAX];
    size_t n;

    if (!pt->ready) {
        return -ENODEV;
    }

    /* Requête : fournie par le capteur (checksum...) ou "cmd" + eol.
     * cmd vide = écoute seule (rien n'est envoyé). */
    if (p->build_request) {
        n = p->build_request(cmd, frame, sizeof(frame));
        if (n == 0) {
            return -EMSGSIZE;
        }
    } else if (cmd[0] == '\0') {
        n = 0;
    } else {
        size_t c = strlen(cmd), e = strlen(p->eol);

        if (c + e > sizeof(frame)) {
            return -EMSGSIZE;
        }
        memcpy(frame, cmd, c);
        memcpy(frame + c, p->eol, e);
        n = c + e;
    }

    port_flush(pt);
    if (n) {
        int rc = port_send(p->bus, (const uint8_t *)frame, n);

        if (rc) {
            return rc;
        }
    }

    /* Réponse : jusqu'au dernier caractère de eol ; \r et \n ignorés */
    size_t eol_len = strlen(p->eol);
    char end_ch = eol_len ? p->eol[eol_len - 1] : '\n';
    size_t len = 0;

    while (1) {
        uint8_t b;

        if (uart_get_byte(pt, &b, end) != 0) {
            return -ETIMEDOUT;
        }
        if (b == (uint8_t)end_ch) {
            if (len == 0) {
                continue;            /* ligne vide : on ignore */
            }
            break;
        }
        if (b == '\r' || b == '\n') {
            continue;
        }
        if (len < size - 1) {
            resp[len++] = (char)b;
        }
    }
    resp[len] = '\0';
    return 0;
}

/* ------------------------------------------------------------------ */
/* I2C (EZO) : commande ASCII, délai, puis lecture "code + texte + 0"  */
/* Code : 1 = OK, 2 = erreur de syntaxe, 254 = pas prêt, 255 = no data */
/* ------------------------------------------------------------------ */

#define I2C_REPLY_MAX 64
#define I2C_POLL_MS   50

int sensor_bus_i2c_query(const struct sensor_profile *p, const char *cmd,
                         char *resp, size_t size, k_timeout_t timeout)
{
    k_timepoint_t end = sys_timepoint_calc(timeout);
    uint8_t buf[I2C_REPLY_MAX];
    int ret = i2c_write(i2c_dev, (const uint8_t *)cmd, strlen(cmd), p->i2c_addr);

    if (ret) {
        return ret;
    }
    k_msleep(p->i2c_wait_ms);

    while (1) {
        ret = i2c_read(i2c_dev, buf, sizeof(buf), p->i2c_addr);
        if (ret) {
            return ret;
        }
        switch (buf[0]) {
        case 1: {
            size_t n = 0;

            while (n + 1 < sizeof(buf) && n < size - 1 && buf[1 + n] != 0) {
                resp[n] = (char)buf[1 + n];
                n++;
            }
            resp[n] = '\0';
            return 0;
        }
        case 254:
            break;                    /* mesure pas encore prête */
        case 255:
            return -ENODATA;
        default:
            return -EIO;
        }
        if (sys_timepoint_expired(end)) {
            return -ETIMEDOUT;
        }
        k_msleep(I2C_POLL_MS);
    }
}

/* ------------------------------------------------------------------ */

int sensor_bus_command(const struct sensor_profile *p, const char *cmd, char *resp,
                       size_t size, k_timeout_t timeout)
{
    int rc = guard(p);
    int idx = index_of(p);

    if (rc) {
        return rc;
    }
    if (idx >= 0) {
        k_mutex_lock(&q_lock[idx], K_FOREVER);
    }
    rc = (p->bus == SENSOR_BUS_I2C)
             ? sensor_bus_i2c_query(p, cmd, resp, size, timeout)
             : uart_query(p, cmd, resp, size, timeout);
    if (idx >= 0) {
        last_rc[idx] = rc;
        k_mutex_unlock(&q_lock[idx]);
    }
    return rc;
}

int sensor_bus_presence(int idx)
{
    if (idx < 0 || idx >= N_SENSORS) {
        return -EINVAL;
    }
    return last_rc[idx];
}

int sensor_bus_probe(int idx)
{
    char resp[SENSOR_LINE_MAX];

    if (idx < 0 || idx >= N_SENSORS) {
        return -EINVAL;
    }
    return sensor_bus_query(sensors[idx], resp, sizeof(resp),
                            K_MSEC(sensors[idx]->acq_timeout_ms));
}

int sensor_bus_query(const struct sensor_profile *p, char *resp, size_t size,
                     k_timeout_t timeout)
{
    return sensor_bus_command(p, p->acq_cmd, resp, size, timeout);
}

/* ------------------------------------------------------------------ */
/* Accès brut UART (commande "tx" de main.c)                           */
/* ------------------------------------------------------------------ */

int sensor_bus_uart_send_raw(const struct sensor_profile *p, const char *txt,
                             const char *eol)
{
    if (p->bus >= SENSOR_N_UART_PORTS) {
        return -EINVAL;
    }
    if (guard(p)) {
        return -EADDRINUSE;
    }
    port_flush(&ports[p->bus]);

    int rc = port_send(p->bus, (const uint8_t *)txt, strlen(txt));

    return rc ? rc : port_send(p->bus, (const uint8_t *)eol, strlen(eol));
}

int sensor_bus_uart_get_byte(const struct sensor_profile *p, uint8_t *b,
                             k_timeout_t timeout)
{
    if (p->bus >= SENSOR_N_UART_PORTS) {
        return -EINVAL;
    }
    return uart_get_byte(&ports[p->bus], b, sys_timepoint_calc(timeout));
}

/* ------------------------------------------------------------------ */
/* État (commande "status" de main.c)                                  */
/* ------------------------------------------------------------------ */

/* Présence d'un capteur en un mot, d'après sa dernière requête */
const char *sensor_bus_presence_str(int idx, char *buf, size_t size)
{
    int rc = sensor_bus_presence(idx);

    if (rc == 0) {
        return "OK";
    }
    if (rc > 0) {
        return "inconnue";
    }
    if (rc == -ETIMEDOUT || (sensors[idx]->bus == SENSOR_BUS_I2C && rc == -EIO)) {
        return "absent";
    }
    snprintk(buf, size, "ERREUR %d", rc);
    return buf;
}

static void print_users(report_out_t out, int bus)
{
    bool first = true;
    char buf[16];

    for (int i = 0; i < N_SENSORS; i++) {
        if (sensors[i]->bus != bus) {
            continue;
        }
        out("%s%d=%s ", first ? "  <- " : ", ", i, sensors[i]->name);
        if (conflict_with[i] >= 0) {
            out("(ignore : voie deja prise)");
        } else {
            out("(%s)", sensor_bus_presence_str(i, buf, sizeof(buf)));
        }
        first = false;
    }
    if (first) {
        out("  <- aucun capteur configure");
    }
    out("\n");
}

void sensor_bus_print_status(report_out_t out, bool probe)
{
    char buf[16];
    int ok = 0, used = 0;

    /* Hors acquisition : on interroge chaque capteur pour savoir s'il est branché */
    if (probe) {
        for (int i = 0; i < N_SENSORS; i++) {
            if (conflict_with[i] < 0) {
                sensor_bus_probe(i);
            }
        }
    }

    out("Bus I2C        : %s", i2c_ok ? "OK" : "ABSENT");
    print_users(out, SENSOR_BUS_I2C);

    out("SC16IS752      : ");
    if (bridge_err > 0) {
        out("non utilise\n");
    } else if (bridge_err == 0) {
        out("OK\n");
    } else {
        out("ERREUR %d (absent ? jumpers I2C ?)\n", bridge_err);
    }

    for (int i = 0; i < SENSOR_N_UART_PORTS; i++) {
        struct uart_port *pt = &ports[i];

        out("%-15s: ", port_name[i]);
        if (!pt->baud) {
            out("non utilise\n");
            continue;
        }
        if (pt->ready) {
            out("OK, %u bauds", pt->baud);
        } else {
            out("ERREUR %d", pt->err);
        }
        print_users(out, i);
    }

    /* Résumé : combien de capteurs répondent vraiment */
    for (int i = 0; i < N_SENSORS; i++) {
        if (conflict_with[i] >= 0) {
            continue;
        }
        used++;
        if (sensor_bus_presence(i) == 0) {
            ok++;
        }
    }
    out("Capteurs       : %d/%d branche(s)", ok, used);
    for (int i = 0, first = 1; i < N_SENSORS; i++) {
        if (conflict_with[i] < 0) {
            out("%s%s %s", first ? "  <- " : ", ", sensors[i]->name,
                   sensor_bus_presence_str(i, buf, sizeof(buf)));
            first = 0;
        }
    }
    out("\n");
}

const char *sensor_bus_name(enum sensor_bus bus)
{
    if (bus == SENSOR_BUS_I2C) {
        return "I2C";
    }
    return (bus < SENSOR_N_UART_PORTS) ? port_name[bus] : "?";
}

int sensor_bus_state(enum sensor_bus bus)
{
    if (bus == SENSOR_BUS_I2C) {
        return i2c_ok ? 0 : -ENODEV;
    }
    if (bus >= SENSOR_N_UART_PORTS) {
        return -EINVAL;
    }
    return ports[bus].ready ? 0 : (ports[bus].err ? ports[bus].err : -ENODEV);
}
