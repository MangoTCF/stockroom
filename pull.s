.intel_syntax noprefix
.text

# Each site has a 16-byte-aligned stack. Keep the volatile registers live
# across the Win64 helper and use its result for the original jbe decision.
.macro save_site name
    .globl stockroom\name\()Bridge
    .seh_proc stockroom\name\()Bridge
stockroom\name\()Bridge:
    sub rsp, 0xc0
    .seh_stackalloc 0xc0
    .seh_endprologue
.endm

.macro save_registers
    mov [rsp + 0x58], rax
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
.endm

.macro decide building, batch, cutoff
    mov [rsp + 0x20], \building
    movaps xmm2, \batch
    movaps xmm3, \cutoff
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
    mov rax, [rsp + 0x58]
    lea rsp, [rsp + 0xc0]
.endm

.macro retail_site name, building, base, index
    save_site \name
    movss xmm0, [\base + \index + 0xc]
    addss xmm0, xmm7
    save_registers
    lea rdx, [\base + \index]
    decide \building, xmm6, xmm0
    jmp qword ptr [rip + stockroom\name\()Resume]
    .seh_endproc
.endm

retail_site Shop, r14, rdi, r8
retail_site Pub, rbx, r8, rsi

# The shorter comparisons are patched with their adjacent jbe. Recreate
# the cargo pointer load and dispatch to the two original branch targets.
.macro fixed_site name, building, base, index, cutoff
    save_site \name
    mov \base, [rcx]
    save_registers
    lea rdx, [\base + \index]
    decide \building, xmm6, \cutoff
    jbe 1f
    jmp qword ptr [rip + stockroom\name\()Resume]
1:
    jmp qword ptr [rip + stockroom\name\()Skip]
    .seh_endproc
.endm

fixed_site Orphanage, rsi, r8, rdi, xmm7
fixed_site Prison, rsi, r8, rdi, xmm7
fixed_site Hotel, r14, rax, rbx, xmm13

save_site Packing
    mov rcx, [r8]
    addss xmm1, [rdi + rcx + 0xc]
    save_registers
    lea rdx, [rdi + rcx]
    mov rcx, r8
    decide rbx, xmm6, xmm1
    jmp qword ptr [rip + stockroomPackingResume]
.seh_endproc
