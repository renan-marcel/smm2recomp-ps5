#pragma once
// Generated from menu.json. The pointer position is the hot spot, not the image origin.
#include "MenuDraw.hpp"
namespace menu_ps5 {
struct HotSpot {float x,y,size1080;};
inline constexpr HotSpot cursorInfo(Id id){
    switch(id) {
    case Id::CursorArrow: return {22, 8, 56};
    case Id::CursorHover: return {46, 7, 56};
    case Id::CursorPressed: return {46, 7, 56};
    case Id::CursorBlocked: return {18, 8, 56};
    default: return {0,0,0};
    }
}
// point is in the same screen units as the current ImDrawList, including viewport offset.
template<class Texture>
inline void drawCursor(ImDrawList& dl, Texture tex, Id id, ImVec2 point, float scale) {
    const auto h=cursorInfo(id);
    if(h.size1080<=0 || scale<=0)return;
    const auto r=region(id);
    const float size=h.size1080*scale;
    draw(dl,tex,id,ImVec2(point.x-h.x*size/r.w,point.y-h.y*size/r.h),ImVec2(size,size));
}
} // namespace menu_ps5
