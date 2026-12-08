; SPDX-License-Identifier: GPL-2.0-only
;
; rt32.asm - 32-bit SMP-safe 16<->32 thunks, USB IDC & NDIS trampolines, DevHlp trampoline
; & wrappers, and low-level 32-bit runtime/SMP/memory/COM1 primitives (Open Watcom WASM).
;
; CRITICAL SMP INVARIANT (from iwlwifi / DRV-NET-RTLUSBWifi):
;   THUNK_TO_32 and THUNK_TO_16 never touch any global stackbase/stacksel variables. All
;   saves are stack-local, and EAX, ECX, EDX and EFLAGS are preserved across
;   KernThunkStackTo32 / KernThunkStackTo16 (working around the OS/2 kernel EFLAGS bug).

        .586p

        include segments.inc

THUNK_TO_32 macro
        push    eax
        push    ecx
        push    edx
        pushfd
        call    KernThunkStackTo32
        popfd
        pop     edx
        pop     ecx
        pop     eax
endm

THUNK_TO_16 macro
        push    eax
        push    ecx
        push    edx
        pushfd
        call    KernThunkStackTo16
        popfd
        pop     edx
        pop     ecx
        pop     eax
endm

LOAD_FLAT_DS macro
        push    eax
        mov     eax, DOS32FLATDS
        mov     ds, eax
        mov     es, eax
        pop     eax
endm

DATA16 segment
        extrn DOS32FLATDS             : abs
        extrn init16_gdt_sels         : word
        extrn init16_usbd_name        : byte
        extrn init16_usbd_idc         : word
DATA16 ends

CODE16 segment
        extrn thunk3216_devhelp       : far
        extrn ctxhook_entry_16        : far
        extrn usb16_tramp_idc         : far
        extrn ndis16_tramp_rxchain    : far
        extrn ndis16_tramp_indcomplete: far
CODE16 ends

FIRSTCODE32 segment
        public __OffBeginCS32
__OffBeginCS32  label byte
FIRSTCODE32 ends

FIRSTDATA32 segment
        public __OffBeginDS32
__OffBeginDS32  label byte
FIRSTDATA32 ends

DATA32 segment
usb16_idc_1632          dd offset CODE16:usb16_tramp_idc
                        dw seg    CODE16:usb16_tramp_idc
                        dw 0
ndis16_rxchain_1632     dd offset CODE16:ndis16_tramp_rxchain
                        dw seg    CODE16:ndis16_tramp_rxchain
                        dw 0
ndis16_indcomp_1632     dd offset CODE16:ndis16_tramp_indcomplete
                        dw seg    CODE16:ndis16_tramp_indcomplete
                        dw 0
DATA32 ends

CODE32 segment
        assume cs:FLAT, ds:FLAT, es:FLAT

        extrn KernThunkStackTo16 : near
        extrn KernThunkStackTo32 : near

        extrn _rt_init32         : near
        extrn _ndis_pi_feed      : near
        extrn _rt_init32_done    : near
        extrn _rt_strategy32     : near
        extrn _rt_idc32          : near
        extrn _ndis_hook_c       : near
        extrn _ndis_c_sysreq     : near
        extrn _ndis_c_genreq     : near
        extrn _ndis_c_transmit   : near
        extrn _ndis_c_transfer   : near
        extrn _ndis_c_release    : near
        extrn _ndis_c_indon      : near
        extrn _ndis_c_indoff     : near

; ===========================================================================================
; 16 -> 32 Entry Thunks
; ===========================================================================================

        align 4
        public INIT32_
INIT32_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        push    ebx
        LOAD_FLAT_DS
        movzx   edx, dx
        movzx   ecx, cx
        movzx   esi, si
        movzx   edi, di
        THUNK_TO_32
        push    edi
        push    esi
        push    ecx
        push    edx
        push    eax
        call    _rt_init32
        add     esp, 20
        THUNK_TO_16
        pop     ebx
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
INIT32_ endp

        align 4
        public PI_FEED32_
PI_FEED32_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        LOAD_FLAT_DS
        THUNK_TO_32
        call    _ndis_pi_feed
        THUNK_TO_16
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
PI_FEED32_ endp

        align 4
        public INIT32_DONE_
INIT32_DONE_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        LOAD_FLAT_DS
        THUNK_TO_32
        call    _rt_init32_done
        THUNK_TO_16
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
INIT32_DONE_ endp

        align 4
        public STRATEGY32_
STRATEGY32_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        LOAD_FLAT_DS
        THUNK_TO_32
        push    eax
        call    _rt_strategy32
        add     esp, 4
        THUNK_TO_16
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
STRATEGY32_ endp

        align 4
        public USB_IDC32_
USB_IDC32_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        LOAD_FLAT_DS
        THUNK_TO_32
        push    eax
        call    _rt_idc32
        add     esp, 4
        THUNK_TO_16
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
USB_IDC32_ endp

        align 4
        public CTXHOOK32_
CTXHOOK32_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        LOAD_FLAT_DS
        THUNK_TO_32
        call    _ndis_hook_c
        THUNK_TO_16
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
CTXHOOK32_ endp

; ---- NDIS 16 -> 32 thunks ----------------------------------------------------------------

        align 4
        public NDIS_SYSREQ32_
NDIS_SYSREQ32_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        LOAD_FLAT_DS
        THUNK_TO_32
        push    esi
        push    ecx
        push    edx
        push    eax
        call    _ndis_c_sysreq
        add     esp, 16
        THUNK_TO_16
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
NDIS_SYSREQ32_ endp

        align 4
        public NDIS_GENREQ32_
NDIS_GENREQ32_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        LOAD_FLAT_DS
        THUNK_TO_32
        push    edi
        push    esi
        push    ecx
        push    edx
        push    eax
        call    _ndis_c_genreq
        add     esp, 20
        THUNK_TO_16
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
NDIS_GENREQ32_ endp

        align 4
        public NDIS_TRANSMIT32_
NDIS_TRANSMIT32_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        LOAD_FLAT_DS
        THUNK_TO_32
        push    ecx
        push    edx
        push    eax
        call    _ndis_c_transmit
        add     esp, 12
        THUNK_TO_16
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
NDIS_TRANSMIT32_ endp

        align 4
        public NDIS_TRANSFER32_
NDIS_TRANSFER32_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        LOAD_FLAT_DS
        THUNK_TO_32
        push    ecx
        push    edx
        push    eax
        call    _ndis_c_transfer
        add     esp, 12
        THUNK_TO_16
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
NDIS_TRANSFER32_ endp

        align 4
        public NDIS_RELEASE32_
NDIS_RELEASE32_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        LOAD_FLAT_DS
        THUNK_TO_32
        push    eax
        call    _ndis_c_release
        add     esp, 4
        THUNK_TO_16
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
NDIS_RELEASE32_ endp

        align 4
        public NDIS_INDON32_
NDIS_INDON32_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        LOAD_FLAT_DS
        THUNK_TO_32
        call    _ndis_c_indon
        THUNK_TO_16
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
NDIS_INDON32_ endp

        align 4
        public NDIS_INDOFF32_
NDIS_INDOFF32_ proc far
        push    ds
        push    es
        push    fs
        push    gs
        LOAD_FLAT_DS
        THUNK_TO_32
        call    _ndis_c_indoff
        THUNK_TO_16
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf
NDIS_INDOFF32_ endp

; ===========================================================================================
; Outbound 32 -> 16 USB IDC & NDIS protocol call wrappers (__cdecl)
; ===========================================================================================

        align 4
        public _rt_idc_call
_rt_idc_call proc near
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        push    ds
        push    es
        mov     edi, ebp
        THUNK_TO_16
        push    dword ptr [edi + 16]
        push    word ptr  [edi + 12]
        push    dword ptr [edi + 8]
        call    fword ptr usb16_idc_1632
        add     sp, 10
        THUNK_TO_32
        pop     es
        pop     ds
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret
_rt_idc_call endp

        align 4
        public _ndis16_call_rxchain
_ndis16_call_rxchain proc near
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        push    ds
        push    es
        mov     edi, ebp
        THUNK_TO_16
        push    word ptr  [edi + 32]
        push    dword ptr [edi + 28]
        push    dword ptr [edi + 24]
        push    word ptr  [edi + 20]
        push    word ptr  [edi + 16]
        push    word ptr  [edi + 12]
        push    dword ptr [edi + 8]
        call    fword ptr ndis16_rxchain_1632
        add     sp, 20
        THUNK_TO_32
        pop     es
        pop     ds
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret
_ndis16_call_rxchain endp

        align 4
        public _ndis16_call_indcomplete
_ndis16_call_indcomplete proc near
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        push    ds
        push    es
        mov     edi, ebp
        THUNK_TO_16
        push    word ptr  [edi + 16]
        push    word ptr  [edi + 12]
        push    dword ptr [edi + 8]
        call    fword ptr ndis16_indcomp_1632
        add     sp, 8
        THUNK_TO_32
        pop     es
        pop     ds
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret
_ndis16_call_indcomplete endp

; ===========================================================================================
; 32 -> 16 DevHlp Trampoline & Minimal Wrappers
; ===========================================================================================
        align 4
DevHlp proc near
        THUNK_TO_16
        jmp     far ptr CODE16:thunk3216_devhelp
        align 4
        public thunk1632_devhelp
thunk1632_devhelp:
        THUNK_TO_32
        ret
DevHlp endp

        align 4
        public _dd_ctxhook_offset
_dd_ctxhook_offset proc near
        xor     eax, eax
        mov     ax, offset CODE16:ctxhook_entry_16
        ret
_dd_ctxhook_offset endp

        align 4
        public _dd_dh_alloc_ctxhook
_dd_dh_alloc_ctxhook proc near
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        movzx   eax, word ptr [ebp + 8]
        mov     ebx, 0FFFFFFFFh
        mov     edx, 63h
        call    DevHlp
        jc      short @@ac_bad
        mov     edi, dword ptr [ebp + 12]
        mov     dword ptr [edi], eax
        xor     eax, eax
        jmp     short @@ac_out
@@ac_bad:
        mov     eax, 1
@@ac_out:
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret
_dd_dh_alloc_ctxhook endp

        align 4
        public _dd_dh_arm_ctxhook
_dd_dh_arm_ctxhook proc near
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        mov     eax, dword ptr [ebp + 8]
        mov     ebx, dword ptr [ebp + 12]
        mov     ecx, 0FFFFFFFFh
        mov     edx, 65h
        call    DevHlp
        jc      short @@ar_bad
        xor     eax, eax
        jmp     short @@ar_out
@@ar_bad:
        mov     eax, 1
@@ar_out:
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret
_dd_dh_arm_ctxhook endp

        align 4
        public _rt_dh_attach_usbd
_rt_dh_attach_usbd proc near
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        xor     ebx, ebx
        mov     bx, offset DATA16:init16_usbd_name
        xor     edi, edi
        mov     di, offset DATA16:init16_usbd_idc
        mov     edx, 2Ah
        call    DevHlp
        jc      short @@au_bad
        xor     eax, eax
        jmp     short @@au_out
@@au_bad:
        mov     eax, 1
@@au_out:
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret
_rt_dh_attach_usbd endp

        align 4
        public _rt_dh_alloc_gdt16
_rt_dh_alloc_gdt16 proc near
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        xor     edi, edi
        mov     di, offset DATA16:init16_gdt_sels
        movzx   ecx, word ptr [ebp + 8]
        mov     edx, 2Dh
        call    DevHlp
        jc      short @@ag_bad
        xor     eax, eax
        jmp     short @@ag_out
@@ag_bad:
        movzx   eax, ax
        test    eax, eax
        jnz     short @@ag_out
        mov     eax, 1
@@ag_out:
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret
_rt_dh_alloc_gdt16 endp

        align 4
        public _rt_dh_phys_to_gdt
_rt_dh_phys_to_gdt proc near
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        mov     eax, dword ptr [ebp + 8]
        movzx   ebx, ax
        shr     eax, 16
        movzx   ecx, word ptr [ebp + 12]
        movzx   esi, word ptr [ebp + 16]
        mov     edx, 2Eh
        call    DevHlp
        jc      short @@pg_bad
        xor     eax, eax
        jmp     short @@pg_out
@@pg_bad:
        movzx   eax, ax
        test    eax, eax
        jnz     short @@pg_out
        mov     eax, 1
@@pg_out:
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret
_rt_dh_phys_to_gdt endp

        align 4
        public _rt_virt16_to_lin
_rt_virt16_to_lin proc near
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        mov     eax, dword ptr [ebp + 8]
        movzx   esi, ax
        shr     eax, 16
        mov     edx, 5Bh
        call    DevHlp
        jc      short @@vl_bad
        jmp     short @@vl_out
@@vl_bad:
        xor     eax, eax
@@vl_out:
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret
_rt_virt16_to_lin endp

        align 4
        public _rt_dh_lin_to_gdt
_rt_dh_lin_to_gdt proc near
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        movzx   eax, word ptr [ebp + 8]
        mov     ebx, dword ptr [ebp + 12]
        mov     ecx, dword ptr [ebp + 16]
        mov     edx, 5Ch
        call    DevHlp
        jc      short @@lg_bad
        xor     eax, eax
        jmp     short @@lg_out
@@lg_bad:
        movzx   eax, ax
        test    eax, eax
        jnz     short @@lg_out
        mov     eax, 1
@@lg_out:
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret
_rt_dh_lin_to_gdt endp

; ===========================================================================================
; Interrupt-safe 16:16 selector copy helpers & flat memory primitives (__cdecl)
; ===========================================================================================

        align 4
        public _copy_from_sel16
_copy_from_sel16 proc near
        push    ebp
        mov     ebp, esp
        push    esi
        push    edi
        push    fs
        mov     edi, dword ptr [ebp + 8]
        mov     fs, word ptr [ebp + 12]
        movzx   esi, word ptr [ebp + 16]
        movzx   ecx, word ptr [ebp + 20]
        cld
        mov     edx, ecx
        shr     ecx, 2
        rep     movs dword ptr es:[edi], dword ptr fs:[esi]
        mov     ecx, edx
        and     ecx, 3
        rep     movs byte ptr es:[edi], byte ptr fs:[esi]
        pop     fs
        pop     edi
        pop     esi
        pop     ebp
        ret
_copy_from_sel16 endp

        align 4
        public _copy_to_sel16
_copy_to_sel16 proc near
        push    ebp
        mov     ebp, esp
        push    esi
        push    edi
        push    es
        mov     es, word ptr [ebp + 8]
        movzx   edi, word ptr [ebp + 12]
        mov     esi, dword ptr [ebp + 16]
        movzx   ecx, word ptr [ebp + 20]
        cld
        rep     movsb
        pop     es
        pop     edi
        pop     esi
        pop     ebp
        ret
_copy_to_sel16 endp

        align 4
        public _rt_setmem
_rt_setmem proc near
        push    ebp
        mov     ebp, esp
        push    edi
        mov     edi, dword ptr [ebp + 8]
        mov     al, byte ptr [ebp + 12]
        movzx   ecx, word ptr [ebp + 16]
        cld
        rep     stosb
        pop     edi
        pop     ebp
        ret
_rt_setmem endp

        align 4
        public _rt_movmem
_rt_movmem proc near
        push    ebp
        mov     ebp, esp
        push    esi
        push    edi
        mov     edi, dword ptr [ebp + 8]
        mov     esi, dword ptr [ebp + 12]
        movzx   ecx, word ptr [ebp + 16]
        cld
        cmp     esi, edi
        jae     short @@mv_fwd
        std
        add     esi, ecx
        dec     esi
        add     edi, ecx
        dec     edi
        rep     movsb
        cld
        jmp     short @@mv_done
@@mv_fwd:
        mov     edx, ecx
        shr     ecx, 2
        rep     movsd
        mov     ecx, edx
        and     ecx, 3
        rep     movsb
@@mv_done:
        pop     edi
        pop     esi
        pop     ebp
        ret
_rt_movmem endp

; ===========================================================================================
; SMP / Atomic / Interrupt / Stack / COM1 primitives (__cdecl)
; ===========================================================================================

        align 4
        public _rt_tas
_rt_tas proc near
        mov     edx, dword ptr [esp + 4]
        mov     al, 1
        xchg    al, byte ptr [edx]
        movzx   eax, al
        ret
_rt_tas endp

        align 4
        public _rt_atomic_inc
_rt_atomic_inc proc near
        mov     edx, dword ptr [esp + 4]
        lock inc word ptr [edx]
        ret
_rt_atomic_inc endp

        align 4
        public _rt_atomic_dec
_rt_atomic_dec proc near
        mov     edx, dword ptr [esp + 4]
        lock dec word ptr [edx]
        ret
_rt_atomic_dec endp

        align 4
        public _rt_atomic_dec_nz
_rt_atomic_dec_nz proc near
        mov     ecx, dword ptr [esp + 4]
@@dnz_retry:
        mov     ax, word ptr [ecx]
        test    ax, ax
        jz      short @@dnz_zero
        mov     dx, ax
        dec     dx
        lock cmpxchg word ptr [ecx], dx
        jnz     short @@dnz_retry
        mov     eax, 1
        ret
@@dnz_zero:
        xor     eax, eax
        ret
_rt_atomic_dec_nz endp

        align 4
        public _rt_cli
_rt_cli proc near
        cli
        ret
_rt_cli endp

        align 4
        public _rt_sti
_rt_sti proc near
        sti
        ret
_rt_sti endp

        align 4
        public _rt_getif
_rt_getif proc near
        pushfd
        pop     eax
        shr     eax, 9
        and     eax, 1
        ret
_rt_getif endp

        align 4
        public _rt_getsp
_rt_getsp proc near
        movzx   eax, sp
        ret
_rt_getsp endp

        align 4
        public _rt_getss
_rt_getss proc near
        xor     eax, eax
        mov     ax, ss
        ret
_rt_getss endp

        align 4
        public _rt_irq_save
_rt_irq_save proc near
        pushfd
        pop     eax
        cli
        and     eax, 0FFFFh
        ret
_rt_irq_save endp

        align 4
        public _rt_irq_restore
_rt_irq_restore proc near
        test    word ptr [esp + 4], 0200h
        jz      short @@ir_keep_cli
        sti
        ret
@@ir_keep_cli:
        cli
        ret
_rt_irq_restore endp

        align 4
        public _rt_cpu_id
_rt_cpu_id proc near
        push    ebx
        mov     eax, 1
        cpuid
        shr     ebx, 24
        movzx   eax, bl
        pop     ebx
        ret
_rt_cpu_id endp

        align 4
        public _rt_lock_try
_rt_lock_try proc near
        mov     ecx, dword ptr [esp + 4]
        mov     dx, word ptr [esp + 8]
        xor     ax, ax
        lock cmpxchg word ptr [ecx], dx
        jz      short @@lt_got
        mov     eax, 1
        ret
@@lt_got:
        xor     eax, eax
        ret
_rt_lock_try endp

        align 4
        public _rt_lock_acquire
_rt_lock_acquire proc near
        mov     ecx, dword ptr [esp + 4]
        mov     dx, word ptr [esp + 8]
@@la_try:
        xor     ax, ax
        lock cmpxchg word ptr [ecx], dx
        jz      short @@la_got
        cmp     ax, dx
        je      short @@la_self
        db      0F3h, 090h
        jmp     short @@la_try
@@la_got:
        xor     eax, eax
        ret
@@la_self:
        mov     eax, 1
        ret
_rt_lock_acquire endp

        align 4
        public _rt_lock_release
_rt_lock_release proc near
        mov     ecx, dword ptr [esp + 4]
        xor     ax, ax
        xchg    ax, word ptr [ecx]
        ret
_rt_lock_release endp

        align 4
        public _rt_wait_zero
_rt_wait_zero proc near
        mov     eax, dword ptr [esp + 4]
        movzx   edx, word ptr [esp + 8]
@@wz_outer:
        mov     ecx, 65536
@@wz_inner:
        cmp     word ptr [eax], 0
        je      short @@wz_zero
        db      0F3h, 090h
        dec     ecx
        jnz     short @@wz_inner
        dec     edx
        jnz     short @@wz_outer
        mov     eax, 1
        ret
@@wz_zero:
        xor     eax, eax
        ret
_rt_wait_zero endp

        align 4
        public _tcom_always
_tcom_always proc near
        mov     ecx, 0FFFFh
        mov     dx, 03FDh
@@tc_wait:
        in      al, dx
        test    al, 20h
        jnz     short @@tc_send
        dec     ecx
        jnz     short @@tc_wait
@@tc_send:
        mov     dx, 03F8h
        mov     al, byte ptr [esp + 4]
        out     dx, al
        ret
_tcom_always endp

CODE32 ends

        end
