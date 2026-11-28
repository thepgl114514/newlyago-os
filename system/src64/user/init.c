/* ---------------------------------------------------------------------------
 * Newlyago 3.2.8 userland
 *   ring 3 ELF program:
 *     - reads a file through the VFS (open/read/close)
 *     - draws its own panel through graphics syscalls (7/8/9)
 *     - tracks the PS/2 mouse (syscall 10) and echoes keys (syscall 11)
 * -------------------------------------------------------------------------*/
typedef unsigned long long u64;

static long sys3(long nr, long a, long b, long c)
{
    long ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(nr), "D"(a), "S"(b), "d"(c) : "memory");
    return ret;
}

static long sys4(long nr, long a, long b, long c, long d)
{
    register long r10 __asm__("r10") = d;
    long ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(nr), "D"(a), "S"(b), "d"(c), "r"(r10) : "memory");
    return ret;
}

static long sys5(long nr, long a, long b, long c, long d, long e)
{
    register long r10 __asm__("r10") = d;
    register long r8 __asm__("r8") = e;
    long ret;
    __asm__ volatile("int $0x80"
                     : "=a"(ret)
                     : "a"(nr), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8)
                     : "memory");
    return ret;
}

static void puts_(const char *s)
{
    long n = 0;
    while (s[n]) n++;
    sys3(1, 1, (long)s, n);
}

#define RGB(r, g, b) ((long)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

static char numbuf[24];
static const char *itoa(long v)
{
    int i = 0;
    int neg = v < 0;
    unsigned long u = neg ? (unsigned long)(-v) : (unsigned long)v;
    if (!u) numbuf[i++] = '0';
    while (u) { numbuf[i++] = (char)('0' + u % 10); u /= 10; }
    if (neg) numbuf[i++] = '-';
    numbuf[i] = 0;
    for (int a = 0, b = i - 1; a < b; a++, b--) {
        char t = numbuf[a]; numbuf[a] = numbuf[b]; numbuf[b] = t;
    }
    return numbuf;
}

#define X 330
#define Y 292
#define W 292
#define H 192

static void label(long row, const char *text, const char *value, long colour)
{
    long yy = Y + 44 + row * 36;
    sys4(9, X + 10, yy, (long)text, RGB(200, 215, 240));
    sys4(9, X + 176, yy, (long)value, colour);
}

static void panel_frame(void)
{
    sys5(8, X, Y, W, H, RGB(24, 32, 52));
    sys5(8, X, Y, W, 20, RGB(40, 70, 130));
    sys4(9, X + 8, Y + 2, (long)"ring 3 window  (syscalls 7/8/9/10/11)", RGB(255, 255, 255));
}

void _start(void)
{
    puts_("[user] Newlyago 3.2.8 userland started in ring 3\n");
    puts_("[user] running as uid 1000, gid 100\n");
    puts_("[user] VFS read of readme.txt (world readable):\n");

    long fd = sys3(4, (long)"readme.txt", 0, 0);
    char buf[256];
    if (fd >= 0) {
        long n = sys3(5, fd, (long)buf, sizeof(buf) - 1);
        if (n > 0) { buf[n] = 0; puts_(buf); }
        sys3(6, fd, 0, 0);
    } else {
        puts_("[user] open failed\n");
    }

    {
        long denied = sys3(4, (long)"build.txt", 0, 0);
        if (denied < 0) puts_("[user] open(build.txt) denied by permissions\n");
        else {
            puts_("[user] open(build.txt) allowed\n");
            sys3(6, denied, 0, 0);
        }
    }

    panel_frame();
    puts_("[user] interactive loop: move the mouse, press keys\n");

    u64 st[8];
    long last_x = -1, last_y = -1, last_b = -1;
    int key_count = 0;
    char keys[40];
    int keys_len = 0;
    keys[0] = 0;

    for (;;) {
        sys3(10, (long)st, 0, 0);
        if ((long)st[0] != last_x || (long)st[1] != last_y || (long)st[2] != last_b) {
            last_x = (long)st[0];
            last_y = (long)st[1];
            last_b = (long)st[2];
            label(0, "mouse x:", itoa(last_x), RGB(160, 230, 180));
            label(1, "mouse y:", itoa(last_y), RGB(160, 230, 180));
            label(2, "buttons:", itoa(last_b), RGB(230, 200, 120));
            label(6, "packets:", itoa((long)st[3]), RGB(160, 230, 180));
            label(7, "irq12:", itoa((long)st[4]), RGB(160, 230, 180));
        }

        long k = sys3(11, 0, 0, 0);
        if (k >= 0) {
            key_count++;
            if (keys_len < 36) {
                keys[keys_len++] = (char)k;
                keys[keys_len] = 0;
            }
            label(3, "last key:", itoa(k), RGB(230, 200, 120));
            label(4, "keys typed:", keys, RGB(255, 255, 255));
            label(5, "key count:", itoa(key_count), RGB(160, 230, 180));
        }

        sys3(3, 0, 0, 0);       /* yield */
    }
}
