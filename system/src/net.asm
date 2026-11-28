; ============================================================================
; Newlyago OS 1.2.0 - network stack
;   PCI scan -> RTL8139 (10/100) -> ARP -> IPv4 -> ICMP/UDP/DNS -> TCP -> HTTP
;   Polled driver (no IRQ), single TCP connection, static IPv4 config that
;   matches QEMU user-mode networking (10.0.2.15 / gw .2 / dns .3).
; ============================================================================
%define NIC_VENDOR  0x10EC
%define NIC_DEVICE  0x8139
; NOTE: the CPU runs with DS/ES base 0x10000, so the *offsets* below are
; physical - 0x10000.  The NIC DMAs from physical addresses, hence the _PHYS
; constants for the ring start register.
%define RX_RING_PHYS 0x30000
%define RX_RING     0x20000         ; 8 KiB + 16  (phys 0x30000)
%define TX_BUF      0x23800         ; 2 KiB       (phys 0x33800)
%define TX_BUF_PHYS 0x33800
%define FRAME_BUF   0x24000         ; 2 KiB       (phys 0x34000)
%define PKT_BUF     0x25000         ; 2 KiB       (phys 0x35000)
%define HTTP_BUF    0x28000         ; 24 KiB      (phys 0x38000)

%define TCP_FIN 0x01
%define TCP_SYN 0x02
%define TCP_RST 0x04
%define TCP_PSH 0x08
%define TCP_ACK 0x10

; ----------------------------------------------------------------------------
; port I/O
; ----------------------------------------------------------------------------
n_outb:                             ; AL=value, DX=port
    out dx, al
    ret
n_inb:                              ; DX=port -> AL
    in al, dx
    ret
n_outl:                             ; EAX=value, DX=port
    out dx, eax
    ret
n_inl:                              ; DX=port -> EAX
    in eax, dx
    ret

; ----------------------------------------------------------------------------
; PCI
; ----------------------------------------------------------------------------
pci_cfg_read:                       ; EAX = dev<<11 | reg  -> EAX
    or eax, 0x80000000
    mov dx, 0xCF8
    out dx, eax
    mov dx, 0xCFC
    in eax, dx
    ret

pci_cfg_write:                      ; EAX = dev<<11 | reg, EBX = value
    or eax, 0x80000000
    mov dx, 0xCF8
    out dx, eax
    mov dx, 0xCFC
    mov eax, ebx
    out dx, eax
    ret

ser_hexw:                           ; AX -> 4 hex digits on COM1
    pushad
    mov cx, 4
.l:
    rol ax, 4
    mov dl, al
    and dl, 0x0F
    cmp dl, 9
    jbe .n
    add dl, 0x27
.n:
    add dl, '0'
    push eax
    mov al, dl
    call serial_char
    pop eax
    dec cx
    jnz .l
    popad
    ret

; ----------------------------------------------------------------------------
; net_init -> CF=0 on success
; ----------------------------------------------------------------------------
net_init:
    pushad
    mov dword [net_up], 0
    xor ebx, ebx
.scan:
    cmp ebx, 32
    jae .fail
    mov eax, ebx
    shl eax, 11
    call pci_cfg_read
    cmp ax, NIC_VENDOR
    jne .next
    shr eax, 16
    cmp ax, NIC_DEVICE
    jne .next
    jmp .found
.next:
    inc ebx
    jmp .scan
.fail:
    popad
    stc
    ret
.found:
    mov [nic_dev], ebx
    ; BAR0 = I/O base
    mov eax, ebx
    shl eax, 11
    or eax, 0x10
    call pci_cfg_read
    and eax, 0xFFFC
    mov [nic_io], eax
    ; enable I/O + bus master
    mov eax, [nic_dev]
    shl eax, 11
    or eax, 0x04
    call pci_cfg_read
    mov ebx, eax
    or ebx, 0x0005
    mov eax, [nic_dev]
    shl eax, 11
    or eax, 0x04
    call pci_cfg_write

    ; MAC
    mov edx, [nic_io]
    xor ecx, ecx
.mac:
    mov dx, [nic_io]
    add dx, cx
    in al, dx
    mov [net_mac + ecx], al
    inc ecx
    cmp ecx, 6
    jb .mac

    ; reset
    mov dx, [nic_io]
    add dx, 0x37
    mov al, 0x10
    out dx, al
    mov ecx, 200000
.rst:
    dec ecx
    jnz .rst

    ; RX buffer + config
    mov dx, [nic_io]
    add dx, 0x30
    mov eax, RX_RING_PHYS
    out dx, eax
    add dx, 0x14                    ; 0x44 RCR
    mov eax, 0x0000000F
    out dx, eax
    sub dx, 0x04                    ; 0x40 TCR
    mov eax, 0x03000700
    out dx, eax
    sub dx, 0x04                    ; 0x3C IMR
    xor eax, eax
    out dx, eax
    add dx, 0x02                    ; 0x3E ISR
    mov al, 0xFF
    out dx, al
    mov dx, [nic_io]
    add dx, 0x38                    ; CAPR
    xor eax, eax
    out dx, eax
    mov dx, [nic_io]
    add dx, 0x37                    ; CR: RX|TX on
    mov al, 0x0C
    out dx, al

    ; zero the ARP cache
    mov dword [arp_ip], 0
    mov dword [net_up], 1
    mov dword [net_isn], 0x23456789
    popad
    clc
    ret

; ----------------------------------------------------------------------------
; eth_recv -> EAX = frame length copied to PKT_BUF (0 = nothing)
; ----------------------------------------------------------------------------
eth_recv:                           ; -> EAX = frame length in PKT_BUF (0 = none)
    pushad
    mov dx, [nic_io]
    add dx, 0x3E
    in ax, dx
    test al, 0x01
    jz .empty
.rok:
    mov ax, 0x0001
    out dx, ax                      ; clear RxOK (16-bit register)

    ; header at RX_RING + rx_ptr (4 bytes, ring may wrap)
    mov eax, [rx_ptr]
    and eax, 0x1FFF
    mov esi, RX_RING
    add esi, eax
    mov edi, rx_hdr
    mov ecx, 4
    mov ebx, RX_RING + 8192 + 16
.hcopy:
    mov al, [esi]
    mov [edi], al
    inc esi
    inc edi
    cmp esi, ebx
    jb .hnw
    mov esi, RX_RING
.hnw:
    loop .hcopy

    movzx ecx, word [rx_hdr + 2]    ; record length incl. CRC
    sub ecx, 4                      ; payload length
    jle .advance
    cmp ecx, 1600
    jbe .lenok
    mov ecx, 1600
.lenok:
    mov [rx_len], ecx
    ; payload starts right after the 4-byte header
    mov eax, [rx_ptr]
    add eax, 4
    mov esi, RX_RING
    add esi, eax
    mov edi, PKT_BUF
    mov ebx, RX_RING + 8192 + 16
.dcopy:
    mov al, [esi]
    mov [edi], al
    inc esi
    inc edi
    cmp esi, ebx
    jb .dnw
    mov esi, RX_RING
.dnw:
    dec ecx
    jnz .dcopy

.advance:
    mov eax, [rx_ptr]
    movzx ecx, word [rx_hdr + 2]
    add eax, ecx
    add eax, 4 + 3
    and eax, 0xFFFFFFFC
    and eax, 0x1FFF
    mov [rx_ptr], eax
    ; driver-visible CAPR is 16 less than the internal ring pointer
    sub eax, 16
    and eax, 0x1FFF
    mov dx, [nic_io]
    add dx, 0x38
    out dx, ax
    popad
    mov eax, [rx_len]
    ret
.empty:
    popad
    xor eax, eax
    ret

; ----------------------------------------------------------------------------
; frame_begin: broadcast/arp_mac as destination, our MAC as source, type 0x0800
; ----------------------------------------------------------------------------
frame_begin_ip:
    pushad
    mov edi, FRAME_BUF
    mov esi, arp_mac
    mov ecx, 6
.c1:
    mov al, [esi]
    stosb
    inc esi
    loop .c1
    mov esi, net_mac
    mov ecx, 6
.c2:
    mov al, [esi]
    stosb
    inc esi
    loop .c2
    mov ax, 0x0008
    stosw
    popad
    ret

frame_begin_arp:
    pushad
    mov edi, FRAME_BUF
    mov esi, bcast_mac
    mov ecx, 6
.c1:
    mov al, [esi]
    stosb
    inc esi
    loop .c1
    mov esi, net_mac
    mov ecx, 6
.c2:
    mov al, [esi]
    stosb
    inc esi
    loop .c2
    mov ax, 0x0608
    stosw
    popad
    ret

; frame_send: ECX = total frame length
frame_send:
    pushad
    mov edi, TX_BUF
    mov esi, FRAME_BUF
    mov ecx, [frame_len]
    rep movsb
    ; transmit descriptors are used round-robin (0..3)
    mov ecx, [tx_idx]
    mov edx, [nic_io]
    mov eax, ecx
    shl eax, 2
    add dx, ax
    add dx, 0x20                    ; TSAD[i]
    mov eax, TX_BUF_PHYS            ; the NIC DMAs from the physical address
    out dx, eax
    mov eax, [frame_len]            ; bit 13 (host owns) must stay 0
    mov edx, [nic_io]
    mov ecx, [tx_idx]
    shl ecx, 2
    add dx, cx
    add dx, 0x10                    ; TSD[i]
    out dx, eax
    mov eax, [tx_idx]
    inc eax
    and eax, 3
    mov [tx_idx], eax
    mov ecx, 500000
.w:
    mov dx, [nic_io]
    add dx, 0x10
    in eax, dx
    test eax, 0x8000
    jnz .d
    dec ecx
    jnz .w
.d:
    popad
    ret

; ----------------------------------------------------------------------------
; arp_resolve: EAX = target IP -> CF=0, arp_mac filled
; ----------------------------------------------------------------------------
arp_resolve:
    pushad
    mov [arp_target], eax
    cmp eax, [arp_ip]
    je .ok
    ; build request (own buffer: ip_send calls us with ip_buf in use)
    mov edi, arp_pkt
    mov ax, 0x0100
    stosw                           ; htype 1
    mov ax, 0x0008
    stosw                           ; ptype 0x0800
    mov al, 6
    stosb
    mov al, 4
    stosb
    mov ax, 0x0100
    stosw                           ; opcode 1
    mov esi, net_mac
    mov ecx, 6
.s1:
    mov al, [esi]
    stosb
    inc esi
    loop .s1
    mov eax, [net_ip]
    stosd                           ; sender protocol address
    xor eax, eax
    stosd                           ; target hardware address (6 bytes)
    stosw
    mov eax, [arp_target]
    stosd                           ; target protocol address
    ; wrap in ethernet
    call frame_begin_arp
    mov esi, arp_pkt
    mov edi, FRAME_BUF + 14
    mov ecx, 28
    rep movsb
    mov dword [frame_len], 42
    call frame_send
    ; wait for the reply
    mov ebx, 0
.wait:
    call eth_recv
    test eax, eax
    jz .next
    cmp word [PKT_BUF + 12], 0x0608
    jne .next
    cmp word [PKT_BUF + 20], 0x0200    ; ARP opcode 2 in network byte order
    jne .next
    mov eax, [PKT_BUF + 28]
    cmp eax, [arp_target]
    jne .next
    mov esi, PKT_BUF + 22
    mov edi, arp_mac
    mov ecx, 6
.cp:
    mov al, [esi]
    stosb
    inc esi
    loop .cp
    mov eax, [arp_target]
    mov [arp_ip], eax
    popad
    clc
    ret
.next:
    inc ebx
    cmp ebx, 500
    jae .fail
    call net_delay
    jmp .wait
.fail:
    popad
    stc
    ret
.ok:
    popad
    clc
    ret

net_delay:
    push ecx
    mov ecx, 30000
.l:
    dec ecx
    jnz .l
    pop ecx
    ret

; ----------------------------------------------------------------------------
; checksum: ESI=buffer, ECX=length -> AX
; ----------------------------------------------------------------------------
csum:
    push ecx
    push esi
    xor eax, eax
.l:
    cmp ecx, 2
    jb .tail
    movzx edx, word [esi]
    add eax, edx
    adc eax, 0
    add esi, 2
    sub ecx, 2
    jmp .l
.tail:
    test ecx, ecx
    jz .fold
    movzx edx, byte [esi]
    add eax, edx
.fold:
    mov edx, eax
    shr edx, 16
    and eax, 0xFFFF
    add eax, edx
    adc eax, 0
    mov edx, eax
    shr edx, 16
    and eax, 0xFFFF
    add eax, edx
    not ax
    pop esi
    pop ecx
    ret

; ----------------------------------------------------------------------------
; ip_send: CL=protocol, EDX=payload length, payload already at ip_buf+20
;          EAX=destination IP
; ----------------------------------------------------------------------------
ip_send:
    pushad
    mov [ip_dst], eax
    mov [ip_proto], cl
    mov [ip_len], edx
    ; resolve the next hop first
    cmp eax, [arp_ip]
    je .mac_ok
    call arp_resolve
.mac_ok:
    ; header at ip_buf
    mov byte [ip_buf + 0], 0x45
    mov byte [ip_buf + 1], 0
    mov eax, edx
    add eax, 20
    mov [ip_buf + 2], ah
    mov [ip_buf + 3], al
    mov ax, [ip_id]
    inc word [ip_id]
    mov [ip_buf + 4], ah
    mov [ip_buf + 5], al
    mov word [ip_buf + 6], 0
    mov byte [ip_buf + 8], 64
    mov al, [ip_proto]
    mov [ip_buf + 9], al
    mov word [ip_buf + 10], 0
    mov eax, [net_ip]
    mov [ip_buf + 12], eax
    mov eax, [ip_dst]
    mov [ip_buf + 16], eax
    mov esi, ip_buf
    mov ecx, 20
    call csum
    mov [ip_buf + 10], ax
    ; copy into frame and send
    call frame_begin_ip
    mov esi, ip_buf
    mov edi, FRAME_BUF + 14
    mov ecx, [ip_len]
    add ecx, 20
    mov [frame_len], ecx
    add dword [frame_len], 14
    rep movsb
    call frame_send
    popad
    ret

; ----------------------------------------------------------------------------
; icmp_ping: EAX = ip -> CF=0 if echoed
; ----------------------------------------------------------------------------
icmp_ping:
    pushad
    mov [ping_ip], eax
    call arp_resolve
    jc .fail
    ; build ICMP at ip_buf+20
    mov byte [ip_buf + 20], 8
    mov byte [ip_buf + 21], 0
    mov word [ip_buf + 22], 0
    mov word [ip_buf + 24], 0x4142
    mov ax, [ip_id]
    mov [ip_buf + 26], ax
    mov esi, ping_payload
    lea edi, [ip_buf + 28]
    mov ecx, 16
.pc:
    mov al, [esi]
    stosb
    inc esi
    loop .pc
    mov esi, ip_buf + 20
    mov ecx, 24
    call csum
    mov [ip_buf + 22], ax
    mov eax, [ping_ip]
    mov cl, 1
    mov edx, 24
    call ip_send
    ; wait for the echo
    mov ebx, 0
.wait:
    call eth_recv
    test eax, eax
    jz .next
    cmp word [PKT_BUF + 12], 0x0008
    jne .next
    cmp byte [PKT_BUF + 23], 1
    jne .next
    cmp byte [PKT_BUF + 34], 0
    jne .next
    mov eax, [PKT_BUF + 26]
    cmp eax, [ping_ip]
    jne .next
    popad
    clc
    ret
.next:
    inc ebx
    cmp ebx, 500
    jae .fail
    call net_delay
    jmp .wait
.fail:
    popad
    stc
    ret

; ----------------------------------------------------------------------------
; udp_send: EAX=dst ip, CX=dst port, DX=src port, ESI=data, EBX=len
; ----------------------------------------------------------------------------
udp_send:
    pushad
    mov [udp_dst], eax
    mov [udp_dport], cx
    mov [udp_sport], dx
    mov [udp_len], ebx
    mov edi, ip_buf + 20
    mov ax, [udp_sport]
    xchg al, ah
    stosw
    mov ax, [udp_dport]
    xchg al, ah
    stosw
    mov eax, ebx
    add eax, 8
    xchg al, ah
    stosw
    mov word [edi], 0
    add edi, 2
    mov ecx, ebx
    rep movsb
    mov eax, [udp_dst]
    mov cl, 17
    mov edx, [udp_len]
    add edx, 8
    call ip_send
    popad
    ret

; ----------------------------------------------------------------------------
; dns_resolve: ESI = hostname -> EAX = IP (CF=1 on failure)
; ----------------------------------------------------------------------------
dns_resolve:
    pushad
    mov [dns_name], esi
    ; header
    mov edi, dns_buf
    mov ax, 0x3412
    stosw                           ; id (big endian 0x1234)
    mov ax, 0x0001                  ; flags: RD set -> bytes 01 00
    stosw
    mov ax, 0x0100                  ; qdcount 1 -> bytes 00 01
    stosw
    xor eax, eax
    stosw                           ; ancount
    stosw                           ; nscount
    stosw                           ; arcount
    ; qname
    mov esi, [dns_name]
    mov ebx, edi                    ; length byte position
    inc edi
.loop:
    mov al, [esi]
    test al, al
    jz .fin
    cmp al, '.'
    je .dot
    mov [edi], al
    inc edi
    inc esi
    jmp .loop
.dot:
    mov eax, edi
    sub eax, ebx
    dec eax
    mov [ebx], al
    mov ebx, edi
    inc edi
    inc esi
    jmp .loop
.fin:
    mov eax, edi
    sub eax, ebx
    dec eax
    mov [ebx], al
    mov byte [edi], 0
    inc edi
    mov ax, 0x0100                  ; qtype A -> bytes 00 01
    stosw
    mov ax, 0x0100                  ; qclass IN
    stosw
    mov ebx, edi
    sub ebx, dns_buf
    ; send
    mov eax, [net_dns]
    mov cx, 53
    mov dx, 1024
    mov esi, dns_buf
    call udp_send
    ; wait for the answer
    mov ebp, 0
.wait:
    call eth_recv
    test eax, eax
    jz .next
    cmp word [PKT_BUF + 12], 0x0008
    jne .next
    cmp byte [PKT_BUF + 23], 17
    jne .next
    cmp word [PKT_BUF + 34], 0x3500
    jne .next
    mov esi, PKT_BUF + 42           ; DNS message
    mov ax, [esi + 6]
    xchg al, ah
    test ax, ax                     ; ancount
    jz .next
    lea edi, [esi + 12]
    ; skip question name
    call dns_skip_name
    add edi, 4                      ; qtype + qclass
    ; first answer
    call dns_skip_name
    mov ax, [edi]                   ; type
    xchg al, ah
    cmp ax, 1
    jne .next
    add edi, 10                     ; type,class,ttl,rdlen
    mov eax, [edi]
    mov [dns_result], eax
    popad
    mov eax, [dns_result]
    clc
    ret
.next:
    inc ebp
    cmp ebp, 500
    jae .fail
    call net_delay
    jmp .wait
.fail:
    popad
    stc
    ret

; advance EDI past a DNS name (handles compression pointers)
dns_skip_name:
    mov al, [edi]
    test al, al
    jz .zero
    mov ah, al
    and ah, 0xC0
    cmp ah, 0xC0
    je .ptr
    movzx eax, al
    add edi, eax
    inc edi
    jmp dns_skip_name
.zero:
    inc edi
    ret
.ptr:
    add edi, 2
    ret

; ----------------------------------------------------------------------------
; TCP: one connection, polled
; ----------------------------------------------------------------------------
; tcp_connect: EAX = ip, CX = port -> CF=0
tcp_connect:
    pushad
    mov [tcp_ip], eax
    mov [tcp_dport], cx
    mov word [tcp_sport], 50000
    mov eax, [net_isn]
    add dword [net_isn], 0x10000
    mov [tcp_snd], eax              ; isn
    mov dword [tcp_rcv], 0
    mov byte [tcp_state], 1         ; SYN_SENT
    mov al, TCP_SYN
    call tcp_build
    call tcp_send_seg
    inc dword [tcp_snd]
    ; wait for SYN+ACK
    mov ebp, 0
.wait:
    call eth_recv
    test eax, eax
    jz .next
    call tcp_match
    jc .next
    mov al, [tcp_rx_flags]
    and al, 0x12
    cmp al, 0x12
    jne .next
    mov eax, [tcp_rx_seq]
    inc eax
    mov [tcp_rcv], eax
    mov byte [tcp_state], 2         ; ESTABLISHED
    mov al, TCP_ACK
    call tcp_build
    call tcp_send_seg
    popad
    clc
    ret
.next:
    inc ebp
    cmp ebp, 600
    jae .fail
    call net_delay
    jmp .wait
.fail:
    popad
    stc
    ret

; tcp_match: check that the received packet is from our peer and port
tcp_match:
    pushad
    cmp word [PKT_BUF + 12], 0x0008
    jne .no
    cmp byte [PKT_BUF + 23], 6
    jne .no
    mov eax, [PKT_BUF + 26]
    cmp eax, [tcp_ip]
    jne .no
    mov ax, [PKT_BUF + 34]          ; tcp src port
    xchg al, ah
    cmp ax, [tcp_dport]
    jne .no
    mov ax, [PKT_BUF + 36]          ; tcp dst port
    xchg al, ah
    cmp ax, [tcp_sport]
    jne .no
    ; capture seq/flags
    mov eax, [PKT_BUF + 38]
    xchg eax, eax
    bswap eax
    mov [tcp_rx_seq], eax
    mov al, [PKT_BUF + 47]
    mov [tcp_rx_flags], al
    ; payload length = ip total length - 20 - 20
    movzx eax, word [PKT_BUF + 16]
    xchg al, ah
    sub eax, 40
    mov [tcp_rx_len], eax
    popad
    clc
    ret
.no:
    popad
    stc
    ret

; tcp_build: AL = flags; payload at tcp_data, length tcp_dlen
tcp_build:
    pushad
    mov [tcp_flags], al
    mov edi, ip_buf + 20
    mov ax, [tcp_sport]
    xchg al, ah
    stosw
    mov ax, [tcp_dport]
    xchg al, ah
    stosw
    mov eax, [tcp_snd]
    bswap eax
    stosd
    mov eax, [tcp_rcv]
    bswap eax
    stosd
    mov al, 0x50                    ; data offset 5, reserved
    stosb
    mov al, [tcp_flags]
    stosb
    mov ax, 0x2000                  ; window 8192
    xchg al, ah
    stosw
    mov word [edi], 0               ; checksum
    add edi, 2
    mov word [edi], 0               ; urgent
    add edi, 2
    ; payload
    mov esi, tcp_data
    mov ecx, [tcp_dlen]
    rep movsb
    ; checksum over pseudo header + tcp segment
    mov eax, [net_ip]
    mov [pseudo], eax
    mov eax, [tcp_ip]
    mov [pseudo + 4], eax
    mov byte [pseudo + 8], 0
    mov byte [pseudo + 9], 6
    mov eax, [tcp_dlen]
    add eax, 20
    xchg al, ah
    mov [pseudo + 10], ax
    mov esi, pseudo
    mov ecx, 12
    call csum_partial
    mov [csum_acc], eax
    mov esi, ip_buf + 20
    mov ecx, [tcp_dlen]
    add ecx, 20
    call csum_partial2              ; adds to [csum_acc], returns AX
    mov [ip_buf + 36], ax           ; checksum field offset 16 within tcp
    popad
    ret

; csum_partial: ESI/ECX -> EAX (unfolded sum, started from 0)
csum_partial:
    xor eax, eax
.l:
    cmp ecx, 2
    jb .t
    movzx edx, word [esi]
    add eax, edx
    adc eax, 0
    add esi, 2
    sub ecx, 2
    jmp .l
.t:
    test ecx, ecx
    jz .d
    movzx edx, byte [esi]
    add eax, edx
.d:
    ret

; csum_partial2: add ESI/ECX to [csum_acc] and fold -> AX
csum_partial2:
    push ebx
    mov ebx, eax
    mov eax, [csum_acc]
.l:
    cmp ecx, 2
    jb .t
    movzx edx, word [esi]
    add eax, edx
    adc eax, 0
    add esi, 2
    sub ecx, 2
    jmp .l
.t:
    test ecx, ecx
    jz .fold
    movzx edx, byte [esi]
    add eax, edx
.fold:
    mov edx, eax
    shr edx, 16
    and eax, 0xFFFF
    add eax, edx
    adc eax, 0
    mov edx, eax
    shr edx, 16
    and eax, 0xFFFF
    add eax, edx
    not ax
    pop ebx
    ret

; tcp_send_seg: send the segment built in ip_buf+20
tcp_send_seg:
    pushad
    mov eax, [tcp_ip]
    mov cl, 6
    mov edx, [tcp_dlen]
    add edx, 20
    call ip_send
    popad
    ret

; tcp_write: ESI=data, ECX=len
tcp_write:
    pushad
    mov [tcp_dlen], ecx
    mov edi, tcp_data
    rep movsb
    mov al, TCP_PSH | TCP_ACK
    call tcp_build
    call tcp_send_seg
    mov eax, [tcp_dlen]
    add [tcp_snd], eax
    popad
    ret

; tcp_read: EDI=buffer, EBX=max -> EAX=bytes (0 = closed/timeout)
tcp_read:
    pushad
    mov [read_buf], edi
    mov [read_max], ebx
    mov dword [read_got], 0
    mov ebp, 0
.wait:
    call eth_recv
    test eax, eax
    jz .next
    call tcp_match
    jc .next
    mov eax, [tcp_rx_len]
    test eax, eax
    jz .fin
    ; copy payload
    mov esi, PKT_BUF + 54
    mov edi, [read_buf]
    mov ecx, eax
    cmp ecx, [read_max]
    jbe .ok
    mov ecx, [read_max]
.ok:
    mov [read_got], ecx
    rep movsb
    ; advance receive sequence and ACK
    mov eax, [tcp_rx_seq]
    add eax, [read_got]
    mov [tcp_rcv], eax
    mov dword [tcp_dlen], 0
    mov al, TCP_ACK
    call tcp_build
    call tcp_send_seg
    popad
    mov eax, [read_got]
    ret
.fin:
    mov al, [tcp_rx_flags]
    test al, TCP_FIN
    jz .next
    mov eax, [tcp_rx_seq]
    inc eax
    mov [tcp_rcv], eax
    mov byte [tcp_state], 4         ; CLOSE_WAIT
    mov dword [tcp_dlen], 0
    mov al, TCP_ACK
    call tcp_build
    call tcp_send_seg
    popad
    xor eax, eax
    ret
.next:
    inc ebp
    cmp ebp, 400
    jae .timeout
    call net_delay
    jmp .wait
.timeout:
    popad
    xor eax, eax
    ret

; ----------------------------------------------------------------------------
; http_get: ESI=host, EDI=path -> EAX=body length (0 = failed), body in HTTP_BUF
; ----------------------------------------------------------------------------
http_get:
    pushad
    mov [http_host], esi
    mov [http_path], edi
    call dns_resolve
    jc .fail
    mov [http_ip], eax
    mov ecx, 80
    mov eax, [http_ip]
    call tcp_connect
    jc .fail
    ; request
    mov edi, http_req
    mov esi, str_get
    call strcpy_asc
    mov esi, [http_path]
    call strcpy_asc
    mov esi, str_http10
    call strcpy_asc
    mov esi, str_host
    call strcpy_asc
    mov esi, [http_host]
    call strcpy_asc
    mov esi, str_crlf2
    call strcpy_asc
    ; send
    mov esi, http_req
    mov ecx, edi
    sub ecx, http_req
    call tcp_write
    ; receive
    mov dword [http_len], 0
    mov ebp, 0
.rx:
    mov edi, HTTP_BUF
    add edi, [http_len]
    mov ebx, 1024
    call tcp_read
    test eax, eax
    jz .done
    add [http_len], eax
    cmp dword [http_len], 20000
    jae .done
    jmp .rx
.done:
    popad
    mov eax, [http_len]
    ret
.fail:
    popad
    xor eax, eax
    ret

; copy ASCIIZ from ESI to EDI (EDI advanced)
strcpy_asc:
    mov al, [esi]
    test al, al
    jz .d
    mov [edi], al
    inc edi
    inc esi
    jmp strcpy_asc
.d:
    ret

; ----------------------------------------------------------------------------
; data
; ----------------------------------------------------------------------------
net_up:        dd 0
rx_ptr:        dd 0
rx_polls:      dd 0
tx_idx:        dd 0
nic_dev:       dd 0
nic_io:        dd 0
net_mac:       times 6 db 0
net_ip:        dd 0x0F02000A
net_mask:      dd 0x00FFFFFF
net_gw:        dd 0x0202000A
net_dns:       dd 0x0302000A
net_isn:       dd 0
rx_capr:       dd 0
rx_len:        dd 0
rx_hdr:        times 8 db 0
frame_len:     dd 0
arp_target:    dd 0
arp_ip:        dd 0
arp_mac:       times 6 db 0
bcast_mac:     db 0xFF,0xFF,0xFF,0xFF,0xFF,0xFF
ip_id:         dw 0x4000
ip_dst:        dd 0
ip_proto:      db 0
ip_len:        dd 0
udp_dst:       dd 0
udp_dport:     dw 0
udp_sport:     dw 0
udp_len:       dd 0
dns_name:      dd 0
dns_result:    dd 0
ping_ip:       dd 0
ping_payload:  db "Newlyago-ping-01",0
tcp_ip:        dd 0
tcp_dport:     dw 0
tcp_sport:     dw 0
tcp_snd:       dd 0
tcp_rcv:       dd 0
tcp_dlen:      dd 0
tcp_flags:     db 0
tcp_state:     db 0
tcp_rx_seq:    dd 0
tcp_rx_flags:  db 0
tcp_rx_len:    dd 0
read_buf:      dd 0
read_max:      dd 0
read_got:      dd 0
csum_acc:      dd 0
http_host:     dd 0
http_path:     dd 0
http_ip:       dd 0
http_len:      dd 0
pseudo:        times 12 db 0
arp_pkt:       times 64 db 0
ip_buf:        times 1600 db 0
dns_buf:       times 512 db 0
tcp_data:      times 1200 db 0
http_req:      times 512 db 0
str_get:       db "GET ",0
str_http10:    db " HTTP/1.0",13,10,0
str_host:      db "Host: ",0
str_crlf2:     db 13,10,13,10,0
