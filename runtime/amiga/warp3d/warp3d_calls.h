/* SPDX-License-Identifier: MIT */
/* Calls into Warp3D.library from 68k C (bebbo's m68k-amigaos-gcc): the LVOs
 * and registers of Warp3D.fd (V3), through the NDK's inline/macros.h. The
 * program defines Warp3DBase. */
#ifndef WARP3D_CALLS_H
#define WARP3D_CALLS_H

#include <inline/macros.h>
#include "warp3d_types.h"

extern struct Library *Warp3DBase;

#define W3D_CreateContext(e, t) LP2(30, W3D_Context *, W3D_CreateContext, ULONG *, e, a0, struct TagItem *, t, a1, , Warp3DBase)
#define W3D_DestroyContext(c) LP1NR(36, W3D_DestroyContext, W3D_Context *, c, a0, , Warp3DBase)
#define W3D_GetState(c, s) LP2(42, ULONG, W3D_GetState, W3D_Context *, c, a0, ULONG, s, d1, , Warp3DBase)
#define W3D_SetState(c, s, a) LP3(48, ULONG, W3D_SetState, W3D_Context *, c, a0, ULONG, s, d0, ULONG, a, d1, , Warp3DBase)
#define W3D_CheckDriver() LP0(54, ULONG, W3D_CheckDriver, , Warp3DBase)
#define W3D_LockHardware(c) LP1(60, ULONG, W3D_LockHardware, W3D_Context *, c, a0, , Warp3DBase)
#define W3D_UnLockHardware(c) LP1NR(66, W3D_UnLockHardware, W3D_Context *, c, a0, , Warp3DBase)
#define W3D_WaitIdle(c) LP1NR(72, W3D_WaitIdle, W3D_Context *, c, a0, , Warp3DBase)
#define W3D_Query(c, q, f) LP3(84, ULONG, W3D_Query, W3D_Context *, c, a0, ULONG, q, d0, ULONG, f, d1, , Warp3DBase)
#define W3D_AllocTexObj(c, e, t) LP3(96, W3D_Texture *, W3D_AllocTexObj, W3D_Context *, c, a0, ULONG *, e, a1, struct TagItem *, t, a2, , Warp3DBase)
#define W3D_FreeTexObj(c, t) LP2NR(102, W3D_FreeTexObj, W3D_Context *, c, a0, W3D_Texture *, t, a1, , Warp3DBase)
#define W3D_SetFilter(c, t, mi, ma) LP4(120, ULONG, W3D_SetFilter, W3D_Context *, c, a0, W3D_Texture *, t, a1, ULONG, mi, d0, ULONG, ma, d1, , Warp3DBase)
#define W3D_SetTexEnv(c, t, e, col) LP4(126, ULONG, W3D_SetTexEnv, W3D_Context *, c, a0, W3D_Texture *, t, a1, ULONG, e, d1, W3D_Color *, col, a2, , Warp3DBase)
#define W3D_SetWrapMode(c, t, s, tt, b) LP5(132, ULONG, W3D_SetWrapMode, W3D_Context *, c, a0, W3D_Texture *, t, a1, ULONG, s, d0, ULONG, tt, d1, W3D_Color *, b, a2, , Warp3DBase)
#define W3D_UpdateTexImage(c, t, i, l, p) LP5(138, ULONG, W3D_UpdateTexImage, W3D_Context *, c, a0, W3D_Texture *, t, a1, void *, i, a2, int, l, d1, ULONG *, p, a3, , Warp3DBase)
#define W3D_DrawLine(c, l) LP2(150, ULONG, W3D_DrawLine, W3D_Context *, c, a0, W3D_Line *, l, a1, , Warp3DBase)
#define W3D_DrawPoint(c, p) LP2(156, ULONG, W3D_DrawPoint, W3D_Context *, c, a0, W3D_Point *, p, a1, , Warp3DBase)
#define W3D_DrawTriangle(c, t) LP2(162, ULONG, W3D_DrawTriangle, W3D_Context *, c, a0, W3D_Triangle *, t, a1, , Warp3DBase)
#define W3D_DrawTriFan(c, t) LP2(168, ULONG, W3D_DrawTriFan, W3D_Context *, c, a0, W3D_Triangles *, t, a1, , Warp3DBase)
#define W3D_DrawTriStrip(c, t) LP2(174, ULONG, W3D_DrawTriStrip, W3D_Context *, c, a0, W3D_Triangles *, t, a1, , Warp3DBase)
#define W3D_SetAlphaMode(c, m, r) LP3(180, ULONG, W3D_SetAlphaMode, W3D_Context *, c, a0, ULONG, m, d1, W3D_Float *, r, a1, , Warp3DBase)
#define W3D_SetBlendMode(c, s, d) LP3(186, ULONG, W3D_SetBlendMode, W3D_Context *, c, a0, ULONG, s, d0, ULONG, d, d1, , Warp3DBase)
#define W3D_SetDrawRegion(c, b, y, s) LP4(192, ULONG, W3D_SetDrawRegion, W3D_Context *, c, a0, struct BitMap *, b, a1, int, y, d1, W3D_Scissor *, s, a2, , Warp3DBase)
#define W3D_SetFogParams(c, f, m) LP3(198, ULONG, W3D_SetFogParams, W3D_Context *, c, a0, W3D_Fog *, f, a1, ULONG, m, d1, , Warp3DBase)
#define W3D_SetColorMask(c, r, g, b, a) LP5(204, ULONG, W3D_SetColorMask, W3D_Context *, c, a0, W3D_Bool, r, d0, W3D_Bool, g, d1, W3D_Bool, b, d2, W3D_Bool, a, d3, , Warp3DBase)
#define W3D_AllocZBuffer(c) LP1(216, ULONG, W3D_AllocZBuffer, W3D_Context *, c, a0, , Warp3DBase)
#define W3D_FreeZBuffer(c) LP1(222, ULONG, W3D_FreeZBuffer, W3D_Context *, c, a0, , Warp3DBase)
#define W3D_ClearZBuffer(c, z) LP2(228, ULONG, W3D_ClearZBuffer, W3D_Context *, c, a0, W3D_Double *, z, a1, , Warp3DBase)
#define W3D_ReadZPixel(c, x, y, z) LP4(234, ULONG, W3D_ReadZPixel, W3D_Context *, c, a0, ULONG, x, d0, ULONG, y, d1, W3D_Double *, z, a1, , Warp3DBase)
#define W3D_SetZCompareMode(c, m) LP2(246, ULONG, W3D_SetZCompareMode, W3D_Context *, c, a0, ULONG, m, d1, , Warp3DBase)
#define W3D_Hint(c, m, q) LP3(294, ULONG, W3D_Hint, W3D_Context *, c, a0, ULONG, m, d0, ULONG, q, d1, , Warp3DBase)
#define W3D_Flush(c) LP1(312, ULONG, W3D_Flush, W3D_Context *, c, a0, , Warp3DBase)
#define W3D_UpdateTexSubImage(c, t, i, l, p, s, b) LP7(372, ULONG, W3D_UpdateTexSubImage, W3D_Context *, c, a0, W3D_Texture *, t, a1, void *, i, a2, ULONG, l, d1, ULONG *, p, a3, W3D_Scissor *, s, a4, ULONG, b, d0, , Warp3DBase)
#define W3D_GetDrivers() LP0(402, W3D_Driver **, W3D_GetDrivers, , Warp3DBase)
#define W3D_SetScissor(c, s) LP2(426, ULONG, W3D_SetScissor, W3D_Context *, c, a0, W3D_Scissor *, s, a1, , Warp3DBase)
#define W3D_FlushFrame(c) LP1NR(432, W3D_FlushFrame, W3D_Context *, c, a0, , Warp3DBase)
#define W3D_ClearDrawRegion(c, col) LP2(450, ULONG, W3D_ClearDrawRegion, W3D_Context *, c, a0, ULONG, col, d0, , Warp3DBase)
#define W3D_GetScreenmodeList() LP0(474, W3D_ScreenMode *, W3D_GetScreenmodeList, , Warp3DBase)
#define W3D_FreeScreenmodeList(l) LP1NR(480, W3D_FreeScreenmodeList, W3D_ScreenMode *, l, a0, , Warp3DBase)
#define W3D_BestModeID(t) LP1(486, ULONG, W3D_BestModeID, struct TagItem *, t, a0, , Warp3DBase)
/* V4 */
#define W3D_VertexPointer(c, p, s, m, f) LP5(492, ULONG, W3D_VertexPointer, W3D_Context *, c, a0, void *, p, a1, int, s, d0, ULONG, m, d1, ULONG, f, d2, , Warp3DBase)
#define W3D_TexCoordPointer(c, p, s, u, v, w, f) LP7(498, ULONG, W3D_TexCoordPointer, W3D_Context *, c, a0, void *, p, a1, int, s, d0, int, u, d1, int, v, d2, int, w, d3, ULONG, f, d4, , Warp3DBase)
#define W3D_ColorPointer(c, p, s, f, m, fl) LP6(504, ULONG, W3D_ColorPointer, W3D_Context *, c, a0, void *, p, a1, int, s, d0, ULONG, f, d1, ULONG, m, d2, ULONG, fl, d3, , Warp3DBase)
#define W3D_BindTexture(c, u, t) LP3(510, ULONG, W3D_BindTexture, W3D_Context *, c, a0, ULONG, u, d0, W3D_Texture *, t, a1, , Warp3DBase)
#define W3D_DrawArray(c, p, b, n) LP4(516, ULONG, W3D_DrawArray, W3D_Context *, c, a0, ULONG, p, d0, ULONG, b, d1, ULONG, n, d2, , Warp3DBase)
#define W3D_DrawElements(c, p, t, n, i) LP5(522, ULONG, W3D_DrawElements, W3D_Context *, c, a0, ULONG, p, d0, ULONG, t, d1, ULONG, n, d2, void *, i, a1, , Warp3DBase)
#define W3D_SetFrontFace(c, d) LP2NR(528, W3D_SetFrontFace, W3D_Context *, c, a0, ULONG, d, d0, , Warp3DBase)

#endif
