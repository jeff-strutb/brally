/* br_dlglide.c -- RESPONSIBILITY: the display-list opcodes whose entire effect
 * is a change of GLIDE raster state.  See br_dlglide.h for what this module is
 * and how each fact in it was established.
 *
 * Every address literal below is from reference/brally/orig/BRGlide.dll, which CONVENTIONS.md
 * names as the reference.  Where the D3D build's handler at the same table
 * slot is a different function, that is called out at the site.
 *
 * Transcribed here, opcode by opcode, from the disassembly:
 *     0xDC 0x1001E2E0   0xDD 0x1001E300   0xDF 0x1001EB30
 *     0xE1 0x1001E720   0xE2 0x1001EBC0   0xED 0x1001EB50
 * Delegated, because br_dl.c already has it and is correct:
 *     0xF2 0x1001EC30
 */

#include "slice1_05.h"   /* br_globals: its objects */
#include "slice2_16.h"   /* br_globals: its objects */
#include "br_dlglide.h"

#include <string.h>

/* ==================================================================== */
/* helpers                                                              */
/* ==================================================================== */

/* The list is already in host order by the time the interpreter sees it (the
 * loader 0x10019040 byte-swaps it), so a command is two host u32s.  Read them
 * byte-wise anyway: CONVENTIONS.md forbids overlaying a struct on a foreign
 * buffer, and a display list is exactly that. */
/* (port-only br_dlgl_w removed) */


/* `shl 20 / sar 20` -- sign-extend the low twelve bits.  Written as the
 * explicit fold rather than as a signed right shift, which C99 leaves
 * implementation-defined.  0x1001E720 uses this on all four fields; the
 * scissor handlers do NOT (they use plain masks), and that difference is
 * load-bearing. */
/* (port-only br_dlgl_s12 removed) */


/* ==================================================================== */
/* state                                                                */
/* ==================================================================== */

/* (port-only BrDlGlInit removed) */


/* (port-only BrDlGlGet5D17C4 removed) */


/* ==================================================================== */
/* opcode 0xDC -- bind a texture                                        */
/* ==================================================================== */
/* THE TRACE.  D3D's 0xDC (0x1001BD70) is 149 bytes and is NOT the same function; Glide is
 * the reference, so this is the 30-byte one.
 *
 *   1001E2E5  mov  eax,[esi]          w0
 *   1001E2E7  and  eax,0xFFFFFF
 *   1001E2EC  push eax
 *   1001E2ED  call [0x118ED1CC]       the hook -- NOT an import
 *   1001E2F3  mov  ecx,[esi+4]        w1
 *   1001E2F9  lea  eax,[esi+ecx*8]    the next command
 *
 * Note the order: the hook is called BEFORE w1 is read, and `add esp,4` sits
 * between the two.  Neither matters to the result here, but the read of w1
 * after the call is why a hook that rewrites the command would be observed. */
/* 0x1001E2E0 -- G_DL opcode 0xDC, 30 bytes.  Bind the texture named by the
 * low 24 bits of w0, through the hook slot at 0x118ED1CC, and return
 * p + 8*w1.  Trace above. */
/* (port-only BrDlGlBindTexture removed) */


/* ==================================================================== */
/* opcode 0xDD -- re-aim that texture                                   */
/* ==================================================================== */
/* THE TRACE.  Shared with D3D 0x1001BE10 (config/brally/shared.csv, by body).
 *
 *   1001E305  mov  ecx,[esi]          w0
 *   1001E307  mov  eax,[esi+4]        w1
 *   1001E30A  and  ecx,0xFFFFFF
 *   1001E310  push eax                -- second argument
 *   1001E311  push ecx                -- first argument
 *   1001E312  call [0x118ED1D0]
 *   1001E31B  lea  eax,[esi+8]
 *
 * cdecl, so the last push is argument one: (w0 & 0xFFFFFF, w1).  w1 is passed
 * WHOLE -- it is an address, and masking it would be a real defect. */
/* 0x1001E300 -- opcode 0xDD, 32 bytes.  Re-aim that texture at a new source
 * address, through the hook slot at 0x118ED1D0, and return p + 8. */
/* (port-only BrDlGlRetarget removed) */


/* ==================================================================== */
/* opcode 0xDF -- park a scalar for the texture-rect helper             */
/* ==================================================================== */
/* THE TRACE.  Glide-only; the D3D 0xDF (0x1001CD80) is the same shape over
 * 0x104C5174 and is slice2_16.c's BrGbiSet4C5174.
 *
 *   1001EB30  mov  eax,[esp+4]        NOTE: no push precedes this, so the
 *                                     argument really is at +4 here, where
 *                                     the other six handlers see it at +8 or
 *                                     +0xC behind their own pushes.
 *   1001EB34  mov  ecx,[eax+4]        w1
 *   1001EB37  add  eax,8
 *   1001EB3A  mov  [0x105D17C4],ecx
 *
 * The store is a plain dword move -- the handler does not interpret it.  Its
 * one reader (0x1002171C, inside the texture-rect helper 0x100215C0) does
 * `fld [0x105D17C4] / fdiv [0x100A9A54]`, so the VALUE is a float; see
 * BrDlGlGet5D17C4. */
/* 0x1001EB30 -- opcode 0xDF, 17 bytes.  Store w1 in the global 0x105D17C4
 * and return p + 8. */
/* (port-only BrDlGlSet5D17C4 removed) */


/* ==================================================================== */
/* opcode 0xE1 -- fill rectangle, integer corners                       */
/* ==================================================================== */
/* THE TRACE.  Shared with D3D 0x1001C7A0.  CONVENTIONS.md already records "command byte
 * 0xE1 is FILL RECTANGLE with integer corners here", and the dispatch table
 * pins it: 0x100A9A58 + 0xE1*4 holds 0x1001E720.  A sibling analysis of the
 * N64 ROM found that title never emits 0xE1 at all, so this is a PC-side
 * repurposing rather than a misread of stock F3D.
 *
 * The register trace, and the pushes are the whole point:
 *
 *   1001E722  mov esi,[esp+0xC]           the argument, behind push ebx/esi
 *   1001E726  mov edx,[0x100A7518]        H, the grSstWinOpen height
 *   1001E72D  mov ebx,edx                 ebx = H
 *   1001E72F  mov eax,[esi+4]             w1
 *   1001E732  mov ecx,[esi]               w0
 *   1001E734  mov edi,eax
 *   1001E736  shl edi,0x14 ; sar edi,0x14     edi = s12(w1)       == uly
 *   1001E73C  sub ebx,edi                     ebx = H - uly
 *   1001E73E  mov edi,ecx
 *   1001E740  shl ecx,0x14                    (ecx and edi both from w0)
 *   1001E743  shl edi,8
 *   1001E746  sar ecx,0x14                    ecx = s12(w0)       == lry
 *   1001E749  sar edi,0x14                    edi = s12(w0 >> 12) == lrx
 *   1001E74C  sub edx,ecx                     edx = H - lry
 *   1001E74E  inc edi                         edi = lrx + 1
 *   1001E74F  shl eax,8
 *   1001E752  push ebx                        H - uly
 *   1001E753  dec edx                         edx = H - lry - 1
 *   1001E754  push edi                        lrx + 1
 *   1001E755  push edx                        H - lry - 1
 *   1001E756  sar eax,0x14                    eax = s12(w1 >> 12) == ulx
 *   1001E759  push eax                        ulx
 *   1001E75A  call 0x1001E380
 *   1001E762  lea  eax,[esi+8]
 *
 * cdecl -- last push first -- so the call is
 *     0x1001E380(ulx, H - lry - 1, lrx + 1, H - uly)
 * which is (minX, minY, maxX, maxY) in Glide's bottom-up window, matching the
 * four clamps 0x1001E380 opens with.
 *
 * w0 CARRIES THE LOWER-RIGHT CORNER and w1 the upper-left -- stock G_FILLRECT
 * packing, and the OPPOSITE way round from G_SETSCISSOR below.  Getting that
 * backwards mirrors the rectangle.
 *
 * The sibling 0xF6 (0x1001E320) is the same function with `sar 0x16` and an
 * `and 0x3FF` on each field instead of `sar 0x14`: 10.2, divided by four, and
 * the sign masked away.  0xE1 does none of that -- its corners are signed. */
/* 0x1001E720 -- opcode 0xE1, 73 bytes.  Fill a screen rectangle whose four
 * corners are signed 12-bit INTEGERS, by calling the emitter 0x1001E380 with
 * (ulx, H - lry - 1, lrx + 1, H - uly); returns p + 8. */
/* (port-only BrDlGlFillRect removed) */


/* ==================================================================== */
/* opcodes 0xE2 and 0xED -- set the clip window, two conventions        */
/* ==================================================================== */
/* THE TRACE.  Both Glide-only (neither is in config/brally/shared.csv), and the two are
 * SAME handler over two coordinate conventions -- exactly the relationship
 * 0xE1 has with 0xF6.  The split is confirmed independently in BRD3D.dll,
 * whose 0xE2 (0x1001CE70) shifts by 12 and masks 0xFFF while its 0xED
 * (0x1001CDA0) shifts by 14 and masks 0x3FF, at the same two instructions.
 *
 * 0x1001EB50 (0xED), and 0x1001EBC0 (0xE2) differs only in the four
 * shift/mask pairs marked:
 *
 *   1001EB52  mov esi,[esp+0xC]           the argument, behind push ebx/esi.
 *                                         NOTE it is read BEFORE the third
 *                                         push (edi) at 1001EB5C, so +0xC is
 *                                         right and +0x10 would be wrong --
 *                                         a displacement means nothing
 *                                         without the esp it is relative to.
 *   1001EB56  mov edx,[0x100A7518]        H
 *   1001EB5D  mov edi,edx
 *   1001EB61  shr eax,0xE ; and eax,0x3FF     <-- 0xE2: shr 0xC / and 0xFFF
 *   1001EB69  mov [0x105D17BC],eax            minX = ulx
 *   1001EB70  shr ecx,2   ; and ecx,0x3FF     <-- 0xE2: no shift / and 0xFFF
 *   1001EB79  sub edi,ecx
 *   1001EB7B  mov [0x105CCFE0],edi            maxY = H - uly
 *   1001EB84  shr ecx,0xE ; and ecx,0x3FF     <-- 0xE2: shr 0xC / and 0xFFF
 *   1001EB8D  push edi                        H - uly
 *   1001EB8E  mov [0x105D17B8],ecx            maxX = lrx
 *   1001EB97  shr ebx,2   ; and ebx,0x3FF     <-- 0xE2: no shift / and 0xFFF
 *   1001EBA0  push ecx                        lrx
 *   1001EBA1  sub edx,ebx
 *   1001EBA3  push edx                        H - lry
 *   1001EBA4  push eax                        ulx
 *   1001EBA5  mov [0x105D17C0],edx            minY = H - lry
 *   1001EBAB  call 0x100729D2  ->  glide2x.dll!grClipWindow
 *   1001EBB0  lea  eax,[esi+8]
 *
 * cdecl: grClipWindow(ulx, H - lry, lrx, H - uly) == (minx, miny, maxx, maxy).
 *
 * THE SHIFTS ARE `shr`, NOT `sar`, and there is no sign fold on either form --
 * unlike 0xE1 three functions up.  Preserved.
 *
 * THE Y FLIP IS THE POINT.  An F3D scissor has uly ABOVE lry in a top-down
 * screen; Glide's origin is at the bottom, so both are subtracted from the
 * window height and the two swap roles.  Store them unflipped and the window
 * comes out inverted -- minY above maxY -- which is what test_br_dlglide.c
 * asserts against. */
/* The body both scissor opcodes share.  Deliberately NOT banner-tagged with
 * either address -- 0x1001EBC0 and 0x1001EB50 are two functions in the
 * original, and each is claimed below by the wrapper that IS it.  They
 * differ only in the shift and mask applied to each of the four fields. */
/* (port-only br_dlgl_scissor removed) */


/* 0x1001EBC0 -- opcode 0xE2, 97 bytes.  The scissor with plain 12-bit
 * integer fields: (w >> 12) & 0xFFF and w & 0xFFF. */
/* @n64 0x80219A1C located */
/* (port-only BrDlGlScissorInt removed) */


/* 0x1001EB50 -- opcode 0xED, 103 bytes.  The scissor with 10.2 fields:
 * (w >> 14) & 0x3FF and (w >> 2) & 0x3FF. */
/* @n64 0x80219A3C located */
/* (port-only BrDlGlScissorFrac removed) */


/* ==================================================================== */
/* opcode 0xF2 -- set tile size.  DELEGATED, and counted.               */
/* ==================================================================== */
/* This is a FRONTIER, not a placeholder: it does nothing, says so, and a run
 * reports how many 0xF2 commands reached it.  Nothing downstream behaves as
 * though the tile size had been set.
 *
 * The real transcription is br_dl.c's static br_dl_settilesize, verified
 * instruction by instruction against 0x1001EC30 by test_br_dlglide.c, which
 * drives it through BrDlRun rather than duplicating it here.  Duplicating it
 * would give one original address two host definitions -- the failure
 * CONVENTIONS.md's "Aliased storage" section is about. */
/* DELEGATED, NOT TRANSCRIBED.  The address is written without a leading
 * banner on purpose: tools/brally/isported.py attributes a banner whose first
 * token is an address to the function beneath it, and this function is a
 * counted frontier, not a port.  Opcode 0xF2 is 178 bytes at Glide
 * 0x1001EC30 and its transcription is br_dl.c's br_dl_settilesize; this
 * entry advances eight, counts itself, and decodes nothing. */
/* (port-only BrDlGlSetTileSize removed) */


/* ==================================================================== */
/* the seven slots of 0x100A9A58 this module owns                       */
/* ==================================================================== */

/* (port-only BrDlGlDispatch removed) */


/* -- Ghidra-matched functions --------------------------- */
/* grBufferNumPending: prototype in br_funcs.h */
/* grBufferSwap: prototype in br_funcs.h */

/* WHAT IT DOES: spin-wait until the Glide back-buffer is idle, then swap. */
/* @implements 0x1001DD50 glide BrGlideFlipWait */

void BrGlideFlipWait(void)

{
  int iVar1;

  /* the original spun here until the card had no buffer pending; the
     renderer presents in order, so none ever is */
  br_gfx_present();
  return;
}

/* grAlphaBlendFunction: prototype in br_funcs.h */
/* grAlphaTestFunction: prototype in br_funcs.h */
/* grAlphaCombine: prototype in br_funcs.h */
/* grColorCombine: prototype in br_funcs.h */
/* grDepthBufferFunction: prototype in br_funcs.h */
/* grDepthMask: prototype in br_funcs.h */
/* grClipWindow: prototype in br_funcs.h */
/* grCullMode: prototype in br_funcs.h */
/* grDrawTriangle: prototype in br_funcs.h */
/* grBufferClear: prototype in br_funcs.h */

/* The live Glide scissor/window state 0x1001E380 clamps against and
 * restores on exit.  Written by the scissor handlers (0xE2/0xED). */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x105D17BC */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x105D17C0 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x105D17B8 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x105CCFE0 */
/* 0xFC's latched combine words -- the magic pair below means "flat prim
 * colour", selecting the float prim channels over the RGBA5551 fill bytes. */
/* 64-bit core: declared once, in br_globals.h or its struct's header */  /* 0x105D17AC */
/* 64-bit core: declared once, in br_globals.h or its struct's header */  /* 0x105D17B0 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */      /* 0x105D17A4, 0..255 (NOT 0..1) */
/* 64-bit core: declared once, in br_globals.h or its struct's header */      /* 0x105D17B4 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */      /* 0x105CE2D0 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */      /* 0x105CD9F0 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */      /* 0x105CCD40, 0xF7's unpacked fill bytes */
/* 64-bit core: declared once, in br_globals.h or its struct's header */      /* 0x105CCFD8 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */      /* 0x105D17A0 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */      /* 0x105CE208 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x105CE2D4, 0x504340 = triangle path */

/* glide2.h GrVertex, 0x3C bytes.  Only x, y, r, g, b, a, oow are written. */
typedef BrGfxVertex BrGrVertex;     /* glide.h; only x, y, r, g, b, a, oow are written */

/* 0x1001E380 -- the 914-byte rectangle emitter (opcodes 0xE1/0xF6 land
 * here).  Clamp the corners into the live window, pick the colour source
 * by the latched combine words, then either draw two triangles (mode
 * 0x504340) or clip+grBufferClear.  Colour bytes are four SEPARATE
 * uint8_t locals -- the dword-read + and 0xff widening in the bytes is
 * VC5's normal codegen for reading them back, not a source-level mask. */
/* WHAT IT DOES: paint one solid-colour rectangle through Glide, in the
 * current fill colour. Clips the corners to the active scissor box first,
 * then hands the hardware two triangles making up the rectangle. This is what
 * the display list's fill commands end up calling. */
/* @implements 0x1001E380 glide BrGlRectFill */
void BrGlRectFill(int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
    uint8_t bR, bG, bB, bA;
    BrGrVertex vB, vA, vC, vD;

    /* x1's clamp reads through a temp -- x1 itself stays memory-homed
     * (orig: cmp via scratch ecx, slot-only store, every later use
     * re-reads the slot). */
    {
        int32_t t1 = x1;
        if (t1 < BrGlClipMinX) x1 = BrGlClipMinX;
    }
    if (y1 < BrGlClipMinY) y1 = BrGlClipMinY;
    if (x2 > BrGlClipMaxX) x2 = BrGlClipMaxX;
    if (y2 > BrGlClipMaxY) y2 = BrGlClipMaxY;

    if (BrGlCombineW0 == 0xFCFFFFFFu && BrGlCombineW1 == 0xFFFDF6FBu) {
        bR = (uint8_t)(int32_t)BrGbiRectG_5D17A4;
        bG = (uint8_t)(int32_t)BrGbiRectG_5D17B4;
        bB = (uint8_t)(int32_t)BrGbiRectG_5CE2D0;
        bA = (uint8_t)(int32_t)BrGlPrimA;
    } else {
        bR = BrGlFillR;
        bG = BrGlFillG;
        bB = BrGlFillB;
        bA = BrGlFillA;
    }

    if (BrGlRectMode == 0x504340) {
        /* Vertex-major in C, B, A, D order with the conversions written
         * inline -- CSE gives each converted value one integer-register
         * home, and /Op serializes each fild through the one scratch
         * slot. */
        vC.x = (float)x1;  vC.y = (float)y2;  vC.oow = 1.0f;
        vC.r = (float)bR;  vC.g = (float)bG;
        vC.b = (float)bB;  vC.a = (float)bA;
        vB.x = (float)x2;  vB.y = (float)y2;  vB.oow = 1.0f;
        vB.r = (float)bR;  vB.g = (float)bG;
        vB.b = (float)bB;  vB.a = (float)bA;
        vA.x = (float)x1;  vA.y = (float)y1;  vA.oow = 1.0f;
        vA.r = (float)bR;  vA.g = (float)bG;
        vA.b = (float)bB;  vA.a = (float)bA;
        vD.x = (float)x2;  vD.y = (float)y1;  vD.oow = 1.0f;
        vD.r = (float)bR;  vD.g = (float)bG;
        vD.b = (float)bB;  vD.a = (float)bA;

        g_brGfx.blend = (BrGfxBlend){ 1, 5, 4, 0 };
        g_brGfx.alpha_test = 7;
        g_brGfx.alpha = (BrGfxCombine){ 1, 0, 0, 2, 0 };
        g_brGfx.color = (BrGfxCombine){ 1, 0, 0, 2, 0 };
        g_brGfx.depth_func = 7;
        g_brGfx.depth_mask = 0;
        g_brGfx.clip = (BrGfxRect){ x1, y1, x2, y2 };
        g_brGfx.cull = 0;
        br_gfx_triangle(&vA, &vB, &vC);
        br_gfx_triangle(&vA, &vD, &vB);
        g_brGfx.clip = (BrGfxRect){ BrGlClipMinX, BrGlClipMinY, BrGlClipMaxX, BrGlClipMaxY };
        g_brGfx.cull = 0;
        g_brGfx.alpha = (BrGfxCombine){ 3, 8, 1, 1, 0 };
        return;
    }

    g_brGfx.clip = (BrGfxRect){ x1, y1, x2, y2 };
    br_gfx_clear(((((uint32_t)bR << 8 | bG) << 8 | bB) << 8) | bA,
                  0, 0xFFFF);
    g_brGfx.clip = (BrGfxRect){ BrGlClipMinX, BrGlClipMinY, BrGlClipMaxX, BrGlClipMaxY };
}

/* grAlphaTestReferenceValue: prototype in br_funcs.h */
/* grDepthBufferFunction: prototype in br_funcs.h */

/* Glide-side blend/test shadow state.  The four blend shadows mirror the
 * grAlphaBlendFunction argument order exactly. */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x105CCC70 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */        /* 0x105D17D4 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */       /* 0x105D17A8 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */       /* 0x105D1758 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */         /* 0x105CCFD4 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */         /* 0x105CCFE4 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x105CE2E0 */

/* 0x10021270 -- the Glide render-mode dispatcher (BrGbiCall slot; the D3D
 * twin 0x10020FA0 in slice5_60.c is a dirty-bit state machine, DIFFERENT
 * CODE).  766 bytes, an if/else chain on the mode word driving the
 * grAlphaTest/AlphaCombine/AlphaBlend/DepthBuffer state directly. */
/* WHAT IT DOES: translate one N64 render-mode word into the equivalent Glide
 * hardware state -- alpha test, alpha combine, blending and depth buffering.
 * The game still speaks the N64's display-list language, so every mode change
 * has to be mapped onto the 3dfx card here. A long if/else chain over the
 * known mode words, matching the original's shape. */
/* @implements 0x10021270 glide BrGlGbiCall */
void BrGlGbiCall(uint32_t w1)
{
    g_brGfx.depth_mask = 1;

    if (w1 == 0x00504F50u) {
        g_brGfx.alpha_ref = 8;
        BrGlAtestFuncShadow = 6;
        g_brGfx.alpha_test = 6;
        if (BrGlBlendLatch == 0) {
            g_brGfx.alpha = (BrGfxCombine){ 3, 8, 1, 1, 0 };
            BrGlBlendSrcRGB = 1;
            BrGlBlendDstRGB = 5;
            BrGlBlendSrcA   = 4;
            BrGlBlendDstA   = 0;
            g_brGfx.blend = (BrGfxBlend){ 1, 5, 4, 0 };
        }
        BrGlDepthFuncShadow = 2;
        g_brGfx.depth_func = 2;
        return;
    }
    if (w1 == 4u) {
        g_brGfx.alpha_ref = 8;
        BrGlAtestFuncShadow = 6;
        g_brGfx.alpha_test = 6;
        if (BrGlBlendLatch == 0) {
            g_brGfx.alpha = (BrGfxCombine){ 3, 8, 1, 1, 0 };
            BrGlBlendSrcRGB = 1;
            BrGlBlendDstRGB = 4;
            BrGlBlendSrcA   = 4;
            BrGlBlendDstA   = 0;
            g_brGfx.blend = (BrGfxBlend){ 1, 4, 4, 0 };
        }
        BrGlDepthFuncShadow = 2;
        g_brGfx.depth_func = 2;
        return;
    }
    if (w1 == 0x0C184240u) {
        g_brGfx.alpha_ref = 0x80;
        BrGlAtestFuncShadow = 6;
        g_brGfx.alpha_test = 6;
        return;
    }
    if (w1 == 0x00504240u) {
        g_brGfx.alpha_ref = 8;
        BrGlAtestFuncShadow = 6;
        g_brGfx.alpha_test = 6;
        if (BrGlBlendLatch == 0) {
            g_brGfx.alpha = (BrGfxCombine){ 3, 8, 1, 1, 0 };
            BrGlBlendSrcRGB = 1;
            BrGlBlendDstRGB = 5;
            BrGlBlendSrcA   = 4;
            BrGlBlendDstA   = 0;
            g_brGfx.blend = (BrGfxBlend){ 1, 5, 4, 0 };
        }
        return;
    }
    if (w1 == 3u) {
        BrGlBlendLatch = 0;
        return;
    }
    if (w1 == 1u) {
        BrGlDepthFuncShadow = 3;
        g_brGfx.depth_func = 3;
        g_brGfx.depth_mask = 0;
        return;
    }
    if (w1 == 0u) {
        BrGlDepthFuncShadow = 1;
        g_brGfx.depth_func = 1;
        return;
    }
    if (w1 == 2u) {
        g_brGfx.alpha = (BrGfxCombine){ 3, 4, 1, 2, 0 };
        BrGlBlendSrcRGB = 1;
        BrGlBlendDstRGB = 4;
        BrGlBlendSrcA   = 4;
        BrGlBlendDstA   = 0;
        g_brGfx.blend = (BrGfxBlend){ 1, 4, 4, 0 };
        g_brGfx.depth_mask = 0;
        BrGlBlendLatch = 1;
        return;
    }
    if (w1 == 0x0D1849D8u) {
        g_brGfx.alpha = (BrGfxCombine){ 3, 4, 1, 2, 0 };
        BrGlBlendSrcRGB = 1;
        BrGlBlendDstRGB = 5;
        BrGlBlendSrcA   = 4;
        BrGlBlendDstA   = 0;
        g_brGfx.blend = (BrGfxBlend){ 1, 5, 4, 0 };
        g_brGfx.depth_mask = 0;
        BrGlBlendLatch = 1;
        return;
    }
    if (w1 & 0x1800u) {
        if (w1 & 0x10000u) {
            g_brGfx.alpha_ref = 0x80;
            BrGlAtestFuncShadow = 6;
            g_brGfx.alpha_test = 6;
            return;
        }
        g_brGfx.alpha_ref = 1;
        BrGlAtestFuncShadow = 6;
        g_brGfx.alpha_test = 6;
        if (BrGlBlendLatch == 0) {
            g_brGfx.alpha = (BrGfxCombine){ 3, 8, 1, 1, 0 };
            BrGlBlendSrcRGB = 1;
            BrGlBlendDstRGB = 5;
            BrGlBlendSrcA   = 4;
            BrGlBlendDstA   = 0;
            g_brGfx.blend = (BrGfxBlend){ 1, 5, 4, 0 };
        }
        g_brGfx.depth_mask = 0;
        return;
    }
    if (BrGlBlendLatch == 0) {
        g_brGfx.alpha = (BrGfxCombine){ 3, 8, 1, 1, 0 };
        BrGlBlendSrcRGB = 4;
        BrGlBlendDstRGB = 0;
        BrGlBlendSrcA   = 4;
        BrGlBlendDstA   = 0;
        g_brGfx.blend = (BrGfxBlend){ 4, 0, 4, 0 };
    }
    BrGlAtestFuncShadow = 7;
    g_brGfx.alpha_test = 7;
}

/* grGlideInit: prototype in br_funcs.h */
/* grSstQueryHardware: prototype in br_funcs.h */
/* grSstSelect: prototype in br_funcs.h */

/* BrGl_1001DD70: prototype in br_funcs.h */
/* BrGl_1001DD80: prototype in br_funcs.h */

/* 64-bit core: declared once, in br_globals.h or its struct's header */        /* 0x106B7AB8 -> 0x1001DD50 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */       /* 0x106B7ABC -> 0x1001DD70 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */     /* 0x105CCBD8, grSstQueryHardware out */
/* 64-bit core: declared once, in br_globals.h or its struct's header */          /* 0x105CCBDC */
/* 64-bit core: declared once, in br_globals.h or its struct's header */        /* 0x105CCBD0 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */        /* 0x105CCC6C */
/* 64-bit core: declared once, in br_globals.h or its struct's header */         /* 0x105CCBE0 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */         /* 0x105CCBE4 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */         /* 0x105CCBE8 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */         /* 0x105CCBEC */
/* 64-bit core: declared once, in br_globals.h or its struct's header */         /* 0x100A7514 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */         /* 0x100A7518 */

/* 0x1001E080 -- Glide bring-up: install the flip hooks, init Glide, probe
 * the SST, derive two hardware parameters by board type, then hand the
 * screen size to 0x1001DD80.  (Renderer slot; the D3D twin 0x1001BAE0 in
 * br_objlife.c is DIFFERENT CODE.)
 *
 * ONE residue region of 3 bytes, and it is the documented CROSS-JUMPING
 * class (see docs/brally/VC5-IDIOMS.md): the function has no frame, so both exits
 * are a bare `ret`, and our cl merges them -- a 6-byte near `je` to the
 * tail -- where the original duplicated the ret and jumped over it with a
 * 2-byte `jne`.  All 40 other instructions are byte-identical.
 * Probed and dead: early-return vs nested-if vs else-return vs explicit
 * trailing return; and all five sweep variants (/O2 wins at 66 diffs, so
 * /Od, /Od /Op, /O2 /Op and /O2 /Oy- are worse).
 *
 * NOW TAGGED, 2026-09-03.  It was withheld, which left the function
 * invisible to triage while a FALSE TWIN claimed the same address:
 * br_objlife.c's BrInstall_1001BAE0 carried `@implements 0x1001BAE0 d3d`,
 * and config/brally/shared.csv maps that to Glide 0x1001E080.  The D3D function
 * is 26 bytes of two pointer stores; this one is 173 bytes of 3dfx
 * bring-up.  Same renderer slot, different code.  That tag is now
 * @d3donly. */
/* @t4-pass 0x1001E080 1 2026-09-07 probes 22 bytes 176 insns 40 regions 1 rows 7 census yes  (tools/brally/crank.py) */
/* @t4-pass 0x1001E080 2 2026-09-07 probes 23 bytes 176 insns 40 regions 1 rows 7 census yes  (tools/brally/crank.py) */
/* WHAT IT DOES: bring the 3dfx card up: installs the frame-flip hooks,
 * initialises Glide, and returns without opening a window if no Voodoo
 * hardware is present -- which is how the game discovers it must fall back. */
/* @t4-pass 0x1001E080 3 2026-09-10 probes 23 bytes 176 insns 40 regions 1 rows 3 census yes  (tools/brally/crank.py) */
/* @t4-pass 0x1001E080 4 2026-09-10 probes 23 bytes 176 insns 40 regions 1 rows 3 census yes  (tools/brally/crank.py) */
/* @t4-pass 0x1001E080 5 2026-09-10 probes 43 bytes 176 insns 40 regions 1 rows 3 census yes  (tools/brally/crank.py) */
/* @t3 0x1001E080 2026-09-10 -- CERTIFIED COMPLETE, NOT BYTE-EXACT.
 * @t3-measure bytes 176/173 insns 40/41 rows 2+1 regions 1 oracle UNCLASSIFIED
 * @t3-effort passes 5 zero-movement 4 5
 * residue after tools/brally/crank.py: 43 compiles this pass, levers accepted: none;
 * every candidate and score is in build/brally/win32/match/crank.log.
 * Do not reopen before the end-grind. */
/* @t4-pass 0x1001E080 6 2026-09-19 probes 23 bytes 176 insns 40 regions 1 rows 3 census yes  (tools/brally/crank.py) */
/* @implements 0x1001E080 glide BrGlInstall */
void BrGlInstall(void)
{
    BrGlFlipHook  = (void *)BrGlideFlipWait;
    BrGlFlipHook2 = (void *)br_gfx_shutdown;   /* 0x1001DD70 is a jump to it */
    /* The original asked the card what it was and sized itself to the
     * answer. The configuration it took on the card it was written for: one
     * texture unit, 4 MB of frame buffer. */
    (DAT_105ccb68[26]) = 1;
    BrGlHwParamB = 4;
    BrGlideResOpen((*(int32_t *)&BrGbiRectG_A7514), (*(int32_t *)&BrGbiRectG_A7518));
    return;
}

/* 0x1001E7A0 -- the G_SETCOMBINE classifier behind 0x1001E770 (br_dlcmd.c).
 * Renderer slot; the D3D function at the same slot (0x1001C820) is
 * DIFFERENT CODE.  br_dl.c's BrDlClassifyCombine is the table form of this
 * same chain for the port; this is the chain as compiled.
 *
 * A flat if / else-if chain of exact (w0, w1) tests, one row per recognised
 * combine, each row ending in its own grColorCombine call.  VC5 tail-merges
 * every `(3, 8, 1, x, 0)` call onto one `push 3 / call` at 0x1001E8F4, and
 * threads the shared `w0 == 0xFCFFFFFF` test between the fifth and sixth
 * rows but NOT between the first and second (the first row's block also
 * carries the fDecal clear, so it is not a pure compare block).  The decal
 * row is the only one that sets 0x105CDA04; the tail then swaps dispatch
 * slot 0x04 (0x100A9A68) between the two lit vertex transforms 0x10021C70
 * and 0x100221D0, and only ever between those two. */
/* grConstantColorValue: prototype in br_funcs.h */
/* BrDlLightSetup_10021C70: prototype in br_funcs.h */
/* BrDlLightSetup_100221D0: prototype in br_funcs.h */
/* 64-bit core: declared once, in br_globals.h or its struct's header */          /* 0x105CDA04 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */              /* 0x100A9A68 dispatch-table slot 0x04 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */

/* WHAT IT DOES: recognise which of the game's texture-and-lighting recipes a
 * display list just asked for, by comparing the two combine words against
 * every recipe the game ever uses, and program the 3dfx colour combiner to
 * the matching Glide setting. The decal recipe is remembered, because it
 * needs a different vertex-lighting routine, which is swapped in here. */
/* @implements 0x1001E7A0 glide BrGlSetCombine */
void BrGlSetCombine(unsigned w0, unsigned w1)
{
    BrGbiRectG_5CDA04 = 0;
    if (w0 == 0xFCFFFFFFu && w1 == 0xFFFCF87Cu) {
        g_brGfx.color = (BrGfxCombine){ 3, 8, 1, 1, 0 };
    } else if (w0 == 0xFCFFFFFFu && w1 == 0xFFFE793Cu) {
        g_brGfx.color = (BrGfxCombine){ 1, 0, 0, 2, 0 };
    } else if (w0 == 0xFC567EACu && w1 == 0xFFFFF3F9u) {
        g_brGfx.constant = 0xFF;
        g_brGfx.color = (BrGfxCombine){ 3, 8, 1, 2, 0 };
    } else if (w0 == 0xFCFF97FFu && w1 == 0xFF2DFEFFu) {
        g_brGfx.color = (BrGfxCombine){ 3, 8, 1, 2, 0 };
    } else if (w0 == 0xFCFFFFFFu && w1 == 0xFFFDF2F9u) {
        g_brGfx.color = (BrGfxCombine){ 3, 8, 1, 2, 0 };
    } else if (w0 == 0xFCFFFFFFu && w1 == 0xFFFF73B9u) {
        g_brGfx.constant = 0xFFFFFFFF;
        g_brGfx.color = (BrGfxCombine){ 3, 8, 1, 2, 0 };
    } else if (w0 == 0xFC127E08u && w1 == 0xF3FFF2F8u) {
        if ((*(int *)((char *)&g_aBrEntRecs + 0x7C)) != 0 || (*(int *)((char *)&g_aBrEntRecs + 0x84)) != 0)
            g_brGfx.color = (BrGfxCombine){ 7, 4, 1, 1, 0 };
    } else if (w0 == 0xFC317E02u && (w1 == 0x5FFEF3FAu || w1 == 0x51FEF3FAu)) {
        g_brGfx.color = (BrGfxCombine){ 3, 1, 0, 1, 0 };
        BrGbiRectG_5CDA04 = 1;
    } else if (w0 == 0xFC127FFFu && w1 == 0xFFFFF838u) {
        g_brGfx.constant = 0;
        g_brGfx.color = (BrGfxCombine){ 3, 8, 1, 2, 0 };
    } else {
        g_brGfx.color = (BrGfxCombine){ 3, 1, 0, 1, 0 };
    }

    /* The decal arm is the `if`: the original falls through into it and
     * jumps (je) to the clear arm. */
    if (BrGbiRectG_5CDA04 != 0) {
        if ((*(void * *)&g_brGbi0A79F0[4]) == (void *)BrDlVtxLit)
            (*(void * *)&g_brGbi0A79F0[4]) = (void *)BrDlVtxLitDecal;
    } else {
        if ((*(void * *)&g_brGbi0A79F0[4]) == (void *)BrDlVtxLitDecal)
            (*(void * *)&g_brGbi0A79F0[4]) = (void *)BrDlVtxLit;
    }
}

