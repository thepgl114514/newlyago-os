; ============================================================================
; Newlyago 3.0.0 - 64-bit kernel entry stub
;   real mode -> VBE 640x480x16 -> protected mode -> long mode
;   identity map 0..1 GiB  +  0xC0000000..0xFFFFFFFF (framebuffer)
; loaded at 0x10000, C kernel linked at 0x11000
; ============================================================================
[BITS 16]
[ORG 0x10000]

%define PML4    0x1000
%define PDPT    0x2000
%define PD      0x3000
%define PD_HI   0x4000
%define FBINFO  0x5000
%define VBEMI   0x6100
%define C_ENTRY 0x11000

start:
    cli
    mov ax, 0
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00

    ; ---- A20 ----
    in al, 0x92
    or al, 2
    out 0x92, al

    ; ---- pick the best available VBE mode: 1024x768, 800x600, 640x480 ----
    mov dword [FBINFO], 0
    mov si, vbe_modes - 0x10000     ; 16-bit offset inside the CS segment
.try_mode:
    mov cx, [cs:si]
    test cx, cx
    jz .novbe
    mov ax, 0x4F01
    mov di, VBEMI
    int 0x10
    cmp ax, 0x004F
    jne .next_mode
    cmp byte [VBEMI + 0x19], 16     ; must be 16 bpp
    jne .next_mode
    mov cx, [cs:si]                 ; 4F01 clobbers CX: reload the mode number
    mov bx, cx
    or bx, 0x4000                   ; linear framebuffer
    mov ax, 0x4F02
    int 0x10
    cmp ax, 0x004F
    je .mode_ok
.next_mode:
    add si, 2
    jmp .try_mode

.mode_ok:

    ; ---- save the mode info at FBINFO ----
    mov dword [FBINFO], 0x4246474E  ; 'NGFB'
    movzx eax, word [VBEMI + 0x10]  ; bytes per scan line
    mov [FBINFO + 4], eax
    movzx eax, word [VBEMI + 0x12]  ; x resolution
    mov [FBINFO + 8], eax
    movzx eax, word [VBEMI + 0x14]  ; y resolution
    mov [FBINFO + 12], eax
    movzx eax, byte [VBEMI + 0x19]  ; bits per pixel
    mov [FBINFO + 16], eax
    mov eax, [VBEMI + 0x28]         ; physical base
    mov [FBINFO + 20], eax

.novbe:
    ; ---- zero the page tables (0x1000-0x4FFF) ----
    mov edi, PML4
    xor eax, eax
    mov ecx, (4 * 4096) / 4
    rep stosd

    ; ---- low 1 GiB: PML4[0] -> PDPT, PDPT[0] -> PD ----
    mov dword [PML4], PDPT + 3
    mov dword [PDPT], PD + 3

    mov edi, PD
    mov eax, 0x83
    mov ecx, 512
.pd_loop:
    mov [edi], eax
    mov dword [edi + 4], 0
    add eax, 0x200000
    add edi, 8
    loop .pd_loop

    ; ---- 0xC0000000-0xFFFFFFFF: PDPT[3] -> PD_HI (framebuffer lives there) ----
    mov dword [PDPT + 3*8], PD_HI + 3
    mov edi, PD_HI
    mov eax, 0xC0000083
    mov ecx, 512
.pdhi_loop:
    mov [edi], eax
    mov dword [edi + 4], 0
    add eax, 0x200000
    add edi, 8
    loop .pdhi_loop

    ; ---- CR3 / PAE / LME / PG ----
    mov eax, PML4
    mov cr3, eax

    mov eax, cr4
    or eax, 1 << 5
    mov cr4, eax

    mov ecx, 0xC0000080
    rdmsr
    or eax, 1 << 8
    wrmsr

    mov eax, cr0
    or eax, 0x80000001
    mov cr0, eax

    lgdt [cs:gdt64_ptr - 0x10000]
    db 0x66, 0xEA                   ; jmp ptr16:32
    dd long_mode
    dw 0x08

; ----------------------------------------------------------------------------
[BITS 64]
long_mode:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov rsp, 0x9F000
    xor rbp, rbp
    mov rax, C_ENTRY
    call rax
.hang:
    cli
    hlt
    jmp .hang

; ----------------------------------------------------------------------------
vbe_modes:
    dw 0x0117                       ; 1024x768x16
    dw 0x0114                       ; 800x600x16
    dw 0x0111                       ; 640x480x16
    dw 0

align 8
gdt64:
    dq 0
    dq 0x00AF9A000000FFFF            ; 0x08: 64-bit code
    dq 0x00CF92000000FFFF            ; 0x10: data
gdt64_end:
gdt64_ptr:
    dw gdt64_end - gdt64 - 1
    dq gdt64
