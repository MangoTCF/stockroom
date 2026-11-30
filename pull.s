.intel_syntax noprefix
.text
.globl stockroomPullBridge

# The shop loop has an aligned stack at this point. Save the volatile
# registers across the helper and pass its decision to the original jbe.
.seh_proc stockroomPullBridge
stockroomPullBridge:
    sub rsp, 0xc0
    .seh_stackalloc 0xc0
    .seh_endprologue
    mov [rsp + 0x20], rax
    mov [rsp + 0x28], rcx
    mov [rsp + 0x30], rdx
    mov [rsp + 0x38], r8
    mov [rsp + 0x40], r9
    mov [rsp + 0x48], r10
    mov [rsp + 0x50], r11
    movaps [rsp + 0x60], xmm0
    movaps [rsp + 0x70], xmm1
    movaps [rsp + 0x80], xmm2
    movaps [rsp + 0x90], xmm3
    movaps [rsp + 0xa0], xmm4
    movaps [rsp + 0xb0], xmm5
    lea rdx, [rdi + r8]
    movaps xmm2, xmm6
    movaps xmm3, xmm7
    call stockroomShouldPull
    test eax, eax
    movaps xmm5, [rsp + 0xb0]
    movaps xmm4, [rsp + 0xa0]
    movaps xmm3, [rsp + 0x90]
    movaps xmm2, [rsp + 0x80]
    movaps xmm1, [rsp + 0x70]
    movaps xmm0, [rsp + 0x60]
    mov r11, [rsp + 0x50]
    mov r10, [rsp + 0x48]
    mov r9, [rsp + 0x40]
    mov r8, [rsp + 0x38]
    mov rdx, [rsp + 0x30]
    mov rcx, [rsp + 0x28]
    mov rax, [rsp + 0x20]
    lea rsp, [rsp + 0xc0]
    jmp qword ptr [rip + stockroomPullResume]
.seh_endproc
