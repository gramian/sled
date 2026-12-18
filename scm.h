// Super Character Mode extension for SLED - Schemy LISP en DOS
//   80x48@16 via text mode 3 using "▀" as two pixels; plus text status row

// Configuration ###############################################################

#define SCM_W       80      // Screen width (one pixel per text column)
#define SCM_H       48      // Screen height (two pixels per text row; row 24 is the status row)
#define SCM_PIXEL   0xDF    // Pixel pair character (extended ASCII character 223 "upper half block")
#define SCM_TRANS   0x10    // Non-color is transparent
#define SCM_BLANK   0x0720  // Space, light gray on black
#define SCM_HDR     4       // Image header: name (Symtab offset), width, height
#define SCM_WID     2       // Header index of width
#define SCM_HGT     3       // Header index of height

// Constants ###################################################################

#define SCM_SIZE    (0x7000u - SCM_W * SCM_H)            // Pool size (EGA/VGA)
#define SCM_SCREEN  ((volatile byte _far*) 0xB8000000L)  // Screen buffer (page 0)
#define SCM_DOUBLE  ((byte _far*) 0xB8001000L)           // Double buffer (page 1)
#define SCM_POOL    ((byte _far*) 0xB8001F00L)           // Offscreen Image pool (SCM_DOUBLE + SCM_W * SCM_H)

#define SCM_MODE    (*(volatile byte _far*) 0x00400049L)  // BIOS video mode
#define SCM_ROWS    (*(volatile byte _far*) 0x00400084L)  // EGA/VGA rows - 1

// State #######################################################################

struct {
    uint top;         // image pool fill level
    sint l, t, r, b;  // edge stacking depth
} Scm;

// BIOS ########################################################################

// Scan code of the next key
sint _cdecl scm_poll(void) {
    uint k = 0xFFFF;  // no key (not a real value)
    _asm {
        kwait:
        mov ah, 1
        int 16h       // ZF set: no key waiting
        jnz kread
        sti
        hlt           // avoid busy-wait
        jmp kwait
        kread:
        xor ah, ah
        int 16h       // AH: scan code, AL: character
        mov k, ax
    }
    if (!k || ((k & 0xFF) == 0x03)) {  // Ctrl+Break (0000h) or Ctrl+C (2E03h)
        Interrupted = TRUE;
        return -1;
    }
    return (k >> 8);                   // scan code
}

// Move the cursor on page 0 to row 24
void _cdecl scm_cursor(void) {
    _asm {
        mov ah, 2
        xor bh, bh
        mov dx, 0x1800
        int 10h  // set cursor
    }
}

// Set page zero and attribute-bit 7 selects bright backgrounds instead of blinking (EGA/VGA)
void _cdecl scm_bright(void) {
    _asm {
        mov ax, 0x0500
        int 10h  // set active page
        mov ax, 0x1003
        xor bx, bx
        int 10h  // set bright instead of blinking
    }
}

// Keys ########################################################################

// Wait for special key
node scm_key(void) {
    const char* k = NONE;
    while (!k && !Interrupted) {
        switch (scm_poll()) {
            case 0x48: k = "up"; break;    // up arrow key
            case 0x50: k = "dn"; break;    // down arrow key
            case 0x4B: k = "lt"; break;    // left arrow key
            case 0x4D: k = "rt"; break;    // right arrow key
            case 0x01: k = "es"; break;    // escape key
            case 0x1C: k = "en"; break;    // enter key
            case 0x39: k = "b1"; break;    // space key
            case 0x2E: k = "b2"; break;    // c key
        }
    }
    return k ? add_sym(k, UNDEF) : ERR;
}

// Images ######################################################################

// Find image by name in pool
byte _far* scm_find(const char* s) {
    byte _far* p = SCM_POOL;
    byte _far* q = SCM_POOL + Scm.top;
    uint n;
    if (!*s) return NONE;
    n = s - Symtab;
    for (; p < q; p += SCM_HDR + (p[SCM_WID] * p[SCM_HGT]))
        if (*(uint _far*) p == n) return p;
    return NONE;
}

// Load hex file with name into pool
const char* scm_load(const char* s, const char* y, const char* d) {  // name, extension, directory prefix
    static const char Imagesize[] = "img size";
    char f[3 * SYMLEN + 3];             // file name: dir \ name . ext
    byte _far* p = SCM_POOL + Scm.top;  // header of the new image
    uint i = SCM_HDR;                   // start of pixels
    const char* e = NONE;
    sint c, k, w = 0, h = 0, x = 0;

    if (!*s) return "img name";
    if (!*y) return "img ext";
    if (scm_find(s)) return "name taken";
    strcp(strcp(strcp(*d ? strcp(strcp(f, d), "\\") : f, s), "."), y);

    if (!iopush(f)) return "";  // iopush reported the error
    do {
        c = read_char();
        if ((c == '\r') || (c == '\n') || (c == EOT)) {  // end of row (CRLF gives a blank row, skipped)
            if (x) {
                if (!w) w = x;
                h++;
                if ((x != w) || (h > SCM_H)) e = Imagesize;
                x = 0;
            }
        } else if ((x < 3) && ((c == ' ') || (c == '!'))) {  // drop XPM2 header lines
            i -= x;
            x = 0;
            while ((c != '\n') && (c != EOT)) c = read_char();
        } else {
            if ((c >= 'a') && (c <= 'f')) c -= 32;
            k = ((c >= '0') && (c <= '9')) ? c - '0' :
                ((c >= 'A') && (c <= 'F')) ? c - 'A' + 10 :
                 (c == '.') ? SCM_TRANS : -1;
            if (k < 0) e = "img char";
            else if (++x > SCM_W) e = Imagesize;
            else if (Scm.top + i >= SCM_SIZE) e = "vram full";
            else p[i++] = (byte) k;
        }
    } while ((c != EOT) && !e);
    iopop();
    if (Interrupted) return "";
    if (!e && !h) e = Imagesize;
    if (e) return e;

    *(uint _far*) p = s - Symtab;  // write header
    p[SCM_WID] = (byte) w;
    p[SCM_HGT] = (byte) h;
    Scm.top += i;
    return NONE;
}

// Screen ######################################################################

// Reset Edges
void scm_reset(void) {
    Scm.l = Scm.t = 0;
    Scm.r = SCM_W;
    Scm.b = SCM_H;
}

// Clear double buffer
void scm_clear(void) {
    uint _far* d = (uint _far*) SCM_DOUBLE;
    uint i;
    for (i = SCM_W * SCM_H / 2; i; i--) *d++ = 0;
    scm_reset();
}

// Stack image centered (on edge t, b, l, r, or centered c) in off-screen buffer
const char* scm_draw(const char* s, const char* e, const char* m) {
    byte _far* p = scm_find(s);
    byte _far* d = SCM_DOUBLE;
    sint w, h, x, y, c0, r0, n, r, c, k, pskip, iskip, dx = 1;

    if (!p) return "not loaded";
    w = p[SCM_WID];
    h = p[SCM_HGT];
    p += SCM_HDR;
    x = Scm.l + ((Scm.r - Scm.l - w) >> 1);
    y = Scm.t + ((Scm.b - Scm.t - h) >> 1);
    switch (*e) {                                 // first letter
        case 0:
        case 'c': x = (SCM_W - w) >> 1; y = (SCM_H - h) >> 1; break;  // draw centered
        case 't': y = Scm.t; Scm.t = (y + h < Scm.b) ? y + h : Scm.b; break;
        case 'b': y = Scm.b - h; Scm.b = (y > Scm.t) ? y : Scm.t; break;
        case 'l': x = Scm.l; Scm.l = (x + w < Scm.r) ? x + w : Scm.r; break;
        case 'r': x = Scm.r - w; Scm.r = (x > Scm.l) ? x : Scm.l; break;
        default:  return "bad edge";
    }
    if (*m == 's') return NONE;
    c0 = (x < 0) ? -x : 0;                        // horizontal clipping
    n  = ((x + w > SCM_W) ? SCM_W - x : w) - c0;  // visible pixels per row
    r0 = (y < 0) ? -y : 0;                        // vertical clipping
    r  = ((y + h > SCM_H) ? SCM_H - y : h) - r0;  // visible rows
    if ((n > 0) && (r > 0)) {
        p += r0 * w + c0;                         // first visible source pixel
        pskip = w - n;                            // next row offset
        if (*m == 'f') {                          // flipped?: read backwards
            p += (w - 1) - (2 * c0);
            pskip = w + n;
            dx = -1;
        }
        d += (y + r0) * SCM_W + x + c0;
        iskip = SCM_W - n;
        for (; r; r--, p += pskip, d += iskip)
            for (c = n; c; c--, p += dx, d++)
                if ((k = *p) != SCM_TRANS) *d = (byte) k;
    }
    return NONE;
}

// Flush off-screen buffer to screen: two pixel rows per text row
void scm_show(void) {
    volatile uint _far* v = (volatile uint _far*) SCM_SCREEN;
    byte _far* p = SCM_DOUBLE;                 // top pixel of the current cell
    uint r, c;
    for (r = SCM_H / 2; r; r--, p += SCM_W)    // skip the bottom pixel row
        for (c = SCM_W; c; c--, p++)           // foreground: top, background: bottom
            *v++ = ((uint) p[SCM_W] << 12) | ((uint) *p << 8) | SCM_PIXEL;
    for (c = SCM_W; c; c--) *v++ = SCM_BLANK;  // status row
    scm_cursor();
    Fresh = TRUE;
    scm_clear();
}

// Dispatch ####################################################################

// (scm sym [sym [sym [sym]]]): symbol, nil or ERR
node scm(node x) {
    const char* a[4];
    const char* e = NONE;
    node p, s;
    sint i = 0;
    SYNTAX_IF(x, 1, 4);
    a[1] = a[2] = a[3] = "";
    for (p = cdr(x); p != NIL; p = cdr(p)) {
        s = car(p);
        ERROR_IF((s != NIL) && !isSymbol(s), Type, x);
        a[i++] = (s == NIL) ? "" : symstr(s);
    }
    if (streq(a[0], "key"))   return scm_key();
    if (streq(a[0], "reset")) { scm_reset(); return NIL; }
    if (Restarted) {
        if ((SCM_MODE != 3) || (SCM_ROWS != 24))  // mode 3 has 80 columns
            e = "need mode 3";
        else {
            scm_bright();
            Restarted = FALSE;
            Scm.top = 0;
            scm_clear();
        }
    }
    if (!e) {
        if      (streq(a[0], "set?")) return K_TRUE;
        else if (streq(a[0], "load")) e = scm_load(a[1], a[2], a[3]);
        else if (streq(a[0], "draw")) e = scm_draw(a[1], a[2], a[3]);
        else if (streq(a[0], "show")) scm_show();
        else                          e = "unknown";
    }
    return e ? (*e ? error(e, x) : ERR) : NIL;
}
