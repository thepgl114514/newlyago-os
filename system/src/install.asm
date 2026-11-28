; ============================================================================
; Newlyago OS v1.1.0 - Installer stub (loaded by the boot sector to 0x0800:0)
; ----------------------------------------------------------------------------
; Automatically FORMATS a hard disk and installs Newlyago:
;   1. picks the target disk: the first disk that is NOT the boot media
;      (boot 0x80 -> target 0x81, boot 0x81 -> target 0x80)
;   2. copies the system image (sectors 0..128) onto that disk
;   3. zeroes the following 512 sectors (blank disk)
;   4. reboots.  Fully automatic, no GUI, no questions.
; ============================================================================
[BITS 16]
[ORG 0]

%define IMG_SECTORS  (1 + 192)      ; boot sector + kernel
%define ZERO_SECTORS 512

start:
    mov ax, cs
    mov ds, ax
    mov es, ax
    mov [bootdrv], dl

    ; ---- choose target disk ----
    mov al, [bootdrv]
    cmp al, 0x80
    jne .t80
    mov byte [tgt], 0x81
    jmp .check
.t80:
    mov byte [tgt], 0x80
.check:
    mov dl, [tgt]
    mov ah, 0x41
    mov bx, 0x55AA
    int 0x13
    jnc .ready
    ; target not present: fall back to the boot disk itself
    mov al, [bootdrv]
    mov [tgt], al
    mov dl, al
    mov ah, 0x41
    mov bx, 0x55AA
    int 0x13
    jc .nodisk
.ready:
    cmp bx, 0xAA55
    jne .nodisk

    mov si, msg_inst
    call puts
    mov al, [tgt]
    call hexbyte
    mov si, msg_inst2
    call puts

    ; zero the bounce buffer at 0x5000:0000 (used for the "format" pass)
    push 0x5000
    pop es
    xor di, di
    mov cx, 256
    xor ax, ax
    rep stosw
    xor ax, ax
    mov es, ax

    mov dword [lba], 0
    mov word [remaining], IMG_SECTORS + ZERO_SECTORS
.copy:
    cmp word [remaining], ZERO_SECTORS
    jbe .write                      ; format pass: buffer already zeroed
    mov eax, [lba]
    call xfer
    mov ah, 0x42
    mov dl, [bootdrv]
    call diskio
    jc .ioerr
.write:
    mov eax, [lba]
    call xfer
    mov ah, 0x43
    xor al, al
    mov dl, [tgt]
    call diskio
    jc .ioerr
    inc dword [lba]
    dec word [remaining]
    jz .done
    mov ax, [lba]
    and ax, 0x1F
    jnz .copy
    mov al, '.'
    call putc
    jmp .copy
.done:
    mov si, msg_done
    call puts
    mov ah, 0x00
    int 0x16
    jmp 0xFFFF:0x0000               ; reboot
.nodisk:
    mov si, msg_nodisk
    call puts
.h: hlt
    jmp .h
.ioerr:
    mov si, msg_err
    call puts
.h2: hlt
    jmp .h2

xfer:                               ; 1 sector, LBA=EAX, buffer 0x5000:0000
    mov word [pkt+2], 1
    mov word [pkt+4], 0
    mov word [pkt+6], 0x5000
    mov [pkt+8], eax
    xor eax, eax
    mov [pkt+12], eax
    ret
diskio:                             ; AH=function, DL=drive
    mov si, pkt
    int 0x13
    ret
puts:
    lodsb
    test al, al
    jz .d
    mov ah, 0x0E
    int 0x10
    jmp puts
.d: ret
putc:
    mov ah, 0x0E
    int 0x10
    ret
hexbyte:                            ; AL -> "80"/"81"
    push eax
    push ebx
    mov bl, al
    shr al, 4
    call .nib
    mov al, bl
    call .nib
    pop ebx
    pop eax
    ret
.nib:
    and al, 0x0F
    cmp al, 9
    jbe .d
    add al, 0x27
.d:
    add al, '0'
    mov ah, 0x0E
    int 0x10
    ret

align 4
pkt:        times 16 db 0
lba:        dd 0
bootdrv:    db 0
tgt:        db 0x80
remaining:  dw 0

msg_inst:   db "Formatting hard disk 0x",0
msg_inst2:  db " and writing Newlyago 1.1.0 ",0
msg_done:   db 13,10,"Install complete! Remove the boot media and press a key to reboot.",13,10,0
msg_nodisk: db "No installable hard disk found.",13,10,0
msg_err:    db "Disk I/O error.",13,10,0
