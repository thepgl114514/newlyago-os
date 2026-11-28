; ============================================================================
; Newlyago OS 3.0.0 - boot sector (64-bit kernel)
;   loads 400 sectors to 0x10000; menu: [1] system  [2] installer
; ============================================================================
[BITS 16]
[ORG 0x7C00]

%define KERNEL_SECTORS 400
%define INSTALLER_LBA  401

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti
    mov [bootdrv], dl

    mov ax, 0x0003
    int 0x10

    mov si, msg_banner
    call puts

    mov ah, 0x41
    mov bx, 0x55AA
    mov dl, [bootdrv]
    int 0x13
    jc .noedd
    cmp bx, 0xAA55
    jne .noedd
    test cl, 1
    jz .noedd

.flush:
    mov ah, 0x01
    int 0x16
    jz .menu
    mov ah, 0x00
    int 0x16
    jmp .flush

.menu:
    mov word [counter], 60
.poll:
    mov ah, 0x01
    int 0x16
    jnz .got
    mov ah, 0x86
    mov cx, 0x0001
    mov dx, 0x86A0                  ; 100 ms
    int 0x15
    dec word [counter]
    jnz .poll
    mov al, '1'
    jmp .chosen
.got:
    mov ah, 0x00
    int 0x16
    cmp al, '1'
    je .chosen
    cmp al, '2'
    je .chosen
    jmp .poll

.chosen:
    cmp al, '2'
    je .inst

    mov si, msg_load
    call puts
    mov dword [lba], 1
    mov cx, KERNEL_SECTORS
    mov ax, 0x1000
    call load
    mov dl, [bootdrv]
    xor ax, ax
    jmp 0x1000:0x0000

.inst:
    mov si, msg_inst
    call puts
    mov dword [lba], INSTALLER_LBA
    mov cx, 4
    mov ax, 0x0800
    call load
    mov dl, [bootdrv]
    jmp 0x0800:0x0000

.noedd:
    mov si, msg_noedd
    call puts
.h: hlt
    jmp .h

; ----------------------------------------------------------------------------
load:
    mov [destseg], ax
    mov [remaining], cx
.chunk:
    mov cx, 16
    cmp word [remaining], 16
    jae .c1
    mov cx, [remaining]
.c1:
    mov [pkt+2], cx
    mov word [pkt+4], 0
    mov ax, [destseg]
    mov [pkt+6], ax
    mov eax, [lba]
    mov [pkt+8], eax
    xor eax, eax
    mov [pkt+12], eax
    mov ah, 0x42
    mov dl, [bootdrv]
    mov si, pkt
    int 0x13
    jc .err
    movzx ecx, word [pkt+2]
    add [lba], ecx
    sub word [remaining], cx
    mov ax, [pkt+2]
    shl ax, 5
    add [destseg], ax
    cmp word [remaining], 0
    jne .chunk
    ret
.err:
    mov si, msg_err
    call puts
.h: hlt
    jmp .h

puts:
    lodsb
    test al, al
    jz .d
    mov ah, 0x0E
    int 0x10
    jmp puts
.d: ret

; ----------------------------------------------------------------------------
align 4
pkt:        times 16 db 0
lba:        dd 0
bootdrv:    db 0
remaining:  dw 0
destseg:    dw 0
counter:    dw 0

msg_banner: db 13,10,"Newlyago 4.5.5 (x86-64 kernel)",13,10
            db "[1] Start system   [2] Install   auto:1",13,10,0
msg_load:   db "Loading 64-bit kernel...",13,10,0
msg_inst:   db "Installer...",13,10,0
msg_err:    db "Disk error!",13,10,0
msg_noedd:  db "No LBA BIOS.",13,10,0

times 510-($-$$) db 0
dw 0xAA55
