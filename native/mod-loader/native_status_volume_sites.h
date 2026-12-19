// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#define HFNS_SHAPE_BRANCH 0x013CF187u
#define HFNS_ZERO_BRANCH 0x013CE871u
#define HFNS_SHAPE_ENTRY 0x013CE876u
#define HFNS_SHAPE_SKIP 0x013CF2A0u
#define HFNS_META_A 0x013CE95Au
#define HFNS_META_B 0x013CE981u

static const uint8_t kCsNsZeroOriginal[] = {0xe9,0x2a,0x0a,0x00,0x00};
static const uint8_t kCsNsMetaAOriginal[] = {0x48,0x89,0x87,0x48,0x02,0x00,0x00};
static const uint8_t kCsNsMetaBOriginal[] = {0x89,0x8f,0x50,0x02,0x00,0x00};

/* This site has an aligned Win64 stack. Restore the native flags, MXCSR and volatile
 * registers before resuming the same stock path. */
static const uint8_t kCsNsStubEnter[] = {
    0x9c, STUB_PUSH_VOLATILE, 0x48,0x81,0xec,0x90,0,0,0, STUB_SAVE_XMM,
    0x0f,0xae,0x9c,0x24,0x80,0,0,0,        /* stmxcsr [rsp+0x80] */
    0x48,0x89,0xd9, 0x48,0x89,0xfa,        /* manager in RBX; output in RDI */
    0x4d,0x89,0xf8, 0x0f,0x28,0xde,        /* row offset in R15; weight in XMM6 */
    0x48,0xb8
};
static const uint8_t kCsNsStubLeave[] = {
    0x0f,0xae,0x94,0x24,0x80,0,0,0,        /* ldmxcsr [rsp+0x80] */
    STUB_LOAD_XMM, 0x48,0x81,0xc4,0x90,0,0,0, STUB_POP_VOLATILE, 0x9d
};
static const uint8_t kCsNsShapeOriginal[] = {0x4c,0x8b,0xb5,0x00,0x01,0x00,0x00};
static const uint8_t kCsNsShapeWitness[] = {
    0x41,0x0f,0x2e,0xf1,0x7a,0x06,0x0f,0x84,0x0c,0x01,0x00,0x00,
    0x4c,0x8b,0xb5,0x00,0x01,0x00,0x00
};

static size_t CsNsStubCode(uint8_t* stub, uintptr_t callback, uintptr_t stock)
{
    size_t at = 0;
    memcpy(stub + at,kCsNsStubEnter,sizeof kCsNsStubEnter); at += sizeof kCsNsStubEnter;
    memcpy(stub + at,&callback,sizeof callback); at += sizeof callback;
    stub[at++] = 0xff;
    stub[at++] = 0xd0;
    memcpy(stub + at,kCsNsStubLeave,sizeof kCsNsStubLeave); at += sizeof kCsNsStubLeave;
    memcpy(stub + at,kCsNsShapeOriginal,sizeof kCsNsShapeOriginal); at += sizeof kCsNsShapeOriginal;
    return at + FarJump(stub + at,stock);
}

/* Keep both continuations transparent to Win64 volatile state and flags.
 * When the callback declines a stock-write suppression, replay the native write. */
static size_t CsNsChoiceStubCode(uint8_t* stub, uintptr_t callback, uintptr_t yes, uintptr_t no,
    const uint8_t* replay, size_t replaySize)
{
    size_t at = 0;
    memcpy(stub + at,kCsNsStubEnter,sizeof kCsNsStubEnter); at += sizeof kCsNsStubEnter;
    memcpy(stub + at,&callback,sizeof callback); at += sizeof callback;
    const uint8_t test[] = {0xff,0xd0,0x85,0xc0,0x74,sizeof kCsNsStubLeave + 14};
    memcpy(stub + at,test,sizeof test); at += sizeof test;
    memcpy(stub + at,kCsNsStubLeave,sizeof kCsNsStubLeave); at += sizeof kCsNsStubLeave;
    at += FarJump(stub + at,yes);
    memcpy(stub + at,kCsNsStubLeave,sizeof kCsNsStubLeave); at += sizeof kCsNsStubLeave;
    if (replaySize) { memcpy(stub + at,replay,replaySize); at += replaySize; }
    return at + FarJump(stub + at,no);
}
