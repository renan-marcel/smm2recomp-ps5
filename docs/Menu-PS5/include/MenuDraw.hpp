#pragma once
#include "MenuAtlas.hpp"
#include "imgui.h"
namespace menu_ps5 {
// Pass the texture handle accepted by the project's version of AddImage.
// p = upper left in screen coordinates, size = destination extent.
template<class Texture>
inline void draw(ImDrawList& list, Texture tex, Id id, ImVec2 p, ImVec2 size,
                 ImU32 tint=IM_COL32_WHITE) {
    if (size.x<=0 || size.y<=0) return;
    const auto r=region(id);
    list.AddImage(tex,p,ImVec2(p.x+size.x,p.y+size.y),
        ImVec2(float(r.x)/Width,float(r.y)/Height),
        ImVec2(float(r.x+r.w)/Width,float(r.y+r.h)/Height),tint);
}
// Static UI pieces have 2 source pixels per logical pixel at 1080p.
// Pass the same output scale used to size the rest of the interface.
template<class Texture>
inline void nine(ImDrawList& list, Texture tex, Id id, ImVec2 p, ImVec2 size,
                 float scale=1.f, ImU32 tint=IM_COL32_WHITE) {
    if (size.x<=0 || size.y<=0 || scale<=0) return;
    const auto r=region(id);
    if (!r.left && !r.top && !r.right && !r.bottom) return draw(list,tex,id,p,size,tint);
    float k=scale*.5f;
    if ((r.left+r.right)*k>size.x) k=size.x/(r.left+r.right);
    if ((r.top+r.bottom)*k>size.y) k=size.y/(r.top+r.bottom);
    const float x[]={p.x,p.x+k*r.left,p.x+size.x-k*r.right,p.x+size.x};
    const float y[]={p.y,p.y+k*r.top,p.y+size.y-k*r.bottom,p.y+size.y};
    const int u[]={r.x,r.x+r.left,r.x+r.w-r.right,r.x+r.w};
    const int v[]={r.y,r.y+r.top,r.y+r.h-r.bottom,r.y+r.h};
    for (int j=0;j<3;++j) for (int i=0;i<3;++i) {
        if (x[i+1]<=x[i] || y[j+1]<=y[j]) continue;
        list.AddImage(tex,ImVec2(x[i],y[j]),ImVec2(x[i+1],y[j+1]),
            ImVec2(float(u[i])/Width,float(v[j])/Height),
            ImVec2(float(u[i+1])/Width,float(v[j+1])/Height),tint);
    }
}
// Example: card + yellow left tile + icon. Draw localized text separately.
template<class Texture>
inline void graphicsCard(ImDrawList& list,Texture tex,Id icon,ImVec2 p,float s) {
    const ImVec2 size(697*s,128*s);
    nine(list,tex,Id::Shadow,ImVec2(p.x,p.y+6*s),size,s);
    nine(list,tex,Id::Card,p,size,s);
    nine(list,tex,Id::IconTile,p,ImVec2(130*s,128*s),s);
    draw(list,tex,icon,ImVec2(p.x+29*s,p.y+28*s),ImVec2(72*s,72*s));
}
} // namespace menu_ps5
