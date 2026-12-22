#pragma once

struct SampleProg {
    const char* name;
    const char* code;
};

static const SampleProg SAMPLES[] = {
    {
        "1. Factorial & Arithmetic (LPC2148)",
        "; LPC2148 ARM7TDMI-S Assembly - Factorial of N\r\n"
        "        AREA    RESET, CODE, READONLY\r\n"
        "        ENTRY\r\n"
        "\r\n"
        "START   MOV     R0, #5          ; N = 5\r\n"
        "        MOV     R1, #1          ; Result = 1\r\n"
        "LOOP    CMP     R0, #1          ; Compare R0 with 1\r\n"
        "        BLE     DONE            ; If R0 <= 1, exit loop\r\n"
        "        MUL     R2, R1, R0      ; R2 = R1 * R0\r\n"
        "        MOV     R1, R2          ; R1 = R2\r\n"
        "        SUB     R0, R0, #1      ; R0--\r\n"
        "        B       LOOP\r\n"
        "\r\n"
        "DONE    LDR     R3, =0x40000000 ; SRAM base address\r\n"
        "        STR     R1, [R3]        ; Store 5! = 120 (0x78) in SRAM\r\n"
        "        SWI     0x11            ; Halt\r\n"
        "        END\r\n"
    },
    {
        "2. Array Sum in SRAM (0x40000000)",
        "; Sum 5 words in LPC2148 SRAM (0x40000000)\r\n"
        "        AREA    PROG, CODE, READONLY\r\n"
        "        ENTRY\r\n"
        "\r\n"
        "        LDR     R0, =0x40000000 ; Destination in SRAM\r\n"
        "        MOV     R1, #10\r\n"
        "        STR     R1, [R0], #4\r\n"
        "        MOV     R1, #20\r\n"
        "        STR     R1, [R0], #4\r\n"
        "        MOV     R1, #30\r\n"
        "        STR     R1, [R0], #4\r\n"
        "        MOV     R1, #40\r\n"
        "        STR     R1, [R0], #4\r\n"
        "\r\n"
        "        LDR     R0, =0x40000000 ; Reset pointer\r\n"
        "        MOV     R2, #4          ; Count = 4\r\n"
        "        MOV     R3, #0          ; Sum = 0\r\n"
        "SUM_LP  LDR     R4, [R0], #4\r\n"
        "        ADD     R3, R3, R4\r\n"
        "        SUBS    R2, R2, #1\r\n"
        "        BNE     SUM_LP\r\n"
        "        STR     R3, [R0]        ; Store sum (100 = 0x64) at 0x40000010\r\n"
        "        SWI     0x11\r\n"
        "        END\r\n"
    },
    {
        "3. LPC2148 GPIO0 Blink (IOPIN0/IOSET0/IOCLR0)",
        "; LPC2148 GPIO Port 0 Blink Example\r\n"
        "        AREA    GPIO_DEMO, CODE, READONLY\r\n"
        "        ENTRY\r\n"
        "\r\n"
        "        LDR     R0, =PINSEL0    ; 0xE002C000\r\n"
        "        MOV     R1, #0\r\n"
        "        STR     R1, [R0]        ; P0.0..P0.15 as GPIO\r\n"
        "\r\n"
        "        LDR     R0, =IO0DIR     ; 0xE0028008\r\n"
        "        LDR     R1, =0x000000FF ; P0.0..P0.7 Output\r\n"
        "        STR     R1, [R0]\r\n"
        "\r\n"
        "        LDR     R2, =IO0SET     ; 0xE0028004\r\n"
        "        LDR     R3, =IO0CLR     ; 0xE002800C\r\n"
        "        MOV     R4, #0x55\r\n"
        "        STR     R4, [R2]        ; Set bits 0x55 on IOPIN0\r\n"
        "        MOV     R4, #0x05\r\n"
        "        STR     R4, [R3]        ; Clear bits 0x05 -> IOPIN0 = 0x50\r\n"
        "        SWI     0x11\r\n"
        "        END\r\n"
    },
    {
        "4. Subroutine Call & Stack (BL / PUSH / POP)",
        "; Subroutine & Stack Demo (SP = 0x40008000)\r\n"
        "        AREA    SUB_DEMO, CODE, READONLY\r\n"
        "        ENTRY\r\n"
        "\r\n"
        "MAIN    MOV     R0, #6\r\n"
        "        MOV     R1, #7\r\n"
        "        BL      CALC            ; R0 = (R0 * R1) + 10\r\n"
        "        LDR     R2, =0x40000000\r\n"
        "        STR     R0, [R2]        ; Store 52 (0x34)\r\n"
        "        SWI     0x11\r\n"
        "\r\n"
        "CALC    PUSH    {R4, LR}\r\n"
        "        MUL     R4, R0, R1\r\n"
        "        ADD     R0, R4, #10\r\n"
        "        POP     {R4, PC}\r\n"
        "        END\r\n"
    }
};

static constexpr int NUM_SAMPLES = sizeof(SAMPLES) / sizeof(SAMPLES[0]);

