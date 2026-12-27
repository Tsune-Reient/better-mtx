#pragma once
#include <d3d9.h>

// First person's arms (1.6; user 2026-12-27: "the model kind of clips so the arms are deformed and i can see the chest"). The game draws the
// rider's shirt (or his bare body) in strips; the head camera sits inside it. From one frame's points it is worked out once which triangles are
// forearm: what lies within 9 in of the gloves, measured along the cloth. Those are drawn whole, in every pose; the upper arm only at the
// picture's left and right edge, below the horizon; the trunk not at all.
using ArmsDraw_t = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
enum class Arms { Unknown, Done };   // Unknown: not worked out (draw it the old way)
void ArmsWorldBegin(bool firstPerson);
Arms ArmsShirt(IDirect3DDevice9* d, ArmsDraw_t draw, D3DPRIMITIVETYPE t, INT base, UINT minIdx, UINT nv, UINT start, UINT prims);
void ArmsGloves(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, INT base, UINT minIdx, UINT nv, UINT start, UINT prims);
void ArmsWorldEnd(IDirect3DDevice9* d);
DWORD ArmsSeenAt();   // when his gloves were last drawn in first person (GetTickCount)
void ArmsForget();    // another level: other models
void ArmsRelease();   // device reset
