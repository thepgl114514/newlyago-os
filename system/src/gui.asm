; ============================================================================
; Newlyago OS 2.2.1 - graphics driver + simple desktop
;   VBE linear framebuffer 640x480x16 (5-6-5)
;   windows: Browser (URL bar + page) and New Super Notes (highlight + RUN)
;   software mouse pointer
; ============================================================================
%define C_BLACK   0x0000
%define C_WHITE   0xFFFF
%define C_DESK    0x18C3
%define C_PANEL   0xE71C
%define C_TITLE   0x0210
%define C_TITLE2  0x031F
%define C_TEXT    0x0000
%define C_GRAY    0x8410
%define C_LGRAY   0xCE79
%define C_BLUE    0x0339
%define C_GREEN   0x0640
%define C_RED     0xC800
%define C_YELL    0xC600

%define WIN_BX     16
%define WIN_BY     40
%define WIN_BW     372
%define WIN_BH     396
%define WIN_NX     404
%define WIN_NY     40
%define WIN_NW     220
%define WIN_NH     396

; ----------------------------------------------------------------------------
; primitives
; ----------------------------------------------------------------------------
gfx_pixel:                          ; EDI=x, ESI=y, DX=colour
    push eax
    push ecx
    mov eax, [fb_pitch]
    imul eax, esi
    mov ecx, edi
    shl ecx, 1
    add eax, ecx
    add eax, [fb_base]
    mov [eax], dx
    pop ecx
    pop eax
    ret

gfx_get:                            ; EDI=x, ESI=y -> DX
    push eax
    push ecx
    mov eax, [fb_pitch]
    imul eax, esi
    mov ecx, edi
    shl ecx, 1
    add eax, ecx
    add eax, [fb_base]
    mov dx, [eax]
    pop ecx
    pop eax
    ret

gfx_fill:                           ; EDI=x, ESI=y, ECX=w, EBX=h, DX=colour
    pushad
    test ecx, ecx
    jle .done
    test ebx, ebx
    jle .done
    mov [gf_x], edi
    mov [gf_y], esi
    mov [gf_w], ecx
    mov [gf_h], ebx
    mov [gf_c], dx
.row:
    mov esi, [gf_y]
    mov edi, [gf_x]
    mov ecx, [gf_w]
    mov dx, [gf_c]
.col:
    call gfx_pixel
    inc edi
    dec ecx
    jnz .col
    inc dword [gf_y]
    dec dword [gf_h]
    jnz .row
.done:
    popad
    ret

gfx_frame:                          ; EDI,ESI,ECX,EBX border only, DX
    pushad
    call gfx_fill
    popad
    ret

gfx_char:                           ; AL=char, EDI=x, ESI=y, EDX=fg, EBX=bg
    pushad
    mov [gc_fg], dx
    mov [gc_bg], bx
    mov [gc_x], edi
    movzx eax, al
    shl eax, 4
    add eax, font_rom
    mov [gc_ptr], eax
    mov [gc_y], esi
    mov ecx, 16
.row:
    push ecx
    mov ebp, [gc_ptr]
    movzx eax, byte [ebp]
    inc ebp
    mov [gc_ptr], ebp
    mov ecx, 8
    mov esi, [gc_y]
    mov edi, [gc_x]
.bit:
    shl al, 1
    jc .fg
    mov dx, [gc_bg]
    jmp .put
.fg:
    mov dx, [gc_fg]
.put:
    push eax
    call gfx_pixel
    pop eax
    inc edi
    dec ecx
    jnz .bit
    inc dword [gc_y]
    pop ecx
    dec ecx
    jnz .row
    popad
    ret

gfx_text:                           ; ESI=str, EDI=x, EBP=y, EDX=fg, EBX=bg
    pushad
.again:
    lodsb
    test al, al
    jz .done
    push esi
    push edi
    mov esi, ebp
    call gfx_char
    pop edi
    pop esi
    add edi, 8
    jmp .again
.done:
    popad
    ret

; ----------------------------------------------------------------------------
; desktop
; ----------------------------------------------------------------------------
gui_clear:
    pushad
    xor edi, edi
    xor esi, esi
    mov ecx, [fb_w]
    mov ebx, [fb_h]
    mov dx, C_DESK
    call gfx_fill
    popad
    ret

gui_chrome:
    pushad
    ; top bar
    xor edi, edi
    xor esi, esi
    mov ecx, [fb_w]
    mov ebx, 22
    mov dx, C_TITLE
    call gfx_fill
    mov esi, str_title
    mov edi, 8
    mov ebp, 3
    mov edx, C_WHITE
    mov ebx, C_TITLE
    call gfx_text
    mov esi, str_hint
    mov edi, 330
    mov ebp, 3
    mov edx, C_LGRAY
    mov ebx, C_TITLE
    call gfx_text
    ; bottom bar
    xor edi, edi
    mov esi, [fb_h]
    sub esi, 22
    mov ecx, [fb_w]
    mov ebx, 22
    mov dx, C_TITLE
    call gfx_fill
    mov esi, str_status
    mov edi, 8
    mov ebp, [fb_h]
    sub ebp, 19
    mov edx, C_LGRAY
    mov ebx, C_TITLE
    call gfx_text
    popad
    ret

win_frame:                          ; EDI=x, ESI=y, ECX=w, EBX=h, EBP=title
    pushad
    mov [wf_x], edi
    mov [wf_y], esi
    mov [wf_w], ecx
    mov [wf_h], ebx
    mov [wf_title], ebp
    mov dx, C_PANEL
    call gfx_fill
    ; title bar
    mov edi, [wf_x]
    mov esi, [wf_y]
    mov ecx, [wf_w]
    mov ebx, 18
    mov dx, C_TITLE2
    call gfx_fill
    mov esi, [wf_title]
    mov edi, [wf_x]
    add edi, 6
    mov ebp, [wf_y]
    add ebp, 2
    mov edx, C_WHITE
    mov ebx, C_TITLE2
    call gfx_text
    popad
    ret

; ----------------------------------------------------------------------------
; browser window
; ----------------------------------------------------------------------------
browser_draw:
    pushad
    mov edi, WIN_BX
    mov esi, WIN_BY
    mov ecx, WIN_BW
    mov ebx, WIN_BH
    mov ebp, str_btitle
    call win_frame

    ; URL field
    mov edi, WIN_BX + 8
    mov esi, WIN_BY + 26
    mov ecx, WIN_BW - 16
    mov ebx, 20
    mov dx, C_WHITE
    call gfx_fill
    mov edi, WIN_BX + 8
    mov esi, WIN_BY + 26
    mov ecx, WIN_BW - 16
    mov bx, 1
    mov dx, C_GRAY
    call gfx_fill

    mov esi, str_urlprefix
    mov edi, WIN_BX + 12
    mov ebp, WIN_BY + 29
    mov edx, C_GRAY
    mov ebx, C_WHITE
    call gfx_text
    mov esi, url_buf
    mov edi, WIN_BX + 12 + 48
    mov ebp, WIN_BY + 29
    mov edx, C_TEXT
    mov ebx, C_WHITE
    call gfx_text

    ; content area
    mov edi, WIN_BX + 8
    mov esi, WIN_BY + 52
    mov ecx, WIN_BW - 16
    mov ebx, WIN_BH - 62
    mov dx, C_WHITE
    call gfx_fill
    call browser_render
    popad
    ret

browser_render:
    pushad
    mov esi, http_view
    mov edi, WIN_BX + 10
    mov ebp, WIN_BY + 55
    mov dword [wrap_col], 0
.loop:
    lodsb
    test al, al
    jz .done
    cmp al, 13
    je .loop
    cmp al, 10
    je .nl
    cmp al, 32
    jb .loop
    push esi
    mov esi, ebp
    mov edx, C_TEXT
    mov ebx, C_WHITE
    call gfx_char
    pop esi
    add edi, 8
    inc dword [wrap_col]
    cmp dword [wrap_col], 43
    jb .loop
.nl:
    mov dword [wrap_col], 0
    mov edi, WIN_BX + 10
    add ebp, 16
    cmp ebp, WIN_BY + WIN_BH - 24
    jb .loop
.done:
    popad
    ret

; ----------------------------------------------------------------------------
; notes window
; ----------------------------------------------------------------------------
notes_draw:
    pushad
    mov edi, WIN_NX
    mov esi, WIN_NY
    mov ecx, WIN_NW
    mov ebx, WIN_NH
    mov ebp, str_ntitle
    call win_frame

    ; RUN button
    mov edi, WIN_NX + 8
    mov esi, WIN_NY + 24
    mov ecx, 56
    mov ebx, 18
    mov dx, C_LGRAY
    call gfx_fill
    mov edi, WIN_NX + 8
    mov esi, WIN_NY + 24
    mov ecx, 56
    mov bx, 1
    mov dx, C_GRAY
    call gfx_fill
    mov esi, str_run
    mov edi, WIN_NX + 22
    mov ebp, WIN_NY + 25
    mov edx, C_TEXT
    mov ebx, C_LGRAY
    call gfx_text

    ; editor
    mov edi, WIN_NX + 8
    mov esi, WIN_NY + 48
    mov ecx, WIN_NW - 16
    mov ebx, 210
    mov dx, C_WHITE
    call gfx_fill
    call notes_render

    ; output pane
    mov edi, WIN_NX + 8
    mov esi, WIN_NY + 268
    mov ecx, WIN_NW - 16
    mov ebx, WIN_NH - 276
    mov dx, C_BLACK
    call gfx_fill
    mov esi, str_output
    mov edi, WIN_NX + 10
    mov ebp, WIN_NY + 270
    mov edx, C_LGRAY
    mov ebx, C_BLACK
    call gfx_text
    call render_out
    popad
    ret

render_out:
    pushad
    mov esi, out_buf
    mov edi, WIN_NX + 10
    mov ebp, WIN_NY + 288
    mov edx, C_GREEN
    mov ebx, C_BLACK
    xor ecx, ecx
.l:
    lodsb
    test al, al
    jz .done
    cmp al, 10
    je .nl
    push esi
    push ecx
    mov esi, ebp
    call gfx_char
    pop ecx
    pop esi
    add edi, 8
    inc ecx
    cmp ecx, 22
    jb .l
.nl:
    xor ecx, ecx
    mov edi, WIN_NX + 10
    add ebp, 14
    cmp ebp, WIN_NY + WIN_NH - 18
    jb .l
.done:
    popad
    ret

; draw the note with per-line keyword colouring
notes_render:
    pushad
    mov dword [nr_i], 0
    mov dword [nr_row], 0
.loop:
    cmp dword [nr_row], 12
    jae .caret
    mov eax, [nr_i]
    cmp eax, [note_len]
    jae .caret
    movzx eax, byte [note_buf + eax]
    test al, al
    jz .caret
    ; start of line: pick a colour by keyword
    call nr_line_colour
    ; draw up to 24 characters of this line
    mov dword [nr_col], 0
.char:
    mov eax, [nr_i]
    cmp eax, [note_len]
    jae .caret
    movzx eax, byte [note_buf + eax]
    test al, al
    jz .caret
    cmp al, 10
    je .eol
    cmp al, 13
    je .skip
    cmp dword [nr_col], 24
    jae .skip
    push eax
    mov edi, WIN_NX + 10
    mov ecx, [nr_col]
    shl ecx, 3
    add edi, ecx
    mov esi, WIN_NY + 51
    mov ecx, [nr_row]
    shl ecx, 4
    add esi, ecx
    mov edx, [nr_colour]
    mov ebx, C_WHITE
    call gfx_char
    pop eax
    inc dword [nr_col]
.skip:
    inc dword [nr_i]
    jmp .char
.eol:
    inc dword [nr_i]
    inc dword [nr_row]
    jmp .loop
.caret:
    mov edi, WIN_NX + 10
    mov eax, [caret_x]
    shl eax, 3
    add edi, eax
    mov esi, WIN_NY + 51
    mov eax, [caret_y]
    shl eax, 4
    add esi, eax
    mov ecx, 1
    mov ebx, 14
    mov dx, C_BLUE
    call gfx_fill
    popad
    ret

; colour of the line starting at note_buf[nr_i]
nr_line_colour:
    pushad
    mov edx, C_TEXT
    mov eax, [nr_i]
    movzx ecx, byte [note_buf + eax]
    cmp cl, 'p'
    jne .l1
    mov edx, C_BLUE
    jmp .d
.l1:
    cmp cl, 'l'
    jne .l2
    mov edx, C_GREEN
    jmp .d
.l2:
    cmp cl, '"'
    jne .d
    mov edx, C_RED
.d:
    mov [nr_colour], edx
    popad
    ret

; ----------------------------------------------------------------------------
; mouse pointer (12x16 arrow)
; ----------------------------------------------------------------------------
cursor_draw:
    pushad
    ; save under
    mov dword [cs_row], 0
.srow:
    cmp dword [cs_row], 16
    jae .paint
    mov dword [cs_col], 0
.scol:
    cmp dword [cs_col], 12
    jae .snext
    mov edi, [gui_mx]
    add edi, [cs_col]
    mov esi, [gui_my]
    add esi, [cs_row]
    call gfx_get
    mov eax, [cs_row]
    imul eax, 24
    mov ecx, [cs_col]
    shl ecx, 1
    add eax, ecx
    mov [cursor_save + eax], dx
    inc dword [cs_col]
    jmp .scol
.snext:
    inc dword [cs_row]
    jmp .srow
.paint:
    mov dword [cs_row], 0
.prow:
    cmp dword [cs_row], 16
    jae .done
    mov eax, [cs_row]
    movzx ebx, word [cursor_bmp + eax*2]
    mov dword [cs_col], 0
.pbit:
    cmp dword [cs_col], 12
    jae .pnext
    test bx, 0x8000
    jz .pskip
    mov edi, [gui_mx]
    add edi, [cs_col]
    mov esi, [gui_my]
    add esi, [cs_row]
    mov dx, C_BLACK
    call gfx_pixel
.pskip:
    shl bx, 1
    inc dword [cs_col]
    jmp .pbit
.pnext:
    inc dword [cs_row]
    jmp .prow
.done:
    popad
    ret

cursor_restore:
    pushad
    mov dword [cs_row], 0
.row:
    cmp dword [cs_row], 16
    jae .done
    mov dword [cs_col], 0
.col:
    cmp dword [cs_col], 12
    jae .next
    mov eax, [cs_row]
    imul eax, 24
    mov ecx, [cs_col]
    shl ecx, 1
    add eax, ecx
    mov dx, [cursor_save + eax]
    mov edi, [gui_mx]
    add edi, [cs_col]
    mov esi, [gui_my]
    add esi, [cs_row]
    call gfx_pixel
    inc dword [cs_col]
    jmp .col
.next:
    inc dword [cs_row]
    jmp .row
.done:
    popad
    ret

; ----------------------------------------------------------------------------
; input
; ----------------------------------------------------------------------------
gui_key:                            ; AL
    pushad
    cmp al, 13
    je .enter
    cmp al, 8
    je .back
    cmp al, 9
    je .tab
    cmp al, 1
    je .run
    cmp al, 32
    jb .done
    cmp dword [focus], 0
    jne .notes
    mov ecx, [url_len]
    cmp ecx, 36
    jae .done
    mov [url_buf + ecx], al
    inc dword [url_len]
    mov byte [url_buf + ecx + 1], 0
    jmp .redraw
.notes:
    mov ecx, [note_len]
    cmp ecx, 900
    jae .done
    mov [note_buf + ecx], al
    inc dword [note_len]
    mov byte [note_buf + ecx + 1], 0
    inc dword [caret_x]
    cmp dword [caret_x], 24
    jb .redraw
    mov dword [caret_x], 0
    inc dword [caret_y]
    jmp .redraw
.back:
    cmp dword [focus], 0
    jne .nb
    cmp dword [url_len], 0
    je .done
    dec dword [url_len]
    mov ecx, [url_len]
    mov byte [url_buf + ecx], 0
    jmp .redraw
.nb:
    cmp dword [note_len], 0
    je .done
    dec dword [note_len]
    mov ecx, [note_len]
    mov byte [note_buf + ecx], 0
    cmp dword [caret_x], 0
    je .done
    dec dword [caret_x]
    jmp .redraw
.enter:
    cmp dword [focus], 0
    jne .ne
    call browser_fetch
    jmp .redraw
.ne:
    mov ecx, [note_len]
    mov byte [note_buf + ecx], 10
    inc dword [note_len]
    mov byte [note_buf + ecx + 1], 0
    mov dword [caret_x], 0
    inc dword [caret_y]
    jmp .redraw
.tab:
    mov eax, [focus]
    xor eax, 1
    mov [focus], eax
    mov byte [gui_redraw], 1
    jmp .done
.run:
    call notes_run
    mov byte [gui_redraw], 1
    jmp .done
.redraw:
    mov byte [gui_redraw], 1
.done:
    popad
    ret

gui_click:                          ; EDI=x, ESI=y
    pushad
    cmp edi, WIN_NX + 8
    jb .focus
    cmp edi, WIN_NX + 64
    ja .focus
    cmp esi, WIN_NY + 24
    jb .focus
    cmp esi, WIN_NY + 42
    ja .focus
    call notes_run
    mov byte [gui_redraw], 1
    jmp .done
.focus:
    cmp edi, WIN_NX
    jb .browser
    mov dword [focus], 1
    jmp .done
.browser:
    cmp edi, WIN_BX
    jb .done
    cmp edi, WIN_BX + WIN_BW
    ja .done
    mov dword [focus], 0
.done:
    popad
    ret

; ----------------------------------------------------------------------------
; main loop
; ----------------------------------------------------------------------------
gui_main:
    mov byte [gui_active], 1
    mov dword [focus], 0
    ; measure the sample note
    mov esi, note_buf
    xor ecx, ecx
.mlen:
    cmp byte [esi + ecx], 0
    je .mlen_done
    inc ecx
    jmp .mlen
.mlen_done:
    mov [note_len], ecx
    call gui_clear
    call gui_chrome
    call browser_draw
    call notes_draw
    mov word [gui_mx], 300
    mov word [gui_my], 200
    call cursor_draw
.loop:
    hlt
    cmp byte [gui_redraw], 0
    je .mouse
    mov byte [gui_redraw], 0
    call cursor_restore
    call gui_clear
    call gui_chrome
    call browser_draw
    call notes_draw
    call cursor_draw
.mouse:
    cmp byte [gui_moved], 0
    je .keys
    mov byte [gui_moved], 0
    call cursor_restore
    call cursor_draw
.keys:
    cmp byte [gui_clicked], 0
    je .getkey
    mov byte [gui_clicked], 0
    mov edi, [gui_mx]
    mov esi, [gui_my]
    call gui_click
.getkey:
    mov ecx, [kb_head]
    cmp ecx, [kb_tail]
    je .loop
    call kb_getchar
    call gui_key
    jmp .loop

; ----------------------------------------------------------------------------
; fetch url_buf over HTTP into http_view
; ----------------------------------------------------------------------------
browser_fetch:
    pushad
    cmp dword [net_up], 0
    jne .netok
    call net_init
    jnc .netok
    mov esi, str_nonnet
    mov edi, http_view
    call str_copy
    popad
    ret
.netok:
    mov esi, url_buf
    cmp dword [esi], '//:p'
    jne .noprefix
    add esi, 7
.noprefix:
    mov edi, fetch_host
    call copy_host
    mov esi, edi
    mov edi, fetch_path
    cmp byte [esi], 0
    jne .havepath
    mov byte [fetch_path], '/'
    mov byte [fetch_path + 1], 0
    jmp .fetch
.havepath:
    call copy_path
.fetch:
    mov esi, fetch_host
    mov edi, fetch_path
    call http_get
    test eax, eax
    jz .failed
    mov esi, HTTP_BUF
    mov ecx, eax
.find:
    cmp ecx, 4
    jb .body
    cmp dword [esi], 0x0A0D0A0D
    je .skip
    inc esi
    dec ecx
    jmp .find
.skip:
    add esi, 4
    sub ecx, 4
.body:
    mov edi, http_view
    mov ebx, 480
.cp:
    test ecx, ecx
    jz .endcp
    test ebx, ebx
    jz .endcp
    mov al, [esi]
    inc esi
    dec ecx
    cmp al, '<'
    jne .st
.tag:
    test ecx, ecx
    jz .endcp
    mov al, [esi]
    inc esi
    dec ecx
    cmp al, '>'
    jne .tag
    jmp .cp
.st:
    mov [edi], al
    inc edi
    dec ebx
    jmp .cp
.endcp:
    mov byte [edi], 0
    popad
    ret
.failed:
    mov esi, str_nofetch
    mov edi, http_view
    call str_copy
    popad
    ret

copy_host:
    push eax
.l:
    mov al, [esi]
    test al, al
    jz .d
    cmp al, '/'
    je .d
    mov [edi], al
    inc edi
    inc esi
    jmp .l
.d:
    mov byte [edi], 0
    pop eax
    ret

copy_path:
    push eax
.l:
    mov al, [esi]
    test al, al
    jz .d
    mov [edi], al
    inc edi
    inc esi
    jmp .l
.d:
    mov byte [edi], 0
    pop eax
    ret

str_copy:
    push eax
.l:
    mov al, [esi]
    test al, al
    jz .d
    mov [edi], al
    inc edi
    inc esi
    jmp .l
.d:
    mov byte [edi], 0
    pop eax
    ret

; ----------------------------------------------------------------------------
; New Super Notes runtime: print "text" / print <expr> / <expr>
; ----------------------------------------------------------------------------
notes_run:
    pushad
    mov byte [out_buf], 0
    mov dword [out_p], out_buf
    mov esi, note_buf
.line:
    cmp byte [esi], 0
    je .done
.sp:
    cmp byte [esi], ' '
    jne .chk
    inc esi
    jmp .sp
.chk:
    cmp byte [esi], 0
    je .done
    cmp byte [esi], 10
    je .nextline
    cmp dword [esi], 'prin'
    jne .expr
    add esi, 5
.sp2:
    cmp byte [esi], ' '
    jne .p2
    inc esi
    jmp .sp2
.p2:
    cmp byte [esi], '"'
    je .pstr
    mov [ev_p], esi
    call eval_expr
    mov esi, [ev_p]
    call emit_num
    jmp .toeol
.expr:
    mov [ev_p], esi
    call eval_expr
    mov esi, [ev_p]
    call emit_num
    jmp .toeol
.pstr:
    inc esi
.pstrl:
    mov al, [esi]
    test al, al
    jz .done
    cmp al, '"'
    je .pstrend
    call emit_al
    inc esi
    jmp .pstrl
.pstrend:
    inc esi
.toeol:
    cmp byte [esi], 0
    je .done
    cmp byte [esi], 10
    je .nextline
    inc esi
    jmp .toeol
.nextline:
    inc esi
    mov al, 10
    call emit_al
    jmp .line
.done:
    mov edi, [out_p]
    mov byte [edi], 0
    popad
    ret

emit_al:                            ; AL -> out_buf
    push eax
    push edi
    mov edi, [out_p]
    mov [edi], al
    inc edi
    mov [out_p], edi
    pop edi
    pop eax
    ret

emit_num:                           ; EAX -> decimal in out_buf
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
    call emit_al
    loop .p
    popad
    ret

eval_expr:                          ; parses at [ev_p] -> EAX
    pushad
    call eval_term
    mov [ex_t1], eax
.l:
    mov esi, [ev_p]
    cmp byte [esi], ' '
    jne .c
    inc dword [ev_p]
    jmp .l
.c:
    mov al, [esi]
    cmp al, '+'
    je .add
    cmp al, '-'
    je .sub
    jmp .done
.add:
    inc dword [ev_p]
    call eval_term
    add [ex_t1], eax
    jmp .l
.sub:
    inc dword [ev_p]
    call eval_term
    sub [ex_t1], eax
    jmp .l
.done:
    popad
    mov eax, [ex_t1]
    ret

eval_term:                          ; parses at [ev_p] -> EAX
    pushad
    call eval_num
    mov [ex_t2], eax
.l:
    mov esi, [ev_p]
    cmp byte [esi], ' '
    jne .c
    inc dword [ev_p]
    jmp .l
.c:
    mov al, [esi]
    cmp al, '*'
    je .mul
    jmp .done
.mul:
    inc dword [ev_p]
    call eval_num
    mov ebx, [ex_t2]
    imul eax, ebx
    mov [ex_t2], eax
    jmp .l
.done:
    popad
    mov eax, [ex_t2]
    ret

eval_num:                           ; parses a decimal at [ev_p] -> EAX
    pushad
    xor eax, eax
.l:
    mov esi, [ev_p]
    movzx ecx, byte [esi]
    sub ecx, '0'
    cmp ecx, 9
    ja .d
    imul eax, eax, 10
    add eax, ecx
    inc dword [ev_p]
    jmp .l
.d:
    mov [ex_t3], eax
    popad
    mov eax, [ex_t3]
    ret

; ----------------------------------------------------------------------------
; data
; ----------------------------------------------------------------------------
fb_addr:        dd 0
fb_pitch:       dd 0
fb_base:        dd 0
fb_w:           dd 640
fb_h:           dd 480
fb_bpp:         db 16
gui_active:     db 0
gui_redraw:     db 1
gui_moved:      db 0
gui_clicked:    db 0
gui_mx:         dw 300
gui_my:         dw 200
gf_x:           dd 0
gf_y:           dd 0
gf_w:           dd 0
gf_h:           dd 0
gf_c:           dw 0
gc_x:           dd 0
gc_y:           dd 0
gc_ptr:         dd 0
gc_fg:          dw 0
gc_bg:          dw 0
wf_x:           dd 0
wf_y:           dd 0
wf_w:           dd 0
wf_h:           dd 0
wf_title:       dd 0
focus:          dd 0
url_len:        dd 0
note_len:       dd 0
caret_x:        dd 0
caret_y:        dd 0
wrap_col:       dd 0
nr_i:           dd 0
nr_row:         dd 0
nr_col:         dd 0
nr_colour:      dd 0
cs_row:         dd 0
cs_col:         dd 0
ex_t1:          dd 0
ex_t2:          dd 0
ex_t3:          dd 0
ev_p:           dd 0
out_p:          dd 0
fetch_host:     times 64 db 0
fetch_path:     times 128 db 0
http_view:      times 640 db 0
url_buf:        times 48 db "10.0.2.2/",0
note_buf:       times 1024 db 'print "New Super Notes"',10,"print 2+3*4",10,0
out_buf:        times 256 db 0
cursor_save:    times 16*24 db 0

str_title:      db "Newlyago OS 2.2.1  -  Desktop",0
str_hint:       db "click a window to focus",0
str_status:     db "FlashShell  |  Browser  |  New Super Notes",0
str_btitle:     db "Browser",0
str_ntitle:     db "New Super Notes",0
str_run:        db "RUN",0
str_output:     db "output",0
str_urlprefix:  db "http://",0
str_nonnet:     db "No network card found.",0
str_nofetch:    db "Fetch failed: no DNS/HTTP reply.",0

cursor_bmp:
    dw 0x8000,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xC000,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xE000,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xF000,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xF800,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xFC00,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xFE00,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xFF00,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xFF80,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xFFC0,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xFFE0,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xFFF0,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xE000,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xE000,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xE000,0x0000,0x0000,0x0000,0x0000,0x0000
    dw 0xE000,0x0000,0x0000,0x0000,0x0000,0x0000
