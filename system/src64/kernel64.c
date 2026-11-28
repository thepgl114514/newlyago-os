/* ===========================================================================
 * Newlyago OS 3.0.0 - 64-bit kernel (long mode)
 *   paging, GDT/TSS, ring 3, int 0x80 syscalls, preemptive round-robin
 * ===========================================================================*/
typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;

#include "ramdisk.h"
#include "font_cn.h"

#define COM1 0x3F8
#define VGA  0xB8000u

/* ---------------------------------------------------------------- port I/O */
static inline void outb(u16 p, u8 v) { __asm__ volatile("out dx, al" ::"d"(p), "a"(v)); }
static inline u8   inb(u16 p)        { u8 r; __asm__ volatile("in al, dx" : "=a"(r) : "d"(p)); return r; }
static inline void io_wait(void)     { outb(0x80, 0); }
static inline void outw(u16 p, u16 v) { __asm__ volatile("out dx, ax" ::"d"(p), "a"(v)); }
static inline u16 inw(u16 p) { u16 r; __asm__ volatile("in ax, dx" : "=a"(r) : "d"(p)); return r; }

/* ------------------------------------------------------------------ serial */
static void serial_init(void)
{
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x80);
    outb(COM1 + 0, 0x01);           /* divisor 1 = 115200 */
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03);
    outb(COM1 + 2, 0xC7);
    outb(COM1 + 4, 0x0B);
}

static void serial_putc(char c)
{
    while (!(inb(COM1 + 5) & 0x20)) { }
    outb(COM1, (u8)c);
    if (c == '\n') serial_putc('\r');
}

/* --------------------------------------------------------------- VGA text */
static volatile u16 *const vga = (u16 *)VGA;
static int vrow, vcol;

static void vga_clear(void)
{
    for (int i = 0; i < 80 * 25; i++) vga[i] = 0x0720;
    vrow = vcol = 0;
}

static void vga_scroll(void)
{
    for (int i = 0; i < 80 * 24; i++) vga[i] = vga[i + 80];
    for (int i = 80 * 24; i < 80 * 25; i++) vga[i] = 0x0720;
    vrow = 24;
}

static void vga_putc(char c)
{
    if (c == '\n') { vcol = 0; vrow++; }
    else if (c == '\r') { vcol = 0; }
    else {
        vga[vrow * 80 + vcol] = (u16)(0x0700 | (u8)c);
        if (++vcol >= 80) { vcol = 0; vrow++; }
    }
    if (vrow >= 25) vga_scroll();
}

void *memset(void *d, int c, unsigned long n)
{
    u8 *p = (u8 *)d;
    while (n--) *p++ = (u8)c;
    return d;
}

void *memcpy(void *d, const void *s, unsigned long n)
{
    u8 *a = (u8 *)d;
    const u8 *b = (const u8 *)s;
    while (n--) *a++ = *b++;
    return d;
}

/* ------------------------------------------------------------------ output */
static void con_putc(char c);

static void kputc(char c)
{
    serial_putc(c);
    vga_putc(c);
    con_putc(c);
}

static void kputs(const char *s)
{
    while (*s) kputc(*s++);
}

static void kputhex(u64 v)
{
    const char *d = "0123456789abcdef";
    kputs("0x");
    for (int i = 60; i >= 0; i -= 4) kputc(d[(v >> i) & 0xF]);
}

static void kputhex2(u8 v)
{
    const char *d = "0123456789abcdef";
    kputc(d[v >> 4]);
    kputc(d[v & 0xF]);
}

static void kputdec(u64 v)
{
    char buf[24];
    int i = 0;
    if (v == 0) { kputc('0'); return; }
    while (v) { buf[i++] = (char)('0' + v % 10); v /= 10; }
    while (i--) kputc(buf[i]);
}

/* ------------------------------------------------------------------ ramdisk */
static const struct rd_file *rd_find(const char *name)
{
    for (int i = 0; ramdisk[i].name; i++) {
        const char *a = ramdisk[i].name;
        const char *b = name;
        while (*a && *a == *b) { a++; b++; }
        if (!*a && !*b) return &ramdisk[i];
    }
    return 0;
}

/* -------------------------------------------------------------- ELF64 loader */
typedef struct {
    unsigned char e_ident[16];
    unsigned short e_type, e_machine;
    unsigned int e_version;
    unsigned long long e_entry, e_phoff, e_shoff;
    unsigned int e_flags;
    unsigned short e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx;
} Elf64_Ehdr;

typedef struct {
    unsigned int p_type, p_flags;
    unsigned long long p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align;
} Elf64_Phdr;

#define PT_LOAD 1
#define USER_LO 0x400000ull
#define USER_HI 0x7FFFFFull

static int elf_load(const unsigned char *img, unsigned long size, u64 *entry)
{
    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)img;
    if (size < sizeof(Elf64_Ehdr)) return -1;
    if (eh->e_ident[0] != 0x7f || eh->e_ident[1] != 'E' ||
        eh->e_ident[2] != 'L' || eh->e_ident[3] != 'F') return -2;
    if (eh->e_type != 2 || eh->e_machine != 62) return -3;

    for (int i = 0; i < eh->e_phnum; i++) {
        const Elf64_Phdr *ph = (const Elf64_Phdr *)(img + eh->e_phoff +
                                                    (u64)i * eh->e_phentsize);
        if (ph->p_type != PT_LOAD) continue;
        if (ph->p_vaddr < USER_LO || ph->p_vaddr + ph->p_memsz > USER_HI)
            return -4;
        u8 *dst = (u8 *)ph->p_vaddr;
        for (u64 k = 0; k < ph->p_filesz; k++) dst[k] = img[ph->p_offset + k];
        for (u64 k = ph->p_filesz; k < ph->p_memsz; k++) dst[k] = 0;
    }
    *entry = eh->e_entry;
    return 0;
}

/* ------------------------------------------------------------- credentials */
static u32 cur_uid;                     /* 0 = root */
static u32 cur_gid;


struct vfs_fd {
    const unsigned char *data;
    u64 size;
    u64 off;
    int used;
};

static struct vfs_fd fds[8];
static int fd_ready;

static void vfs_init(void)
{
    for (int i = 0; i < 8; i++) { fds[i].used = 0; fds[i].off = 0; }
    fd_ready = 1;
}

static int vfs_open(const char *name)
{
    if (!fd_ready) vfs_init();
    const struct rd_file *f = rd_find(name);
    if (!f) return -1;

    /* permission check: root bypasses, otherwise owner/group/other mode bits */
    if (cur_uid != 0) {
        int allowed = 0;
        if ((u32)f->uid == cur_uid && (f->mode & 1)) allowed = 1;
        else if ((u32)f->gid == cur_gid && (f->mode & 2)) allowed = 1;
        else if (f->mode & 4) allowed = 1;
        if (!allowed) return -2;        /* EACCES */
    }
    for (int i = 0; i < 8; i++) {
        if (!fds[i].used) {
            fds[i].used = 1;
            fds[i].data = f->data;
            fds[i].size = f->size;
            fds[i].off = 0;
            return i + 3;
        }
    }
    return -1;
}

static long vfs_read(int fd, u8 *buf, u64 len)
{
    int i = fd - 3;
    if (i < 0 || i >= 8 || !fds[i].used) return -1;
    u64 left = fds[i].size - fds[i].off;
    if (len > left) len = left;
    for (u64 k = 0; k < len; k++) buf[k] = fds[i].data[fds[i].off + k];
    fds[i].off += len;
    return (long)len;
}

static int vfs_close(int fd)
{
    int i = fd - 3;
    if (i < 0 || i >= 8 || !fds[i].used) return -1;
    fds[i].used = 0;
    return 0;
}

/* --------------------------------------------------------------- graphics */
#include "font8x16.h"

#define RGB565(r, g, b) ((u16)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define CHAR_W 16
#define CHAR_H 32

static volatile u16 *fb_mem;
static u32 fb_pitch, fb_w, fb_h;
static int fb_ok;
static int cur_x = 16, cur_y = 96;

static void gfx_init(void)
{
    volatile u32 *info = (u32 *)0x5000;
    if (info[0] != 0x4246474E) return;          /* 'NGFB' */
    fb_pitch = info[1];
    fb_w = info[2];
    fb_h = info[3];
    u32 bpp = info[4];
    u32 base = info[5];
    if (bpp != 16 || !base || !fb_pitch || !fb_w || !fb_h) return;
    fb_mem = (volatile u16 *)(u64)base;
    fb_ok = 1;
}

static void fb_pixel(u32 x, u32 y, u16 c)
{
    if (x >= fb_w || y >= fb_h) return;
    fb_mem[y * (fb_pitch >> 1) + x] = c;
}

static void fb_fill(u32 x, u32 y, u32 w, u32 h, u16 c)
{
    if (!fb_ok) return;
    if (x >= fb_w || y >= fb_h) return;
    if (x + w > fb_w) w = fb_w - x;
    if (y + h > fb_h) h = fb_h - y;
    for (u32 row = 0; row < h; row++) {
        volatile u16 *line = fb_mem + (y + row) * (fb_pitch >> 1) + x;
        for (u32 col = 0; col < w; col++) line[col] = c;
    }
}

static void fb_rect(u32 x, u32 y, u32 w, u32 h, u16 c)
{
    fb_fill(x, y, w, 1, c);
    fb_fill(x, y + h - 1, w, 1, c);
    fb_fill(x, y, 1, h, c);
    fb_fill(x + w - 1, y, 1, h, c);
}

/* one 8x16 glyph scaled 2x -> 16x32 */
static void fb_glyph(u32 x, u32 y, const unsigned char *glyph, u16 fg, u16 bg)
{
    for (int row = 0; row < 16; row++) {
        unsigned char bits = glyph[row];
        for (int col = 0; col < 8; col++) {
            u16 c = (bits & (0x80 >> col)) ? fg : bg;
            fb_fill(x + (u32)col * 2, y + (u32)row * 2, 2, 2, c);
        }
    }
}


static void fb_char(u32 x, u32 y, char c, u16 fg, u16 bg)
{
    unsigned char ch = (unsigned char)c;
    if (ch < 32 || ch > 126) ch = '?';
    fb_glyph(x, y, font8x16[ch - 32], fg, bg);
}

static void gfx_desktop(void)
{
    if (!fb_ok) return;
    fb_fill(0, 0, fb_w, fb_h, RGB565(30, 34, 44));
}

static void fb_puts(u32 x, u32 y, const char *str, u16 fg, u16 bg)
{
    if (!fb_ok) return;
    u32 cx = x;
    for (int i = 0; str[i]; i++) {
        unsigned char ch = (unsigned char)str[i];
        if (ch < 32 || ch > 126) ch = '?';
        fb_glyph(cx, y, font8x16[ch - 32], fg, bg);
        cx += CHAR_W;
        if (cx + CHAR_W > fb_w) break;
    }
}

static void con_putc(char c)
{
    if (!fb_ok) return;
    if (c == '\n') {
        cur_x = 22;
        cur_y += CHAR_H;
        if (cur_y > fb_h - 96) cur_y = 40;
        return;
    }
    if (c == '\r') { cur_x = 22; return; }
    fb_char(cur_x, cur_y, c, RGB565(220, 230, 245), RGB565(16, 20, 32));
    cur_x += CHAR_W;
    if (cur_x + CHAR_W > fb_w - 10) {
        cur_x = 22;
        cur_y += CHAR_H;
        if (cur_y > fb_h - 96) cur_y = 40;
    }
}


/* ------------------------------------------------------------ CJK support */
static void fb_fill(u32 x, u32 y, u32 w, u32 h, u16 c);
static void fb_puts(u32 x, u32 y, const char *s, u16 fg, u16 bg);

static int ui_lang;                     /* 0 = english, 1 = chinese */

static int str_eq(const char *a, const char *b)
{
    int i = 0;
    while (a[i] && b[i]) { if (a[i] != b[i]) return 0; i++; }
    return a[i] == b[i];
}

static const struct cn_glyph *cn_lookup(u32 cp)
{
    int lo = 0, hi = CN_COUNT - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (cn_font[mid].cp == cp) return &cn_font[mid];
        if (cn_font[mid].cp < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    return 0;
}

static u32 utf8_next(const char **pp)
{
    const u8 *p = (const u8 *)*pp;
    u32 c = p[0];
    if (c < 0x80) { *pp += 1; return c; }
    if ((c & 0xE0) == 0xC0) {
        if (!p[1]) { *pp += 1; return c; }
        *pp += 2;
        return ((c & 0x1F) << 6) | (p[1] & 0x3F);
    }
    if ((c & 0xF0) == 0xE0) {
        if (!p[1] || !p[2]) { *pp += 1; return c; }
        *pp += 3;
        return ((c & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
    }
    *pp += 1;
    return c;
}

static u32 fb_puts_utf8(u32 x, u32 y, const char *str, u16 fg, u16 bg)
{
    const char *p = str;
    while (*p) {
        u32 cp = utf8_next(&p);
        if (cp < 0x80) {
            char one[2] = { (char)cp, 0 };
            fb_puts(x, y, one, fg, bg);
            x += CHAR_W;
        } else {
            const struct cn_glyph *g = cn_lookup(cp);
            if (g) {
                for (int row = 0; row < CN_GLYPH; row++) {
                    u32 bits = g->rows[row];
                    for (int col = 0; col < CN_GLYPH; col++) {
                        if (!(bits & (1u << (CN_GLYPH - 1 - col)))) continue;
                        fb_fill(x + (u32)col * 2, y + 4 + (u32)row * 2, 2, 2, fg);
                    }
                }
            }
            x += CN_GLYPH * 2;
        }
        if (x > fb_w) break;
    }
    return x;
}

struct tr_pair { const char *en; const char *zh; };
static const struct tr_pair tr_tab[] = {
    { "Console", "\xe6\x8e\xa7\xe5\x88\xb6\xe5\x8f\xb0" },
    { "Browser", "\xe6\xb5\x8f\xe8\xa7\x88\xe5\x99\xa8" },
    { "Notes", "\xe7\xac\x94\xe8\xae\xb0" },
    { "Mines", "\xe6\x89\xab\xe9\x9b\xb7" },
    { "Shell", "\xe7\xbb\x88\xe7\xab\xaf" },
    { "Start", "\xe5\xbc\x80\xe5\xa7\x8b" },
    { "New Super Notes", "\xe8\xb6\x85\xe7\xba\xa7\xe7\xac\x94\xe8\xae\xb0" },
    { "Minesweeper", "\xe6\x89\xab\xe9\x9b\xb7" },
    { "Search documents", "\xe6\x96\x87\xe6\xa1\xa3\xe6\x90\x9c\xe7\xb4\xa2" },
    { "Run ring-3 program", "\xe8\xbf\x90\xe8\xa1\x8c\xe7\x94\xa8\xe6\x88\xb7\xe7\xa8\x8b\xe5\xba\x8f" },
    { "About Newlyago", "\xe5\x85\xb3\xe4\xba\x8e" },
    { "Restart", "\xe9\x87\x8d\xe5\x90\xaf" },
    { "Player", "\xe6\x92\xad\xe6\x94\xbe\xe5\x99\xa8" },
    { "Media Player", "\xe5\xaa\x92\xe4\xbd\x93\xe6\x92\xad\xe6\x94\xbe\xe5\x99\xa8" },
    { "type an address above and press Enter", "\xe5\x9c\xa8\xe4\xb8\x8a\xe6\x96\xb9\xe8\xbe\x93\xe5\x85\xa5\xe5\x9c\xb0\xe5\x9d\x80\xe5\x90\x8e\xe6\x8c\x89\xe5\x9b\x9e\xe8\xbd\xa6" },
    { "10 mines", "10 \xe4\xb8\xaa\xe9\x9b\xb7" },
    { "you win!", "\xe8\x83\x9c\xe5\x88\xa9" },
    { 0, 0 }
};

static const char *tr(const char *en)
{
    if (!ui_lang) return en;
    for (int i = 0; tr_tab[i].en; i++)
        if (str_eq(en, tr_tab[i].en)) return tr_tab[i].zh;
    return en;
}

/* ------------------------------------------------------------ input state */
static unsigned int mouse_packets;
static unsigned int mouse_irqs;
static unsigned int mouse_polls;

static u8 kb_buf[128];
static int kb_head, kb_tail;

/* ---------------------------------------------------------------- PS/2 mouse */
static volatile int mouse_x = 320, mouse_y = 240;
static volatile int mouse_btn;
static int mouse_drawn;
static int mouse_ready;
static int mouse_cycle;
static u8 mouse_pkt[3];

static const u16 cursor_rows[18] = {
    0x800, 0xC00, 0xE00, 0xF00, 0xF80, 0xFC0, 0xFE0, 0xFF0, 0xFF8,
    0xC00, 0xC00, 0xC00, 0xC00, 0x000, 0x000, 0x000, 0x000, 0x000
};
static u16 cursor_saved[12 * 18];
static int cursor_sx, cursor_sy;

static void ps2_wait_write(void)
{
    for (int i = 0; i < 100000; i++)
        if (!(inb(0x64) & 0x02)) return;
}

static void ps2_wait_read(void)
{
    for (int i = 0; i < 100000; i++)
        if (inb(0x64) & 0x01) return;
}

static void mouse_cmd(u8 cmd)
{
    ps2_wait_write();
    outb(0x64, 0xD4);
    ps2_wait_write();
    outb(0x60, cmd);
    ps2_wait_read();
    inb(0x60);
}

static void cursor_restore(void)
{
    if (!mouse_drawn || !fb_ok) return;
    for (int row = 0; row < 18; row++)
        for (int col = 0; col < 12; col++) {
            u32 px = (u32)(cursor_sx + col), py = (u32)(cursor_sy + row);
            if (px < fb_w && py < fb_h)
                fb_mem[py * (fb_pitch >> 1) + px] = cursor_saved[row * 12 + col];
        }
    mouse_drawn = 0;
}

static void cursor_draw(int x, int y)
{
    if (!fb_ok) return;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > (int)fb_w - 12) x = (int)fb_w - 12;
    if (y > (int)fb_h - 18) y = (int)fb_h - 18;
    cursor_sx = x;
    cursor_sy = y;
    for (int row = 0; row < 18; row++)
        for (int col = 0; col < 12; col++) {
            u32 px = (u32)(x + col), py = (u32)(y + row);
            if (px >= fb_w || py >= fb_h) continue;
            u32 idx = (u32)(row * 12 + col);
            cursor_saved[idx] = fb_mem[py * (fb_pitch >> 1) + px];
            if (cursor_rows[row] & (0x800 >> col))
                fb_mem[py * (fb_pitch >> 1) + px] = RGB565(255, 255, 255);
        }
    mouse_drawn = 1;
}

static void cursor_move(int x, int y)
{
    y = mouse_y;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > (int)fb_w - 12) x = (int)fb_w - 12;
    if (y > (int)fb_h - 18) y = (int)fb_h - 18;
    cursor_restore();
    cursor_draw(x, y);
    mouse_drawn = 1;
}

static void cursor_update(void)
{
    cursor_restore();
    cursor_draw(mouse_x, mouse_y);
}

static void mouse_init(void)
{
    ps2_wait_write();
    outb(0x64, 0xA8);                   /* enable auxiliary device */

    ps2_wait_write();
    outb(0x64, 0x20);                   /* read config byte */
    ps2_wait_read();
    u8 cfg = inb(0x60);
    cfg |= 0x03;                        /* IRQ1 (keyboard) + IRQ12 (mouse) */
    cfg &= (u8)~0x20;                   /* enable aux clock */
    ps2_wait_write();
    outb(0x64, 0x60);
    ps2_wait_write();
    outb(0x60, cfg);

    mouse_cmd(0xF6);                    /* set defaults */
    mouse_cmd(0xF4);                    /* enable reporting */
    mouse_cycle = 0;
    mouse_ready = 1;
}

static static void mouse_feed(u8 b)
{
    switch (mouse_cycle) {
    case 0:
        if (!(b & 0x08)) return;
        mouse_pkt[0] = b;
        mouse_cycle = 1;
        break;
    case 1:
        mouse_pkt[1] = b;
        mouse_cycle = 2;
        break;
    default: {
        mouse_pkt[2] = b;
        mouse_cycle = 0;
        int dx = (int)mouse_pkt[1];
        int dy = (int)mouse_pkt[2];
        if (mouse_pkt[0] & 0x10) dx -= 256;
        if (mouse_pkt[0] & 0x20) dy -= 256;
        mouse_packets++;
        mouse_btn = mouse_pkt[0] & 0x07;
        mouse_x += dx;
        mouse_y -= dy;
        if (mouse_x < 0) mouse_x = 0;
        if (mouse_y < 0) mouse_y = 0;
        if (mouse_x > (int)fb_w - 1) mouse_x = (int)fb_w - 1;
        if (mouse_y > (int)fb_h - 1) mouse_y = (int)fb_h - 1;
        cursor_update();
        break;
    }
    }
}

void mouse_irq(void)
{
    mouse_irqs++;
    for (int i = 0; i < 32; i++) {
        u8 st = inb(0x64);
        if (!(st & 0x01) || !(st & 0x20)) break;
        mouse_feed(inb(0x60));
    }
    outb(0xA0, 0x20);
    outb(0x20, 0x20);
}

/* polling fallback: QEMU's i8042 does not raise IRQ12 for this driver, so the
   timer and the mouse syscall drain the controller directly */
static void mouse_poll(void)
{
    for (int i = 0; i < 32; i++) {
        u8 st = inb(0x64);
        if (!(st & 0x01) || !(st & 0x20)) break;
        mouse_polls++;
        mouse_feed(inb(0x60));
    }
}

static const char kbd_map[128] = {
    0, 27, '1','2','3','4','5','6','7','8','9','0','-','=', '\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,'a','s','d','f','g','h','j','k','l',';','\'','`',
    0,'\\','z','x','c','v','b','n','m',',','.','/',0,'*',0,' '
};

static const char kbd_shift[128] = {
    0, 27, '!','@','#','$','%','^','&','*','(',')','_','+', '\b',
    '\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',
    0,'A','S','D','F','G','H','J','K','L',':','"','~',
    0,'|','Z','X','C','V','B','N','M','<','>','?',0,'*',0,' '
};

static int kbd_shift_down;

void kb_irq(void)
{
    /* the 8042 has a single-byte output buffer: if we do not drain it, keys
       typed while the CPU is busy drawing are simply lost */
    for (int guard = 0; guard < 32; guard++) {
        u8 st = inb(0x64);
        if (!(st & 0x01)) break;
        if (st & 0x20) break;           /* mouse byte: leave it to mouse_poll */
        u8 sc = inb(0x60);

        if (sc == 0x2A || sc == 0x36) { kbd_shift_down = 1; continue; }
        if (sc == 0xAA || sc == 0xB6) { kbd_shift_down = 0; continue; }
        if (sc & 0x80) continue;

        char c = (sc < 128) ? (kbd_shift_down ? kbd_shift[sc] : kbd_map[sc]) : 0;
        if (c) {
            int next = (kb_head + 1) & 127;
            if (next != kb_tail) {
                kb_buf[kb_head] = (u8)c;
                kb_head = next;
            }
        }
    }
    outb(0x20, 0x20);
}

static int kb_read(void)
{
    if (kb_tail == kb_head) return -1;
    int c = kb_buf[kb_tail];
    kb_tail = (kb_tail + 1) & 127;
    return c;
}

/* ------------------------------------------------------------------ network */
static inline void outl(u16 port, u32 v) { __asm__ volatile("out dx, eax" ::"d"(port), "a"(v)); }
static inline u32 inl(u16 port) { u32 r; __asm__ volatile("in eax, dx" : "=a"(r) : "d"(port)); return r; }

#define RX_RING_ADDR 0x800000u
#define TX_BUF_ADDR  0x810000u
#define PKT_BUF_ADDR 0x820000u
#define RX_RING_SIZE 8192u

static u16 nic_io;
static u8 net_mac[6];
static u32 rx_ptr;
static int net_up;
static u32 pkt_len;
static u8 *const pkt = (u8 *)PKT_BUF_ADDR;
static u8 arp_mac[6];
static u32 arp_ip;
static u32 tx_idx;

#define MY_IP   0x0A00020Fu             /* 10.0.2.15 */
#define GW_IP   0x0A000202u             /* 10.0.2.2  */

static u32 be32(u32 v) { return ((v & 0xFF) << 24) | ((v & 0xFF00) << 8) | ((v >> 8) & 0xFF00) | ((v >> 24) & 0xFF); }
static u16 be16(u16 v) { return (u16)((v >> 8) | (v << 8)); }

static u32 pci_read(u8 bus, u8 dev, u8 fn, u8 off)
{
    u32 addr = 0x80000000u | ((u32)bus << 16) | ((u32)dev << 11) | ((u32)fn << 8) | (off & 0xFC);
    outl(0xCF8, addr);
    return inl(0xCFC);
}

static void pci_write(u8 bus, u8 dev, u8 fn, u8 off, u32 v)
{
    u32 addr = 0x80000000u | ((u32)bus << 16) | ((u32)dev << 11) | ((u32)fn << 8) | (off & 0xFC);
    outl(0xCF8, addr);
    outl(0xCFC, v);
}

static u16 ip_csum(const u8 *d, int n)
{
    u32 sum = 0;
    for (int i = 0; i + 1 < n; i += 2) sum += (u32)((d[i] << 8) | d[i + 1]);
    if (n & 1) sum += (u32)(d[n - 1] << 8);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (u16)~sum;
}

static int rtl_init(void)
{
    int found = 0;
    for (int dev = 0; dev < 32 && !found; dev++) {
        u32 id = pci_read(0, (u8)dev, 0, 0);
        if ((id & 0xFFFF) == 0x10EC && (id >> 16) == 0x8139) {
            u32 bar = pci_read(0, (u8)dev, 0, 0x10);
            if (bar & 1) {
                nic_io = (u16)(bar & 0xFFFC);
                u32 cmd = pci_read(0, (u8)dev, 0, 0x04);
                pci_write(0, (u8)dev, 0, 0x04, cmd | 0x0005);
                found = 1;
            }
        }
    }
    if (!found) return 0;

    for (int i = 0; i < 6; i++) net_mac[i] = inb((u16)(nic_io + i));

    outb(nic_io + 0x52, 0x00);          /* power on */
    for (int i = 0; i < 1000000 && (inb(nic_io + 0x52) & 1) == 0; i++) { }

    outb(nic_io + 0x37, 0x10);          /* reset */
    for (int i = 0; i < 1000000 && (inb(nic_io + 0x37) & 0x10); i++) { }

    outl(nic_io + 0x30, RX_RING_ADDR);  /* RBSTART */
    outl(nic_io + 0x44, 0x0000000F);    /* RCR */
    outl(nic_io + 0x40, 0x03000700);    /* TCR */
    outl(nic_io + 0x3C, 0x00000005);    /* IMR: RxOK + TxOK */
    outb(nic_io + 0x3E, 0xFF);          /* ISR clear */
    outw(nic_io + 0x38, (u16)(0 - 16));  /* CAPR: empty ring */
    outb(nic_io + 0x37, 0x0C);          /* RE | TE */

    rx_ptr = 0;
    net_up = 1;
    return 1;
}

static int net_poll(void)
{
    if (!net_up) return 0;

    /* CBR advances as the NIC DMAs a frame; ISR's RxOK is unreliable here */
    u16 cbr = (u16)(inw(nic_io + 0x3A) & (RX_RING_SIZE - 1));
    u32 p = rx_ptr & (RX_RING_SIZE - 1);
    u32 avail = (u32)((cbr - p) & (RX_RING_SIZE - 1));
    if (avail < 8) return 0;

    u8 *ring = (u8 *)RX_RING_ADDR;
    u8 hdr[4];
    for (int i = 0; i < 4; i++) hdr[i] = ring[(p + i) & (RX_RING_SIZE - 1)];

    u16 rec = (u16)(hdr[2] | (hdr[3] << 8));    /* little-endian! */
    if (rec < 8 || rec > 1604) {
        rx_ptr = cbr;                           /* corrupt: resync */
        outw(nic_io + 0x38, (u16)((rx_ptr - 16) & (RX_RING_SIZE - 1)));
        return 0;
    }
    if (avail < (u32)rec + 4) return 0;         /* frame not complete yet */

    u32 len = (u32)rec - 4;
    if (len > 1600) len = 1600;
    pkt_len = len;
    for (u32 i = 0; i < len; i++) pkt[i] = ring[(p + 4 + i) & (RX_RING_SIZE - 1)];

    rx_ptr = (p + rec + 4 + 3) & ~3u;
    rx_ptr &= (RX_RING_SIZE - 1);
    outw(nic_io + 0x38, (u16)((rx_ptr - 16) & (RX_RING_SIZE - 1)));
    outw(nic_io + 0x3E, inw(nic_io + 0x3E));
    return (int)len;
}

static void net_send(const u8 *frame, u32 len)
{
    u8 *tx = (u8 *)TX_BUF_ADDR;
    for (u32 i = 0; i < len; i++) tx[i] = frame[i];
    u32 i = tx_idx & 3;
    outl(nic_io + 0x20 + i * 4, TX_BUF_ADDR);
    outl(nic_io + 0x10 + i * 4, len);
    tx_idx = (i + 1) & 3;
    for (int spin = 0; spin < 2000000; spin++) {
        if (inl(nic_io + 0x10 + i * 4) & 0x8000) break;
    }
}

static u32 eth_begin(u8 *f, const u8 *dst, u16 type)
{
    for (int i = 0; i < 6; i++) f[i] = dst[i];
    for (int i = 0; i < 6; i++) f[6 + i] = net_mac[i];
    f[12] = (u8)(type >> 8);
    f[13] = (u8)(type & 0xFF);
    return 14;
}

static int arp_resolve(u32 ip)
{
    u8 f[64];
    u32 n = eth_begin(f, (const u8 *)"\xFF\xFF\xFF\xFF\xFF\xFF", 0x0806);
    f[n++] = 0; f[n++] = 1;             /* htype ethernet */
    f[n++] = 0x08; f[n++] = 0x00;       /* ptype IPv4 */
    f[n++] = 6; f[n++] = 4;
    f[n++] = 0; f[n++] = 1;             /* request */
    for (int i = 0; i < 6; i++) f[n++] = net_mac[i];
    f[n++] = (u8)(MY_IP >> 24); f[n++] = (u8)(MY_IP >> 16);
    f[n++] = (u8)(MY_IP >> 8);  f[n++] = (u8)MY_IP;
    for (int i = 0; i < 6; i++) f[n++] = 0;
    f[n++] = (u8)(ip >> 24); f[n++] = (u8)(ip >> 16);
    f[n++] = (u8)(ip >> 8);  f[n++] = (u8)ip;
    net_send(f, n);

    for (int spins = 0; spins < 3000000; spins++) {
        if (net_poll() >= 42) {
            if (pkt[12] == 0x08 && pkt[13] == 0x06 && pkt[20] == 0 && pkt[21] == 2) {
                for (int i = 0; i < 6; i++) arp_mac[i] = pkt[22 + i];
                arp_ip = ip;
                return 1;
            }
        }
    }
    return 0;
}

static int icmp_ping(u32 ip)
{
    u8 f[128];
    u8 *mac = arp_mac;
    u32 n = eth_begin(f, mac, 0x0800);
    u32 ip_off = n;
    f[n++] = 0x45; f[n++] = 0x00;
    u16 total = 20 + 8 + 32;
    f[n++] = (u8)(total >> 8); f[n++] = (u8)total;
    f[n++] = 0x12; f[n++] = 0x34;       /* id */
    f[n++] = 0x00; f[n++] = 0x00;       /* flags/frag */
    f[n++] = 64;  f[n++] = 1;           /* ttl, icmp */
    f[n++] = 0; f[n++] = 0;             /* checksum placeholder */
    f[n++] = (u8)(MY_IP >> 24); f[n++] = (u8)(MY_IP >> 16);
    f[n++] = (u8)(MY_IP >> 8);  f[n++] = (u8)MY_IP;
    f[n++] = (u8)(ip >> 24); f[n++] = (u8)(ip >> 16);
    f[n++] = (u8)(ip >> 8);  f[n++] = (u8)ip;
    u16 c = ip_csum(f + ip_off, 20);
    f[ip_off + 10] = (u8)(c >> 8);
    f[ip_off + 11] = (u8)c;

    u32 icmp_off = n;
    f[n++] = 8; f[n++] = 0;             /* echo request */
    f[n++] = 0; f[n++] = 0;             /* checksum */
    f[n++] = 0xAB; f[n++] = 0xCD;       /* id */
    f[n++] = 0x00; f[n++] = 0x01;       /* seq */
    for (int i = 0; i < 32; i++) f[n++] = (u8)('a' + (i % 26));
    u16 c2 = ip_csum(f + icmp_off, 8 + 32);
    f[icmp_off + 2] = (u8)(c2 >> 8);
    f[icmp_off + 3] = (u8)c2;

    net_send(f, n);

    for (int spins = 0; spins < 4000000; spins++) {
        if (net_poll() >= 42) {
            if (pkt[12] == 0x08 && pkt[13] == 0x00 && pkt[23] == 1) {
                u32 ihl = (u32)(pkt[14] & 0x0F) * 4;
                u32 ic = 14 + ihl;
                if (pkt[ic] == 0) return 1;     /* echo reply */
            }
        }
    }
    return 0;
}

/* ------------------------------------------------------------- TCP + HTTP */
static u16 tcp_lport = 40000;
static u32 tcp_sseq = 0x11223344;
static u32 tcp_sack;
static u32 tcp_rip;
static u16 tcp_rport;
static int tcp_state;
static u8 tcp_dst_mac[6];

#define HTTP_MAX 131072
#define HTTP_BUF_ADDR 0x900000u          /* identity mapped, 128 KiB */
static u8 *const http_buf = (u8 *)HTTP_BUF_ADDR;
static u32 http_len;
static u8 tcp_frame[1600];
static int http_status;

static int str_pref(const char *a, const char *b, int n)
{
    for (int i = 0; i < n; i++) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 1;
}

static int str_len(const char *s) { int n = 0; while (s[n]) n++; return n; }

static void put16(u8 *p, u16 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static void put32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static u16 get16(const u8 *p) { return (u16)((p[0] << 8) | p[1]); }
static u32 get32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

static u16 tcp_csum(u32 sip, u32 dip, const u8 *seg, u32 len)
{
    u32 sum = 0;
    sum += (sip >> 16) & 0xFFFF; sum += sip & 0xFFFF;
    sum += (dip >> 16) & 0xFFFF; sum += dip & 0xFFFF;
    sum += 6; sum += len;
    for (u32 i = 0; i + 1 < len; i += 2) sum += (u32)((seg[i] << 8) | seg[i + 1]);
    if (len & 1) sum += (u32)(seg[len - 1] << 8);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (u16)~sum;
}

static u32 tcp_rcv_nxt;

static void tcp_send(u8 flags, const u8 *data, u32 len)
{
    u8 *f = tcp_frame;
    for (int i = 0; i < 6; i++) f[i] = tcp_dst_mac[i];
    for (int i = 0; i < 6; i++) f[6 + i] = net_mac[i];
    f[12] = 0x08; f[13] = 0x00;

    u32 ip_off = 14, total = 20 + 20 + len;
    f[ip_off + 0] = 0x45;
    f[ip_off + 1] = 0x00;
    put16(f + ip_off + 2, (u16)total);
    put16(f + ip_off + 4, 0x4321);
    put16(f + ip_off + 6, 0x0000);
    f[ip_off + 8] = 64;
    f[ip_off + 9] = 6;
    put16(f + ip_off + 10, 0);
    put32(f + ip_off + 12, MY_IP);
    put32(f + ip_off + 16, tcp_rip);
    put16(f + ip_off + 10, ip_csum(f + ip_off, 20));

    u32 t = ip_off + 20;
    put16(f + t + 0, tcp_lport);
    put16(f + t + 2, tcp_rport);
    put32(f + t + 4, tcp_sseq);
    put32(f + t + 8, tcp_sack);
    f[t + 12] = (u8)(5 << 4);
    f[t + 13] = flags;
    put16(f + t + 14, 8192);
    put16(f + t + 16, 0);
    put16(f + t + 18, 0);
    for (u32 i = 0; i < len; i++) f[t + 20 + i] = data[i];
    put16(f + t + 16, tcp_csum(MY_IP, tcp_rip, f + t, 20 + len));
    net_send(f, total + 14);
}

static int tcp_poll(void)
{
    int n = net_poll();
    if (n < 42) return 0;
    if (pkt[12] != 0x08 || pkt[13] != 0x00) return 0;
    if (pkt[23] != 6) return 0;

    u32 ihl = (u32)(pkt[14] & 0x0F) * 4;
    u32 t = 14 + ihl;
    if (get16(pkt + t + 0) != tcp_rport || get16(pkt + t + 2) != tcp_lport) return 0;

    u32 seq = get32(pkt + t + 4);
    u32 ack = get32(pkt + t + 8);
    u8 flags = pkt[t + 13];
    u32 thl = (u32)(pkt[t + 12] >> 4) * 4;
    u32 iplen = (u32)get16(pkt + 16);
    if (iplen > (u32)n) iplen = (u32)n;
    u32 dlen = (iplen > t + thl) ? (iplen - t - thl) : 0;

    if ((flags & 0x12) == 0x12) {
        tcp_sack = seq + 1;
        tcp_rcv_nxt = seq + 1;
        tcp_sseq = ack;
        tcp_state = 2;
        tcp_send(0x10, 0, 0);
        return 1;
    }
    if (tcp_state != 2 && tcp_state != 3) return 1;

    if (dlen > 0) {
        if (http_len + dlen < HTTP_MAX) {
            for (u32 i = 0; i < dlen; i++) http_buf[http_len + i] = pkt[t + thl + i];
            http_len += dlen;
        }
        tcp_sack = seq + dlen;
        tcp_send(0x10, 0, 0);
    }
    if (flags & 0x01) {
        tcp_sack = seq + dlen + 1;
        tcp_send(0x11, 0, 0);
        tcp_state = 3;
    }
    return 1;
}

static int tcp_connect(u32 ip, u16 port)
{
    if (!net_up) return -1;
    /* only the local /24 is reachable directly; everything else goes via the gateway */
    u32 arp_target = ((ip & 0xFFFFFF00u) == (MY_IP & 0xFFFFFF00u)) ? ip : GW_IP;
    if (!arp_resolve(arp_target)) return -2;
    for (int i = 0; i < 6; i++) tcp_dst_mac[i] = arp_mac[i];

    tcp_rip = ip;
    tcp_rport = port;
    tcp_sseq = 0x11223344;
    tcp_sack = 0;
    tcp_state = 1;
    tcp_rcv_nxt = 0;
    http_len = 0;

    tcp_send(0x02, 0, 0);
    for (int i = 0; i < 3000000; i++) {
        tcp_poll();
        if (tcp_state == 2) return 0;
    }
    return -3;
}

/* ------------------------------------------------------------------ DNS */
#define DNS_PORT 53
#define DNS_SRV  0x0A000203u            /* 10.0.2.3 */

static u8 udp_frame[600];

static void udp_send(u32 dst_ip, u16 sport, u16 dport, const u8 *payload, u32 len)
{
    if (!arp_ip || arp_ip != dst_ip) {
        if (!arp_resolve(dst_ip)) return;
    }
    u8 *f = udp_frame;
    for (int i = 0; i < 6; i++) f[i] = arp_mac[i];
    for (int i = 0; i < 6; i++) f[6 + i] = net_mac[i];
    f[12] = 0x08; f[13] = 0x00;

    u32 ip_off = 14, total = 20 + 8 + len;
    f[ip_off + 0] = 0x45;
    f[ip_off + 1] = 0x00;
    put16(f + ip_off + 2, (u16)total);
    put16(f + ip_off + 4, 0x5501);
    put16(f + ip_off + 6, 0x0000);
    f[ip_off + 8] = 64;
    f[ip_off + 9] = 17;                 /* UDP */
    put16(f + ip_off + 10, 0);
    put32(f + ip_off + 12, MY_IP);
    put32(f + ip_off + 16, dst_ip);
    put16(f + ip_off + 10, ip_csum(f + ip_off, 20));

    u32 u = ip_off + 20;
    put16(f + u + 0, sport);
    put16(f + u + 2, dport);
    put16(f + u + 4, (u16)(8 + len));
    put16(f + u + 6, 0);                /* checksum optional */
    for (u32 i = 0; i < len; i++) f[u + 8 + i] = payload[i];

    net_send(f, total + 14);
}

static int dns_resolve(const char *name, u32 *out_ip)
{
    u8 q[256];
    int n = 0;

    static u16 dns_id = 0x1234;
    dns_id++;
    put16(q + 0, dns_id);
    put16(q + 2, 0x0100);               /* recursion desired */
    put16(q + 4, 1);                    /* qdcount */
    put16(q + 6, 0);
    put16(q + 8, 0);
    put16(q + 10, 0);
    n = 12;

    int label = 0;
    int i = 0;
    while (name[i]) {
        int start = n++;
        label = 0;
        while (name[i] && name[i] != '.') {
            q[n++] = (u8)name[i++];
            label++;
        }
        q[start] = (u8)label;
        if (name[i] == '.') i++;
        if (n > 200) return -1;
    }
    q[n++] = 0;                         /* root label */
    put16(q + n, 1); n += 2;            /* A */
    put16(q + n, 1); n += 2;            /* IN */

    udp_send(DNS_SRV, 33333, DNS_PORT, q, (u32)n);

    for (int spin = 0; spin < 3000000; spin++) {
        int len = net_poll();
        if (len < 42) continue;
        if (pkt[12] != 0x08 || pkt[13] != 0x00) continue;
        u32 ihl = (u32)(pkt[14] & 0x0F) * 4;
        if (pkt[14 + 9] != 17) continue;        /* UDP */
        u32 u = 14 + ihl;
        if (get16(pkt + u) != DNS_PORT) continue;        /* source port 53 */
        if (get16(pkt + u + 2) != 33333) continue;       /* our port */

        const u8 *d = pkt + u + 8;
        u32 dlen = (u32)get16(pkt + u + 4);
        if (dlen < 12) continue;
        if (get16(d + 0) != dns_id) continue;

        u32 qd = get16(d + 4), an = get16(d + 6);
        u32 off = 12;
        for (u32 k = 0; k < qd; k++) {
            while (off < dlen && d[off] != 0) {
                if ((d[off] & 0xC0) == 0xC0) { off += 2; break; }
                off += 1 + d[off];
            }
            if (off < dlen && d[off] == 0) off++;
            off += 4;
        }
        for (u32 k = 0; k < an && off + 10 < dlen; k++) {
            if ((d[off] & 0xC0) == 0xC0) off += 2;
            else { while (off < dlen && d[off]) off += 1 + d[off]; off++; }
            if (off + 10 > dlen) break;
            u16 type = get16(d + off);
            u16 rdlen = get16(d + off + 8);
            u32 rdata = off + 10;
            if (type == 1 && rdlen == 4) {
                *out_ip = ((u32)d[rdata] << 24) | ((u32)d[rdata + 1] << 16) |
                          ((u32)d[rdata + 2] << 8) | d[rdata + 3];
                return 0;
            }
            off = rdata + rdlen;
        }
    }
    return -2;
}

/* ------------------------------------------------------------- HTML -> text */
#define TXT_COLS 58
#define TXT_ROWS 24
static char txt_lines[TXT_ROWS][TXT_COLS + 1];

static void txt_clear(void)
{
    for (int i = 0; i < TXT_ROWS; i++) txt_lines[i][0] = 0;
}

static void txt_push(int *row)
{
    if (*row < TXT_ROWS - 1) {
        (*row)++;
    } else {
        for (int i = 1; i < TXT_ROWS; i++)
            for (int j = 0; j <= TXT_COLS; j++) txt_lines[i - 1][j] = txt_lines[i][j];
        txt_lines[TXT_ROWS - 1][0] = 0;
    }
}

static void txt_char(char c, int *row, int *col)
{
    if (c == '\n') { txt_lines[*row][*col] = 0; *col = 0; txt_push(row); return; }
    if (*col >= TXT_COLS) { txt_lines[*row][*col] = 0; *col = 0; txt_push(row); }
    txt_lines[*row][(*col)++] = c;
}

static int js_row, js_col;
static void js_run(const char *src, int len);
static void txt_char(char c, int *row, int *col);

static void js_emit_char(char c)
{
    txt_char(c, &js_row, &js_col);
}

static void js_emit_str(const char *s)
{
    while (*s) {
        if (s[0] == '<' && (s[1] == 'b' || s[1] == 'B') && (s[2] == 'r' || s[2] == 'R')) {
            js_emit_char('\n');
            while (*s && *s != '>') s++;
            if (*s == '>') s++;
            continue;
        }
        if (s[0] == '<') {
            while (*s && *s != '>') s++;
            if (*s == '>') s++;
            continue;
        }
        js_emit_char(*s++);
    }
}

static void js_emit_num(long v)
{
    char buf[16];
    int n = 0;
    if (v < 0) { js_emit_char('-'); v = -v; }
    if (!v) { js_emit_char('0'); return; }
    while (v && n < 15) { buf[n++] = (char)('0' + v % 10); v /= 10; }
    while (n--) js_emit_char(buf[n]);
}

static void js_num_to_str(long v, char *out, int max)
{
    char buf[16];
    int n = 0, k = 0;
    if (v < 0) { if (k < max - 1) out[k++] = '-'; v = -v; }
    if (!v) { if (k < max - 1) out[k++] = '0'; out[k] = 0; return; }
    while (v && n < 15) { buf[n++] = (char)('0' + v % 10); v /= 10; }
    while (n-- && k < max - 1) out[k++] = buf[n];
    out[k] = 0;
}

static void html_render(const char *html, u32 len)
{
    txt_clear();
    js_row = 0;
    js_col = 0;
    int skip = 0;
    for (u32 i = 0; i < len; i++) {
        char c = html[i];
        if (c == '<') {
            u32 j = i + 1;
            char tag[16];
            int tn = 0;
            while (j < len && html[j] != '>' && tn < 15) {
                char ch = html[j];
                if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);
                tag[tn++] = ch;
                j++;
            }
            tag[tn] = 0;
            i = j;
            if (str_pref(tag, "script", 6)) {
                const char *body = html + i + 1;
                const char *close = 0;
                for (const char *q = body; q + 8 < html + len; q++) {
                    if (q[0] == '<' && q[1] == '/' &&
                        (q[2] == 's' || q[2] == 'S') && q[3] == 'c') { close = q; break; }
                }
                if (close) {
                    js_run(body, (int)(close - body));
                    i = (u32)(close - html) + 8;
                    while (i < len && html[i] != '>') i++;
                } else {
                    skip = 1;
                }
            }
            else if (str_pref(tag, "style", 5)) skip = 1;
            else if (str_pref(tag, "/style", 6)) skip = 0;
            else if (str_pref(tag, "br", 2) || str_pref(tag, "p", 1) ||
                     str_pref(tag, "h1", 2) || str_pref(tag, "h2", 2) ||
                     str_pref(tag, "h3", 2) || str_pref(tag, "div", 3) ||
                     str_pref(tag, "li", 2) || str_pref(tag, "tr", 2) ||
                     str_pref(tag, "/p", 2) || str_pref(tag, "/h", 2) ||
                     str_pref(tag, "/div", 4) || str_pref(tag, "title", 5)) {
                if (js_col > 0) { txt_lines[js_row][js_col] = 0; js_col = 0; txt_push(&js_row); }
            }
            continue;
        }
        if (skip) continue;
        if (c == '&') {
            if (str_pref(html + i, "&amp;", 5)) { txt_char('&', &js_row, &js_col); i += 4; }
            else if (str_pref(html + i, "&lt;", 4)) { txt_char('<', &js_row, &js_col); i += 3; }
            else if (str_pref(html + i, "&gt;", 4)) { txt_char('>', &js_row, &js_col); i += 3; }
            else if (str_pref(html + i, "&quot;", 6)) { txt_char('"', &js_row, &js_col); i += 5; }
            else if (str_pref(html + i, "&nbsp;", 6)) { txt_char(' ', &js_row, &js_col); i += 5; }
            else txt_char('&', &js_row, &js_col);
            continue;
        }
        if (c == '\r') continue;
        txt_char(c, &js_row, &js_col);
    }
}

static void ui_add(const char *txt);

/* ------------------------------------------------------------------- BMP */
static u32 le32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static u32 le16(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8); }

static int bmp_draw(const u8 *d, u32 len, int x0, int y0, int maxw, int maxh)
{
    if (len < 54 || d[0] != 'B' || d[1] != 'M') return 0;
    u32 off = le32(d + 10);
    int w = (int)le32(d + 18);
    int h = (int)le32(d + 22);
    u32 bpp = le16(d + 28);
    u32 comp = le32(d + 30);
    if ((bpp != 24 && bpp != 32) || comp != 0) return 0;
    if (w <= 0 || h == 0) return 0;

    int topdown = h < 0;
    if (topdown) h = -h;

    int dw = w < maxw ? w : maxw;
    int dh = h < maxh ? h : maxh;
    u32 stride = ((u32)w * (bpp / 8) + 3) & ~3u;

    for (int y = 0; y < dh; y++) {
        int sy = topdown ? y : (h - 1 - y);
        for (int x = 0; x < dw; x++) {
            u32 o = off + (u32)sy * stride + (u32)x * (bpp / 8);
            if (o + 2 >= len) continue;
            fb_pixel((u32)(x0 + x), (u32)(y0 + y), RGB565(d[o + 2], d[o + 1], d[o]));
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ SHA-256 */
static const u32 sha_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
    0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
    0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
    0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

#define ROTR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256(const u8 *data, u32 len, u8 out[32])
{
    u32 h[8] = { 0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u };
    u32 w[64];
    u32 total = len;
    u32 off = 0;

    /* process full 64-byte blocks */
    while (len >= 64) {
        for (int i = 0; i < 16; i++)
            w[i] = ((u32)data[off + i * 4] << 24) | ((u32)data[off + i * 4 + 1] << 16) |
                   ((u32)data[off + i * 4 + 2] << 8) | (u32)data[off + i * 4 + 3];
        for (int i = 16; i < 64; i++) {
            u32 s0 = ROTR32(w[i - 15], 7) ^ ROTR32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            u32 s1 = ROTR32(w[i - 2], 17) ^ ROTR32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++) {
            u32 S1 = ROTR32(e, 6) ^ ROTR32(e, 11) ^ ROTR32(e, 25);
            u32 ch = (e & f) ^ ((~e) & g);
            u32 t1 = hh + S1 + ch + sha_k[i] + w[i];
            u32 S0 = ROTR32(a, 2) ^ ROTR32(a, 13) ^ ROTR32(a, 22);
            u32 maj = (a & b) ^ (a & c) ^ (b & c);
            u32 t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
        off += 64;
        len -= 64;
    }

    /* padding */
    u8 tail[128];
    for (int i = 0; i < 128; i++) tail[i] = 0;
    for (u32 i = 0; i < len; i++) tail[i] = data[off + i];
    tail[len] = 0x80;
    u32 padlen = (len < 56) ? 64 : 128;
    u64 bits = (u64)total * 8;
    for (int i = 0; i < 8; i++) tail[padlen - 1 - i] = (u8)(bits >> (8 * i));

    for (u32 blk = 0; blk < padlen; blk += 64) {
        for (int i = 0; i < 16; i++)
            w[i] = ((u32)tail[blk + i * 4] << 24) | ((u32)tail[blk + i * 4 + 1] << 16) |
                   ((u32)tail[blk + i * 4 + 2] << 8) | (u32)tail[blk + i * 4 + 3];
        for (int i = 16; i < 64; i++) {
            u32 s0 = ROTR32(w[i - 15], 7) ^ ROTR32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            u32 s1 = ROTR32(w[i - 2], 17) ^ ROTR32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++) {
            u32 S1 = ROTR32(e, 6) ^ ROTR32(e, 11) ^ ROTR32(e, 25);
            u32 ch = (e & f) ^ ((~e) & g);
            u32 t1 = hh + S1 + ch + sha_k[i] + w[i];
            u32 S0 = ROTR32(a, 2) ^ ROTR32(a, 13) ^ ROTR32(a, 22);
            u32 maj = (a & b) ^ (a & c) ^ (b & c);
            u32 t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    for (int i = 0; i < 8; i++) {
        out[i * 4 + 0] = (u8)(h[i] >> 24);
        out[i * 4 + 1] = (u8)(h[i] >> 16);
        out[i * 4 + 2] = (u8)(h[i] >> 8);
        out[i * 4 + 3] = (u8)h[i];
    }
}

/* -------------------------------------------------------------------- AES */
static const u8 aes_sbox[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};

static const u8 aes_rsbox[256] = {
    0x52,0x09,0x6a,0xd5,0x30,0x36,0xa5,0x38,0xbf,0x40,0xa3,0x9e,0x81,0xf3,0xd7,0xfb,
    0x7c,0xe3,0x39,0x82,0x9b,0x2f,0xff,0x87,0x34,0x8e,0x43,0x44,0xc4,0xde,0xe9,0xcb,
    0x54,0x7b,0x94,0x32,0xa6,0xc2,0x23,0x3d,0xee,0x4c,0x95,0x0b,0x42,0xfa,0xc3,0x4e,
    0x08,0x2e,0xa1,0x66,0x28,0xd9,0x24,0xb2,0x76,0x5b,0xa2,0x49,0x6d,0x8b,0xd1,0x25,
    0x72,0xf8,0xf6,0x64,0x86,0x68,0x98,0x16,0xd4,0xa4,0x5c,0xcc,0x5d,0x65,0xb6,0x92,
    0x6c,0x70,0x48,0x50,0xfd,0xed,0xb9,0xda,0x5e,0x15,0x46,0x57,0xa7,0x8d,0x9d,0x84,
    0x90,0xd8,0xab,0x00,0x8c,0xbc,0xd3,0x0a,0xf7,0xe4,0x58,0x05,0xb8,0xb3,0x45,0x06,
    0xd0,0x2c,0x1e,0x8f,0xca,0x3f,0x0f,0x02,0xc1,0xaf,0xbd,0x03,0x01,0x13,0x8a,0x6b,
    0x3a,0x91,0x11,0x41,0x4f,0x67,0xdc,0xea,0x97,0xf2,0xcf,0xce,0xf0,0xb4,0xe6,0x73,
    0x96,0xac,0x74,0x22,0xe7,0xad,0x35,0x85,0xe2,0xf9,0x37,0xe8,0x1c,0x75,0xdf,0x6e,
    0x47,0xf1,0x1a,0x71,0x1d,0x29,0xc5,0x89,0x6f,0xb7,0x62,0x0e,0xaa,0x18,0xbe,0x1b,
    0xfc,0x56,0x3e,0x4b,0xc6,0xd2,0x79,0x20,0x9a,0xdb,0xc0,0xfe,0x78,0xcd,0x5a,0xf4,
    0x1f,0xdd,0xa8,0x33,0x88,0x07,0xc7,0x31,0xb1,0x12,0x10,0x59,0x27,0x80,0xec,0x5f,
    0x60,0x51,0x7f,0xa9,0x19,0xb5,0x4a,0x0d,0x2d,0xe5,0x7a,0x9f,0x93,0xc9,0x9c,0xef,
    0xa0,0xe0,0x3b,0x4d,0xae,0x2a,0xf5,0xb0,0xc8,0xeb,0xbb,0x3c,0x83,0x53,0x99,0x61,
    0x17,0x2b,0x04,0x7e,0xba,0x77,0xd6,0x26,0xe1,0x69,0x14,0x63,0x55,0x21,0x0c,0x7d
};

static const u8 aes_rcon[11] = { 0x00,0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x1b,0x36 };

static u8 aes_xtime(u8 x)
{
    return (u8)((x << 1) ^ ((x & 0x80) ? 0x1B : 0x00));
}

static void aes_expand(const u8 key[16], u8 rk[176])
{
    for (int i = 0; i < 16; i++) rk[i] = key[i];
    for (int i = 16; i < 176; i += 4) {
        u8 t0 = rk[i - 4], t1 = rk[i - 3], t2 = rk[i - 2], t3 = rk[i - 1];
        if ((i % 16) == 0) {
            u8 tmp = t0;
            t0 = (u8)(aes_sbox[t1] ^ aes_rcon[i / 16]);
            t1 = aes_sbox[t2];
            t2 = aes_sbox[t3];
            t3 = aes_sbox[tmp];
        }
        rk[i + 0] = (u8)(rk[i - 16] ^ t0);
        rk[i + 1] = (u8)(rk[i - 15] ^ t1);
        rk[i + 2] = (u8)(rk[i - 14] ^ t2);
        rk[i + 3] = (u8)(rk[i - 13] ^ t3);
    }
}

static void aes_encrypt_block(const u8 in[16], u8 out[16], const u8 rk[176])
{
    u8 s[16];
    for (int i = 0; i < 16; i++) s[i] = (u8)(in[i] ^ rk[i]);

    for (int round = 1; round <= 10; round++) {
        /* SubBytes */
        for (int i = 0; i < 16; i++) s[i] = aes_sbox[s[i]];
        /* ShiftRows (state is column-major: s[r + 4c]) */
        u8 t;
        t = s[1]; s[1] = s[5]; s[5] = s[9]; s[9] = s[13]; s[13] = t;
        t = s[2]; s[2] = s[10]; s[10] = t;
        t = s[6]; s[6] = s[14]; s[14] = t;
        t = s[3]; s[3] = s[15]; s[15] = s[11]; s[11] = s[7]; s[7] = t;
        /* MixColumns */
        if (round != 10) {
            for (int c = 0; c < 4; c++) {
                u8 *col = s + 4 * c;
                u8 a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
                u8 x = (u8)(a0 ^ a1 ^ a2 ^ a3);
                col[0] = (u8)(a0 ^ x ^ aes_xtime((u8)(a0 ^ a1)));
                col[1] = (u8)(a1 ^ x ^ aes_xtime((u8)(a1 ^ a2)));
                col[2] = (u8)(a2 ^ x ^ aes_xtime((u8)(a2 ^ a3)));
                col[3] = (u8)(a3 ^ x ^ aes_xtime((u8)(a3 ^ a0)));
            }
        }
        /* AddRoundKey */
        for (int i = 0; i < 16; i++) s[i] ^= rk[16 * round + i];
    }
    for (int i = 0; i < 16; i++) out[i] = s[i];
}

static void aes_decrypt_block(const u8 in[16], u8 out[16], const u8 rk[176])
{
    u8 s[16];
    for (int i = 0; i < 16; i++) s[i] = (u8)(in[i] ^ rk[160 + i]);

    for (int round = 9; round >= 0; round--) {
        /* InvShiftRows */
        u8 t;
        t = s[13]; s[13] = s[9]; s[9] = s[5]; s[5] = s[1]; s[1] = t;
        t = s[2]; s[2] = s[10]; s[10] = t;
        t = s[6]; s[6] = s[14]; s[14] = t;
        t = s[3]; s[3] = s[7]; s[7] = s[11]; s[11] = s[15]; s[15] = t;
        /* InvSubBytes */
        for (int i = 0; i < 16; i++) s[i] = aes_rsbox[s[i]];
        /* AddRoundKey */
        for (int i = 0; i < 16; i++) s[i] ^= rk[16 * round + i];
        /* InvMixColumns: matrix with 9/11/13/14 multipliers */
        if (round != 0) {
            for (int c = 0; c < 4; c++) {
                u8 *col = s + 4 * c;
                u8 a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];

                u8 x0_2 = aes_xtime(a0), x1_2 = aes_xtime(a1);
                u8 x2_2 = aes_xtime(a2), x3_2 = aes_xtime(a3);
                u8 x0_4 = aes_xtime(x0_2), x1_4 = aes_xtime(x1_2);
                u8 x2_4 = aes_xtime(x2_2), x3_4 = aes_xtime(x3_2);
                u8 x0_8 = aes_xtime(x0_4), x1_8 = aes_xtime(x1_4);
                u8 x2_8 = aes_xtime(x2_4), x3_8 = aes_xtime(x3_4);

                u8 m0_9 = (u8)(x0_8 ^ a0), m1_9 = (u8)(x1_8 ^ a1);
                u8 m2_9 = (u8)(x2_8 ^ a2), m3_9 = (u8)(x3_8 ^ a3);
                u8 m0_11 = (u8)(x0_8 ^ x0_2 ^ a0), m1_11 = (u8)(x1_8 ^ x1_2 ^ a1);
                u8 m2_11 = (u8)(x2_8 ^ x2_2 ^ a2), m3_11 = (u8)(x3_8 ^ x3_2 ^ a3);
                u8 m0_13 = (u8)(x0_8 ^ x0_4 ^ a0), m1_13 = (u8)(x1_8 ^ x1_4 ^ a1);
                u8 m2_13 = (u8)(x2_8 ^ x2_4 ^ a2), m3_13 = (u8)(x3_8 ^ x3_4 ^ a3);
                u8 m0_14 = (u8)(x0_8 ^ x0_4 ^ x0_2), m1_14 = (u8)(x1_8 ^ x1_4 ^ x1_2);
                u8 m2_14 = (u8)(x2_8 ^ x2_4 ^ x2_2), m3_14 = (u8)(x3_8 ^ x3_4 ^ x3_2);

                col[0] = (u8)(m0_14 ^ m1_11 ^ m2_13 ^ m3_9);
                col[1] = (u8)(m0_9 ^ m1_14 ^ m2_11 ^ m3_13);
                col[2] = (u8)(m0_13 ^ m1_9 ^ m2_14 ^ m3_11);
                col[3] = (u8)(m0_11 ^ m1_13 ^ m2_9 ^ m3_14);
            }
        }
    }
    for (int i = 0; i < 16; i++) out[i] = s[i];
}

/* ------------------------------------------------------------------- HMAC */
static void hmac_sha256(const u8 *key, u32 klen, const u8 *msg, u32 mlen, u8 out[32])
{
    u8 k[64];
    u8 ipad[64], opad[64];
    u8 inner[32];
    u8 buf[64 + 128];

    for (int i = 0; i < 64; i++) k[i] = 0;
    if (klen > 64) {
        sha256(key, klen, k);
    } else {
        for (u32 i = 0; i < klen; i++) k[i] = key[i];
    }
    for (int i = 0; i < 64; i++) { ipad[i] = (u8)(k[i] ^ 0x36); opad[i] = (u8)(k[i] ^ 0x5c); }

    /* inner = H(ipad || msg) */
    for (int i = 0; i < 64; i++) buf[i] = ipad[i];
    for (u32 i = 0; i < mlen && i < 128; i++) buf[64 + i] = msg[i];
    if (mlen <= 128) {
        sha256(buf, 64 + mlen, inner);
    } else {
        sha256(msg, mlen, inner);       /* long messages are not needed here */
    }

    /* out = H(opad || inner) */
    for (int i = 0; i < 64; i++) buf[i] = opad[i];
    for (int i = 0; i < 32; i++) buf[64 + i] = inner[i];
    sha256(buf, 96, out);
}

/* ------------------------------------------------------------- big integers */
#define BN_LIMBS 64                     /* 64 * 32 = 2048 bits */
#define BN_BYTES (BN_LIMBS * 4)

typedef struct { u32 v[BN_LIMBS]; } bn;

static void bn_zero(bn *a)
{
    for (int i = 0; i < BN_LIMBS; i++) a->v[i] = 0;
}

static void bn_from_bytes(bn *a, const u8 *b, int n)
{
    bn_zero(a);
    for (int i = 0; i < n; i++) {
        int bit = (n - 1 - i) * 8;      /* b[0] is the most significant */
        int limb = bit / 32, sh = bit % 32;
        if (limb < BN_LIMBS) a->v[limb] |= (u32)b[i] << sh;
        if (sh > 24 && limb + 1 < BN_LIMBS) a->v[limb + 1] |= (u32)b[i] >> (32 - sh);
    }
}

static void bn_to_bytes(const bn *a, u8 *b, int n)
{
    for (int i = 0; i < n; i++) {
        int bit = (n - 1 - i) * 8;
        int limb = bit / 32, sh = bit % 32;
        u32 lo = (limb < BN_LIMBS) ? (a->v[limb] >> sh) : 0;
        u32 hi = 0;
        if (sh && limb + 1 < BN_LIMBS) hi = a->v[limb + 1] << (32 - sh);
        b[i] = (u8)(lo | hi);
    }
}

static int bn_cmp(const bn *a, const bn *b)
{
    for (int i = BN_LIMBS - 1; i >= 0; i--) {
        if (a->v[i] > b->v[i]) return 1;
        if (a->v[i] < b->v[i]) return -1;
    }
    return 0;
}

static int bn_is_zero(const bn *a)
{
    for (int i = 0; i < BN_LIMBS; i++) if (a->v[i]) return 0;
    return 1;
}

/* r = a + b, returns carry out */
static u32 bn_add_raw(bn *r, const bn *a, const bn *b)
{
    u64 carry = 0;
    for (int i = 0; i < BN_LIMBS; i++) {
        u64 t = (u64)a->v[i] + b->v[i] + carry;
        r->v[i] = (u32)t;
        carry = t >> 32;
    }
    return (u32)carry;
}

/* r = a - b, requires a >= b */
static void bn_sub_raw(bn *r, const bn *a, const bn *b)
{
    u64 borrow = 0;
    for (int i = 0; i < BN_LIMBS; i++) {
        u64 t = (u64)a->v[i] - b->v[i] - borrow;
        r->v[i] = (u32)t;
        borrow = (t >> 63) & 1;
    }
}

/* r = (a + b) mod n */
static void bn_addmod(bn *r, const bn *a, const bn *b, const bn *n)
{
    bn t;
    u32 carry = bn_add_raw(&t, a, b);
    if (carry || bn_cmp(&t, n) >= 0) bn_sub_raw(&t, &t, n);
    *r = t;
}

/* r = (a * b) mod n  (double-and-add, simple and correct) */
static void bn_mulmod(bn *r, const bn *a, const bn *b, const bn *n)
{
    bn acc, base;
    bn_zero(&acc);
    base = *a;
    if (bn_cmp(&base, n) >= 0) bn_sub_raw(&base, &base, n);

    for (int i = BN_LIMBS * 32 - 1; i >= 0; i--) {
        bn_addmod(&acc, &acc, &acc, n);
        if (b->v[i / 32] & (1u << (i % 32))) bn_addmod(&acc, &acc, &base, n);
    }
    *r = acc;
}

/* r = base^exp mod n */
static void bn_modexp(bn *r, const bn *base, const bn *exp, const bn *n)
{
    bn one, acc, b;
    bn_zero(&one);
    one.v[0] = 1;
    if (bn_cmp(n, &one) == 0) { bn_zero(r); return; }

    acc = one;
    b = *base;
    if (bn_cmp(&b, n) >= 0) {
        bn t;
        bn_zero(&t);
        /* b mod n by repeated subtraction is too slow for large b; assume b < n */
    }

    int started = 0;
    for (int i = BN_LIMBS * 32 - 1; i >= 0; i--) {
        if (!started) {
            if (!(exp->v[i / 32] & (1u << (i % 32)))) continue;
            started = 1;
        }
        bn_mulmod(&acc, &acc, &acc, n);
        if (exp->v[i / 32] & (1u << (i % 32))) bn_mulmod(&acc, &acc, &b, n);
    }
    *r = acc;
}

/* ------------------------------------------------------ mini JavaScript */
/* Subset: var/assignment, numbers, strings, + - * /, parentheses,
   if/else, { } blocks and document.write(...).  Not a general JS engine. */

struct jsval {
    int is_str;
    long num;
    char str[96];
};

struct jsvar {
    char name[16];
    struct jsval v;
};

struct jsfunc {
    char name[16];
    char params[3][12];
    int nparams;
    const char *body;
    const char *end;
};

static struct jsfunc js_funcs[8];
static int js_nfuncs;
static struct jsval js_retval;
static int js_has_ret;
static int js_depth;

static struct jsvar js_vars[16];
static int js_nvars;
static const char *js_p;
static const char *js_end;
static int js_row, js_col;
static int js_error;

static int strcmp_js(const char *a, const char *b)
{
    int i = 0;
    while (a[i] && b[i]) { if (a[i] != b[i]) return 1; i++; }
    return a[i] != b[i];
}

static void txt_char(char c, int *row, int *col);
static void js_emit_char(char c);
static void js_emit_str(const char *s);

static void js_skip(void)
{
    for (;;) {
        while (js_p < js_end && (*js_p == ' ' || *js_p == '\t' ||
                                 *js_p == '\r' || *js_p == '\n')) js_p++;
        if (js_p + 1 < js_end && js_p[0] == '/' && js_p[1] == '/') {
            while (js_p < js_end && *js_p != '\n') js_p++;
            continue;
        }
        break;
    }
}

static int js_match(const char *lit)
{
    js_skip();
    int n = 0;
    while (lit[n]) n++;
    if (js_end - js_p < n) return 0;
    for (int i = 0; i < n; i++)
        if (js_p[i] != lit[i]) return 0;
    js_p += n;
    return 1;
}

static int js_ident(char *out, int max)
{
    js_skip();
    int n = 0;
    while (js_p < js_end && ((*js_p >= 'a' && *js_p <= 'z') ||
                             (*js_p >= 'A' && *js_p <= 'Z') ||
                             (*js_p >= '0' && *js_p <= '9') || *js_p == '_')) {
        if (n < max - 1) out[n++] = *js_p;
        js_p++;
    }
    out[n] = 0;
    return n;
}

static struct jsval *js_lookup(const char *name)
{
    for (int i = 0; i < js_nvars; i++)
        if (name[0] && !strcmp_js(js_vars[i].name, name)) return &js_vars[i].v;
    return 0;
}

static void js_set(const char *name, struct jsval v)
{
    struct jsval *p = js_lookup(name);
    if (p) { *p = v; return; }
    if (js_nvars < 16) {
        int i = js_nvars++;
        int k = 0;
        while (name[k] && k < 15) { js_vars[i].name[k] = name[k]; k++; }
        js_vars[i].name[k] = 0;
        js_vars[i].v = v;
    }
}

static struct jsval js_expr(void);
static int js_stmt(void);

static struct jsval js_factor(void)
{
    struct jsval v;
    v.is_str = 0; v.num = 0; v.str[0] = 0;
    js_skip();
    if (js_p >= js_end) return v;

    if (*js_p == '(') {
        js_p++;
        v = js_expr();
        js_skip();
        if (js_p < js_end && *js_p == ')') js_p++;
        return v;
    }
    if (*js_p == '"' || *js_p == '\'') {
        char q = *js_p++;
        int n = 0;
        while (js_p < js_end && *js_p != q) {
            char c = *js_p++;
            if (c == '\\' && js_p < js_end) {
                char e = *js_p++;
                if (e == 'n') c = '\n';
                else if (e == 't') c = '\t';
                else c = e;
            }
            if (n < 95) v.str[n++] = c;
        }
        v.str[n] = 0;
        v.is_str = 1;
        if (js_p < js_end && *js_p == q) js_p++;
        return v;
    }
    if (*js_p == '-') { js_p++; v = js_factor(); v.num = -v.num; return v; }
    if (*js_p >= '0' && *js_p <= '9') {
        long n = 0;
        while (js_p < js_end && *js_p >= '0' && *js_p <= '9') n = n * 10 + (*js_p++ - '0');
        v.num = n;
        return v;
    }
    char name[16];
    if (js_ident(name, sizeof(name)) > 0) {
        if (js_p < js_end && *js_p == '(') {
            /* function call */
            for (int fi = 0; fi < js_nfuncs; fi++) {
                if (strcmp_js(js_funcs[fi].name, name)) continue;
                js_p++;                     /* skip '(' */
                struct jsval args[3];
                int na = 0;
                js_skip();
                if (js_p < js_end && *js_p != ')') {
                    while (na < 3) {
                        args[na++] = js_expr();
                        js_skip();
                        if (js_p < js_end && *js_p == ',') { js_p++; continue; }
                        break;
                    }
                }
                js_match(")");
                if (js_depth > 8) return v;
                js_depth++;
                struct jsval saved[16];
                char saved_names[16][16];
                int saved_n = js_nvars;
                for (int i = 0; i < js_nvars; i++) { saved[i] = js_vars[i].v; }
                for (int i = 0; i < js_nvars; i++)
                    for (int k = 0; k < 16; k++) saved_names[i][k] = js_vars[i].name[k];
                js_nvars = 0;
                for (int i = 0; i < js_funcs[fi].nparams && i < na; i++)
                    js_set(js_funcs[fi].params[i], args[i]);
                const char *ret_p = js_p;
                js_p = js_funcs[fi].body;
                js_has_ret = 0;
                js_retval.is_str = 0; js_retval.num = 0; js_retval.str[0] = 0;
                js_stmt();
                js_p = ret_p;
                js_depth--;
                js_nvars = saved_n;
                for (int i = 0; i < js_nvars; i++) { js_vars[i].v = saved[i]; }
                for (int i = 0; i < js_nvars; i++)
                    for (int k = 0; k < 16; k++) js_vars[i].name[k] = saved_names[i][k];
                return js_has_ret ? js_retval : v;
            }
        }
        struct jsval *p = js_lookup(name);
        if (p) return *p;
        return v;
    }
    js_p++;
    return v;
}

static struct jsval js_term(void)
{
    struct jsval a = js_factor();
    for (;;) {
        js_skip();
        if (js_p >= js_end || (*js_p != '*' && *js_p != '/')) return a;
        char op = *js_p++;
        struct jsval b = js_factor();
        if (op == '*') a.num = a.num * b.num;
        else if (b.num) a.num = a.num / b.num;
        a.is_str = 0;
    }
}

static struct jsval js_expr(void)
{
    struct jsval a = js_term();
    for (;;) {
        js_skip();
        if (js_p >= js_end || (*js_p != '+' && *js_p != '-')) return a;
        char op = *js_p++;
        struct jsval b = js_term();
        if (op == '+') {
            if (a.is_str || b.is_str) {
                char tmp[96];
                int n = 0;
                if (a.is_str) { for (int i = 0; a.str[i] && n < 90; i++) tmp[n++] = a.str[i]; }
                else { char nb[16]; js_num_to_str(a.num, nb, 16); for (int i = 0; nb[i] && n < 90; i++) tmp[n++] = nb[i]; }
                if (b.is_str) { for (int i = 0; b.str[i] && n < 94; i++) tmp[n++] = b.str[i]; }
                else { char nb[16]; js_num_to_str(b.num, nb, 16); for (int i = 0; nb[i] && n < 94; i++) tmp[n++] = nb[i]; }
                tmp[n] = 0;
                for (int i = 0; i <= n; i++) a.str[i] = tmp[i];
                a.is_str = 1;
            } else {
                a.num = a.num + b.num;
            }
        } else {
            a.num = a.num - b.num;
            a.is_str = 0;
        }
    }
}

static int js_stmt(void);
static struct jsval js_cond(void);

static int js_block(void)
{
    while (js_p < js_end) {
        js_skip();
        if (js_p < js_end && *js_p == '}') { js_p++; return 0; }
        if (js_stmt() != 0) return 1;
    }
    return 0;
}

static struct jsval js_cond(void)
{
    struct jsval a = js_expr();
    js_skip();
    char op[3] = { 0, 0, 0 };
    if (js_p + 1 < js_end &&
        ((js_p[0] == '=' && js_p[1] == '=') || (js_p[0] == '!' && js_p[1] == '='))) {
        op[0] = js_p[0]; op[1] = js_p[1]; js_p += 2;
    } else if (js_p + 1 < js_end &&
               ((js_p[0] == '>' && js_p[1] == '=') || (js_p[0] == '<' && js_p[1] == '='))) {
        op[0] = js_p[0]; op[1] = '='; js_p += 2;
    } else if (js_p < js_end && (js_p[0] == '>' || js_p[0] == '<')) {
        op[0] = *js_p++; 
    } else {
        return a;
    }

    struct jsval b = js_expr();
    struct jsval r;
    r.is_str = 0;
    r.str[0] = 0;
    r.num = 0;

    if (op[0] == '=' && op[1] == '=') {
        r.num = a.is_str ? (strcmp_js(a.str, b.is_str ? b.str : "")) == 0
                         : (a.num == b.num);
    } else if (op[0] == '!' && op[1] == '=') {
        r.num = a.is_str ? (strcmp_js(a.str, b.is_str ? b.str : "") != 0)
                         : (a.num != b.num);
    } else if (op[0] == '>' && op[1] == '=') r.num = a.num >= b.num;
    else if (op[0] == '<' && op[1] == '=') r.num = a.num <= b.num;
    else if (op[0] == '>') r.num = a.num > b.num;
    else if (op[0] == '<') r.num = a.num < b.num;
    return r;
}

static int js_stmt(void)
{
    js_skip();
    if (js_p >= js_end) return 1;

    if (*js_p == '{') { js_p++; return js_block(); }
    if (*js_p == ';') { js_p++; return 0; }

    if (js_match("function")) {
        char nm[16];
        if (js_ident(nm, sizeof(nm)) == 0) return 1;
        if (!js_match("(")) return 1;
        int nparams = 0;
        char params[3][12];
        js_skip();
        while (js_p < js_end && *js_p != ')') {
            char pn[12];
            if (js_ident(pn, sizeof(pn)) == 0) { js_p++; continue; }
            if (nparams < 3) {
                for (int i = 0; i < 12; i++) params[nparams][i] = pn[i];
                nparams++;
            }
            js_skip();
            if (js_p < js_end && *js_p == ',') js_p++;
        }
        js_match(")");
        js_skip();
        if (js_p >= js_end || *js_p != '{') return 1;
        const char *body = js_p;
        int d = 0;
        const char *q = body;
        while (q < js_end) {
            if (*q == '{') d++;
            else if (*q == '}') { d--; if (d == 0) { q++; break; } }
            q++;
        }
        if (js_nfuncs < 8) {
            int k = 0;
            while (nm[k] && k < 15) { js_funcs[js_nfuncs].name[k] = nm[k]; k++; }
            js_funcs[js_nfuncs].name[k] = 0;
            js_funcs[js_nfuncs].nparams = nparams;
            for (int i = 0; i < nparams; i++)
                for (int j = 0; j < 12; j++) js_funcs[js_nfuncs].params[i][j] = params[i][j];
            js_funcs[js_nfuncs].body = body;
            js_funcs[js_nfuncs].end = q;
            js_nfuncs++;
        }
        js_p = q;
        return 0;
    }

    if (js_match("return")) {
        js_retval = js_expr();
        js_has_ret = 1;
        js_match(";");
        js_p = js_end;                      /* stop the body */
        return 1;
    }

    if (js_match("var")) {
        char name[16];
        if (js_ident(name, sizeof(name)) == 0) return 1;
        struct jsval v;
        v.is_str = 0; v.num = 0; v.str[0] = 0;
        if (js_match("=")) v = js_expr();
        js_set(name, v);
        js_match(";");
        return 0;
    }

    if (js_match("while")) {
        if (!js_match("(")) return 1;
        const char *cond_start = js_p;
        int depth = 0;
        while (js_p < js_end) {
            if (*js_p == '(') depth++;
            else if (*js_p == ')') { if (depth == 0) break; depth--; }
            js_p++;
        }
        if (!js_match(")")) return 1;
        const char *body_start = js_p;

        const char *body_end;
        if (*body_start == '{') {
            int d = 0;
            const char *q = body_start;
            while (q < js_end) {
                if (*q == '{') d++;
                else if (*q == '}') { d--; if (d == 0) { q++; break; } }
                q++;
            }
            body_end = q;
        } else {
            const char *q = body_start;
            while (q < js_end && *q != ';') q++;
            if (q < js_end) q++;
            body_end = q;
        }

        for (int iter = 0; iter < 200; iter++) {
            js_p = cond_start;
            struct jsval c = js_cond();
            int truth = c.is_str ? (c.str[0] != 0) : (c.num != 0);
            if (!truth) break;
            js_p = body_start;
            if (js_stmt() != 0) break;
        }
        js_p = body_end;
        return 0;
    }

    if (js_match("for")) {
        if (!js_match("(")) return 1;

        /* init clause */
        if (js_match("function")) {
        char nm[16];
        if (js_ident(nm, sizeof(nm)) == 0) return 1;
        if (!js_match("(")) return 1;
        int nparams = 0;
        char params[3][12];
        js_skip();
        while (js_p < js_end && *js_p != ')') {
            char pn[12];
            if (js_ident(pn, sizeof(pn)) == 0) { js_p++; continue; }
            if (nparams < 3) {
                for (int i = 0; i < 12; i++) params[nparams][i] = pn[i];
                nparams++;
            }
            js_skip();
            if (js_p < js_end && *js_p == ',') js_p++;
        }
        js_match(")");
        js_skip();
        if (js_p >= js_end || *js_p != '{') return 1;
        const char *body = js_p;
        int d = 0;
        const char *q = body;
        while (q < js_end) {
            if (*q == '{') d++;
            else if (*q == '}') { d--; if (d == 0) { q++; break; } }
            q++;
        }
        if (js_nfuncs < 8) {
            int k = 0;
            while (nm[k] && k < 15) { js_funcs[js_nfuncs].name[k] = nm[k]; k++; }
            js_funcs[js_nfuncs].name[k] = 0;
            js_funcs[js_nfuncs].nparams = nparams;
            for (int i = 0; i < nparams; i++)
                for (int j = 0; j < 12; j++) js_funcs[js_nfuncs].params[i][j] = params[i][j];
            js_funcs[js_nfuncs].body = body;
            js_funcs[js_nfuncs].end = q;
            js_nfuncs++;
        }
        js_p = q;
        return 0;
    }

    if (js_match("return")) {
        js_retval = js_expr();
        js_has_ret = 1;
        js_match(";");
        js_p = js_end;                      /* stop the body */
        return 1;
    }

    if (js_match("var")) {
            char nm[16];
            if (js_ident(nm, sizeof(nm)) == 0) return 1;
            struct jsval v;
            v.is_str = 0; v.num = 0; v.str[0] = 0;
            if (js_match("=")) v = js_expr();
            js_set(nm, v);
        } else {
            while (js_p < js_end && *js_p != ';') js_p++;
        }
        js_match(";");

        const char *cond_start = js_p;

        /* find the ';' that ends the condition (respect nested parens) */
        int depth = 0;
        while (js_p < js_end) {
            if (*js_p == '(') depth++;
            else if (*js_p == ')') { if (depth == 0) break; depth--; }
            else if (*js_p == ';' && depth == 0) break;
            js_p++;
        }
        if (!js_match(";")) return 1;

        const char *step_start = js_p;
        while (js_p < js_end && *js_p != ')') js_p++;
        if (!js_match(")")) return 1;
        const char *body_start = js_p;

        /* find the body extent without executing it */
        const char *body_end;
        if (*body_start == '{') {
            int d = 0;
            const char *q = body_start;
            while (q < js_end) {
                if (*q == '{') d++;
                else if (*q == '}') { d--; if (d == 0) { q++; break; } }
                q++;
            }
            body_end = q;
        } else {
            const char *q = body_start;
            while (q < js_end && *q != ';') q++;
            if (q < js_end) q++;
            body_end = q;
        }

        for (int iter = 0; iter < 200; iter++) {
            js_p = cond_start;
            struct jsval c = js_cond();
            int truth = c.is_str ? (c.str[0] != 0) : (c.num != 0);
            if (!truth) break;

            js_p = body_start;
            if (js_stmt() != 0) break;

            js_p = step_start;
            if (js_stmt() != 0) break;
        }

        js_p = body_end;
        return 0;
    }

    if (js_match("if")) {
        struct jsval cnd;
        if (!js_match("(")) return 1;
        cnd = js_cond();
        if (!js_match(")")) return 1;
        int truth = cnd.is_str ? (cnd.str[0] != 0) : (cnd.num != 0);
        if (truth) {
            if (js_stmt() != 0) return 1;
        } else {
            /* skip the then-branch */
            int depth = 0;
            if (js_p < js_end && *js_p == '{') {
                js_p++;
                depth = 1;
                while (js_p < js_end && depth) {
                    if (*js_p == '{') depth++;
                    else if (*js_p == '}') depth--;
                    js_p++;
                }
            } else {
                while (js_p < js_end && *js_p != ';') js_p++;
                if (js_p < js_end) js_p++;
            }
        }
        if (js_match("else")) return js_stmt();
        return 0;
    }

    if (js_match("document.write")) {
        if (!js_match("(")) return 1;
        struct jsval v = js_expr();
        if (!js_match(")")) return 1;
        js_match(";");
        if (v.is_str) js_emit_str(v.str);
        else js_emit_num(v.num);
        return 0;
    }

    char name[16];
    if (js_ident(name, sizeof(name)) > 0) {
        if (js_match("+=")) {
            struct jsval v = js_expr();
            struct jsval *old = js_lookup(name);
            if (old) {
                if (old->is_str || v.is_str) {
                    char tmp[96];
                    int n = 0;
                    if (old->is_str) { for (int i = 0; old->str[i] && n < 60; i++) tmp[n++] = old->str[i]; }
                    if (v.is_str) { for (int i = 0; v.str[i] && n < 90; i++) tmp[n++] = v.str[i]; }
                    else { char nb[16]; js_num_to_str(v.num, nb, 16); for (int i = 0; nb[i] && n < 94; i++) tmp[n++] = nb[i]; }
                    tmp[n] = 0;
                    for (int i = 0; i <= n; i++) old->str[i] = tmp[i];
                    old->is_str = 1;
                } else {
                    old->num += v.num;
                }
            } else {
                js_set(name, v);
            }
            js_match(";");
            return 0;
        }
        if (js_match("=")) {
            struct jsval v = js_expr();
            js_set(name, v);
            js_match(";");
            return 0;
        }
        js_match(";");
        return 0;
    }

    js_p++;
    return 0;
}

static void js_run(const char *src, int len)
{
    js_p = src;
    js_end = src + len;
    js_nvars = 0;
    js_error = 0;
    for (int guard = 0; guard < 4000 && js_p < js_end; guard++) {
        js_skip();
        if (js_p >= js_end) break;
        if (*js_p == '}') { js_p++; continue; }
        if (js_stmt() != 0) break;
    }
}

/* ----------------------------------------------------------------- search */
static int ci_eq(const char *a, const char *b, int n)
{
    for (int i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
    }
    return 1;
}

/* count case-insensitive whole-word occurrences of w in text */
static int count_word(const char *text, u32 len, const char *w, int wl)
{
    int hits = 0;
    for (u32 i = 0; i + (u32)wl <= len; i++) {
        if (!ci_eq(text + i, w, wl)) continue;
        char before = (i == 0) ? ' ' : text[i - 1];
        char after = (i + (u32)wl < len) ? text[i + wl] : ' ';
        int b_ok = !((before >= 'a' && before <= 'z') || (before >= 'A' && before <= 'Z') || (before >= '0' && before <= '9'));
        int a_ok = !((after >= 'a' && after <= 'z') || (after >= 'A' && after <= 'Z') || (after >= '0' && after <= '9'));
        if (b_ok && a_ok) hits++;
    }
    return hits;
}

static void ui_search(const char *q)
{
    /* split the query into up to 4 terms */
    char terms[4][16];
    int nt = 0, ti = 0;
    for (int i = 0; q[i] && nt < 4; i++) {
        char c = q[i];
        if (c == ' ') {
            if (ti > 0) { terms[nt][ti] = 0; nt++; ti = 0; }
        } else if (ti < 15) {
            terms[nt][ti++] = c;
        }
    }
    if (ti > 0 && nt < 4) { terms[nt][ti] = 0; nt++; }
    if (nt == 0) { ui_add("empty query"); return; }

    int scores[8];
    int ndocs = 0;
    for (int d = 0; ramdisk[d].name; d++) {
        /* index text only: skip anything with a NUL in the first 64 bytes */
        int is_text = 1;
        for (u32 i = 0; i < 64 && i < ramdisk[d].size; i++)
            if (ramdisk[d].data[i] == 0) { is_text = 0; break; }
        if (!is_text) { scores[d] = 0; continue; }

        int score = 0;
        for (int t = 0; t < nt; t++)
            score += count_word((const char *)ramdisk[d].data, (u32)ramdisk[d].size,
                                terms[t], str_len(terms[t]));
        if (score > 0) {
            scores[d] = score;
            ndocs++;
        } else {
            scores[d] = 0;
        }
    }

    char head[64];
    int n = 0;
    const char *p1 = "search \"";
    while (*p1 && n < 20) head[n++] = *p1++;
    for (int i = 0; q[i] && n < 44; i++) head[n++] = q[i];
    head[n++] = '"';
    head[n] = 0;
    ui_add(head);

    if (ndocs == 0) { ui_add("no document matched"); return; }

    for (int rank = 0; rank < 5; rank++) {
        int best = -1, bestv = 0;
        int dcount = 0;
        for (int d = 0; ramdisk[d].name; d++) {
            if (scores[d] > bestv) { bestv = scores[d]; best = d; }
            dcount++;
        }
        if (best < 0) break;
        char line[64];
        int k2 = 0;
        for (int i = 0; ramdisk[best].name[i] && k2 < 30; i++) line[k2++] = ramdisk[best].name[i];
        line[k2++] = ' ';
        line[k2++] = '(';
        char num[8];
        int nn = 0, v = bestv;
        if (!v) num[nn++] = '0';
        while (v) { num[nn++] = (char)('0' + v % 10); v /= 10; }
        while (nn--) line[k2++] = num[nn];
        line[k2++] = ')';
        line[k2] = 0;
        ui_add(line);
        scores[best] = 0;
    }
}

/* ------------------------------------------------------------------ shell */
#define UI_LINES 16
static char ui_buf[UI_LINES][64];
static int ui_n;
static char ui_line[80];
static int ui_len;

static void ui_reset(void)
{
    ui_n = 0;
    for (int i = 0; i < UI_LINES; i++) ui_buf[i][0] = 0;
}

static void ui_add(const char *txt)
{
    if (ui_n == UI_LINES) {
        for (int i = 1; i < UI_LINES; i++)
            for (int j = 0; j < 64; j++) ui_buf[i - 1][j] = ui_buf[i][j];
        ui_n = UI_LINES - 1;
    }
    int i = 0;
    while (txt[i] && i < 63) { ui_buf[ui_n][i] = txt[i]; i++; }
    ui_buf[ui_n][i] = 0;
    ui_n++;
}

static void ui_addf(const char *a, const char *b, const char *c)
{
    char tmp[64];
    int n = 0;
    for (int i = 0; a[i] && n < 60; i++) tmp[n++] = a[i];
    for (int i = 0; b[i] && n < 60; i++) tmp[n++] = b[i];
    for (int i = 0; c[i] && n < 63; i++) tmp[n++] = c[i];
    tmp[n] = 0;
    ui_add(tmp);
}

static int app_focus;                   /* 0 = console, 1 = browser */
static char browser_url[72];
static int browser_len;
static int browser_has_page;
static int browser_has_image;
static const u8 *browser_img;
static u32 browser_img_len;

#define TB_H 48
#define APP_CONSOLE 0
#define APP_BROWSER 1
#define APP_NOTES   2
#define APP_MINES   3
#define APP_PLAYER  4
#define APP_COUNT   5

static int app_focus;                   /* one of APP_* */
static char browser_url[72];
static int browser_len;
static int browser_has_page;
static int browser_has_image;
static const u8 *browser_img;
static u32 browser_img_len;

static volatile u64 total_ticks;

static int start_open;
static int menu_sel;

#define MENU_N 9
static const char *menu_items[MENU_N] = {
    "Console",
    "Browser",
    "New Super Notes",
    "Minesweeper",
    "Media Player",
    "Search documents",
    "Run ring-3 program",
    "About Newlyago",
    "Restart"
};

/* ------------------------------------------------------------ rounded box */
static void fb_round_fill(int x, int y, int w, int h, int r, u16 c)
{
    if (w <= 0 || h <= 0) return;
    if (r < 1) { fb_fill((u32)x, (u32)y, (u32)w, (u32)h, c); return; }
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    for (int row = 0; row < h; row++) {
        int inset = 0;
        if (row < r) inset = r - row;
        else if (row >= h - r) inset = r - (h - row) + 1;
        if (inset < 0) inset = 0;
        fb_fill((u32)(x + inset), (u32)(y + row), (u32)(w - 2 * inset), 1, c);
    }
}

static void fb_round_frame(int x, int y, int w, int h, int r, u16 c)
{
    fb_round_fill(x, y, w, h, r, c);
    fb_round_fill(x + 2, y + 2, w - 4, h - 4, r > 2 ? r - 2 : 0, RGB565(28, 32, 42));
}

/* ----------------------------------------------------------- taskbar/apps */
struct tab_def { const char *label; int app; };
static const struct tab_def tabs[APP_COUNT] = {
    { "Console", APP_CONSOLE },
    { "Browser", APP_BROWSER },
    { "Notes",   APP_NOTES },
    { "Mines",   APP_MINES },
    { "Player",  APP_PLAYER }
};

#define TAB_W 124
#define TAB_X0 62

static int taskbar_button_at(int mx, int my)
{
    int top = (int)fb_h - TB_H;
    if (my < top + 8 || my > top + TB_H - 8) return -1;
    for (int i = 0; i < APP_COUNT; i++) {
        int x = TAB_X0 + i * TAB_W;
        if (mx >= x && mx < x + TAB_W - 4) return tabs[i].app;
    }
    return -1;
}

static int start_button_at(int mx, int my)
{
    int top = (int)fb_h - TB_H;
    return (my >= top + 6 && my <= top + TB_H - 6 && mx >= 6 && mx <= 58);
}

static void start_button_draw(int top)
{
    u16 accent = start_open ? RGB565(90, 160, 240) : RGB565(0, 120, 212);
    fb_round_fill(6, top + 6, 52, TB_H - 12, 6, accent);
    /* four-square logo */
    int cx = 20, cy = top + 15;
    fb_fill((u32)cx, (u32)cy, 8, 8, RGB565(255, 255, 255));
    fb_fill((u32)(cx + 10), (u32)cy, 8, 8, RGB565(255, 255, 255));
    fb_fill((u32)cx, (u32)(cy + 10), 8, 8, RGB565(255, 255, 255));
    fb_fill((u32)(cx + 10), (u32)(cy + 10), 8, 8, RGB565(255, 255, 255));
}

static void start_menu_draw(void);

static void taskbar_draw(void)
{
    int top = (int)fb_h - TB_H;
    u16 bar = RGB565(24, 24, 28);
    u16 fg = RGB565(236, 240, 248);
    u16 dim = RGB565(150, 156, 168);

    fb_fill(0, (u32)top, fb_w, TB_H, bar);
    fb_fill(0, (u32)top, fb_w, 1, RGB565(58, 60, 68));

    start_button_draw(top);

    for (int i = 0; i < APP_COUNT; i++) {
        int x = TAB_X0 + i * TAB_W;
        int active = (app_focus == tabs[i].app);
        u16 bg = active ? RGB565(48, 52, 64) : bar;
        fb_round_fill(x, top + 6, TAB_W - 8, TB_H - 12, 4, bg);
        fb_puts_utf8((u32)(x + 12), (u32)(top + 15), tr(tabs[i].label),
                     active ? fg : dim, bg);
        if (active) fb_fill((u32)(x + 10), (u32)(top + TB_H - 5), TAB_W - 28, 3,
                            RGB565(0, 120, 212));
    }

    /* clock: derive hh:mm:ss from the PIT tick counter */
    {
        u32 secs = (u32)(total_ticks / 100);
        u32 hh = (secs / 3600) % 24, mm = (secs / 60) % 60, ss = secs % 60;
        char clk[12];
        int k2 = 0;
        clk[k2++] = (char)('0' + hh / 10); clk[k2++] = (char)('0' + hh % 10);
        clk[k2++] = ':';
        clk[k2++] = (char)('0' + mm / 10); clk[k2++] = (char)('0' + mm % 10);
        clk[k2++] = ':';
        clk[k2++] = (char)('0' + ss / 10); clk[k2++] = (char)('0' + ss % 10);
        clk[k2] = 0;
        fb_puts(fb_w - 120, (u32)(top + 15), clk, dim, bar);
    }
    start_menu_draw();
}

static void start_menu_draw(void)
{
    if (!start_open) return;
    int w = 340, ih = 42, h = 56 + MENU_N * ih + 10;
    int x = 6, y = (int)fb_h - TB_H - h;
    u16 panel = RGB565(32, 34, 42);
    u16 hi = RGB565(0, 120, 212);
    u16 fg = RGB565(240, 244, 250);
    u16 dim = RGB565(150, 156, 168);

    fb_round_fill(x - 2, y - 2, w + 4, h + 4, 10, RGB565(70, 74, 84));
    fb_round_fill(x, y, w, h, 8, panel);

    /* header strip */
    fb_round_fill(x, y, w, 40, 8, RGB565(44, 48, 58));
    fb_fill((u32)x, (u32)(y + 30), (u32)w, 10, RGB565(44, 48, 58));
    fb_puts((u32)(x + 18), (u32)(y + 8), "Newlyago", fg, RGB565(44, 48, 58));
    fb_puts((u32)(x + 210), (u32)(y + 8), "v4.3.2", dim, RGB565(44, 48, 58));

    for (int i = 0; i < MENU_N; i++) {
        int iy = y + 52 + i * ih;
        u16 bg = (i == menu_sel) ? hi : panel;
        fb_round_fill(x + 8, iy, w - 16, ih - 4, 4, bg);
        fb_puts_utf8((u32)(x + 24), (u32)(iy + 8), tr(menu_items[i]), fg, bg);
    }
}

static int menu_item_at(int mx, int my)
{
    if (!start_open) return -1;
    int w = 340, ih = 42, h = 56 + MENU_N * ih + 10;
    int x = 6, y = (int)fb_h - TB_H - h;
    if (mx < x || mx > x + w || my < y || my > y + h) return -1;
    int idx = (my - (y + 52)) / ih;
    if (idx < 0 || idx >= MENU_N) return -1;
    return idx;
}

/* ------------------------------------------------------------ desktop view */
static const char *icon_labels[4] = { "Notes", "Shell", "Mines", "Player" };
static const int icon_apps[4] = { APP_NOTES, APP_CONSOLE, APP_MINES, APP_PLAYER };

static int icon_rect(int i, int *rx, int *ry)
{
    int cx = 26 + (i % 4) * 108;
    int cy = 10;
    *rx = cx; *ry = cy;
    return 0;
}

static int icon_at(int mx, int my)
{
    for (int i = 0; i < 4; i++) {
        int x, y;
        icon_rect(i, &x, &y);
        if (mx >= x && mx < x + 88 && my >= y && my < y + 92) return icon_apps[i];
    }
    return -1;
}

static void icon_draw(int i)
{
    int x, y;
    icon_rect(i, &x, &y);
    u16 tile = RGB565(54, 60, 74);
    u16 bg = RGB565(30, 34, 44);
    if (mouse_x >= x && mouse_x < x + 88 && mouse_y >= y && mouse_y < y + 92)
        tile = RGB565(72, 82, 102);
    fb_round_fill(x, y, 88, 64, 8, tile);
    if (i == 0) {                        /* notes: page with lines */
        fb_fill((u32)(x + 26), (u32)(y + 12), 36, 40, RGB565(240, 240, 230));
        for (int k = 0; k < 5; k++)
            fb_fill((u32)(x + 31), (u32)(y + 19 + k * 6), 26, 2, RGB565(150, 150, 160));
    } else if (i == 1) {                 /* shell: prompt */
        fb_fill((u32)(x + 18), (u32)(y + 14), 52, 36, RGB565(18, 22, 30));
        fb_puts((u32)(x + 22), (u32)(y + 20), ">_", RGB565(120, 220, 150), RGB565(18, 22, 30));
    } else if (i == 2) {                 /* mines: grid */
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++)
                fb_fill((u32)(x + 24 + c * 14), (u32)(y + 12 + r * 14), 12, 12,
                        RGB565(200, 70, 70));
    } else {                             /* player: play triangle */
        fb_fill((u32)(x + 22), (u32)(y + 14), 44, 36, RGB565(18, 22, 30));
        for (int row = 0; row < 24; row++) {
            int w = 24 - row;
            if (w > 0)
                fb_fill((u32)(x + 32), (u32)(y + 20 + row), (u32)w, 1, RGB565(120, 220, 150));
        }
    }
    fb_puts_utf8((u32)(x + 4), (u32)(y + 68), tr(icon_labels[i]),
                 RGB565(236, 240, 248), bg);
}

/* --------------------------------------------------------------- notes app */
#define NOTE_ROWS 12
#define NOTE_COLS 56
static char note_text[NOTE_ROWS][NOTE_COLS + 1];
static int note_row, note_col;
static int note_init;

static void notes_init(void)
{
    if (note_init) return;
    note_init = 1;
    for (int r = 0; r < NOTE_ROWS; r++)
        for (int c = 0; c <= NOTE_COLS; c++) note_text[r][c] = 0;
    const char *l0 = "New Super Notes";
    const char *l1 = "type to edit, Enter for a new line";
    const char *l2 = "this buffer lives in kernel memory";
    for (int i = 0; l0[i]; i++) note_text[0][i] = l0[i];
    for (int i = 0; l1[i]; i++) note_text[1][i] = l1[i];
    for (int i = 0; l2[i]; i++) note_text[3][i] = l2[i];
    note_row = 5;
    note_col = 0;
}

static void notes_key(int c)
{
    notes_init();
    if (c == '\n' || c == '\r') {
        note_row = (note_row + 1) % NOTE_ROWS;
        note_col = 0;
        for (int i = 0; i <= NOTE_COLS; i++) note_text[note_row][i] = 0;
    } else if (c == 8) {
        if (note_col > 0) note_text[note_row][--note_col] = 0;
    } else if (c >= 32 && c <= 126 && note_col < NOTE_COLS) {
        note_text[note_row][note_col++] = (char)c;
        note_text[note_row][note_col] = 0;
    }
}

/* ---------------------------------------------------------- minesweeper app */
#define MS_N 9
#define MS_CELL 38
static u8 ms_cell[MS_N][MS_N];           /* bit0 mine, bit1 revealed, bit2 flag */
static int ms_started, ms_dead, ms_win, ms_seed;
static int ms_origin_x, ms_origin_y;

static u32 ms_rand(void)
{
    ms_seed = ms_seed * 1103515245u + 12345u;
    return (ms_seed >> 16) & 0x7fff;
}

static void ms_reset(void)
{
    for (int r = 0; r < MS_N; r++)
        for (int c = 0; c < MS_N; c++) ms_cell[r][c] = 0;
    ms_dead = 0; ms_win = 0; ms_started = 0;
    ms_seed = (int)(inb(0x40) | (inb(0x40) << 8) | ((u32)inb(0x40) << 16));
    if (!ms_seed) ms_seed = 1;
}

static void ms_mines(void)
{
    int placed = 0;
    while (placed < 10) {
        int r = (int)(ms_rand() % MS_N);
        int c = (int)(ms_rand() % MS_N);
        if (ms_cell[r][c] & 1) continue;
        ms_cell[r][c] |= 1;
        placed++;
    }
    ms_started = 1;
}

static int ms_neighbors(int r, int c)
{
    int n = 0;
    for (int dr = -1; dr <= 1; dr++)
        for (int dc = -1; dc <= 1; dc++) {
            int rr = r + dr, cc = c + dc;
            if (rr < 0 || rr >= MS_N || cc < 0 || cc >= MS_N) continue;
            if (dr == 0 && dc == 0) continue;
            if (ms_cell[rr][cc] & 1) n++;
        }
    return n;
}

static void ms_reveal(int r, int c)
{
    if (r < 0 || r >= MS_N || c < 0 || c >= MS_N) return;
    if (ms_cell[r][c] & 6) return;       /* revealed or flagged */
    ms_cell[r][c] |= 2;
    if (ms_cell[r][c] & 1) { ms_dead = 1; return; }
    if (ms_neighbors(r, c) == 0) {
        for (int dr = -1; dr <= 1; dr++)
            for (int dc = -1; dc <= 1; dc++)
                if (dr || dc) ms_reveal(r + dr, c + dc);
    }
}

static void ms_check_win(void)
{
    for (int r = 0; r < MS_N; r++)
        for (int c = 0; c < MS_N; c++)
            if (!(ms_cell[r][c] & 1) && !(ms_cell[r][c] & 2)) return;
    ms_win = 1;
}

static void ms_draw(void)
{
    int w = MS_N * MS_CELL;
    int x = (int)(fb_w - (u32)w) / 2;
    int y = TB_H + 80;
    ms_origin_x = x;
    ms_origin_y = y;

    u16 panel = RGB565(238, 238, 242);
    u16 hidden = RGB565(150, 158, 176);
    u16 open = RGB565(214, 214, 220);
    u16 border = RGB565(90, 96, 110);

    fb_round_fill(x - 6, y - 46, w + 12, w + 58, 8, panel);
    fb_puts_utf8((u32)(x + 4), (u32)(y - 38), tr("Mines"), RGB565(30, 34, 44), panel);
    if (ms_win) fb_puts_utf8((u32)(x + 190), (u32)(y - 38), tr("you win!"),
                             RGB565(0, 130, 60), panel);
    else if (ms_dead) fb_puts((u32)(x + 190), (u32)(y - 38), "boom", RGB565(190, 40, 40), panel);
    else fb_puts_utf8((u32)(x + 190), (u32)(y - 38), tr("10 mines"),
                      RGB565(90, 96, 110), panel);

    for (int r = 0; r < MS_N; r++) {
        for (int c = 0; c < MS_N; c++) {
            int cx = x + c * MS_CELL, cy = y + r * MS_CELL;
            u8 cell = ms_cell[r][c];
            if (cell & 2) {
                fb_fill((u32)cx, (u32)cy, MS_CELL - 2, MS_CELL - 2, open);
                if (cell & 1) {
                    fb_round_fill(cx + 10, cy + 10, 16, 16, 8, RGB565(200, 50, 50));
                } else {
                    int n = ms_neighbors(r, c);
                    if (n) {
                        char d[2] = { (char)('0' + n), 0 };
                        u16 col = (n == 1) ? RGB565(30, 80, 200) :
                                  (n == 2) ? RGB565(30, 130, 60) :
                                  (n == 3) ? RGB565(190, 60, 50) :
                                             RGB565(120, 40, 150);
                        fb_puts((u32)(cx + 10), (u32)(cy + 4), d, col, open);
                    }
                }
            } else {
                fb_fill((u32)cx, (u32)cy, MS_CELL - 2, MS_CELL - 2, hidden);
                fb_fill((u32)cx, (u32)cy, MS_CELL - 2, 2, RGB565(190, 198, 214));
                if (cell & 4) fb_puts((u32)(cx + 10), (u32)(cy + 4), "F",
                                     RGB565(220, 60, 60), hidden);
                if (ms_dead && (cell & 1)) fb_puts((u32)(cx + 10), (u32)(cy + 4), "*",
                                                  RGB565(40, 40, 40), hidden);
            }
        }
    }
    (void)border;
}

static int ms_hit(int mx, int my, int *r, int *c)
{
    int d = (int)(fb_w - (u32)(MS_N * MS_CELL)) / 2;
    if (mx < d || my < ms_origin_y) return 0;
    *c = (mx - d) / MS_CELL;
    *r = (my - ms_origin_y) / MS_CELL;
    return (*r >= 0 && *r < MS_N && *c >= 0 && *c < MS_N);
}

/* --------------------------------------------------------- forward decls */
static u32 parse_ip(const char **pp, int *ok);
static int str_len(const char *s);

/* ------------------------------------------------------------------ player */
#define PLAYER_MAX_FRAMES 24
static char player_url[72];
static char player_input[72];
static int player_input_len;
static char player_base[64];            /* url with the frame number replaced by %d */
static int player_len;
static int player_has_url;
static int player_playing;
static int player_frame;
static int player_frames;               /* number of frames discovered */
static int player_fps;
static int player_loaded;
static const u8 *player_img;
static u32 player_img_len;
static u32 player_last_tick;
static const char *player_stage = "idle";
static int player_stage_val;

/* fetch a URL into http_buf and return the body pointer (binary safe) */
static const u8 *asset_fetch(const char *url, u32 *out_len)
{
    const char *q = url;
    if (str_pref(q, "http://", 7)) q += 7;

    int ok = 0;
    u32 ip = parse_ip(&q, &ok);
    if (!ok) {
        char host[64];
        int hn = 0;
        const char *r = q;
        while (*r && *r != ':' && *r != '/' && hn < 60) host[hn++] = *r++;
        host[hn] = 0;
        q = r;
        if (!hn) return 0;
        u32 resolved = 0;
        if (dns_resolve(host, &resolved) != 0) return 0;
        ip = resolved;
    }

    u16 port = 80;
    if (*q == ':') {
        q++;
        int v = 0;
        while (*q >= '0' && *q <= '9') { v = v * 10 + (*q - '0'); q++; }
        if (v > 0) port = (u16)v;
    }
    const char *path = (*q == '/') ? q : "/";

    player_stage = "connect";
    int rc = tcp_connect(ip, port);
    if (rc != 0) { player_stage_val = rc; return 0; }

    char req[192];
    int n = 0;
    const char *g = "GET ";
    while (*g && n < 180) req[n++] = *g++;
    for (int i = 0; path[i] && n < 180; i++) req[n++] = path[i];
    const char *tail = " HTTP/1.0\r\nHost: h\r\nConnection: close\r\n\r\n";
    for (int i = 0; tail[i] && n < 190; i++) req[n++] = tail[i];

    tcp_send(0x18, (const u8 *)req, (u32)n);
    tcp_sseq += (u32)n;

    for (int i = 0; i < 6000000; i++) {
        tcp_poll();
        if (tcp_state == 3) break;
    }
    /* keep draining: a FIN can arrive while segments are still queued */
    {
        u32 last = http_len;
        for (int idle = 0; idle < 4000 && http_len < (u32)HTTP_MAX - 1600; ) {
            tcp_poll();
            if (http_len == last) idle++;
            else { idle = 0; last = http_len; }
        }
    }
    player_stage = "http";
    player_stage_val = (int)http_len;
    if (http_len < 16) return 0;

    /* locate the body: prefer the CRLFCRLF separator, else the BM signature */
    u32 body = 0;
    for (u32 i = 0; i + 3 < http_len; i++) {
        if (http_buf[i] == '\r' && http_buf[i + 1] == '\n' &&
            http_buf[i + 2] == '\r' && http_buf[i + 3] == '\n') { body = i + 4; break; }
    }
    if (!body) {
        for (u32 i = 0; i + 1 < http_len; i++)
            if (http_buf[i] == 'B' && http_buf[i + 1] == 'M') { body = i; break; }
    }
    if (!body) { player_stage = "nobody"; return 0; }
    player_stage = "ok";
    *out_len = http_len - body;
    return http_buf + body;
}

/* build "name%d.bmp" style url for frame n: uses the last digits as the index */
static void player_frame_url(int n, char *out, int max)
{
    if (!player_base[0]) {
        int k = 0;
        for (int i = 0; player_url[i] && k < max - 1; i++) out[k++] = player_url[i];
        out[k] = 0;
        return;
    }
    int k = 0;
    for (int i = 0; player_base[i] && k < max - 6; i++) out[k++] = player_base[i];
    if (n >= 10) out[k++] = (char)('0' + (n / 10) % 10);
    out[k++] = (char)('0' + n % 10);
    const char *ext = ".bmp";
    for (int i = 0; ext[i] && k < max - 1; i++) out[k++] = ext[i];
    out[k] = 0;
}

static void player_load(int n)
{
    char url[72];
    player_frame_url(n, url, sizeof(url));
    u32 len = 0;
    const u8 *body = asset_fetch(url, &len);
    if (!body) { player_loaded = 0; return; }
    player_img = body;
    player_img_len = len;
    player_frame = n;
    player_loaded = 1;
}

static void player_open(const char *url)
{
    int k = 0;
    for (int i = 0; url[i] && k < 71; i++) player_url[k++] = url[i];
    player_url[k] = 0;
    player_len = k;
    player_has_url = 1;
    player_base[0] = 0;

    /* "xxx.bmp" -> base "xxx" so frames become xxx00.bmp, xxx01.bmp ... */
    int dot = -1;
    for (int i = k - 1; i >= 0; i--)
        if (player_url[i] == '.') { dot = i; break; }
    if (dot > 0) {
        int j = 0;
        for (int i = 0; i < dot && j < 63; i++) player_base[j++] = player_url[i];
        player_base[j] = 0;
    }

    player_playing = 0;
    player_frames = 1;
    player_fps = 2;
    player_frame = 0;
    player_last_tick = total_ticks;
    player_load(0);
}

static void player_draw(void)
{
    u32 top = 132, bottom = fb_h - TB_H - 10;
    u16 bg = RGB565(12, 14, 20);
    u16 fg = RGB565(220, 230, 245);
    u16 dim = RGB565(140, 150, 170);

    fb_round_fill(12, (int)top, (int)fb_w - 24, (int)(bottom - top), 6, RGB565(40, 46, 58));
    fb_fill(12, top, fb_w - 24, (u32)(bottom - top), bg);

    /* HUD */
    char hud[64];
    int k = 0;
    const char *a = "frame ";
    while (*a) hud[k++] = *a++;
    hud[k++] = (char)('0' + (player_frame / 10) % 10);
    hud[k++] = (char)('0' + player_frame % 10);
    const char *b2 = "  fps ";
    while (*b2) hud[k++] = *b2++;
    hud[k++] = (char)('0' + player_fps % 10);
    const char *c2 = player_playing ? "  > playing" : "  || paused";
    while (*c2) hud[k++] = *c2++;
    hud[k] = 0;
    fb_puts(22, top + 8, hud, fg, bg);

    const char *hint = "space play/pause   n/p frame   +/- fps   enter load";
    fb_puts(fb_w - 24 - (u32)str_len(hint) * CHAR_W, top + 8, hint, dim, bg);

    if (player_input_len > 0) {
        fb_round_fill(18, (int)top + 34, (int)fb_w - 40, 34, 4, RGB565(26, 30, 40));
        fb_puts(24, top + 40, player_input, RGB565(255, 255, 255), RGB565(26, 30, 40));
    }

    if (!player_loaded) {
        if (!player_has_url) {
            fb_puts_utf8(24, top + 56, tr("no media - type a url and press Enter"),
                         dim, bg);
            fb_puts(24, top + 96, "example: 10.0.2.2:8080/logo.bmp", dim, bg);
            fb_puts(24, top + 136, "frames: 10.0.2.2:8080/anim.bmp -> anim00.bmp, anim01.bmp ...",
                    dim, bg);
        } else {
            {
                char msg[64];
                int k2 = 0;
                const char *pre = "failed at ";
                while (*pre) msg[k2++] = *pre++;
                for (int i = 0; player_stage[i] && k2 < 40; i++) msg[k2++] = player_stage[i];
                msg[k2++] = ' ';
                int v = player_stage_val;
                if (v == 0) msg[k2++] = '0';
                else {
                    char nb[12]; int nn = 0;
                    if (v < 0) { msg[k2++] = '-'; v = -v; }
                    while (v && nn < 10) { nb[nn++] = (char)('0' + v % 10); v /= 10; }
                    while (nn--) msg[k2++] = nb[nn];
                }
                msg[k2] = 0;
                fb_puts(24, top + 56, msg, dim, bg);
            }
        }
        return;
    }

    int area_y = (int)top + 40;
    int area_h = (int)bottom - area_y - 8;
    bmp_draw(player_img, player_img_len, 24, area_y, (int)fb_w - 48, area_h);
}

/* -------------------------------------------------------------- ui drawing */
static void ui_draw_prompt(void)
{
    if (!fb_ok || app_focus != APP_CONSOLE) return;
    u16 bg = RGB565(16, 20, 32);
    u16 accent = RGB565(120, 220, 150);
    int py = (int)fb_h - TB_H - CHAR_H - 10;
    fb_fill(14, (u32)py, fb_w - 28, CHAR_H, bg);
    fb_puts(22, (u32)py, "flash> ", accent, bg);
    fb_puts(22 + 7 * CHAR_W, (u32)py, ui_line, RGB565(255, 255, 255), bg);
    fb_fill(22 + (7 + (u32)ui_len) * CHAR_W, (u32)py + 4, 3, CHAR_H - 8,
            RGB565(255, 255, 255));
}

static void ui_draw(void)
{
    if (!fb_ok) return;
    u16 desk = RGB565(30, 34, 44);
    u16 bg = RGB565(16, 20, 32);
    u16 fg = RGB565(215, 225, 240);
    u16 accent = RGB565(120, 220, 150);

    u32 top = 108;
    u32 bottom = fb_h - TB_H - 6;

    /* vertical gradient wallpaper */
    for (u32 yy = 0; yy < fb_h; yy += 2) {
        u32 t = yy * 100 / (fb_h ? fb_h : 1);
        u16 c = RGB565((u8)(18 + t / 6), (u8)(24 + t / 5), (u8)(40 + t / 3));
        fb_fill(0, yy, fb_w, 2, c);
    }

    if (app_focus == APP_CONSOLE) {
        fb_round_fill(12, (int)top, (int)fb_w - 24, (int)(bottom - top), 6, RGB565(40, 46, 58));
        fb_fill(12, top, fb_w - 24, (u32)(bottom - top), bg);
        int y = (int)top + 10;
        for (int i = 0; i < ui_n && y < (int)bottom - CHAR_H; i++) {
            fb_puts_utf8(22, (u32)y, ui_buf[i], fg, bg);
            y += CHAR_H;
        }
        int py = (int)bottom - CHAR_H - 6;
        fb_puts(22, (u32)py, "flash> ", accent, bg);
        fb_puts(22 + 7 * CHAR_W, (u32)py, ui_line, RGB565(255, 255, 255), bg);
        fb_fill(22 + (7 + (u32)ui_len) * CHAR_W, (u32)py + 4, 3, CHAR_H - 8,
                RGB565(255, 255, 255));
        for (int i = 0; i < 4; i++) icon_draw(i);
        taskbar_draw();
        return;
    }

    if (app_focus == APP_BROWSER) {
        fb_round_fill(12, (int)top, (int)fb_w - 24, (int)(bottom - top), 6, RGB565(40, 46, 58));
        fb_fill(12, top, fb_w - 24, (u32)(bottom - top), bg);
        fb_round_fill(14, (int)top + 6, (int)fb_w - 28, 38, 4, RGB565(30, 40, 62));
        fb_puts(22, (u32)top + 12, "url:", RGB565(150, 200, 255), RGB565(30, 40, 62));
        fb_puts(22 + 4 * CHAR_W, (u32)top + 12, browser_url,
                RGB565(255, 255, 255), RGB565(30, 40, 62));
        fb_fill(22 + (4 + (u32)browser_len) * CHAR_W, (u32)top + 16, 3, CHAR_H - 8,
                RGB565(255, 255, 255));

        /* status line: http status + payload size */
        if (browser_has_page || browser_has_image) {
            char st[48];
            int k3 = 0;
            const char *pre = "HTTP ";
            while (*pre) st[k3++] = *pre++;
            st[k3++] = (char)('0' + (http_status / 100) % 10);
            st[k3++] = (char)('0' + (http_status / 10) % 10);
            st[k3++] = (char)('0' + http_status % 10);
            const char *mid = "   body ";
            while (*mid) st[k3++] = *mid++;
            u32 v = http_len;
            char num[12];
            int nn = 0;
            if (!v) num[nn++] = '0';
            while (v && nn < 11) { num[nn++] = (char)('0' + v % 10); v /= 10; }
            while (nn-- && k3 < 44) st[k3++] = num[nn];
            const char *post = " B";
            while (*post && k3 < 46) st[k3++] = *post++;
            st[k3] = 0;
            fb_puts(22, top + 46, st, RGB565(120, 190, 140), bg);
        }

        int y = (int)top + 76;
        if (browser_has_image) {
            if (!bmp_draw(browser_img, browser_img_len, 24, y, (int)fb_w - 48, (int)bottom - y - 10))
                fb_puts(24, (u32)y, "unsupported image format (BMP 24/32-bit only)",
                        RGB565(255, 180, 160), bg);
            taskbar_draw();
            return;
        }
        if (!browser_has_page) {
            fb_puts_utf8(24, (u32)y, tr("type an address above and press Enter"),
                         RGB565(160, 175, 200), bg);
            fb_puts_utf8(24, (u32)(y + CHAR_H * 2), tr("try 10.0.2.2:8080/test.html"),
                         RGB565(120, 140, 170), bg);
            for (int i = 0; i < 4; i++) icon_draw(i);
            taskbar_draw();
            return;
        }
        for (int i = 0; i < TXT_ROWS && y < (int)bottom - CHAR_H; i++) {
            if (!txt_lines[i][0]) continue;
            fb_puts(24, (u32)y, txt_lines[i], fg, bg);
            y += CHAR_H;
        }
        taskbar_draw();
        return;
    }

    if (app_focus == APP_NOTES) {
        notes_init();
        fb_round_fill(12, (int)top, (int)fb_w - 24, (int)(bottom - top), 6, RGB565(40, 46, 58));
        fb_round_fill(12, (int)top, (int)fb_w - 24, 36, 6, RGB565(250, 250, 245));
        fb_fill(12, top + 26, fb_w - 24, 10, RGB565(250, 250, 245));
        fb_puts_utf8(22, (u32)top + 4, tr("New Super Notes"),
                     RGB565(30, 34, 44), RGB565(250, 250, 245));
        fb_fill(12, top + 36, fb_w - 24, (u32)(bottom - top - 36), RGB565(250, 250, 245));
        for (int r = 0; r < NOTE_ROWS; r++) {
            int yy = (int)top + 48 + r * 24;
            if (yy > (int)bottom - 24) break;
            fb_puts(24, (u32)yy, note_text[r], RGB565(30, 34, 44), RGB565(250, 250, 245));
        }
        fb_fill(24 + (u32)note_col * CHAR_W, (u32)(top + 48 + note_row * 24),
                2, CHAR_H - 8, RGB565(30, 34, 44));
        for (int i = 0; i < 4; i++) icon_draw(i);
        taskbar_draw();
        return;
    }

    if (app_focus == APP_PLAYER) {
        player_draw();
        for (int i = 0; i < 4; i++) icon_draw(i);
        taskbar_draw();
        return;
    }

    /* minesweeper */
    ms_draw();
    for (int i = 0; i < 4; i++) icon_draw(i);
    taskbar_draw();
}

static u32 parse_ip(const char **pp, int *ok)
{
    const char *p = *pp;
    u32 ip = 0;
    *ok = 0;
    for (int part = 0; part < 4; part++) {
        int v = 0, digits = 0;
        while (*p >= '0' && *p <= '9' && digits < 3) { v = v * 10 + (*p - '0'); p++; digits++; }
        if (!digits || v > 255) return 0;
        ip = (ip << 8) | (u32)v;
        if (part < 3) {
            if (*p != '.') return 0;
            p++;
        }
    }
    *pp = p;
    *ok = 1;
    return ip;
}

static void ui_fetch(const char *url)
{
    const char *p = url;
    if (str_pref(p, "http://", 7)) p += 7;

    int ok = 0;
    u32 ip = parse_ip(&p, &ok);
    if (!ok) {
        /* not dotted-decimal: treat what follows as a host name */
        char host[64];
        int hn = 0;
        const char *q = p;
        while (*q && *q != ':' && *q != '/' && hn < 60) host[hn++] = *q++;
        host[hn] = 0;
        p = q;
        if (hn == 0) { ui_add("bad address"); ui_draw(); return; }
        ui_addf("resolving ", host, " ...");
        ui_draw();
        u32 resolved = 0;
        if (dns_resolve(host, &resolved) != 0) {
            ui_add("DNS lookup failed");
            ui_draw();
            return;
        }
        ip = resolved;
        {
            char msg[40];
            int k = 0;
            const char *pre = "-> ";
            while (*pre) msg[k++] = *pre++;
            for (int sh = 24; sh >= 0; sh -= 8) {
                u32 oct = (resolved >> sh) & 0xFF;
                if (oct >= 100) msg[k++] = (char)('0' + oct / 100);
                if (oct >= 10) msg[k++] = (char)('0' + (oct / 10) % 10);
                msg[k++] = (char)('0' + oct % 10);
                if (sh) msg[k++] = '.';
            }
            msg[k] = 0;
            ui_add(msg);
        }
    }

    u16 port = 80;
    if (*p == ':') {
        p++;
        int v = 0;
        while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); p++; }
        if (v > 0) port = (u16)v;
    }
    const char *path = (*p == '/') ? p : "/";

    ui_addf("GET ", path, "");
    int rc = tcp_connect(ip, port);
    if (rc != 0) { ui_add("connect failed"); ui_draw(); return; }

    char req[160];
    int n = 0;
    const char *g = "GET ";
    while (*g && n < 150) req[n++] = *g++;
    for (int i = 0; path[i] && n < 150; i++) req[n++] = path[i];
    const char *tail = " HTTP/1.0\r\nHost: host\r\nConnection: close\r\n\r\n";
    for (int i = 0; tail[i] && n < 158; i++) req[n++] = tail[i];

    tcp_send(0x18, (const u8 *)req, (u32)n);   /* PSH+ACK, then wait */
    tcp_sseq += (u32)n;

    for (int i = 0; i < 6000000; i++) {
        tcp_poll();
        if (tcp_state == 3) break;
    }

    if (http_len > 12 && http_buf[0] == 'H') {
        http_status = (http_buf[9] - '0') * 100 + (http_buf[10] - '0') * 10 + (http_buf[11] - '0');
    } else {
        http_status = 0;
    }

    /* split headers from body: accept CRLFCRLF, LFLF, or the first tag */
    u32 body = 0;
    for (u32 i = 0; i + 3 < http_len; i++) {
        if (http_buf[i] == '\r' && http_buf[i + 1] == '\n' &&
            http_buf[i + 2] == '\r' && http_buf[i + 3] == '\n') { body = i + 4; break; }
        if (http_buf[i] == '\n' && http_buf[i + 1] == '\n') { body = i + 2; break; }
    }
    if (body == 0) {
        for (u32 i = 0; i < http_len; i++)
            if (http_buf[i] == '<') { body = i; break; }
    }
    if (body == 0) {
        char tmp[64];
        int k = 0;
        const char *a = "state=";
        while (*a && k < 20) tmp[k++] = *a++;
        tmp[k++] = (char)('0' + (tcp_state % 10));
        a = " len=";
        while (*a && k < 30) tmp[k++] = *a++;
        u32 v = http_len;
        char num[12];
        int nn = 0;
        if (!v) num[nn++] = '0';
        while (v) { num[nn++] = (char)('0' + v % 10); v /= 10; }
        while (nn--) tmp[k++] = num[nn];
        a = " data=";
        while (*a && k < 40) tmp[k++] = *a++;
        for (u32 i = 0; i < 16 && i < http_len && k < 60; i++) {
            char ch = (char)http_buf[i];
            tmp[k++] = (ch >= 32 && ch <= 126) ? ch : '.';
        }
        tmp[k] = 0;
        ui_add(tmp);
        ui_draw();
        return;
    }

    if (http_len > 4 && !(http_buf[body] == 'B' && http_buf[body + 1] == 'M')) {
        /* no separator found: look for the BMP signature in the first 2 KiB */
        for (u32 i = 0; i + 1 < http_len && i < 2048; i++) {
            if (http_buf[i] == 'B' && http_buf[i + 1] == 'M') { body = i; break; }
        }
    }

    if (http_len - body > 2 && http_buf[body] == 'B' && http_buf[body + 1] == 'M') {
        browser_has_image = 1;
        browser_img = http_buf + body;
        browser_img_len = http_len - body;
        browser_has_page = 0;
        app_focus = 1;
        ui_add("image loaded (BMP)");
        ui_draw();
        return;
    }
    browser_has_image = 0;
    browser_has_page = 1;
    app_focus = 1;
    html_render((const char *)http_buf + body, http_len - body);
    for (int i = 0; i < TXT_ROWS; i++) {
        if (!txt_lines[i][0]) continue;
        ui_add(txt_lines[i]);
    }
    ui_add("--- end of page ---");
    ui_draw();
}

static void ui_run_elf(void);
static void menu_activate(int idx);

static void ui_exec(void)
{
    ui_line[ui_len] = 0;
    if (ui_len == 0) return;

    char cmd[80];
    for (int i = 0; i <= ui_len; i++) cmd[i] = ui_line[i];

    ui_add(cmd);
    ui_len = 0;
    ui_line[0] = 0;

    if (str_pref(cmd, "clear", 5)) { ui_reset(); ui_draw(); return; }
    if (str_pref(cmd, "run", 3)) { ui_add("launching ring-3 ELF ..."); ui_draw(); ui_run_elf(); return; }

    if (str_pref(cmd, "lang", 4)) {
        const char *q = cmd + 4;
        while (*q == ' ') q++;
        if ((unsigned char)q[0] >= 0x80 || str_pref(q, "zh", 2) || str_pref(q, "cn", 2)) {
            ui_lang = 1;
            ui_add("界面已切换为中文");
        } else if (str_pref(q, "en", 2)) {
            ui_lang = 0;
            ui_add("interface set to english");
        } else {
            ui_add(ui_lang ? "current: 中文  (lang en to switch)"
                           : "current: english  (lang zh to switch)");
        }
        ui_draw();
        return;
    }

    if (str_pref(cmd, "manual", 6) || str_pref(cmd, "usage", 5)) {
        ui_add("== files ==");
        ui_add("  ls              list ramdisk files");
        ui_add("  ls -l           with mode and owner");
        ui_add("  cat <file>      print a text file");
        ui_add("== identity ==");
        ui_add("  id / whoami     current uid and gid");
        ui_add("== network ==");
        ui_add("  ip              MAC, IP, gateway, DNS");
        ui_add("  ping <ip>       ICMP echo, e.g. ping 10.0.2.2");
        ui_add("  dns <name>      resolve, e.g. dns example.com");
        ui_add("== web ==");
        ui_add("  web             switch to the browser app");
        ui_add("  <addr>          fetch a page, e.g. 10.0.2.2:8080/test.html");
        ui_add("  <words>         search ramdisk docs, e.g. tcp http");
        ui_add("== crypto ==");
        ui_add("  sha <text>      SHA-256, e.g. sha abc");
        ui_add("  hmac <k> <m>    HMAC-SHA256");
        ui_add("  aes <k32> <p32> AES-128 block, hex");
        ui_add("== system ==");
        ui_add("  status          video, task, network");
        ui_add("  run             start the ring-3 ELF");
        ui_add("  clear           clear the screen");
        ui_add("  reboot          restart the machine");
        ui_add("== keys ==");
        ui_add("  Esc / Start     open the start menu");
        ui_add("  Tab             switch Console / Browser");
        ui_draw();
        return;
    }

    if (str_pref(cmd, "help", 4) || str_pref(cmd, "?", 1)) {
        ui_add("commands:");
        ui_add("  help            this list");
        ui_add("  manual          usage of every command");
        ui_add("  lang zh|en      switch interface language");
        ui_add("  ls              ramdisk files");
        ui_add("  cat <file>      print a file");
        ui_add("  sha <text>      SHA-256 of the text");
        ui_add("  hmac <k> <msg>  HMAC-SHA256");
        ui_add("  modexp_test     big-int modexp vector");
        ui_add("  aes <k32> <p32> AES-128 block (hex)");
        ui_add("  id / whoami     credentials");
        ui_add("  ls -l           permissions + owner");
        ui_add("  ip              MAC / IP / gateway");
        ui_add("  ping <ip>       ICMP echo");
        ui_add("  dns <name>      resolve a name");
        ui_add("  status          system state");
        ui_add("  run             start the ring-3 ELF");
        ui_add("  web             open the Web app");
        ui_add("  clear           clear the screen");
        ui_add("  reboot          restart");
        ui_add("  <addr>          fetch a page");
        ui_add("  <words>         search ramdisk documents");
        ui_draw();
        return;
    }

    if (str_pref(cmd, "ls", 2)) {
        int long_fmt = (cmd[2] == ' ' && cmd[3] == '-');
        for (int i = 0; ramdisk[i].name; i++) {
            char line[64];
            int k = 0;
            if (long_fmt) {
                line[k++] = (ramdisk[i].mode & 1) ? 'r' : '-';
                line[k++] = (ramdisk[i].mode & 2) ? 'r' : '-';
                line[k++] = (ramdisk[i].mode & 4) ? 'r' : '-';
                line[k++] = ' ';
                line[k++] = (char)('0' + (ramdisk[i].uid % 10));
                line[k++] = ':';
                line[k++] = (char)('0' + (ramdisk[i].gid % 10));
                line[k++] = ' ';
            }
            for (int j = 0; ramdisk[i].name[j] && k < 30; j++) line[k++] = ramdisk[i].name[j];
            while (k < 32) line[k++] = ' ';
            char num[16];
            int nn = 0;
            u32 v = (u32)ramdisk[i].size;
            if (!v) num[nn++] = '0';
            while (v) { num[nn++] = (char)('0' + v % 10); v /= 10; }
            while (nn-- && k < 50) line[k++] = num[nn];
            line[k++] = ' ';
            line[k++] = 'B';
            line[k] = 0;
            ui_add(line);
        }
        ui_draw();
        return;
    }

    if (str_pref(cmd, "cat ", 4)) {
        const struct rd_file *f = rd_find(cmd + 4);
        if (!f) { ui_add("cat: no such file"); ui_draw(); return; }
        int is_text = 1;
        for (u32 i = 0; i < 64 && i < f->size; i++)
            if (f->data[i] == 0) { is_text = 0; break; }
        if (!is_text) { ui_add("cat: binary file"); ui_draw(); return; }
        u32 n = f->size;
        if (n > 1200) n = 1200;
        for (u32 i = 0; i < n; ) {
            char line[64];
            int k = 0;
            while (i < n && f->data[i] != '\n' && k < 60) {
                char c = (char)f->data[i++];
                line[k++] = (c >= 32 && c <= 126) ? c : ' ';
            }
            line[k] = 0;
            if (i < n && f->data[i] == '\n') i++;
            ui_add(line);
        }
        ui_draw();
        return;
    }

    if (str_pref(cmd, "aes ", 4)) {
        /* aes <32 hex key> <32 hex plain> : prints the ciphertext */
        const char *q = cmd + 4;
        u8 key[16], pt[16], ct[16];
        int ok = 1;
        for (int i = 0; i < 16; i++) {
            int hi = q[i * 2], lo = q[i * 2 + 1];
            int hv = (hi >= '0' && hi <= '9') ? hi - '0' : (hi | 32) - 'a' + 10;
            int lv = (lo >= '0' && lo <= '9') ? lo - '0' : (lo | 32) - 'a' + 10;
            if (hv < 0 || hv > 15 || lv < 0 || lv > 15) { ok = 0; break; }
            key[i] = (u8)((hv << 4) | lv);
        }
        if (!ok || str_len(q) < 33) { ui_add("usage: aes <32hex> <32hex>"); ui_draw(); return; }
        const char *r2 = q + 33;
        for (int i = 0; i < 16; i++) {
            int hi = r2[i * 2], lo = r2[i * 2 + 1];
            int hv = (hi >= '0' && hi <= '9') ? hi - '0' : (hi | 32) - 'a' + 10;
            int lv = (lo >= '0' && lo <= '9') ? lo - '0' : (lo | 32) - 'a' + 10;
            pt[i] = (u8)((hv << 4) | lv);
        }
        u8 rk[176];
        aes_expand(key, rk);
        aes_encrypt_block(pt, ct, rk);
        char line[72];
        int k2 = 0;
        const char *hx = "0123456789abcdef";
        for (int i = 0; i < 16; i++) { line[k2++] = hx[(ct[i] >> 4) & 0xF]; line[k2++] = hx[ct[i] & 0xF]; }
        line[k2] = 0;
        ui_add(line);
        ui_draw();
        return;
    }

    if (str_pref(cmd, "hmac ", 5)) {
        /* hmac <key> <message> */
        const char *q = cmd + 5;
        char key[32];
        int kn = 0;
        while (*q && *q != ' ' && kn < 31) key[kn++] = *q++;
        if (*q == ' ') q++;
        key[kn] = 0;
        u8 mac[32];
        hmac_sha256((const u8 *)key, (u32)kn, (const u8 *)q, (u32)str_len(q), mac);
        char line[72];
        int k2 = 0;
        const char *hx = "0123456789abcdef";
        for (int i = 0; i < 32; i++) {
            line[k2++] = hx[(mac[i] >> 4) & 0xF];
            line[k2++] = hx[mac[i] & 0xF];
            if (i == 15) { line[k2] = 0; ui_add(line); k2 = 0; }
        }
        line[k2] = 0;
        ui_add(line);
        ui_draw();
        return;
    }

    if (str_pref(cmd, "modexp_test", 11)) {
        /* RSA-style check: 4^65537 mod n, compared with the Python reference */
        static const char *modhex =
            "c8f2ba9f2f0d3f0a5d3b7c1e9a4f6b2d8e7c5a3f1b9d7e5c3a1f8e6d4b2c0a98"
            "76543210fedcba9876543210fedcba9876543210fedcba9876543210fedcba98"
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
            "13579bdf2468ace013579bdf2468ace013579bdf2468ace013579bdf2468ace0";
        u8 mb[BN_BYTES];
        int mlen = str_len(modhex) / 2;
        for (int i = 0; i < mlen; i++) {
            int hi = modhex[i * 2], lo = modhex[i * 2 + 1];
            int hv = (hi >= '0' && hi <= '9') ? hi - '0' : (hi | 32) - 'a' + 10;
            int lv = (lo >= '0' && lo <= '9') ? lo - '0' : (lo | 32) - 'a' + 10;
            mb[i] = (u8)((hv << 4) | lv);
        }
        bn n, base, exp, r;
        u8 rb[BN_BYTES];
        bn_from_bytes(&n, mb, mlen);
        bn_zero(&base); base.v[0] = 4;
        bn_zero(&exp);  exp.v[0] = 65537;
        bn_modexp(&r, &base, &exp, &n);
        bn_to_bytes(&r, rb, mlen);
        char line[72];
        int k = 0;
        const char *hx = "0123456789abcdef";
        for (int i = 0; i < mlen; i++) {
            line[k++] = hx[(rb[i] >> 4) & 0xF];
            line[k++] = hx[rb[i] & 0xF];
            if (k >= 64) { line[k] = 0; ui_add(line); k = 0; }
        }
        if (k) { line[k] = 0; ui_add(line); }
        ui_draw();
        return;
    }

    if (str_pref(cmd, "modexp", 6)) {
        /* modexp <base hex> <exp hex> <mod hex>  (all big-endian, <= 512 hex chars) */
        ui_add("modexp: use 'modexp_test' for the built-in vector");
        ui_draw();
        return;
    }

    if (str_pref(cmd, "sha ", 4)) {
        u8 d[32];
        sha256((const u8 *)cmd + 4, (u32)str_len(cmd + 4), d);
        char line[72];
        int k = 0;
        const char *hx = "0123456789abcdef";
        for (int i = 0; i < 32; i++) {
            line[k++] = hx[(d[i] >> 4) & 0xF];
            line[k++] = hx[d[i] & 0xF];
            if (i == 15) { line[k] = 0; ui_add(line); k = 0; }
        }
        line[k] = 0;
        ui_add(line);
        ui_draw();
        return;
    }

    if (str_pref(cmd, "id", 2)) {
        if (cur_uid == 0) ui_add("uid=0 gid=0 (root)");
        else ui_add("uid=1000 gid=100 (user)");
        ui_draw();
        return;
    }

    if (str_pref(cmd, "whoami", 6)) {
        ui_add(cur_uid == 0 ? "root" : "user");
        ui_draw();
        return;
    }

    if (str_pref(cmd, "ip", 2)) {
        char line[64];
        int k = 0;
        const char *a = "mac ";
        while (*a) line[k++] = *a++;
        for (int i = 0; i < 6; i++) {
            const char *hx = "0123456789abcdef";
            line[k++] = hx[(net_mac[i] >> 4) & 0xF];
            line[k++] = hx[net_mac[i] & 0xF];
            if (i < 5) line[k++] = ':';
        }
        line[k] = 0;
        ui_add(line);
        ui_add("ip 10.0.2.15   gw 10.0.2.2   dns 10.0.2.3");
        ui_draw();
        return;
    }

    if (str_pref(cmd, "ping ", 5)) {
        const char *q = cmd + 5;
        int ok = 0;
        u32 ip = parse_ip(&q, &ok);
        if (!ok) { ui_add("ping: bad address"); ui_draw(); return; }
        ui_add("PING ...");
        ui_draw();
        if (icmp_ping(ip)) ui_add("reply received"); else ui_add("timeout");
        ui_draw();
        return;
    }

    if (str_pref(cmd, "dns ", 4)) {
        const char *name = cmd + 4;
        u32 ip = 0;
        ui_add("resolving ...");
        ui_draw();
        if (dns_resolve(name, &ip) == 0) {
            char msg[40];
            int k = 0;
            for (int sh = 24; sh >= 0; sh -= 8) {
                u32 oct = (ip >> sh) & 0xFF;
                if (oct >= 100) msg[k++] = (char)('0' + oct / 100);
                if (oct >= 10) msg[k++] = (char)('0' + (oct / 10) % 10);
                msg[k++] = (char)('0' + oct % 10);
                if (sh) msg[k++] = '.';
            }
            msg[k] = 0;
            ui_add(msg);
        } else {
            ui_add("dns: lookup failed");
        }
        ui_draw();
        return;
    }

    if (str_pref(cmd, "status", 6)) {
        char line[64];
        int k = 0;
        const char *a = "video ";
        while (*a) line[k++] = *a++;
        u32 w = fb_w, h = fb_h;
        line[k++] = (char)('0' + (w / 1000) % 10);
        line[k++] = (char)('0' + (w / 100) % 10);
        line[k++] = (char)('0' + (w / 10) % 10);
        line[k++] = (char)('0' + w % 10);
        line[k++] = 'x';
        line[k++] = (char)('0' + (h / 1000) % 10);
        line[k++] = (char)('0' + (h / 100) % 10);
        line[k++] = (char)('0' + (h / 10) % 10);
        line[k++] = (char)('0' + h % 10);
        line[k] = 0;
        ui_add(line);
        ui_add("task: ring-3 ELF loaded");
        ui_add("net: RTL8139 + ARP + ICMP + TCP + DNS");
        ui_add("apps: console, web  (Tab to switch)");
        ui_draw();
        return;
    }

    if (str_pref(cmd, "web", 3)) {
        app_focus = 1;
        ui_draw();
        return;
    }

    if (str_pref(cmd, "reboot", 6)) {
        ui_add("rebooting ...");
        ui_draw();
        for (int i = 0; i < 50; i++) { outb(0x80, 0); }
        outb(0x64, 0xFE);
        for (;;) __asm__ volatile("cli; hlt");
    }

    int digits = 0, dots = 0, colon = 0, spaces = 0;
    for (int i = 0; cmd[i]; i++) {
        if (cmd[i] >= '0' && cmd[i] <= '9') digits++;
        if (cmd[i] == '.') dots++;
        if (cmd[i] == ':') colon++;
        if (cmd[i] == ' ') spaces++;
    }
    /* a single token with a dot or a colon is an address; anything else is a query */
    if (spaces == 0 && (dots > 0 || colon > 0)) ui_fetch(cmd);
    else if (str_pref(cmd, "http://", 7) || str_pref(cmd, "https://", 8)) ui_fetch(cmd);
    else ui_search(cmd);
}

static void ui_run_elf(void);
static void menu_activate(int idx);

static void menu_activate(int idx)
{
    start_open = 0;
    switch (idx) {
    case 0: app_focus = APP_CONSOLE; ui_draw(); break;
    case 1: app_focus = APP_BROWSER; ui_draw(); break;
    case 2: app_focus = APP_NOTES; notes_init(); ui_draw(); break;
    case 3: ms_reset(); app_focus = APP_MINES; ui_draw(); break;
    case 4:
        app_focus = APP_CONSOLE;
        ui_add("type words to search the ramdisk documents");
        ui_draw();
        break;
    case 5:
        ui_add("launching ring-3 ELF ...");
        ui_draw();
        ui_run_elf();
        break;
    case 6:
        app_focus = 0;
        ui_add("Newlyago OS 4.5.5 (x86-64, long mode)");
        ui_add("kernel: paging, ring3, 100 Hz preemptive scheduling");
        ui_add("apps: console, browser, notes, minesweeper");
        ui_add("net: RTL8139, ARP, ICMP, TCP, HTTP, DNS");
        ui_draw();
        break;
    case 7:
        for (int i = 0; i < 50; i++) { outb(0x80, 0); }
        outb(0x64, 0xFE);               /* 8042 reset */
        for (;;) __asm__ volatile("cli; hlt");
    }
}

static void ui_shell(void)
{
    ui_reset();
    ui_add("Newlyago 4.5.5 - desktop");
    ui_add("bottom bar: Start | Console Browser Notes Mines Player");
    ui_add("desktop icons: Notes, Shell, Mines, Player  (click to open)");
    ui_add("console: manual | clear | run | <address> | <words>");
    browser_len = 0;
    browser_url[0] = 0;
    app_focus = 0;
    ui_draw();

    int last_btn = 0;
    for (;;) {
        /* advance the player when it is running */
        if (app_focus == APP_PLAYER && player_playing) {
            u32 span = (u32)(100 / (player_fps > 0 ? player_fps : 1));
            if ((u32)(total_ticks - player_last_tick) >= span) {
                player_last_tick = total_ticks;
                int nxt = player_frame + 1;
                if (nxt >= 8) nxt = 0;
                player_load(nxt);
                ui_draw();
            }
        }
        mouse_poll();
        int btn = mouse_btn;
        int press = btn & ~last_btn;
        if (press) {
            if (start_button_at(mouse_x, mouse_y)) {
                start_open = !start_open;
                menu_sel = 0;
                ui_draw();
            } else {
                int mi = menu_item_at(mouse_x, mouse_y);
                if (mi >= 0) {
                    menu_activate(mi);
                } else {
                    if (start_open) { start_open = 0; ui_draw(); }
                    int hit = taskbar_button_at(mouse_x, mouse_y);
                    if (hit >= 0) {
                        app_focus = hit;
                        ui_line[0] = 0;
                        ui_len = 0;
                        if (hit == APP_MINES && !ms_started) ms_reset();
                        ui_draw();
                    } else {
                        int ic = icon_at(mouse_x, mouse_y);
                        if (ic >= 0) {
                            app_focus = ic;
                            if (ic == APP_NOTES) notes_init();
                            if (ic == APP_MINES) ms_reset();
                            ui_draw();
                        } else if (app_focus == APP_MINES) {
                            int mr, mc;
                            if (ms_hit(mouse_x, mouse_y, &mr, &mc) && !ms_dead && !ms_win) {
                                if (!ms_started) ms_mines();
                                if (press & 2) ms_cell[mr][mc] ^= 4;   /* right: flag */
                                else {
                                    ms_reveal(mr, mc);
                                    ms_check_win();
                                }
                                ui_draw();
                            }
                        }
                    }
                }
            }
        }
        last_btn = btn;

        int c = kb_read();
        if (c < 0) {
            __asm__ volatile("sti; hlt");
            continue;
        }

        if (start_open) {
            if (c == 27) { start_open = 0; ui_draw(); continue; }
            if (c == '\n' || c == '\r') { menu_activate(menu_sel); continue; }
            if (c == '\t') { menu_sel = (menu_sel + 1) % MENU_N; ui_draw(); continue; }
            continue;
        }

        if (c == 27) {
            start_open = 1;
            menu_sel = 0;
            ui_draw();
            continue;
        }

        if (c == '\t') {
            app_focus = (app_focus + 1) % APP_COUNT;
            ui_line[0] = 0;
            ui_len = 0;
            browser_url[0] = 0;
            browser_len = 0;
            if (app_focus == APP_MINES && !ms_started) ms_reset();
            ui_draw();
            continue;
        }

        if (app_focus == 0) {
            if (c == '\n' || c == '\r') { ui_exec(); ui_draw(); }
            else if (c == 8) { if (ui_len > 0) { ui_len--; ui_line[ui_len] = 0; ui_draw_prompt(); } }
            else if (c >= 32 && c <= 126 && ui_len < 70) {
                ui_line[ui_len++] = (char)c;
                ui_line[ui_len] = 0;
                ui_draw_prompt();
            }
        } else if (app_focus == APP_NOTES) {
            notes_key(c);
            ui_draw();
        } else if (app_focus == APP_MINES) {
            if (c == 'r' || c == 'R' || c == 'n') { ms_reset(); ui_draw(); }
        } else if (app_focus == APP_PLAYER) {
            if (c == ' ') { player_playing = !player_playing; ui_draw(); }
            else if (c == 'n') { player_load(player_frame + 1); ui_draw(); }
            else if (c == 'p') { if (player_frame > 0) player_load(player_frame - 1); ui_draw(); }
            else if (c == '+' || c == '=') { if (player_fps < 30) player_fps++; ui_draw(); }
            else if (c == '-') { if (player_fps > 1) player_fps--; ui_draw(); }
            else if (c == '\n' || c == '\r') {
                player_len = 0;
                for (int i = 0; i < player_input_len && i < 71; i++)
                    player_url[i] = player_input[i];
                player_url[player_len = player_input_len] = 0;
                if (player_len > 0) player_open(player_url);
                player_input_len = 0;
                ui_draw();
            } else if (c == 8) {
                if (player_input_len > 0) player_input[--player_input_len] = 0;
                ui_draw();
            } else if (c >= 32 && c <= 126 && player_input_len < 68) {
                player_input[player_input_len++] = (char)c;
                player_input[player_input_len] = 0;
                ui_draw();
            }
        } else {
            if (c == '\n' || c == '\r') {
                browser_url[browser_len] = 0;
                if (browser_len > 0) {
                    ui_addf("fetch ", browser_url, "");
                    ui_fetch(browser_url);
                }
                ui_draw();
            } else if (c == 8) {
                if (browser_len > 0) { browser_len--; browser_url[browser_len] = 0; ui_draw(); }
            } else if (c >= 32 && c <= 126 && browser_len < 68) {
                browser_url[browser_len++] = (char)c;
                browser_url[browser_len] = 0;
                ui_draw();
            }
        }
    }
}

/* --------------------------------------------------------------------- GDT */
struct gdt_entry { u16 limit_lo; u16 base_lo; u8 base_mid; u8 access; u8 gran; u8 base_hi; } __attribute__((packed));
struct tss_entry { u32 rsv0; u64 rsp0, rsp1, rsp2; u64 rsv1; u64 ist[7]; u64 rsv2; u16 rsv3; u16 iomap; } __attribute__((packed));
struct desc_ptr { u16 limit; u64 base; } __attribute__((packed));

static u64 gdt[8];
static struct tss_entry tss;
static struct desc_ptr gdtr;

static void set_desc(int i, u64 base, u32 limit, u8 access, u8 gran)
{
    u64 d = 0;
    d |= (u64)(limit & 0xFFFF);
    d |= (u64)(base & 0xFFFF) << 16;
    d |= (u64)((base >> 16) & 0xFF) << 32;
    d |= (u64)access << 40;
    d |= (u64)((limit >> 16) & 0x0F) << 48;
    d |= (u64)(gran & 0xF0) << 48;
    d |= (u64)((base >> 24) & 0xFF) << 56;
    gdt[i] = d;
}

static void gdt_init(void)
{
    for (int i = 0; i < 8; i++) gdt[i] = 0;
    set_desc(1, 0, 0xFFFFF, 0x9A, 0xAF);       /* 0x08 kernel code */
    set_desc(2, 0, 0xFFFFF, 0x92, 0xCF);       /* 0x10 kernel data */
    set_desc(3, 0, 0xFFFFF, 0xFA, 0xAF);       /* 0x18 user code   */
    set_desc(4, 0, 0xFFFFF, 0xF2, 0xCF);       /* 0x20 user data   */

    for (u64 i = 0; i < sizeof(tss); i++) ((u8 *)&tss)[i] = 0;
    tss.iomap = sizeof(tss);

    u64 base = (u64)&tss;
    u32 limit = sizeof(tss) - 1;
    /* 64-bit TSS descriptor: two entries */
    gdt[5] = (u64)(limit & 0xFFFF) | ((base & 0xFFFF) << 16) |
             ((u64)((base >> 16) & 0xFF) << 32) | ((u64)0x89 << 40) |
             ((u64)((limit >> 16) & 0x0F) << 48) | ((u64)((base >> 24) & 0xFF) << 56);
    gdt[6] = base >> 32;

    gdtr.limit = sizeof(gdt) - 1;
    gdtr.base = (u64)&gdt;
    __asm__ volatile("lgdt %0" ::"m"(gdtr) : "memory");

    /* reload segments with the new descriptors */
    __asm__ volatile(
        "push 0x08\n"
        "lea rax, [rip + 1f]\n"
        "push rax\n"
        "retfq\n"
        "1:\n"
        "mov ax, 0x10\n"
        "mov ds, ax\n"
        "mov es, ax\n"
        "mov fs, ax\n"
        "mov gs, ax\n"
        "mov ss, ax\n" ::: "rax", "memory");

    __asm__ volatile("ltr %0" ::"r"((u16)0x28));
}

/* --------------------------------------------------------------------- IDT */
struct idt_entry { u16 off_lo; u16 sel; u8 ist; u8 type; u16 off_mid; u32 off_hi; u32 zero; } __attribute__((packed));

static struct idt_entry idt[256];
static struct desc_ptr idtr;

static void idt_set(int v, u64 handler)
{
    idt[v].off_lo = (u16)(handler & 0xFFFF);
    idt[v].sel = 0x08;
    idt[v].ist = 0;
    idt[v].type = 0x8E;                 /* present, DPL0, interrupt gate */
    idt[v].off_mid = (u16)((handler >> 16) & 0xFFFF);
    idt[v].off_hi = (u32)(handler >> 32);
    idt[v].zero = 0;
}

void exc_handler(u64 vec);
void timer_irq_entry(void);
void syscall_entry(void);
void irq1_entry(void);
void irq12_entry(void);

static void idt_init(void)
{
    for (int i = 0; i < 256; i++) idt_set(i, (u64)exc_handler);
    idt_set(0x20, (u64)timer_irq_entry);
    idt_set(0x21, (u64)irq1_entry);
    idt_set(0x2C, (u64)irq12_entry);
    idt_set(0x80, (u64)syscall_entry);
    idt[0x80].type = 0xEE;              /* DPL3 so ring3 can call int 0x80 */

    idtr.limit = sizeof(idt) - 1;
    idtr.base = (u64)&idt;
    __asm__ volatile("lidt %0" ::"m"(idtr) : "memory");
}

/* --------------------------------------------------------------------- PIC */
static void pic_init(void)
{
    outb(0x20, 0x11); io_wait();
    outb(0xA0, 0x11); io_wait();
    outb(0x21, 0x20); io_wait();
    outb(0xA1, 0x28); io_wait();
    outb(0x21, 0x04); io_wait();
    outb(0xA1, 0x02); io_wait();
    outb(0x21, 0x01); io_wait();
    outb(0xA1, 0x01); io_wait();
    outb(0x21, 0xFC);                   /* IRQ0 timer + IRQ1 keyboard */
    outb(0xA1, 0xEF);                   /* IRQ12 mouse */
}

static void pit_init(void)
{
    u32 div = 1193182 / 100;            /* 100 Hz */
    outb(0x43, 0x36);
    outb(0x40, (u8)(div & 0xFF));
    outb(0x40, (u8)((div >> 8) & 0xFF));
}

/* ------------------------------------------------------------------- tasks */
struct task {
    u64 rsp;
    u64 kstack_top;
    u64 ustack_top;
    u64 ticks;
    int id;
    u32 uid;
    u32 gid;
};

static struct task tasks[2];
static u64 g_user_entry;
static int cur_task;
static int n_tasks = 1;
static volatile u64 total_ticks;

static u64 *build_frame(u64 stack_top, u64 entry, u64 ustack)
{
    u64 *sp = (u64 *)stack_top;
    *--sp = 0x23;                       /* ss  (user data, GDT index 4) */
    *--sp = ustack;                     /* rsp */
    *--sp = 0x202;                      /* rflags (IF) */
    *--sp = 0x1B;                       /* cs  (user code, GDT index 3) */
    *--sp = entry;                      /* rip */
    /* registers, in the order the stub pushes them */
    *--sp = 0;                          /* rax */
    *--sp = 0;                          /* rcx */
    *--sp = 0;                          /* rdx */
    *--sp = 0;                          /* rbx */
    *--sp = 0;                          /* rbp */
    *--sp = 0;                          /* rsi */
    *--sp = 0;                          /* rdi */
    *--sp = 0;                          /* r8  */
    *--sp = 0;                          /* r9  */
    *--sp = 0;                          /* r10 */
    *--sp = 0;                          /* r11 */
    *--sp = 0;                          /* r12 */
    *--sp = 0;                          /* r13 */
    *--sp = 0;                          /* r14 */
    *--sp = 0;                          /* r15 */
    return sp;
}

u64 timer_irq(u64 rsp)
{
    mouse_poll();
    tasks[cur_task].rsp = rsp;
    tasks[cur_task].ticks++;
    total_ticks++;

    int next = (cur_task + 1) % n_tasks;
    cur_task = next;
    tss.rsp0 = tasks[next].kstack_top;

    outb(0x20, 0x20);                   /* EOI */
    return tasks[next].rsp;
}

/* real syscall dispatch: rdi/rsi/rdx come from the frame */
#define USER_LO_PTR 0x400000ull
#define USER_HI_PTR 0x800000ull

static int user_ptr_ok(u64 p, u64 len)
{
    if (p < USER_LO_PTR) return 0;
    if (p + len > USER_HI_PTR) return 0;
    return 1;
}

u64 sys_call(u64 nr, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5)
{
    switch (nr) {
    case 1: {                           /* write(fd, buf, len) */
        if (!user_ptr_ok(a2, a3)) return (u64)-1;
        const char *p = (const char *)a2;
        for (u64 i = 0; i < a3; i++) kputc(p[i]);
        return a3;
    }
    case 2:                             /* exit */
        kputs("\n[user] task exited, system halted\n");
        for (;;) __asm__ volatile("cli; hlt");
    case 3:                             /* yield */
        return 0;
    case 4:                             /* open(path, flags) */
        return (u64)(long)vfs_open((const char *)a1);
    case 5:                             /* read(fd, buf, len) */
        if (!user_ptr_ok(a2, a3)) return (u64)-1;
        return (u64)vfs_read((int)a1, (u8 *)a2, a3);
    case 6:                             /* close(fd) */
        return (u64)(long)vfs_close((int)a1);
    case 7:                             /* clear(color) */
        if (fb_ok) fb_fill(0, 0, fb_w, fb_h, (u16)a1);
        return 0;
    case 8:                             /* rect(x, y, w, h, color) */
        if (fb_ok) {
            u16 bg = RGB565(16, 20, 32);
            fb_fill((u32)a1, (u32)a2, (u32)a3, (u32)a4, (u16)a5);
            (void)bg;
        }
        return 0;
    case 10: {                          /* mouse(state *out) */
        mouse_poll();
        u64 *out = (u64 *)a1;
        if (out) {
            out[0] = (u64)mouse_x;
            out[1] = (u64)mouse_y;
            out[2] = (u64)mouse_btn;
            out[3] = mouse_packets;
            out[4] = mouse_irqs;
            out[5] = mouse_polls;
        }
        return 0;
    }
    case 11:                            /* read_key() */
        return (u64)(long)kb_read();
    case 9: {                           /* text(x, y, str, color) */
        if (!user_ptr_ok(a3, 1)) return (u64)-1;
        if (fb_ok) {
            u32 x = (u32)a1, y = (u32)a2;
            const char *p = (const char *)a3;
            u16 fg = (u16)a4, bg = RGB565(16, 20, 32);
            while (*p) { fb_char(x, y, *p++, fg, bg); x += CHAR_W; }
        }
        return 0;
    }
    default:
        return (u64)-1;
    }
}

/* ------------------------------------------------------------------ userland */
static u8 *const UCODE0 = (u8 *)0x400000;
static u8 *const UCODE1 = (u8 *)0x401000;

static void emit(u8 **p, const u8 *bytes, int n)
{
    for (int i = 0; i < n; i++) *(*p)++ = bytes[i];
}

static void build_user(u8 *base, const char *msg, int len, u64 *entry_out)
{
    u8 *p = base;
    u64 start = (u64)base;
    static const u8 m_rax[] = { 0x48, 0xC7, 0xC0 };
    static const u8 m_rdi[] = { 0x48, 0xC7, 0xC7 };
    static const u8 m_rdx[] = { 0x48, 0xBA };
    static const u8 m_rsi[] = { 0x48, 0xBE };
    static const u8 m_int[] = { 0xCD, 0x80 };
    u32 one = 1, three = 3;
    u64 maddr, llen = (u64)len;

    emit(&p, m_rax, 3); *(u32 *)p = one; p += 4;         /* mov rax, 1 */
    emit(&p, m_rdi, 3); *(u32 *)p = one; p += 4;         /* mov rdi, 1 */
    maddr = (u64)(base + 64);                            /* message address */
    emit(&p, m_rsi, 2); *(u64 *)p = maddr; p += 8;       /* mov rsi, msg */
    emit(&p, m_rdx, 2); *(u64 *)p = llen; p += 8;        /* mov rdx, len */
    emit(&p, m_int, 2);                                  /* int 0x80       */
    emit(&p, m_rax, 3); *(u32 *)p = three; p += 4;       /* mov rax, 3     */
    emit(&p, m_int, 2);                                  /* int 0x80       */
    p[0] = 0xEB;                                         /* jmp start      */
    p[1] = (u8)(start - ((u64)p + 2));
    p += 2;
    while ((u64)p < (u64)base + 64) *p++ = 0x90;
    for (int i = 0; i < len; i++) base[64 + i] = (u8)msg[i];
    *entry_out = start;
}

/* --------------------------------------------------------------- entry point */
extern void enter_task(u64 rsp);

__asm__(
    ".intel_syntax noprefix\n"
    ".global enter_task\n"
    "enter_task:\n"
    "  mov rsp, rdi\n"
    "  pop r15\n  pop r14\n  pop r13\n  pop r12\n  pop r11\n  pop r10\n  pop r9\n  pop r8\n"
    "  pop rdi\n  pop rsi\n  pop rbp\n  pop rbx\n  pop rdx\n  pop rcx\n  pop rax\n"
    "  iretq\n"
);

__asm__(
    ".intel_syntax noprefix\n"
    ".global exc_handler\n"
    "exc_handler:\n"
    "  mov rdi, rsp\n"
    "  call exc_report\n"
    ".Lhalt: cli\n  hlt\n  jmp .Lhalt\n"
);

void exc_report(u64 *f)
{
    kputs("\n[FAULT] ");
    kputs("rip=");
    kputhex(f[0]);
    kputs(" cs=");
    kputhex(f[1]);
    kputs(" rflags=");
    kputhex(f[2]);
    kputs(" rsp=");
    kputhex(f[3]);
    kputs(" ss=");
    kputhex(f[4]);
    kputs("\n - halting\n");
    for (;;) __asm__ volatile("cli; hlt");
}

__asm__(
    ".intel_syntax noprefix\n"
    ".global timer_irq_entry\n"
    "timer_irq_entry:\n"
    "  push rax\n  push rcx\n  push rdx\n  push rbx\n  push rbp\n  push rsi\n  push rdi\n"
    "  push r8\n  push r9\n  push r10\n  push r11\n  push r12\n  push r13\n  push r14\n  push r15\n"
    "  mov rdi, rsp\n"
    "  call timer_irq\n"
    "  mov rsp, rax\n"
    "  pop r15\n  pop r14\n  pop r13\n  pop r12\n  pop r11\n  pop r10\n  pop r9\n  pop r8\n"
    "  pop rdi\n  pop rsi\n  pop rbp\n  pop rbx\n  pop rdx\n  pop rcx\n  pop rax\n"
    "  iretq\n"
);

/* int 0x80: rax=nr, rdi, rsi, rdx args; returns to ring3 afterwards */
__asm__(
    ".intel_syntax noprefix\n"
    ".global syscall_entry\n"
    "syscall_entry:\n"
    "  push rax\n  push rcx\n  push rdx\n  push rbx\n  push rbp\n  push rsi\n  push rdi\n"
    "  push r8\n  push r9\n  push r10\n  push r11\n  push r12\n  push r13\n  push r14\n  push r15\n"
    "  mov rdi, [rsp + 14*8]\n"      /* rax = syscall number */
    "  mov rsi, [rsp + 8*8]\n"       /* rdi = arg1 */
    "  mov rdx, [rsp + 9*8]\n"       /* rsi = arg2 */
    "  mov rcx, [rsp + 12*8]\n"      /* rdx = arg3 */
    "  mov r8, [rsp + 5*8]\n"       /* arg4 = user r10 */
    "  mov r9, [rsp + 7*8]\n"       /* arg5 = user r8  */
    "  call sys_call\n"
    "  mov [rsp + 14*8], rax\n"        /* syscall result -> ring3 rax */

    "  pop r15\n  pop r14\n  pop r13\n  pop r12\n  pop r11\n  pop r10\n  pop r9\n  pop r8\n"
    "  pop rdi\n  pop rsi\n  pop rbp\n  pop rbx\n  pop rdx\n  pop rcx\n  pop rax\n"
    "  iretq\n"
);


__asm__(
    ".intel_syntax noprefix\n"
    ".global irq1_entry\n"
    "irq1_entry:\n"
    "  push rax\n  push rcx\n  push rdx\n  push rbx\n  push rbp\n  push rsi\n  push rdi\n"
    "  push r8\n  push r9\n  push r10\n  push r11\n  push r12\n  push r13\n  push r14\n  push r15\n"
    "  call kb_irq\n"
    "  pop r15\n  pop r14\n  pop r13\n  pop r12\n  pop r11\n  pop r10\n  pop r9\n  pop r8\n"
    "  pop rdi\n  pop rsi\n  pop rbp\n  pop rbx\n  pop rdx\n  pop rcx\n  pop rax\n"
    "  iretq\n"
);

__asm__(
    ".intel_syntax noprefix\n"
    ".global irq12_entry\n"
    "irq12_entry:\n"
    "  push rax\n  push rcx\n  push rdx\n  push rbx\n  push rbp\n  push rsi\n  push rdi\n"
    "  push r8\n  push r9\n  push r10\n  push r11\n  push r12\n  push r13\n  push r14\n  push r15\n"
    "  call mouse_irq\n"
    "  pop r15\n  pop r14\n  pop r13\n  pop r12\n  pop r11\n  pop r10\n  pop r9\n  pop r8\n"
    "  pop rdi\n  pop rsi\n  pop rbp\n  pop rbx\n  pop rdx\n  pop rcx\n  pop rax\n"
    "  iretq\n"
);

static void ui_run_elf(void)
{
    if (!g_user_entry) return;
    cur_uid = tasks[0].uid;
    cur_gid = tasks[0].gid;
    /* give the ring-3 program a clean console area */
    if (fb_ok) {
        fb_fill(12, TB_H + 34, fb_w - 24, fb_h - TB_H - 80, RGB565(16, 20, 32));
        cur_x = 22;
        cur_y = TB_H + 40;
    }
    tasks[0].rsp = (u64)build_frame(tasks[0].kstack_top, g_user_entry, tasks[0].ustack_top);
    enter_task(tasks[0].rsp);
}

__attribute__((section(".text.kmain"))) void kmain(void)
{
    serial_init();
    vga_clear();
    gfx_init();
    gfx_desktop();

    kputs("\n");
    kputs("==============================================\n");
    kputs("  Newlyago OS 4.5.5 (x86-64, long mode)\n");
    kputs("  64-bit kernel rewrite - M6 mouse + keyboard + userland\n");
    kputs("==============================================\n");

    gdt_init();
    idt_init();
    pic_init();
    pit_init();
    mouse_init();
    cursor_update();
    kputs("mouse: aux=");
    kputdec((u64)(mouse_ready ? 1 : 0));
    {
        ps2_wait_write();
        outb(0x64, 0x20);
        ps2_wait_read();
        u8 cfg2 = inb(0x60);
        kputs("  i8042 cfg=");
        kputdec(cfg2);
        kputs("  pic1=");
        kputdec(inb(0x21));
        kputs("  pic2=");
        kputdec(inb(0xA1));
        kputs("\n");
    }

    /* user pages: the U/S bit must be set at EVERY level (PML4, PDPT, PD) */
    volatile u64 *pml4 = (u64 *)0x1000;
    volatile u64 *pdpt = (u64 *)0x2000;
    volatile u64 *pd = (u64 *)0x3000;
    pml4[0] |= 0x04;
    pdpt[0] |= 0x04;
    pd[2] |= 0x04;                      /* 0x400000-0x5FFFFF: user code  */
    pd[3] |= 0x04;                      /* 0x600000-0x7FFFFF: user stack */

    /* ---- M3: load the user program from the ramdisk and run it ---- */
    const struct rd_file *init = rd_find("init");
    if (!init) {
        kputs("ramdisk: 'init' not found\n");
        for (;;) __asm__ volatile("hlt");
    }
    u64 entry = 0;
    int rc = elf_load(init->data, init->size, &entry);
    if (rc != 0) {
        kputs("elf_load failed: ");
        kputdec((u64)(-rc));
        kputs("\n");
        for (;;) __asm__ volatile("hlt");
    }

    tasks[0].id = 0;
    tasks[0].uid = 1000;
    tasks[0].gid = 100;
    tasks[0].kstack_top = 0x320000;
    tasks[0].ustack_top = 0x700000;
    tasks[0].ticks = 0;
    g_user_entry = entry;
    tasks[0].rsp = (u64)build_frame(tasks[0].kstack_top, entry, tasks[0].ustack_top);
    cur_task = 0;
    tss.rsp0 = tasks[0].kstack_top;

    if (rtl_init()) {
        kputs("net: RTL8139 io=");
        kputdec(nic_io);
        kputs(" mac=");
        for (int i = 0; i < 6; i++) { kputhex2(net_mac[i]); if (i < 5) kputc(':'); }
        kputs("\n");
        if (arp_resolve(GW_IP)) {
            kputs("net: ARP reply for 10.0.2.2 ok\n");
            if (icmp_ping(GW_IP)) kputs("net: ping 10.0.2.2 -> reply received\n");
            else kputs("net: ping 10.0.2.2 -> timeout\n");
        } else {
            kputs("net: ARP timeout\n");
        }
    } else {
        kputs("net: no RTL8139 found\n");
    }

    kputs("paging: on   ring3: ready   syscall gate: 0x80\n");
    kputs("ramdisk: \"init\" is an ELF64 binary, entry=");
    kputhex(entry);
    kputs("\n");
    kputs("--- ring 3 output below ---\n\n");

    ui_shell();
    for (;;) __asm__ volatile("hlt");

    for (;;) __asm__ volatile("hlt");
}
