/* br_glidestate.c -- drawing: putting the 3dfx card into a drawing state.
 *
 * RESPONSIBILITY: drawing/ -- turn geometry and images into pixels.
 *
 * Filed out of slice2_17.c, an address batch and not a module.  Everything
 * here talks to Glide directly: the standard render state a frame opens
 * with, the fog table, binding one texture slot to the card, and emptying
 * the card's texture table again.
 *
 * slice2_17.c's preamble is carried over verbatim.  An include set that
 * looks redundant has already been shown elsewhere in this module to move
 * VC5's register allocation (see br_rdpmode.c), so nothing is trimmed here
 * on the grounds that it is unused.
 */
/* slice2_17.h prototypes a list pointer the original never takes. */
#define BrPtrListContains BrPtrListContains_port
/* The original is /MD: CRT calls go through the import table (FF 15). */
#define _CRTIMP __declspec(dllimport)
#include "br_dl.h"   /* br_globals: its objects */
#include "slice1_05.h"   /* br_globals: its objects */
#include "slice2_17.h"
#undef BrPtrListContains

#include <math.h>
#include <stdio.h>
#include <string.h>


/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* guFogGenerateLinear: prototype in br_funcs.h */
/* grFogTable: prototype in br_funcs.h */

/* WHAT IT DOES: choose the fog distances for the current situation and hand
 * them to the fog table generator. Three of the four cases share the same
 * wide range and only the ordinary in-race case pulls the fog in close,
 * which is why the branch chain looks redundant. */
/* @implements 0x10023AA0 glide FUN_10023aa0 */
/* auto-filed from ghidra --refine; transforms: as-is */

void FUN_10023aa0(void)

{
  if ((*(int *)((char *)&g_aBrEntRecs + 0x78)) != 0) {
    if ((*(int *)((char *)&g_aBrEntRecs + 0x84)) != 0) {
      br_gfx_fog_linear(&DAT_105d1718,-100.0f,300.0f);
    }
    else if ((*(int *)((char *)&g_aBrEntRecs + 0x80)) != 0) {
      br_gfx_fog_linear(&DAT_105d1718,-100.0f,300.0f);
    }
    else if ((*(int *)((char *)&g_aBrEntRecs + 0x7C)) != 0) {
      br_gfx_fog_linear(&DAT_105d1718,60.0f,200.0f);
    }
    else {
      br_gfx_fog_linear(&DAT_105d1718,-40.0f,220.0f);
    }
  }
  memcpy(g_brGfx.fog_table, &DAT_105d1718, BR_GFX_FOG_TABLE_SIZE);
  return;
}

/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* shadow of the alpha-blend RGB source factor */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* shadow of the alpha-blend RGB dest factor   */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* shadow of the alpha-blend A source factor   */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* shadow of the alpha-blend A dest factor     */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* DL nesting depth, reset to 0 each frame     */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* previous frame's millisecond timestamp      */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* most recent frame delta (ms)                */
/* 64-bit core: declared once, in br_globals.h or its struct's header */  /* 0x100B4C28  ring length                      */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x100B4C2C  ring write index (< 0 == empty) */
/* 64-bit core: declared once, in br_globals.h or its struct's header *//* 0x10B73348  base of the inline sample ring  */
/* 64-bit core: declared once, in br_globals.h or its struct's header */  /* the status/watermark text drawn each frame  */

typedef void (*BrFlipHook)(void);
/* 64-bit core: declared once, in br_globals.h or its struct's header */      /* 0x106B7AB8  buffer-flip callback   */
/* 64-bit core: declared once, in br_globals.h or its struct's header */     /* DL write cursor                    */

/* grAlphaCombine: prototype in br_funcs.h */
/* grAlphaBlendFunction: prototype in br_funcs.h */
/* grDepthMask: prototype in br_funcs.h */
/* BrTexQueuePop: prototype in br_funcs.h */
/* BrGbiRun: prototype in br_funcs.h */
/* BrSetGlobal_ABB30: prototype in br_funcs.h */
/* BrTextDraw: prototype in br_funcs.h */
/* BrSub10075020: prototype in br_funcs.h */

/* WHAT IT DOES: shows one finished frame. It resets the card to the frame's
 * standard alpha/blend/depth state, runs the display list it was handed,
 * lays a line of status text over the top, flips the finished image to the
 * screen, and then folds this frame's duration into the running table of
 * frame times the FPS readout averages. */
/* @t4-pass 0x10023B70 1 2026-09-10 probes 40 bytes 273 insns 78 regions 2 rows 0 census yes  (tools/brally/crank.py) */
/* @t4-pass 0x10023B70 2 2026-09-10 probes 40 bytes 273 insns 78 regions 2 rows 0 census yes  (tools/brally/crank.py) */
/* @t3 0x10023B70 2026-09-10 -- CERTIFIED COMPLETE, NOT BYTE-EXACT.
 * @t3-measure bytes 273/273 insns 78/78 rows 0+0 regions 2 oracle UNCLASSIFIED
 * @t3-effort passes 2 zero-movement 1 2
 * residue after tools/brally/crank.py: 40 compiles this pass, levers accepted: none;
 * every candidate and score is in build/brally/win32/match/crank.log.
 * Do not reopen before the end-grind. */
/* @implements 0x10023B70 glide BrFramePresent */
void BrFramePresent(BrGfxWords *pCmd)
{
    BrGfxWords aList[0x1000];
    int now, delta, count, gate;

    g_brGfx.alpha = (BrGfxCombine){ 3, 8, 1, 1, 0 };
    (*(int *)&BrGlBlendSrcRGB) = 4;
    (*(int *)&BrGlBlendDstRGB) = 0;
    (*(int *)&BrGlBlendSrcA) = 4;
    (*(int *)&BrGlBlendDstA) = 0;
    g_brGfx.blend = (BrGfxBlend){ 4, 0, 4, 0 };
    g_brGfx.depth_mask = 1;
    DAT_105ccfe8 = 0;
    BrTexQueuePop();
    BrGbiRun(pCmd);

    /* Build a one-item list in place: the text draw appends its commands
     * through the shared cursor, then we cap it with the end marker and run
     * the local list. */
    (*(BrGfxWords * *)&g_BrGfxPtr) = aList;
    BrSetGlobal_ABB30(0x14);
    BrTextDraw(&(DAT_118ee590[0]), 0, 0x3c);
    {
        BrGfxWords *p = (*(BrGfxWords * *)&g_BrGfxPtr)++;
        p->w0 = 0xB8000000u;
        p->w1 = 0;
    }
    BrGbiRun(aList);

    ((void (*)(void))BrGlFlipHook)();

    now = BrSub10075020();
    delta = now - DAT_105d17dc;
    DAT_105d17dc = now;
    DAT_105d17e0 = delta;
    count = (*(int *)&g_BrFpsCountB);
    gate = (*(int *)&g_BrFpsGateB);
    if (gate < 0) {
        gate = 0;
        if (count > 0) {
            /* First frame: seed every slot with this delta. */
            int i;
            for (i = 0; i < count; ++i)
                g_aBrFpsSamplesB[i] = delta;
            gate = count;
        }
    }
    ++gate;
    (*(int *)&g_BrFpsGateB) = gate;
    if (gate >= count) {
        (*(int *)&g_BrFpsGateB) = gate = 0;
    }
    g_aBrFpsSamplesB[gate] = delta;
}

/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* grClipWindow: prototype in br_funcs.h */
/* grDepthBufferMode: prototype in br_funcs.h */
/* grDepthBufferFunction: prototype in br_funcs.h */
/* grDepthMask: prototype in br_funcs.h */
/* grBufferClear: prototype in br_funcs.h */
/* grCullMode: prototype in br_funcs.h */
/* grAlphaCombine: prototype in br_funcs.h */
/* grAlphaTestFunction: prototype in br_funcs.h */
/* grAlphaTestReferenceValue: prototype in br_funcs.h */
/* grTexFilterMode: prototype in br_funcs.h */
/* grConstantColorValue: prototype in br_funcs.h */
/* grColorCombine: prototype in br_funcs.h */
/* grTexCombine: prototype in br_funcs.h */

/* WHAT IT DOES: put the 3dfx card into the game's standard drawing state for
 * a frame -- scissor box to the full screen, depth buffering on and cleared,
 * culling off, and the default alpha and colour combiners. Called once at
 * the top of rendering so nothing inherits state from the previous frame. */
/* @implements 0x1001DFB0 glide FUN_1001dfb0 */
/* auto-filed from ghidra --refine; transforms: as-is */

void FUN_1001dfb0(void)

{
  int uVar1;
  int uVar2;
  int uVar3;
  int uVar4;
  
  g_brGfx.clip = (BrGfxRect){ 0, 0, BrGbiRectG_A7514, BrGbiRectG_A7518 };
  g_brGfx.depth_mode = 2;
  g_brGfx.depth_func = 7;
  g_brGfx.depth_mask = 1;
  br_gfx_clear(0,0,0xffff);
  g_brGfx.cull = 0;
  g_brGfx.alpha = (BrGfxCombine){ 3, 8, 1, 1, 0 };
  g_brGfx.alpha_test = 7;
  g_brGfx.alpha_ref = 0x80;
  g_brGfx.min_filter = 0;
  g_brGfx.mag_filter = 0;
  g_brGfx.constant = 0xffffffff;
  g_brGfx.color = (BrGfxCombine){ 1, 0, 0, 2, 0 };
  if (1 < (*(int *)&DAT_105ccb68[26])) {
    g_brGfx.tex = (BrGfxTexCombine){ 3, 8, 3, 8, 0, 0 };
  }
  else {
    g_brGfx.tex = (BrGfxTexCombine){ 1, 0, 1, 0, 0, 0 };
  }
  return;
}

/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* grTexSource: prototype in br_funcs.h */
/* grTexClampMode: prototype in br_funcs.h */
/* grTexFilterMode: prototype in br_funcs.h */
/* grTexLodBiasValue: prototype in br_funcs.h */
/* grTexMipMapMode: prototype in br_funcs.h */

/* WHAT IT DOES: bind one texture slot to the 3dfx card: sets its source,
 * clamping, filtering and level-of-detail bias from the stored table entry.
 * Silently does nothing if the index is past the high-water mark or the slot
 * is empty. */
/* @implements 0x10028420 glide FUN_10028420 */
/* auto-filed from ghidra --refine; transforms: as-is */

void FUN_10028420(unsigned int param_1)

{
  BrTexSlot *slot;

  if ((param_1 < DAT_105d17ec) && (slot = &g_aBrTexSlot[param_1], slot->bLive != 0)) {
    /* only the first texture unit draws: a slot made for the second sets nothing */
    if (slot->tmu == 0) {
      if (slot->tex == 0)
        slot->tex = br_gfx_texture_set(0, &slot->info);     /* nothing downloaded yet */
      g_brGfx.texture = slot->tex;
      g_brGfx.clamp_s = slot->clampS;
      g_brGfx.clamp_t = slot->clampT;
      g_brGfx.min_filter = slot->minFilter;
      g_brGfx.mag_filter = slot->magFilter;
    }
    /* the slot's LOD bias and mip-map mode: the renderer samples the top
       level only, so they set nothing */
  }
  return;
}


/* 64-bit core: duplicate declaration removed */

/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* grTexMinAddress: prototype in br_funcs.h */

/* WHAT IT DOES: clear the whole texture table -- marks every slot free and
 * lets go of its texture, so the next frame's textures start from an empty
 * table. */
/* @implements 0x100281C0 glide FUN_100281c0 */
/* auto-filed from ghidra --refine; transforms: callconv */

void FUN_100281c0(void)

{
  int i;

  for (i = 0; i < 0x400; i++) {
    g_aBrTexSlot[i].bLive = 0;
    br_gfx_texture_free(g_aBrTexSlot[i].tex);
    g_aBrTexSlot[i].tex = 0;
  }
  DAT_105d17ec = 0;
  return;
}

/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */

/* WHAT IT DOES: make texture record `idx` the card's current texture, unless
 * it already is. Binds the slot to the card (0x10028420), switches the
 * combine units if the record's mode changed (a `switch` on the mode: VC5
 * lowers the lone `case 1` to `dec/jne`, where an `if (x==1)` spells
 * `cmp,1`), then copies the record's UV scale pair and its active tile's
 * four cached fields into the globals the triangle emitters read. */
/* @implements 0x100284E0 glide BrTex3dMakeCurrent */

void BrTex3dMakeCurrent(int param_1)

{
  int iVar1;

  if (param_1 != (*(int *)&s_g5E1808)) {
    FUN_10028420(DAT_106b7aa0[param_1].hTex);
    iVar1 = (int)DAT_106b7aa0[param_1].req.fTmu2;
    if ((*(int *)&s_g5E1820) != iVar1) {
      switch (iVar1) {
      case 1:
        g_brGfx.tex = (BrGfxTexCombine){ 3, 8, 3, 8, 0, 0 };
        break;
      default:
        g_brGfx.tex = (BrGfxTexCombine){ 1, 0, 1, 0, 0, 0 };
      }
      (*(int *)&s_g5E1820) = (int)DAT_106b7aa0[param_1].req.fTmu2;
    }
    DAT_118ed1a4 = DAT_106b7aa0[param_1].scaleS;
    DAT_118ed1a8 = DAT_106b7aa0[param_1].scaleT;
    {
      const BrTexReq272 *r = &DAT_106b7aa0[param_1].req;
      BrGbiRectG_18ED198 = r->lv[r->iLevel][12];
      BrGbiRectG_186C950 = r->lv[r->iLevel][13];
      BrGbiRectG_186C954 = r->lv[r->iLevel][14];
      BrGbiRectG_18EC988 = r->lv[r->iLevel][15];
    }
    (*(int *)&s_g5E1808) = param_1;
  }
  return;
}

