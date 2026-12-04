/*
 * iw2serial - copy print data to an ImageWriter II on a USB serial adapter.
 *
 * macOS's System Integrity Protection blocks third-party CUPS backends, so
 * the queue uses CUPS's own socket:// backend aimed at 127.0.0.1:9101.
 * launchd listens there (inetd style) and starts `iw2serial --inetd` for
 * each job, with the connection on stdin. The data goes out at the link
 * settings MacPalette II used: 9600 baud, 8 data bits, no parity, 2 stop
 * bits, CTS hardware flow control plus XON/XOFF.
 *
 * It also works by hand:
 *     iw2serial [-d /dev/cu.usbserial-XXXX] [file]     (stdin if no file)
 *     iw2serial -l                                      (list candidate ports)
 *
 * Settings come from the command line, then the environment (IW2_DEVICE,
 * IW2_BAUD), then /Library/Printers/ImageWriterII/iw2serial.conf:
 *     device=/dev/cu.usbserial-A10KXYZ   (default: first /dev/cu.usbserial-*)
 *     baud=9600                          (300 1200 2400 9600 19200)
 *     stopbits=2
 *     crtscts=1                          (CTS flow control from printer DTR)
 *     xonxoff=1
 */
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <syslog.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define CONF_PATH "/Library/Printers/ImageWriterII/iw2serial.conf"

typedef struct {
    char device[256];
    int baud;
    int stopbits;
    int crtscts;
    int xonxoff;
} config;

static int g_syslog = 0;

static void logmsg(int prio, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (g_syslog) {
        vsyslog(prio, fmt, ap);
    } else {
        vfprintf(stderr, fmt, ap);
        fputc('\n', stderr);
    }
    va_end(ap);
}

static void trim(char *s)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = 0;
}

static void load_conf(config *c, const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        trim(line);
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || !*p)
            continue;
        char *eq = strchr(p, '=');
        if (!eq)
            continue;
        *eq = 0;
        char *k = p, *v = eq + 1;
        trim(k);
        while (*v == ' ') v++;
        if (!strcmp(k, "device")) snprintf(c->device, sizeof c->device, "%s", v);
        else if (!strcmp(k, "baud")) c->baud = atoi(v);
        else if (!strcmp(k, "stopbits")) c->stopbits = atoi(v);
        else if (!strcmp(k, "crtscts")) c->crtscts = atoi(v);
        else if (!strcmp(k, "xonxoff")) c->xonxoff = atoi(v);
    }
    fclose(f);
}

static int autodetect(char *out, size_t n, int list)
{
    glob_t g;
    int found = 0;
    const char *pats[] = {"/dev/cu.usbserial*", "/dev/cu.usbmodem*", "/dev/cu.SLAB*", "/dev/cu.PL2303*"};
    for (size_t i = 0; i < sizeof pats / sizeof pats[0]; i++) {
        if (glob(pats[i], 0, NULL, &g) == 0) {
            for (size_t j = 0; j < g.gl_pathc; j++) {
                if (list)
                    printf("%s\n", g.gl_pathv[j]);
                if (!found) {
                    snprintf(out, n, "%s", g.gl_pathv[j]);
                    found = 1;
                }
            }
            globfree(&g);
        }
    }
    return found ? 0 : -1;
}

static speed_t baud_const(int b)
{
    switch (b) {
    case 300: return B300;
    case 1200: return B1200;
    case 2400: return B2400;
    case 4800: return B4800;
    case 9600: return B9600;
    case 19200: return B19200;
    default: return 0;
    }
}

static int open_port(const config *c)
{
    int fd;
    time_t start = time(NULL);
    /* Wait for the port: the adapter may be unplugged, or another job may hold it. */
    for (;;) {
        fd = open(c->device, O_RDWR | O_NOCTTY | O_NONBLOCK);
        if (fd >= 0) {
            if (flock(fd, LOCK_EX | LOCK_NB) == 0)
                break;
            close(fd);
        }
        if (time(NULL) - start > 600) {
            logmsg(LOG_ERR, "cannot open %s: %s", c->device, strerror(errno));
            return -1;
        }
        if (time(NULL) - start == 0)
            logmsg(LOG_NOTICE, "waiting for %s (%s)", c->device,
                   fd < 0 ? strerror(errno) : "in use");
        sleep(2);
    }
    ioctl(fd, TIOCEXCL);

    struct termios t;
    if (tcgetattr(fd, &t) < 0) {
        logmsg(LOG_ERR, "tcgetattr %s: %s", c->device, strerror(errno));
        close(fd);
        return -1;
    }
    cfmakeraw(&t);
    speed_t sp = baud_const(c->baud);
    cfsetispeed(&t, sp);
    cfsetospeed(&t, sp);
    t.c_cflag &= ~(tcflag_t)(CSIZE | PARENB | CSTOPB | CRTSCTS);
    t.c_cflag |= CS8 | CREAD | CLOCAL;
    if (c->stopbits == 2)
        t.c_cflag |= CSTOPB;
    if (c->crtscts)
        t.c_cflag |= CCTS_OFLOW; /* stop sending while the printer drops DTR */
    t.c_iflag &= ~(tcflag_t)(IXON | IXOFF | IXANY);
    if (c->xonxoff)
        t.c_iflag |= IXON;
    t.c_cc[VSTART] = 0x11;
    t.c_cc[VSTOP] = 0x13;
    t.c_cc[VMIN] = 0;
    t.c_cc[VTIME] = 0;
    if (tcsetattr(fd, TCSANOW, &t) < 0) {
        logmsg(LOG_ERR, "tcsetattr %s: %s", c->device, strerror(errno));
        close(fd);
        return -1;
    }
    int bits = TIOCM_DTR | TIOCM_RTS;
    ioctl(fd, TIOCMBIS, &bits);
    tcflush(fd, TCIOFLUSH);
    /* back to blocking writes; poll() supplies the timeouts */
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    return fd;
}

static int cts_state(int fd)
{
    int bits = 0;
    if (ioctl(fd, TIOCMGET, &bits) < 0)
        return -1;
    return (bits & TIOCM_CTS) != 0;
}

static int write_all(int fd, const unsigned char *p, size_t n, const config *c)
{
    time_t stalled_since = 0;
    int warned = 0;
    while (n > 0) {
        struct pollfd pf = {fd, POLLOUT, 0};
        int r = poll(&pf, 1, 5000);
        if (r < 0 && errno == EINTR)
            continue;
        if (r == 0) {
            if (!stalled_since)
                stalled_since = time(NULL);
            if (!warned && time(NULL) - stalled_since >= 15) {
                int cts = cts_state(fd);
                logmsg(LOG_WARNING, "printer not accepting data%s - is it SELECTed, with paper and the cable's handshake line connected?",
                       cts == 0 ? " (CTS low)" : "");
                warned = 1;
            }
            continue;
        }
        ssize_t w = write(fd, p, n > 1024 ? 1024 : n);
        if (w < 0) {
            if (errno == EINTR || errno == EAGAIN)
                continue;
            logmsg(LOG_ERR, "write: %s", strerror(errno));
            return -1;
        }
        if (warned) {
            logmsg(LOG_NOTICE, "printer resumed");
            warned = 0;
        }
        stalled_since = 0;
        p += w;
        n -= (size_t)w;
    }
    (void)c;
    return 0;
}

static void usage(void)
{
    fprintf(stderr, "usage: iw2serial [-d device] [-b baud] [-s 1|2] [-H 0|1] [-x 0|1] [--inetd] [file]\n"
                    "       iw2serial -l    list serial ports\n");
    exit(2);
}

int main(int argc, char **argv)
{
    config c = {"", 9600, 2, 1, 1};
    load_conf(&c, CONF_PATH);
    const char *e;
    if ((e = getenv("IW2_DEVICE")) && *e) snprintf(c.device, sizeof c.device, "%s", e);
    if ((e = getenv("IW2_BAUD")) && *e) c.baud = atoi(e);

    const char *file = NULL;
    int inetd = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--inetd")) inetd = 1;
        else if (!strcmp(argv[i], "-l")) { char d[256]; return autodetect(d, sizeof d, 1) ? 1 : 0; }
        else if (!strcmp(argv[i], "-d") && i + 1 < argc) snprintf(c.device, sizeof c.device, "%s", argv[++i]);
        else if (!strcmp(argv[i], "-b") && i + 1 < argc) c.baud = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-s") && i + 1 < argc) c.stopbits = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-H") && i + 1 < argc) c.crtscts = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-x") && i + 1 < argc) c.xonxoff = atoi(argv[++i]);
        else if (argv[i][0] == '-') usage();
        else file = argv[i];
    }
    if (inetd) {
        g_syslog = 1;
        openlog("iw2serial", LOG_PID, LOG_LPR);
    }
    signal(SIGPIPE, SIG_IGN);

    if (!baud_const(c.baud)) {
        logmsg(LOG_ERR, "unsupported baud rate %d", c.baud);
        return 1;
    }
    if (!c.device[0] && autodetect(c.device, sizeof c.device, 0)) {
        logmsg(LOG_ERR, "no USB serial adapter found (/dev/cu.usbserial*); set device= in %s", CONF_PATH);
        return 1;
    }

    int in = 0;
    if (file && (in = open(file, O_RDONLY)) < 0) {
        logmsg(LOG_ERR, "%s: %s", file, strerror(errno));
        return 1;
    }

    int fd = open_port(&c);
    if (fd < 0)
        return 1;
    logmsg(LOG_INFO, "printing to %s at %d baud, 8N%d, CTS %s, XON/XOFF %s", c.device, c.baud,
           c.stopbits, c.crtscts ? "on" : "off", c.xonxoff ? "on" : "off");

    unsigned char buf[8192];
    long total = 0;
    int rc = 0;
    for (;;) {
        ssize_t n = read(in, buf, sizeof buf);
        if (n < 0) {
            if (errno == EINTR) continue;
            logmsg(LOG_ERR, "read: %s", strerror(errno));
            rc = 1;
            break;
        }
        if (n == 0)
            break;
        if (write_all(fd, buf, (size_t)n, &c)) {
            rc = 1;
            break;
        }
        total += n;
    }
    tcdrain(fd); /* return only once the bytes have left the adapter */
    close(fd);
    if (inetd)
        shutdown(1, SHUT_WR);
    logmsg(LOG_INFO, "sent %ld bytes", total);
    return rc;
}
