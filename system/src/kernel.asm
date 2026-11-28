; ============================================================================
; Newlyago OS v1.1.0 - Kernel (32-bit protected mode)
; ----------------------------------------------------------------------------
; * Runs on any x86 / x86-64 CPU (i386+ instruction set)
; * Drivers: VGA text mode (with dual font blocks for CJK), PS/2 keyboard,
;   PIT timer, CMOS RTC, CPU (CPUID), A20
; * Shell with localized help (en / fr / de / zh) and a simple browser
; * Loaded at physical 0x10000 by the boot loader; ORG 0, segment bases
;   are 0x10000 so every label offset is already correct in PM.
; ============================================================================
[ORG 0]
%define KBASE   0x10000
%define VIDOFF  (0xB8000 - KBASE)
%define HTTP_BUF 0x28000

; ============================================================================
; 16-bit entry stub (executed in real mode right after the boot loader)
; ============================================================================
[BITS 16]
start16:
    push ax                         ; keep the mode byte handed over by the loader
    mov ax, cs
    mov ds, ax
    mov es, ax
    pop ax
    sub al, '0'                     ; menu char -> small integer
    mov [boot_mode], al             ; 1 = FlashShell, 2 = Desktop

    ; --- enable A20 (fast port method) ---
    in al, 0x92
    or al, 2
    out 0x92, al

    ; --- detect memory (INT 15h AX=E801) ---
    xor cx, cx
    xor dx, dx
    mov ax, 0xE801
    int 0x15
    mov [mem_lo_kb], cx             ; KiB between 1 MiB and 16 MiB
    mov [mem_hi_64], dx             ; 64 KiB blocks above 16 MiB

    ; --- graphics (VBE) when the desktop was chosen ---
    cmp byte [boot_mode], 2
    jne .no_vbe
    call vbe_init
.no_vbe:

    ; --- save the BIOS 8x16 font so Latin glyphs can be restored later ---
    mov ax, 0x1130
    mov bh, 6
    int 0x10                        ; ES:BP -> font table, CX = bytes/char
    mov dx, es
    mov ax, ds
    mov es, ax
    mov si, bp
    mov di, font_rom
    mov ax, dx
    mov ds, ax                      ; DS = BIOS font segment
    mov cx, 4096
    cld
    rep movsb
    mov ax, 0x1000
    mov ds, ax

    ; --- load CJK bitmap fonts into VGA font blocks 0 and 1 ---
    ; block 0, chars 1..31
    mov cx, ZH_FONT_B0A_COUNT
    cmp cx, 0
    je .nb0a
    mov ax, 0x1100
    mov bh, 16
    mov bl, 0
    mov dx, 1
    mov bp, zh_font_b0a
    int 0x10
.nb0a:
    ; block 0, chars 128..255 (ASCII 32..126 and Latin accents 128..175 are
    ; restored from the ROM font whenever a Latin language is selected)
    mov cx, ZH_FONT_B0B_COUNT
    cmp cx, 0
    je .nb0b
    mov ax, 0x1100
    mov bh, 16
    mov bl, 0
    mov dx, 128
    mov bp, zh_font_b0b
    int 0x10
.nb0b:
    ; block 1, chars 1..255
    mov cx, ZH_FONT_B1_COUNT
    cmp cx, 0
    je .nb1
    mov ax, 0x1100
    mov bh, 16
    mov bl, 1
    mov dx, 1
    mov bp, zh_font_b1
    int 0x10
.nb1:

    cli
    lgdt [gdt_ptr]
    mov eax, cr0
    or al, 1
    mov cr0, eax
    ; far jump to 32-bit code (ptr16:32)
    db 0x66, 0xEA
    dd start32
    dw 0x08

; ----------------------------------------------------------------------------
; vbe_init: set 640x480x16 VBE mode with linear framebuffer
; ----------------------------------------------------------------------------
vbe_init:
    pusha
    mov ax, 0x4F01
    mov cx, 0x0111                  ; 640x480, 16 bpp
    mov di, vbe_mi
    int 0x10
    mov [vbe_rc], ax
    cmp ax, 0x004F
    jne .fail
    test byte [vbe_mi], 1           ; mode supported?
    jz .fail
    movzx eax, word [vbe_mi + 0x10]
    mov [fb_pitch], eax
    movzx eax, word [vbe_mi + 0x12]
    mov [fb_w], eax
    movzx eax, word [vbe_mi + 0x14]
    mov [fb_h], eax
    mov al, [vbe_mi + 0x19]
    mov [fb_bpp], al
    mov eax, [vbe_mi + 0x28]
    mov [fb_addr], eax
    mov ax, 0x4F02
    mov bx, 0x4111                  ; mode | linear framebuffer
    int 0x10
    cmp ax, 0x004F
    jne .fail
    popa
    ret
.fail:
    mov byte [boot_mode], 1         ; fall back to the text shell
    popa
    ret

vbe_mi:     times 256 db 0
vbe_rc:     dw 0
boot_mode:  db 1


; ============================================================================
; GDT: flat 4 GiB code/data, both based at KBASE so ORG 0 offsets work
; ============================================================================
align 8
gdt:
    dq 0                            ; null descriptor
    dw 0xFFFF, 0x0000               ; code: limit, base[15:0]
    db 0x01, 0x9A, 0xCF, 0x00       ; base[23:16]=0x01 (=>0x10000), exec/read
    dw 0xFFFF, 0x0000               ; data
    db 0x01, 0x92, 0xCF, 0x00       ; read/write
gdt_end:
gdt_ptr:
    dw gdt_end - gdt - 1
    dd gdt + KBASE

; ============================================================================
; 32-bit protected mode kernel
; ============================================================================
[BITS 32]
start32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x7F000                ; stack at phys 0x8F000

    call serial_init
    call init_idt
    call init_pic
    sti
    call mouse_init

    cmp byte [boot_mode], 2
    jne .text_mode
    ; ---- graphical desktop ----
    mov eax, [fb_addr]
    sub eax, KBASE                  ; DS/ES are based at 0x10000
    mov [fb_base], eax
    call gui_main                   ; never returns

.text_mode:
    mov byte [cur_attr], 0x07
    mov dword [curpos], 0
    mov dword [scr_rows], 25
    mov dword [scr_cells], 2000
    call vga_clear

    mov eax, MSG_WELCOME1
    call print_msg
    call nl
    mov eax, MSG_WELCOME2
    call print_msg
    call nl

; ----------------------------------------------------------------------------
; main shell loop
; ----------------------------------------------------------------------------
shell:
    mov eax, MSG_PROMPT
    call print_msg
    mov esi, linebuf
    call readline
    call exec_line
    jmp shell

; ----------------------------------------------------------------------------
; parse linebuf and dispatch to a command handler
; ----------------------------------------------------------------------------
exec_line:
    mov esi, linebuf
    call skip_sp
    cmp byte [esi], 0
    je .ret
    ; copy command token (lowercased) into cmdbuf
    mov edi, cmdbuf
.cp:
    lodsb
    test al, al
    jz .end0
    cmp al, ' '
    je .done
    cmp al, 'A'
    jb .st
    cmp al, 'Z'
    ja .st
    add al, 32
.st:
    stosb
    jmp .cp
.end0:
    dec esi                         ; step back onto the terminator
.done:
    mov byte [edi], 0
    mov [argptr], esi               ; rest of the line = arguments
    ; look up command table
    mov ebx, cmd_table
.find:
    mov eax, [ebx]
    test eax, eax
    jz .nf
    mov esi, cmdbuf
    mov edi, eax
    call strcmp_ci
    je .match
    add ebx, 12
    jmp .find
.match:
    call dword [ebx+4]
    ret
.nf:
    mov eax, MSG_UNKNOWN
    call print_msg
    call nl
.ret:
    ret

; ============================================================================
; Commands
; ============================================================================

; ---- help [cmd] -----------------------------------------------------------
c_help:
    mov esi, [argptr]
    call skip_sp
    cmp byte [esi], 0
    jne .one
    mov eax, MSG_HELP_HDR
    call print_msg
    call nl
    mov ebx, cmd_table
.list:
    mov eax, [ebx]
    test eax, eax
    jz .done
    push ebx
    mov al, ' '
    call putc
    call putc
    mov esi, [ebx]
    call print_str                  ; command name
    ; pad to column 14
    mov edi, [ebx]
    call strlen
    mov ecx, 14
    sub ecx, eax
.pad:
    cmp ecx, 0
    jle .nopad
    mov al, ' '
    call putc
    dec ecx
    jmp .pad
.nopad:
    mov eax, [ebx+8]                ; help message id
    call print_msg
    call nl
    pop ebx
    add ebx, 12
    jmp .list
.one:
    ; explain a single command
    mov edi, cmdbuf2
.cp:
    lodsb
    test al, al
    jz .cpd
    cmp al, ' '
    je .cpd
    cmp al, 'A'
    jb .st
    cmp al, 'Z'
    ja .st
    add al, 32
.st:
    stosb
    jmp .cp
.cpd:
    mov byte [edi], 0
    mov ebx, cmd_table
.find:
    mov eax, [ebx]
    test eax, eax
    jz .nf
    mov esi, cmdbuf2
    mov edi, eax
    call strcmp_ci
    je .match
    add ebx, 12
    jmp .find
.match:
    mov eax, [ebx+8]
    call print_msg
    call nl
    ret
.nf:
    mov eax, MSG_UNKNOWN
    call print_msg
    call nl
.done:
    ret

; ---- lang [en|fr|de|zh] ---------------------------------------------------
c_lang:
    mov esi, [argptr]
    call skip_sp
    cmp byte [esi], 0
    jne .set
    mov eax, MSG_LANG_LIST
    call print_msg
    ; show current language code
    mov ebx, [lang]
    shl ebx, 2
    mov esi, [langtab + ebx]
    call print_str
    call nl
    ret
.set:
    xor ebx, ebx                    ; index
.try:
    cmp ebx, 4
    jae .bad
    mov edi, [langtab + ebx*4]
    mov esi, [argptr]
    call skip_sp
    call strcmp_ci
    je .ok
    inc ebx
    jmp .try
.ok:
    mov [lang], ebx
    cmp ebx, 3
    je .zh
    call zhfont_off
    jmp .msg
.zh:
    call zhfont_on
.msg:
    call vga_clear                  ; repaint: old-language glyphs would be stale
    mov eax, MSG_LANG_SET
    call print_msg
    call nl
    ret
.bad:
    mov eax, MSG_USAGE_LANG
    call print_msg
    call nl
    ret

; ---- ver / about ----------------------------------------------------------
c_ver:
    mov eax, MSG_VER_LINE
    call print_msg
    call nl
    ret

c_about:
    mov eax, MSG_ABOUT_L1
    call print_msg
    call nl
    mov eax, MSG_ABOUT_L2
    call print_msg
    call nl
    mov eax, MSG_ABOUT_L3
    call print_msg
    call nl
    ret

; ---- clear ----------------------------------------------------------------
c_clear:
    call vga_clear
    ret

; ---- echo <text> ----------------------------------------------------------
c_echo:
    mov esi, [argptr]
    call skip_sp
    call print_str
    call nl
    ret

; ---- mem ------------------------------------------------------------------
c_mem:
    movzx eax, word [mem_lo_kb]
    movzx ebx, word [mem_hi_64]
    shl ebx, 6                      ; 64 KiB blocks -> KiB
    add eax, ebx
    add eax, 1024                   ; first MiB
    mov [tmpa], eax
    mov eax, MSG_MEM_A
    call print_msg
    mov eax, [tmpa]
    call print_dec
    mov eax, MSG_MEM_KB
    call print_msg
    mov eax, [tmpa]
    shr eax, 10
    call print_dec
    mov eax, MSG_MEM_MB
    call print_msg
    call nl
    ret

; ---- cpuinfo (CPUID driver) ----------------------------------------------
c_cpuinfo:
    ; vendor
    mov eax, 0
    cpuid
    mov [cpu_vendor], ebx
    mov [cpu_vendor+4], edx
    mov [cpu_vendor+8], ecx
    mov byte [cpu_vendor+12], 0
    mov eax, MSG_CPU_VENDOR
    call print_msg
    mov esi, cpu_vendor
    call print_str
    call nl
    ; brand string
    mov eax, 0x80000000
    cpuid
    cmp eax, 0x80000004
    jb .nobrand
    mov eax, 0x80000002
    cpuid
    mov [cpu_brand], eax
    mov [cpu_brand+4], ebx
    mov [cpu_brand+8], ecx
    mov [cpu_brand+12], edx
    mov eax, 0x80000003
    cpuid
    mov [cpu_brand+16], eax
    mov [cpu_brand+20], ebx
    mov [cpu_brand+24], ecx
    mov [cpu_brand+28], edx
    mov eax, 0x80000004
    cpuid
    mov [cpu_brand+32], eax
    mov [cpu_brand+36], ebx
    mov [cpu_brand+40], ecx
    mov [cpu_brand+44], edx
    mov byte [cpu_brand+48], 0
    mov eax, MSG_CPU_BRAND
    call print_msg
    mov esi, cpu_brand
.skipsp:                            ; brand strings often start with spaces
    cmp byte [esi], ' '
    jne .pbrand
    inc esi
    jmp .skipsp
.pbrand:
    call print_str
    call nl
.nobrand:
    ; family / model / stepping
    mov eax, 1
    cpuid
    mov [cpuid1_eax], eax
    mov [cpuid1_ecx], ecx
    mov [cpuid1_edx], edx
    mov eax, MSG_CPU_FAMILY
    call print_msg
    mov eax, [cpuid1_eax]
    shr eax, 8
    and eax, 0x0F
    call print_dec
    mov al, '/'
    call putc
    mov eax, [cpuid1_eax]
    shr eax, 4
    and eax, 0x0F
    call print_dec
    mov al, '/'
    call putc
    mov eax, [cpuid1_eax]
    and eax, 0x0F
    call print_dec
    call nl
    ; feature flags
    mov eax, MSG_CPU_FEAT
    call print_msg
    mov ebx, feat_table
.fl:
    mov al, [ebx]
    cmp al, 0xFF
    je .lm
    mov cl, [ebx+1]
    mov edx, [cpuid1_edx]
    cmp al, 0
    je .edx
    mov edx, [cpuid1_ecx]
.edx:
    bt edx, ecx
    jnc .next
    push ebx
    mov esi, [ebx+4]
    call print_str
    mov al, ' '
    call putc
    pop ebx
.next:
    add ebx, 8
    jmp .fl
.lm:
    ; long mode check (x86-64)
    mov eax, 0x80000000
    cpuid
    cmp eax, 0x80000001
    jb .nolm
    mov eax, 0x80000001
    cpuid
    bt edx, 29
    jnc .nolm
    mov esi, feat_lm
    call print_str
.nolm:
    call nl
    ret

; ---- time (CMOS RTC driver) ----------------------------------------------
c_time:
    mov eax, MSG_TIME_LABEL
    call print_msg
    mov al, '2'
    call putc
    mov al, '0'
    call putc
    mov al, 0x09                    ; year
    call rtc_field
    mov al, '-'
    call putc
    mov al, 0x08                    ; month
    call rtc_field
    mov al, '-'
    call putc
    mov al, 0x07                    ; day
    call rtc_field
    mov al, ' '
    call putc
    mov al, 0x04                    ; hour
    call rtc_field
    mov al, ':'
    call putc
    mov al, 0x02                    ; minute
    call rtc_field
    mov al, ':'
    call putc
    mov al, 0x00                    ; second
    call rtc_field
    call nl
    ret

rtc_field:                          ; AL = CMOS register -> print 2 digits
    call cmos_read
    call bcd2
    call print_dec2
    ret

; ---- uptime ---------------------------------------------------------------
c_uptime:
    mov eax, MSG_UPTIME_A
    call print_msg
    mov eax, [ticks]
    xor edx, edx
    mov ecx, 18
    div ecx
    call print_dec
    mov eax, MSG_UPTIME_S
    call print_msg
    call nl
    ret

; ---- ls -------------------------------------------------------------------
c_ls:
    mov eax, MSG_FILES_HDR
    call print_msg
    call nl
    mov ebx, files
.l:
    mov eax, [ebx]
    test eax, eax
    jz .done
    push ebx
    mov al, ' '
    call putc
    call putc
    mov esi, [ebx]
    call print_str
    call nl
    pop ebx
    add ebx, 8
    jmp .l
.done:
    ret

; ---- type <file> ----------------------------------------------------------
c_type:
    mov esi, [argptr]
    call skip_sp
    cmp byte [esi], 0
    je .nf
    mov ebx, files
.find:
    mov eax, [ebx]
    test eax, eax
    jz .nf
    mov edi, eax
    mov esi, [argptr]
    call skip_sp
    call strcmp_ci
    je .match
    add ebx, 8
    jmp .find
.match:
    mov eax, [ebx+4]
    call print_msg
    call nl
    ret
.nf:
    mov eax, MSG_NOFILE
    call print_msg
    call nl
    ret

; ---- browse [page] --------------------------------------------------------
c_browse:
    mov esi, [argptr]
    call skip_sp
    cmp byte [esi], 0
    je .home
    ; match page id
    xor ebx, ebx
.try:
    cmp ebx, 4
    jae .bad
    mov eax, ebx
    shl eax, 4
    mov edi, [pages + eax]          ; page id string
    mov esi, [argptr]
    call skip_sp
    call strcmp_ci
    je .go
    inc ebx
    jmp .try
.home:
    xor ebx, ebx
.go:
    mov [br_cur], ebx
    mov dword [br_hc], 0
.open:
    call render_page
.input:
    mov esi, str_browse_prompt
    call print_str
    mov esi, linebuf
    call readline
    mov esi, linebuf
    call skip_sp
    cmp byte [esi], 0
    je .input
    cmp byte [esi], 'q'
    je .quit
    cmp byte [esi], 'b'
    je .back
    ; number?
    movzx eax, byte [esi]
    cmp al, '1'
    jb .tryid
    cmp al, '9'
    ja .tryid
    call atoi
    dec eax                         ; link index
    ; find link target
    mov ebx, [br_cur]
    shl ebx, 4
    mov edi, [pages + ebx + 12]     ; links array
    shl eax, 3                      ; 8 bytes per link entry
    add edi, eax
    mov eax, [edi]
    cmp eax, -1
    je .bad
    ; push history
    mov ebx, [br_hc]
    cmp ebx, 15
    jae .np
    mov edx, [br_cur]
    mov [br_hist + ebx*4], edx
    inc dword [br_hc]
    mov [br_cur], eax
    jmp .open
.back:
    mov ebx, [br_hc]
    test ebx, ebx
    jz .input
    dec ebx
    mov [br_hc], ebx
    mov eax, [br_hist + ebx*4]
    mov [br_cur], eax
    jmp .open
.tryid:
    xor ebx, ebx
.t2:
    cmp ebx, 4
    jae .bad
    mov eax, ebx
    shl eax, 4
    mov edi, [pages + eax]
    mov esi, linebuf
    call skip_sp
    push ebx
    call strcmp_ci
    pop ebx
    je .go2
    inc ebx
    jmp .t2
.go2:
    mov eax, [br_hc]
    cmp eax, 15
    jae .np2
    mov edx, [br_cur]
    mov [br_hist + eax*4], edx
    inc dword [br_hc]
.np2:
    mov [br_cur], ebx
    jmp .open
.bad:
    mov eax, MSG_NOPAGE
    call print_msg
    call nl
.np:
    jmp .input
.quit:
    ret

render_page:
    ; "== title =="
    mov ebx, [br_cur]
    shl ebx, 4
    lea ebp, [pages + ebx]
    call nl
    mov al, '='
    call putc
    call putc
    mov al, ' '
    call putc
    mov eax, [ebp+4]
    call print_msg
    mov al, ' '
    call putc
    mov al, '='
    call putc
    call putc
    call nl
    ; body lines (print_msg clobbers esi -> keep pointer in memory)
    mov eax, [ebp+8]
    mov [br_ptr], eax
.ll:
    mov esi, [br_ptr]
    lodsd
    test eax, eax
    jz .links
    mov [br_ptr], esi
    call print_msg
    call nl
    jmp .ll
.links:
    mov eax, MSG_LINKS
    call print_msg
    mov eax, [ebp+12]
    mov [br_ptr], eax
    xor ebx, ebx
.lk:
    mov esi, [br_ptr]
    mov eax, [esi]
    cmp eax, -1
    je .done
    inc ebx
    mov al, ' '
    call putc
    mov al, '['
    call putc
    mov eax, ebx
    call print_dec
    mov al, ']'
    call putc
    mov al, ' '
    call putc
    mov esi, [br_ptr]
    mov eax, [esi+4]
    call print_msg
    mov esi, [br_ptr]
    add esi, 8
    mov [br_ptr], esi
    jmp .lk
.done:
    call nl
    mov eax, MSG_BROWSE_HINT
    call print_msg
    call nl
    ret

; ---- color <fg> <bg> ------------------------------------------------------
c_color:
    mov esi, [argptr]
    call skip_sp
    cmp byte [esi], 0
    je .bad
    call atoi
    mov [tmpa], eax
    call skip_sp
    call atoi
    mov ebx, eax
    mov eax, [tmpa]
    cmp eax, 15
    ja .bad
    cmp ebx, 15
    ja .bad
    shl ebx, 4
    or eax, ebx
    mov [cur_attr], al
    mov eax, MSG_COLOR_OK
    call print_msg
    call nl
    ret
.bad:
    mov eax, MSG_COLOR_USAGE
    call print_msg
    call nl
    ret

; ---- install --------------------------------------------------------------
c_install:
    mov eax, MSG_INSTALL1
    call print_msg
    call nl
    mov eax, MSG_INSTALL2
    call print_msg
    call nl
    mov eax, MSG_INSTALL3
    call print_msg
    call nl
    ret

; ---- reboot ---------------------------------------------------------------
c_reboot:
    mov eax, MSG_REBOOTING
    call print_msg
    call nl
    mov ebx, [ticks]
    add ebx, 18
.w:
    cmp [ticks], ebx
    jb .w
    mov al, 0xFE
    out 0x64, al
    cli
    hlt

; ---- halt -----------------------------------------------------------------
c_halt:
    mov eax, MSG_HALTED
    call print_msg
    call nl
    cli
    hlt
    jmp $

; ============================================================================
; 1.2.0: keyboard controller / PS/2 mouse
; ============================================================================
kb_wait_in:
    push ecx
    mov ecx, 100000
.l:
    mov dx, 0x64
    in al, dx
    test al, 0x02                   ; input buffer full?
    jz .d
    dec ecx
    jnz .l
.d:
    pop ecx
    ret

kb_wait_out:
    push ecx
    mov ecx, 100000
.l:
    mov dx, 0x64
    in al, dx
    test al, 0x01                   ; output buffer full?
    jnz .d
    dec ecx
    jnz .l
.d:
    pop ecx
    ret

kb_cmd:                             ; AL = command byte for 0x64
    push eax
    call kb_wait_in
    pop eax
    mov dx, 0x64
    out dx, al
    ret

kb_write_data:                      ; AL = data byte for 0x60
    push eax
    call kb_wait_in
    pop eax
    mov dx, 0x60
    out dx, al
    ret

kb_read_data:                       ; -> AL
    call kb_wait_out
    mov dx, 0x60
    in al, dx
    ret

mouse_init:
    pushad
    call kb_cmd                     ; enable auxiliary device
    mov al, 0xA8
    call kb_cmd
    ; read the controller configuration byte
    mov al, 0x20
    call kb_cmd
    call kb_read_data
    or al, 0x03                     ; enable IRQ1 + IRQ12? bit1 = aux IRQ
    and al, 0xDF                    ; clear "disable aux clock"
    mov bl, al
    mov al, 0x60
    call kb_cmd
    mov al, bl
    call kb_write_data
    ; mouse: defaults, then enable data reporting
    mov al, 0xD4
    call kb_cmd
    mov al, 0xF6
    call kb_write_data
    call kb_read_data
    mov al, 0xD4
    call kb_cmd
    mov al, 0xF4
    call kb_write_data
    call kb_read_data
    mov byte [mouse_on], 1
    mov word [mouse_x], 40
    mov word [mouse_y], 12
    mov byte [mouse_visible], 0
    popad
    ret

isr_mouse:
    pusha
    xor eax, eax
    in al, 0x60
    mov ecx, [mouse_cycle]
    mov [mouse_packet + ecx], al
    inc ecx
    cmp ecx, 3
    jb .save
    xor ecx, ecx
    mov al, [mouse_packet]
    test al, 0x08
    jz .save                        ; out of sync
    ; dx
    movzx eax, byte [mouse_packet + 1]
    test byte [mouse_packet], 0x10
    jz .xs
    sub eax, 256
.xs:
    mov [mouse_dx], ax
    ; dy (PS/2 is positive up, screen is positive down)
    movzx eax, byte [mouse_packet + 2]
    test byte [mouse_packet], 0x20
    jz .ys
    sub eax, 256
.ys:
    neg eax
    mov [mouse_dy], ax
    cmp byte [gui_active], 0
    je .textcur
    ; graphical pointer: pixels, with a small acceleration factor
    movsx eax, word [mouse_dx]
    shl eax, 1
    add ax, [gui_mx]
    cmp ax, 0
    jge .gx1
    xor eax, eax
.gx1:
    cmp ax, 628
    jbe .gx2
    mov ax, 628
.gx2:
    mov [gui_mx], ax
    movsx eax, word [mouse_dy]
    shl eax, 1
    add ax, [gui_my]
    cmp ax, 0
    jge .gy1
    xor eax, eax
.gy1:
    cmp ax, 462
    jbe .gy2
    mov ax, 462
.gy2:
    mov [gui_my], ax
    mov byte [gui_moved], 1
    test byte [mouse_packet], 0x01
    jz .save
    mov byte [gui_clicked], 1
    jmp .save
.textcur:
    call mouse_move
.save:
    mov [mouse_cycle], ecx
    mov al, 0x20
    out 0xA0, al
    out 0x20, al
    popa
    iretd

; ============================================================================
; 1.2.0: BIOS call trampoline (real mode round trip) - used for video mode
;       switching and font loading
; ============================================================================
bios_int10:
    cli
    pushad
    pushfd
    mov [save_esp], esp
    lidt [ivt_ptr]
    mov eax, cr0
    and al, 0xFE
    mov cr0, eax
    db 0x66, 0xEA
    dd tramp16
    dw 0x1000

[BITS 16]
tramp16:
    mov ax, 0x0000
    mov ss, ax
    mov sp, 0x7C00
    mov ax, 0x1000
    mov ds, ax
    mov es, [bios_es]
    mov ax, [bios_ax]
    mov bx, [bios_bx]
    mov cx, [bios_cx]
    mov dx, [bios_dx]
    mov bp, [bios_bp]
    int 0x10
    mov ax, 0x1000
    mov ds, ax
    mov es, ax
    lgdt [gdt_ptr]
    mov eax, cr0
    or al, 1
    mov cr0, eax
    db 0x66, 0xEA
    dd tramp32
    dw 0x08

[BITS 32]
tramp32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    lidt [idt_ptr]
    mov esp, [save_esp]
    popfd
    popad
    ret

; font_load_chunk: ESI = glyph data, DX = first char, ECX = count
font_load_chunk:
    pushad
    cmp ecx, 0
    je .d
    mov [bios_ax], word 0x1100
    mov [bios_bx], word 0x0010      ; BH = 16 bytes per glyph, BL = block 0
    mov [bios_cx], cx
    mov [bios_dx], dx
    mov [bios_es], word 0x1000
    mov [bios_bp], si
    call bios_int10
.d:
    popad
    ret

zhfont_on:
    mov dx, 0x3C4
    mov ax, 0x0403
    out dx, ax
    ret

zhfont_off:
    mov dx, 0x3C4
    mov ax, 0x0003
    out dx, ax
    ret

; reload the glyph tables for the current language
font_apply:
    pushad
    cmp dword [lang], 3
    jne .latin
    ; Chinese: ASCII/Latin-1 slots are reused for CJK halves
    mov esi, zh_font_b0a
    mov dx, 1
    mov ecx, ZH_FONT_B0A_COUNT
    call font_load_chunk
    mov esi, zh_font_b0b
    mov dx, 128
    mov ecx, ZH_FONT_B0B_COUNT
    call font_load_chunk
    mov esi, zh_font_b1
    mov dx, 1
    mov ecx, ZH_FONT_B1_COUNT
    call font_load_chunk
    ; block 1 via attribute bit 3
    mov dx, 0x3C4
    mov ax, 0x0403
    out dx, ax
    popad
    ret
.latin:
    ; restore the original VGA font for chars 1..31 and 128..255
    mov esi, font_rom + 16          ; char 1
    mov dx, 1
    mov ecx, 31
    call font_load_chunk
    mov esi, font_rom + 128*16
    mov dx, 128
    mov ecx, 128
    call font_load_chunk
    mov dx, 0x3C4
    mov ax, 0x0003
    out dx, ax
    popad
    ret

; ============================================================================
; 1.2.0: display mode switching (80x25 <-> 80x50)
; ============================================================================
set_mode_50:
    pushad
    mov [bios_ax], word 0x1112      ; BIOS: load 8x8 font -> 50 rows
    mov [bios_bx], word 0x0000
    call bios_int10
    mov dword [scr_rows], 50
    mov dword [scr_cells], 4000
    ; 8x8 cells cannot show 16x16 CJK glyphs
    cmp dword [lang], 3
    jne .keep
    mov dword [lang], 0
.keep:
    call font_apply                 ; restore per-language glyphs
    mov byte [cur_attr], 0x07
    call vga_clear
    mov word [mouse_y], 24
    call mouse_show
    mov eax, MSG_MODE_SET
    call print_msg
    mov al, '8'
    call putc
    mov al, '0'
    call putc
    mov al, 'x'
    call putc
    mov al, '5'
    call putc
    mov al, '0'
    call putc
    call nl
    popad
    ret

set_mode_25:
    pushad
    mov [bios_ax], word 0x1114      ; BIOS: load 8x16 font -> 25 rows
    mov [bios_bx], word 0x0000
    call bios_int10
    mov dword [scr_rows], 25
    mov dword [scr_cells], 2000
    call font_apply
    mov byte [cur_attr], 0x07
    call vga_clear
    mov word [mouse_y], 12
    call mouse_show
    mov eax, MSG_MODE_SET
    call print_msg
    mov al, '8'
    call putc
    mov al, '0'
    call putc
    mov al, 'x'
    call putc
    mov al, '2'
    call putc
    mov al, '5'
    call putc
    call nl
    popad
    ret

; ============================================================================
; 1.2.0: network / display / system commands
; ============================================================================
print_ip:                           ; EAX = IPv4 (little endian)
    pushad
    mov ebp, eax
    xor ecx, ecx
.l:
    mov eax, ebp
    push ecx
    shl ecx, 3
    shr eax, cl
    pop ecx
    and eax, 0xFF
    call print_dec
    inc ecx
    cmp ecx, 4
    jae .d
    mov al, '.'
    call putc
    jmp .l
.d:
    popad
    ret

print_mac:                          ; ESI = 6 bytes
    pushad
    mov ebx, 6
.l:
    movzx eax, byte [esi]
    call print_hex8
    inc esi
    dec ebx
    jz .d
    mov al, ':'
    call putc
    jmp .l
.d:
    popad
    ret

print_hex8:                         ; AL -> two hex digits
    pushad
    mov ah, al
    shr al, 4
    call .n
    mov al, ah
    call .n
    popad
    ret
.n:
    and al, 0x0F
    cmp al, 9
    jbe .d
    add al, 0x27
.d:
    add al, '0'
    call putc
    ret

parse_ip:                           ; ESI -> EAX, CF=1 on error
    pushad
    xor ebx, ebx
    xor ecx, ecx
.l:
    movzx eax, byte [esi]
    sub eax, '0'
    cmp eax, 9
    ja .err
    push ecx                        ; atoi clobbers ecx
    call atoi
    pop ecx
    cmp eax, 255
    ja .err
    push ecx
    mov edx, ecx
    shl edx, 3
    mov ecx, edx
    shl eax, cl
    pop ecx
    or ebx, eax
    inc ecx
    cmp ecx, 4
    jae .ok
    cmp byte [esi], '.'
    jne .err
    inc esi
    jmp .l
.ok:
    mov [parse_tmp], ebx
    popad
    mov eax, [parse_tmp]
    clc
    ret
.err:
    popad
    stc
    ret

c_ip:
    cmp dword [net_up], 0
    jne .up
    call net_init
    jnc .up
    mov eax, MSG_NET_DOWN
    call print_msg
    call nl
    ret
.up:
    mov esi, [argptr]
    call skip_sp
    cmp byte [esi], 0
    je .show
    call parse_ip
    jc .show
    mov [net_ip], eax
    call skip_sp
    cmp byte [esi], 0
    je .show
    call parse_ip
    jc .show
    mov [net_gw], eax
    call skip_sp
    cmp byte [esi], 0
    je .show
    call parse_ip
    jc .show
    mov [net_dns], eax
.show:
    mov eax, MSG_NET_NIC
    call print_msg
    call nl
    mov eax, MSG_NET_MAC
    call print_msg
    mov esi, net_mac
    call print_mac
    call nl
    mov eax, MSG_NET_IP
    call print_msg
    mov eax, [net_ip]
    call print_ip
    call nl
    mov eax, MSG_NET_GW
    call print_msg
    mov eax, [net_gw]
    call print_ip
    call nl
    mov eax, MSG_NET_DNS
    call print_msg
    mov eax, [net_dns]
    call print_ip
    call nl
    ret

c_ping:
    mov esi, [argptr]
    call skip_sp
    cmp byte [esi], 0
    je .usage
    mov [ping_arg], esi
    call parse_ip
    jc .resolve
    mov [ping_ipx], eax
    jmp .go
.resolve:
    mov esi, [ping_arg]
    call dns_resolve
    jc .fail_dns
    mov [ping_ipx], eax
.go:
    cmp dword [net_up], 0
    jne .netok
    call net_init
    jnc .netok
    mov eax, MSG_NET_DOWN
    call print_msg
    call nl
    ret
.netok:
    mov eax, MSG_PING_SEND
    call print_msg
    mov eax, [ping_ipx]
    call print_ip
    call nl
    mov eax, [ticks]
    mov [ping_t0], eax
    mov eax, [ping_ipx]
    call icmp_ping
    jc .timeout
    mov eax, [ticks]
    sub eax, [ping_t0]
    imul eax, 55                    ; ticks -> ms
    mov [ping_dt], eax
    mov eax, MSG_PING_FROM
    call print_msg
    mov eax, [ping_ipx]
    call print_ip
    mov eax, MSG_PING_TIME
    call print_msg
    mov eax, [ping_dt]
    call print_dec
    mov eax, MSG_PING_MS
    call print_msg
    call nl
    ret
.timeout:
    mov eax, MSG_PING_SEND
    call print_msg
    mov eax, [ping_ipx]
    call print_ip
    mov al, ':'
    call putc
    mov al, ' '
    call putc
    mov eax, MSG_PING_FAIL
    call print_msg
    call nl
    ret
.fail_dns:
    mov eax, MSG_DNS_FAIL
    call print_msg
    call nl
    ret
.usage:
    mov eax, MSG_USAGE_PING
    call print_msg
    call nl
    ret

c_dns:
    mov esi, [argptr]
    call skip_sp
    cmp byte [esi], 0
    je .usage
    mov [ping_arg], esi
    cmp dword [net_up], 0
    jne .ok
    call net_init
    jnc .ok
    mov eax, MSG_NET_DOWN
    call print_msg
    call nl
    ret
.ok:
    mov esi, [ping_arg]
    call dns_resolve
    jc .fail
    mov ebx, eax
    mov esi, [ping_arg]
    call print_str
    mov eax, MSG_DNS_OK
    call print_msg
    mov eax, ebx
    call print_ip
    call nl
    ret
.fail:
    mov eax, MSG_DNS_FAIL
    call print_msg
    call nl
    ret
.usage:
    mov eax, MSG_USAGE_DNS
    call print_msg
    call nl
    ret

c_wget:
    mov esi, [argptr]
    call skip_sp
    cmp byte [esi], 0
    je .usage
    ; strip http:// prefix
    cmp dword [esi], '//:p'
    jne .nohttp
    add esi, 7
.nohttp:
    mov [wget_host], esi
    ; split host and path
    mov edi, wget_hostbuf
.copy:
    mov al, [esi]
    test al, al
    jz .endhost
    cmp al, '/'
    je .slash
    mov [edi], al
    inc edi
    inc esi
    jmp .copy
.slash:
    mov byte [edi], 0
    mov edi, wget_pathbuf
.cp2:
    mov al, [esi]
    test al, al
    jz .endpath
    mov [edi], al
    inc edi
    inc esi
    jmp .cp2
.endpath:
    mov byte [edi], 0
    jmp .fetch
.endhost:
    mov byte [edi], 0
    mov dword [wget_pathbuf], '/'
    mov byte [wget_pathbuf + 1], 0
.fetch:
    cmp dword [net_up], 0
    jne .netok
    call net_init
    jnc .netok
    mov eax, MSG_NET_DOWN
    call print_msg
    call nl
    ret
.netok:
    mov eax, MSG_HTTP_GET
    call print_msg
    mov esi, wget_hostbuf
    call print_str
    mov esi, wget_pathbuf
    call print_str
    call nl
    mov esi, wget_hostbuf
    mov edi, wget_pathbuf
    call http_get
    test eax, eax
    jz .fail
    mov [wget_len], eax
    ; skip the HTTP response headers
    mov esi, HTTP_BUF
    mov ecx, [wget_len]
.find_end:
    cmp ecx, 4
    jb .body
    cmp dword [esi], 0x0A0D0A0D
    je .skip4
    inc esi
    dec ecx
    jmp .find_end
.skip4:
    add esi, 4
    sub ecx, 4
.body:
    mov edi, 0                      ; in-tag flag
    mov ebp, ecx
.print_loop:
    test ebp, ebp
    jz .done
    mov al, [esi]
    inc esi
    dec ebp
    cmp al, '<'
    jne .not_lt
    mov edi, 1
    jmp .print_loop
.not_lt:
    cmp al, '>'
    jne .not_gt
    xor edi, edi
    jmp .print_loop
.not_gt:
    test edi, edi
    jnz .print_loop                 ; inside a tag
    cmp al, 13
    je .print_loop
    cmp al, 10
    je .put_nl
    cmp al, 32
    jb .print_loop
    call putc
    jmp .print_loop
.put_nl:
    call nl
    jmp .print_loop
.done:
    call nl
    mov eax, [wget_len]
    call print_dec
    mov eax, MSG_HTTP_OK
    call print_msg
    call nl
    ret
.fail:
    mov eax, MSG_HTTP_FAIL
    call print_msg
    call nl
    ret
.usage:
    mov eax, MSG_USAGE_WGET
    call print_msg
    call nl
    ret

c_mode:
    mov esi, [argptr]
    call skip_sp
    cmp byte [esi], 0
    je .show
    cmp byte [esi], '5'
    je .m50
    cmp word [esi], 0x3532          ; "25"
    je .m25
    jmp .usage
.m50:
    call set_mode_50
    ret
.m25:
    call set_mode_25
    ret
.show:
    mov eax, MSG_MODE_SET
    call print_msg
    mov eax, [scr_rows]
    cmp eax, 50
    jne .s25
    mov al, '8'
    call putc
    mov al, '0'
    call putc
    mov al, 'x'
    call putc
    mov al, '5'
    call putc
    mov al, '0'
    call putc
    call nl
    ret
.s25:
    mov al, '8'
    call putc
    mov al, '0'
    call putc
    mov al, 'x'
    call putc
    mov al, '2'
    call putc
    mov al, '5'
    call putc
    call nl
    ret
.usage:
    mov al, 'm'
    call putc
    ret

c_mouse:
    mov esi, [argptr]
    call skip_sp
    cmp byte [esi], 0
    je .toggle_hint
    cmp word [esi], 0x6E6F          ; "on"
    je .on
    cmp word [esi], 0x666F          ; "off"
    je .off
    jmp .hint
.on:
    mov byte [mouse_on], 1
    call mouse_show
    mov eax, MSG_MOUSE_ON
    call print_msg
    call nl
    ret
.off:
    mov byte [mouse_on], 0
    call mouse_hide
    mov eax, MSG_MOUSE_OFF
    call print_msg
    call nl
    ret
.toggle_hint:
    cmp byte [mouse_on], 0
    je .on
    jmp .off
.hint:
    mov eax, MSG_MOUSE_ON
    call print_msg
    call nl
    ret

c_sysinfo:
    mov eax, MSG_SYS_L1
    call print_msg
    call nl
    mov eax, MSG_SYS_L2
    call print_msg
    call nl
    mov eax, MSG_SYS_L3
    call print_msg
    call nl
    mov eax, MSG_SYS_L4
    call print_msg
    call nl
    mov eax, MSG_MEM_A
    call print_msg
    movzx eax, word [mem_lo_kb]
    movzx ebx, word [mem_hi_64]
    shl ebx, 6
    add eax, ebx
    add eax, 1024
    call print_dec
    mov eax, MSG_MEM_KB
    call print_msg
    call nl
    ret

; ============================================================================
; serial debug (COM1, 115200 8N1) - used to trace early boot
; ============================================================================
serial_init:
    mov dx, 0x3FB
    mov al, 0x80                    ; DLAB on
    out dx, al
    mov dx, 0x3F8
    mov al, 1                       ; divisor 1
    out dx, al
    mov dx, 0x3F9
    xor al, al
    out dx, al
    mov dx, 0x3FB
    mov al, 0x03                    ; 8N1, DLAB off
    out dx, al
    mov dx, 0x3FA
    mov al, 0xC7
    out dx, al
    mov dx, 0x3FC
    mov al, 0x0B
    out dx, al
    ret

serial_char:                        ; AL
    push eax
    push edx
    mov ah, al
    mov dx, 0x3FD
.w:
    in al, dx
    test al, 0x20
    jz .w
    mov al, ah
    mov dx, 0x3F8
    out dx, al
    pop edx
    pop eax
    ret

dbg:                                ; ESI = ASCIIZ
    push eax
    push esi
.l:
    mov al, [esi]
    test al, al
    jz .d
    inc esi
    call serial_char
    jmp .l
.d:
    pop esi
    pop eax
    ret






dbg_EXC: db "EXCEPTION",13,10,0






; ============================================================================
; IDT / PIC
; ============================================================================
init_idt:
    mov edi, idt
    mov ecx, 48
    mov ebx, isr_irq                ; NOTE: IDT gate offset = offset inside CS
.fill:                              ; (CS base 0x10000 is added by the CPU)
    mov [edi], bx
    mov word [edi+2], 0x08
    mov byte [edi+4], 0
    mov byte [edi+5], 0x8E
    mov eax, ebx
    shr eax, 16
    mov [edi+6], ax
    add edi, 8
    loop .fill
    ; CPU exceptions 0..31 -> fault handler
    mov ecx, 32
    mov ebx, isr_fault
    mov edi, idt
.fault:
    mov [edi], bx
    mov eax, ebx
    shr eax, 16
    mov [edi+6], ax
    add edi, 8
    loop .fault
    ; timer IRQ0 -> 0x20
    mov eax, isr_timer
    mov [idt + 0x20*8], ax
    shr eax, 16
    mov [idt + 0x20*8 + 6], ax
    ; keyboard IRQ1 -> 0x21
    mov eax, isr_kbd
    mov [idt + 0x21*8], ax
    shr eax, 16
    mov [idt + 0x21*8 + 6], ax
    ; mouse IRQ12 -> 0x2C
    mov eax, isr_mouse
    mov [idt + 0x2C*8], ax
    shr eax, 16
    mov [idt + 0x2C*8 + 6], ax
    lidt [idt_ptr]
    ret

init_pic:
    mov al, 0x11
    out 0x20, al
    out 0xA0, al
    mov al, 0x20
    out 0x21, al
    mov al, 0x28
    out 0xA1, al
    mov al, 4
    out 0x21, al
    mov al, 2
    out 0xA1, al
    mov al, 1
    out 0x21, al
    out 0xA1, al
    mov al, 0xF8                    ; IRQ0 timer, IRQ1 kbd, IRQ2 cascade
    out 0x21, al
    mov al, 0xEF                    ; IRQ12 = PS/2 mouse
    out 0xA1, al
    ret

isr_irq:                            ; unused IRQ -> acknowledge and return
    pusha
    mov al, 0x20
    out 0x20, al
    out 0xA0, al
    popa
    iretd

isr_fault:                          ; CPU exception -> report and stop
    pushad
    mov esi, dbg_EXC
    call dbg
    popad
.h:
    cli
    hlt
    jmp .h

isr_timer:
    pusha
    inc dword [ticks]
    mov al, 0x20
    out 0x20, al
    popa
    iretd

isr_kbd:
    pusha
    xor eax, eax
    in al, 0x60
    call kbd_process
    mov al, 0x20
    out 0x20, al
    popa
    iretd

; ============================================================================
; PS/2 keyboard driver (scancode set 1, US layout + shift + caps lock)
; ============================================================================
kbd_process:                        ; AL = scancode
    cmp al, 0xE0
    je .ret
    test al, 0x80
    jnz .brk
    cmp al, 0x2A
    je .sh1
    cmp al, 0x36
    je .sh1
    cmp al, 0x3A
    je .caps
    cmp al, 0x3C
    je .f2
    cmp al, 0x3A
    jae .ret
    movzx ebx, al
    cmp byte [shiftflg], 0
    je .n
    mov cl, [sc_shift + ebx]
    jmp .got
.n:
    mov cl, [sc_norm + ebx]
.got:
    test cl, cl
    jz .ret
    cmp byte [capsflg], 0
    je .store
    cmp cl, 'a'
    jb .chku
    cmp cl, 'z'
    ja .store
    xor cl, 0x20
    jmp .store
.chku:
    cmp cl, 'A'
    jb .store
    cmp cl, 'Z'
    ja .store
    xor cl, 0x20
.store:
    mov edx, [kb_head]
    mov [kbbuf + edx], cl
    inc edx
    and edx, 0xFF
    mov [kb_head], edx
.ret:
    ret
.brk:
    and al, 0x7F
    cmp al, 0x2A
    je .sh0
    cmp al, 0x36
    je .sh0
    ret
.sh1:
    mov byte [shiftflg], 1
    ret
.sh0:
    mov byte [shiftflg], 0
    ret
.caps:
    xor byte [capsflg], 1
    ret
.f2:
    mov edx, [kb_head]
    mov byte [kbbuf + edx], 1
    inc edx
    and edx, 0xFF
    mov [kb_head], edx
    ret

kb_getchar:                         ; -> AL (blocking)
    push ecx
.w:
    mov ecx, [kb_tail]
    cmp ecx, [kb_head]
    jne .g
    hlt
    jmp .w
.g:
    mov al, [kbbuf + ecx]
    inc ecx
    and ecx, 0xFF
    mov [kb_tail], ecx
    pop ecx
    ret

; ============================================================================
; line input with echo + backspace
; ============================================================================
readline:                           ; ESI = buffer (>=121 bytes)
    xor ebx, ebx
.loop:
    call kb_getchar
    cmp al, 13
    je .enter
    cmp al, 8
    je .bs
    cmp al, 32
    jb .loop
    cmp ebx, 120
    jae .loop
    mov [esi + ebx], al
    inc ebx
    call putc
    jmp .loop
.bs:
    test ebx, ebx
    jz .loop
    dec ebx
    mov edi, [curpos]
    test edi, edi
    jz .loop
    dec edi
    mov [curpos], edi
    push eax
    mov byte [VIDOFF + edi*2], ' '
    pop eax
    call setcur
    jmp .loop
.enter:
    mov byte [esi + ebx], 0
    call nl
    ret

; ============================================================================
; VGA text driver
; ============================================================================
vga_clear:
    pushad
    call mouse_hide
    mov edi, VIDOFF
    mov ecx, [scr_cells]
    mov ah, [cur_attr]
    mov al, ' '
.l:
    mov [edi], ax
    add edi, 2
    loop .l
    mov dword [curpos], 0
    call setcur
    call mouse_show
    popad
    ret

scroll:
    pushad
    call mouse_hide
    mov esi, VIDOFF + 160
    mov edi, VIDOFF
    mov eax, [scr_rows]
    dec eax
    imul eax, 40                    ; 80 chars * 2 bytes / 4 = 40 dwords
    mov ecx, eax
    rep movsd
    ; clear the last line
    mov eax, [scr_rows]
    dec eax
    imul eax, 160
    add eax, VIDOFF
    mov edi, eax
    mov ecx, 80
    mov ah, [cur_attr]
    mov al, ' '
.cl:
    mov [edi], ax
    add edi, 2
    loop .cl
    ; cursor position -> first cell of the last line
    mov eax, [scr_rows]
    dec eax
    imul eax, 80
    mov [curpos], eax
    ; the mouse cursor scrolls up one line too
    movzx eax, word [mouse_y]
    test eax, eax
    jz .nomove
    dec eax
    mov [mouse_y], ax
.nomove:
    popad
    call mouse_show
    ret

setcur:
    push eax
    push ebx
    push edx
    mov ebx, [curpos]
    mov dx, 0x3D4
    mov al, 0x0F
    out dx, al
    inc dx
    mov al, bl
    out dx, al
    dec dx
    mov al, 0x0E
    out dx, al
    inc dx
    mov al, bh
    out dx, al
    pop edx
    pop ebx
    pop eax
    ret

putc:                               ; AL = char (10 = newline)
    pushad
    cmp al, 10
    je .nl
    mov edi, [curpos]
    cmp edi, [scr_cells]
    jb .w
    call scroll
    mov edi, [curpos]
.w:
    mov ah, [cur_attr]
    mov [VIDOFF + edi*2], al
    mov [VIDOFF + edi*2 + 1], ah
    inc edi
    mov [curpos], edi
    call setcur
    popad
    ret
.nl:
    call nl
    popad
    ret

putc_cell:                          ; AL = char, BL = attribute (for CJK halves)
    pushad
    mov edi, [curpos]
    cmp edi, [scr_cells]
    jb .w
    call scroll
    mov edi, [curpos]
.w:
    mov [VIDOFF + edi*2], al
    mov [VIDOFF + edi*2 + 1], bl
    inc edi
    mov [curpos], edi
    call setcur
    popad
    ret

nl:
    pushad
    mov eax, [curpos]
    xor edx, edx
    mov ecx, 80
    div ecx
    inc eax
    mul ecx
    cmp eax, [scr_cells]
    jb .s
    mov [curpos], eax
    call scroll
    jmp .c
.s:
    mov [curpos], eax
.c:
    call setcur
    popad
    ret

; ----------------------------------------------------------------------------
; mouse cursor (text-mode highlight cell)
; ----------------------------------------------------------------------------
mouse_hide:
    pushad
    cmp byte [mouse_on], 0
    je .d
    cmp byte [mouse_visible], 0
    je .d
    mov eax, [mouse_cell]
    mov dl, [mouse_saved]
    mov [VIDOFF + eax*2 + 1], dl
    mov byte [mouse_visible], 0
.d:
    popad
    ret

mouse_show:
    pushad
    cmp byte [mouse_on], 0
    je .d
    movzx eax, word [mouse_y]
    imul eax, 80
    movzx ebx, word [mouse_x]
    add eax, ebx
    cmp eax, [scr_cells]
    jae .d
    mov [mouse_cell], eax
    mov dl, [VIDOFF + eax*2 + 1]
    mov [mouse_saved], dl
    mov dl, [cur_attr]
    xor dl, 0x70                    ; highlight
    or dl, 0x70
    mov [VIDOFF + eax*2 + 1], dl
    mov byte [mouse_visible], 1
.d:
    popad
    ret

mouse_move:
    pushad
    call mouse_hide
    movzx eax, word [mouse_dx]
    add ax, [mouse_x]
    cmp ax, 0
    jge .x1
    xor eax, eax
.x1:
    cmp ax, 79
    jbe .x2
    mov ax, 79
.x2:
    mov [mouse_x], ax
    movzx eax, word [mouse_dy]
    neg ax
    add ax, [mouse_y]
    cmp ax, 0
    jge .y1
    xor eax, eax
.y1:
    movzx ecx, word [scr_rows]
    dec ecx
    cmp ax, cx
    jbe .y2
    mov ax, cx
.y2:
    mov [mouse_y], ax
    mov word [mouse_dx], 0
    mov word [mouse_dy], 0
    popad
    call mouse_show
    ret

; ============================================================================
; localized message printing
; ============================================================================
print_msg:                          ; EAX = message id
    shl eax, 4
    lea eax, [msg_table + eax]
    mov ecx, [lang]
    mov esi, [eax + ecx*4]
    cmp ecx, 3
    je print_zh
    ; fall through to print_str

print_str:                          ; ESI = CP437/ASCII string
    pushad
    mov edi, esi
.l:
    mov al, [edi]
    test al, al
    jz .d
    inc edi
    cmp al, 10
    je .nl
    call putc
    jmp .l
.nl:
    call nl
    jmp .l
.d:
    popad
    ret

print_zh:                           ; ESI = UTF-16LE string
    pushad
    mov ebp, esi
.l:
    mov ax, [ebp]
    test ax, ax
    jz .d
    add ebp, 2
    cmp ax, 10
    je .nl
    cmp ax, 0x80
    jb .ascii
    ; look up CJK glyph map
    mov edi, zh_map
.scan:
    mov cx, [edi]
    test cx, cx
    jz .nf
    cmp cx, ax
    je .found
    add edi, 6
    jmp .scan
.found:
    ; left half
    mov bl, [cur_attr]
    and bl, 0xF7
    cmp byte [edi+3], 0
    je .l0
    or bl, 0x08
.l0:
    mov al, [edi+2]
    call putc_cell
    ; right half
    mov bl, [cur_attr]
    and bl, 0xF7
    cmp byte [edi+5], 0
    je .r0
    or bl, 0x08
.r0:
    mov al, [edi+4]
    call putc_cell
    jmp .l
.nf:
    mov al, '?'
    call putc
    jmp .l
.ascii:
    call putc
    jmp .l
.nl:
    call nl
    jmp .l
.d:
    popad
    ret

; ============================================================================
; small utilities
; ============================================================================
skip_sp:
    cmp byte [esi], ' '
    jne .d
    inc esi
    jmp skip_sp
.d:
    ret

strcmp_ci:                          ; ESI vs EDI, ZF=1 if equal
    push esi
    push edi
.l:
    mov al, [esi]
    mov cl, [edi]
    ; lowercase al
    cmp al, 'A'
    jb .a1
    cmp al, 'Z'
    ja .a1
    add al, 32
.a1:
    cmp cl, 'A'
    jb .a2
    cmp cl, 'Z'
    ja .a2
    add cl, 32
.a2:
    cmp al, cl
    jne .ne
    test al, al
    jz .eq
    inc esi
    inc edi
    jmp .l
.eq:
    xor eax, eax                    ; ZF=1
    pop edi
    pop esi
    ret
.ne:
    cmp al, cl                      ; ZF=0
    pop edi
    pop esi
    ret

strlen:                             ; EDI -> EAX
    push edi
    xor eax, eax
.l:
    cmp byte [edi], 0
    je .d
    inc edi
    inc eax
    jmp .l
.d:
    pop edi
    ret

atoi:                               ; ESI -> EAX
    xor eax, eax
.l:
    movzx ecx, byte [esi]
    sub ecx, '0'
    cmp ecx, 9
    ja .d
    imul eax, eax, 10
    add eax, ecx
    inc esi
    jmp .l
.d:
    ret

print_dec:                          ; EAX unsigned decimal
    pushad
    mov ebx, 10
    xor ecx, ecx
.d:
    xor edx, edx
    div ebx
    push edx
    inc ecx
    test eax, eax
    jnz .d
.p:
    pop eax
    add al, '0'
    call putc
    loop .p
    popad
    ret

print_dec2:                         ; AL (0..99) as two digits
    pushad
    movzx eax, al
    xor edx, edx
    mov ecx, 10
    div ecx
    add al, '0'
    add dl, '0'
    push edx
    call putc
    pop edx
    mov al, dl
    call putc
    popad
    ret

cmos_read:                          ; AL = register -> AL = value
    or al, 0x80
    out 0x70, al
    in al, 0x71
    ret

bcd2:                               ; AL bcd -> AL binary
    mov cl, al
    shr cl, 4
    mov ch, cl
    shl cl, 3
    add cl, ch
    add cl, ch                      ; high nibble * 10
    and al, 0x0F
    add al, cl
    ret

; ============================================================================
; static data
; ============================================================================
sc_norm:
    db 0, 27, '1','2','3','4','5','6','7','8','9','0','-','=', 8, 9
    db 'q','w','e','r','t','y','u','i','o','p','[',']', 13, 0
    db 'a','s','d','f','g','h','j','k','l',';', 39, '`', 0
    db 92
    db 'z','x','c','v','b','n','m',',','.','/'
    db 0, 0, 0, ' ', 0
sc_shift:
    db 0, 27, '!','@','#','$','%','^','&','*','(',')','_','+', 8, 9
    db 'Q','W','E','R','T','Y','U','I','O','P','{','}', 13, 0
    db 'A','S','D','F','G','H','J','K','L',':', 34, '~', 0
    db '|'
    db 'Z','X','C','V','B','N','M','<','>','?'
    db 0, 0, 0, ' ', 0

feat_lm:    db "x86-64", 0
str_browse_prompt: db "browse> ", 0

; feature table: db reg (0=edx, 1=ecx), db bit, dw pad, dd name
feat_fpu:   db "FPU",0
feat_tsc:   db "TSC",0
feat_msr:   db "MSR",0
feat_pae:   db "PAE",0
feat_apic:  db "APIC",0
feat_mtrr:  db "MTRR",0
feat_pge:   db "PGE",0
feat_cmov:  db "CMOV",0
feat_mmx:   db "MMX",0
feat_fxsr:  db "FXSR",0
feat_sse:   db "SSE",0
feat_sse2:  db "SSE2",0
feat_sse3:  db "SSE3",0
feat_ssse3: db "SSSE3",0
feat_sse41: db "SSE4.1",0
feat_sse42: db "SSE4.2",0
feat_popc:  db "POPCNT",0

align 4
feat_table:
    db 0, 0
    dw 0
    dd feat_fpu
    db 0, 4
    dw 0
    dd feat_tsc
    db 0, 5
    dw 0
    dd feat_msr
    db 0, 6
    dw 0
    dd feat_pae
    db 0, 9
    dw 0
    dd feat_apic
    db 0, 12
    dw 0
    dd feat_mtrr
    db 0, 13
    dw 0
    dd feat_pge
    db 0, 15
    dw 0
    dd feat_cmov
    db 0, 23
    dw 0
    dd feat_mmx
    db 0, 24
    dw 0
    dd feat_fxsr
    db 0, 25
    dw 0
    dd feat_sse
    db 0, 26
    dw 0
    dd feat_sse2
    db 1, 0
    dw 0
    dd feat_sse3
    db 1, 9
    dw 0
    dd feat_ssse3
    db 1, 19
    dw 0
    dd feat_sse41
    db 1, 20
    dw 0
    dd feat_sse42
    db 1, 23
    dw 0
    dd feat_popc
    db 0xFF, 0
    dw 0
    dd 0

; command table: dd name, dd handler, dd help-message-id
cmd_help_s:    db "help",0
cmd_lang_s:    db "lang",0
cmd_ver_s:     db "ver",0
cmd_about_s:   db "about",0
cmd_clear_s:   db "clear",0
cmd_echo_s:    db "echo",0
cmd_mem_s:     db "mem",0
cmd_cpu_s:     db "cpuinfo",0
cmd_time_s:    db "time",0
cmd_uptime_s:  db "uptime",0
cmd_ls_s:      db "ls",0
cmd_type_s:    db "type",0
cmd_browse_s:  db "browse",0
cmd_color_s:   db "color",0
cmd_install_s: db "install",0
cmd_reboot_s:  db "reboot",0
cmd_halt_s:    db "halt",0
cmd_ip_s:      db "ip",0
cmd_ping_s:    db "ping",0
cmd_dns_s:     db "dns",0
cmd_wget_s:    db "wget",0
cmd_mouse_s:   db "mouse",0
cmd_sysinfo_s: db "sysinfo",0

align 4
cmd_table:
    dd cmd_help_s,    c_help,    MSG_H_HELP
    dd cmd_lang_s,    c_lang,    MSG_H_LANG
    dd cmd_ver_s,     c_ver,     MSG_H_VER
    dd cmd_about_s,   c_about,   MSG_H_ABOUT
    dd cmd_clear_s,   c_clear,   MSG_H_CLEAR
    dd cmd_echo_s,    c_echo,    MSG_H_ECHO
    dd cmd_mem_s,     c_mem,     MSG_H_MEM
    dd cmd_cpu_s,     c_cpuinfo, MSG_H_CPUINFO
    dd cmd_time_s,    c_time,    MSG_H_TIME
    dd cmd_uptime_s,  c_uptime,  MSG_H_UPTIME
    dd cmd_ls_s,      c_ls,      MSG_H_LS
    dd cmd_type_s,    c_type,    MSG_H_TYPE
    dd cmd_browse_s,  c_browse,  MSG_H_BROWSE
    dd cmd_color_s,   c_color,   MSG_H_COLOR
    dd cmd_install_s, c_install, MSG_H_INSTALL
    dd cmd_reboot_s,  c_reboot,  MSG_H_REBOOT
    dd cmd_halt_s,    c_halt,    MSG_H_HALT
    dd cmd_ip_s,      c_ip,      MSG_H_IP
    dd cmd_ping_s,    c_ping,    MSG_H_PING
    dd cmd_dns_s,     c_dns,     MSG_H_DNS
    dd cmd_wget_s,    c_wget,    MSG_H_WGET
    dd cmd_mouse_s,   c_mouse,   MSG_H_MOUSE
    dd cmd_sysinfo_s, c_sysinfo, MSG_H_SYSINFO
    dd 0, 0, 0

; language code strings
lc_en: db "en",0
lc_fr: db "fr",0
lc_de: db "de",0
lc_zh: db "zh",0
align 4
langtab: dd lc_en, lc_fr, lc_de, lc_zh

; built-in files (virtual file system)
f_readme: db "readme.txt",0
f_ver:    db "version.txt",0
f_lic:    db "license.txt",0
align 4
files:
    dd f_readme, MSG_FILE_README
    dd f_ver,    MSG_FILE_VERSION
    dd f_lic,    MSG_FILE_LICENSE
    dd 0, 0

; browser pages: dd id-string, dd title-msg, dd lines-array, dd links-array
pg_home_id:  db "home",0
pg_cmds_id:  db "cmds",0
pg_langs_id: db "langs",0
pg_about_id: db "about",0

align 4
pg_home_lines:  dd MSG_HOME_L1, MSG_HOME_L2, 0
pg_cmds_lines:  dd MSG_CMDS_L1, MSG_CMDS_L2, MSG_CMDS_L3, 0
pg_langs_lines: dd MSG_LANGS_L1, MSG_LANGS_L2, MSG_LANGS_L3, MSG_LANGS_L4, 0
pg_about_lines: dd MSG_ABOUT_L1, MSG_ABOUT_L2, MSG_ABOUT_L3, 0

pg_home_links:  dd 1, MSG_LNK_CMDS, 2, MSG_LNK_LANGS, 3, MSG_LNK_ABOUT, -1, 0
pg_cmds_links:  dd 0, MSG_LNK_HOME, -1, 0
pg_langs_links: dd 0, MSG_LNK_HOME, -1, 0
pg_about_links: dd 0, MSG_LNK_HOME, -1, 0

pages:
    dd pg_home_id,  MSG_T_HOME,  pg_home_lines,  pg_home_links
    dd pg_cmds_id,  MSG_T_CMDS,  pg_cmds_lines,  pg_cmds_links
    dd pg_langs_id, MSG_T_LANGS, pg_langs_lines, pg_langs_links
    dd pg_about_id, MSG_T_ABOUT, pg_about_lines, pg_about_links

; ============================================================================
; variables
; ============================================================================
align 4
ticks:       dd 0
kb_head:     dd 0
kb_tail:     dd 0
kbbuf:       times 256 db 0
shiftflg:    db 0
capsflg:     db 0
align 4
curpos:      dd 0
cur_attr:    db 0x07
align 4
lang:        dd 0
linebuf:     times 128 db 0
cmdbuf:      times 32 db 0
cmdbuf2:     times 32 db 0
argptr:      dd 0
mem_lo_kb:   dw 0
mem_hi_64:   dw 0
cpu_vendor:  times 13 db 0
cpu_brand:   times 49 db 0
cpuid1_eax:  dd 0
cpuid1_ecx:  dd 0
cpuid1_edx:  dd 0
tmpa:        dd 0
br_cur:      dd 0
br_hc:       dd 0
br_ptr:      dd 0
br_hist:     times 16 dd 0

; ---- 1.2.0 state -----------------------------------------------------------
scr_rows:    dd 25
scr_cells:   dd 2000
mouse_on:    db 0
mouse_visible: db 0
mouse_saved: db 0
align 4
mouse_x:     dw 40
mouse_y:     dw 12
mouse_dx:    dw 0
mouse_dy:    dw 0
mouse_cell:  dd 0
mouse_cycle: dd 0
mouse_packet: times 3 db 0
bios_ax:     dw 0
bios_bx:     dw 0
bios_cx:     dw 0
bios_dx:     dw 0
bios_es:     dw 0x1000
bios_bp:     dw 0
save_esp:    dd 0
ivt_ptr:
    dw 0x3FF
    dd 0
font_rom:    times 4096 db 0
parse_tmp:   dd 0
ping_arg:    dd 0
ping_ipx:    dd 0
ping_t0:     dd 0
ping_dt:     dd 0
wget_host:   dd 0
wget_hostbuf: times 64 db 0
wget_pathbuf: times 128 db 0
wget_len:    dd 0

idt:         times 384 db 0
idt_ptr:
    dw 384 - 1
    dd idt + KBASE

; ============================================================================
; 1.2.0 network stack
; ============================================================================
%include "net.asm"

; ============================================================================
; 2.2.1 graphics driver and desktop
; ============================================================================
%include "gui.asm"

; ============================================================================
; generated localization data (strings, CJK font, glyph map)
; ============================================================================
%include "gen.inc"
