#pragma once
#include "ChoiceState.hpp"
#include "MenuDraw.hpp"
namespace menu_ps5 {
struct Labels {
    const char* current="Atual";
    const char* yes="Confirmar";
    const char* no="Cancelar";
};
// topLeft and extent refer to the actual ImGui viewport. Call after the base menu.
// The caller retains the same immutable choices while the popup is open.
// (Local adaptation for the SMM2 port, Prompt 04: the dialog centred in the menu's reference frame - origin, scale s,
// ref units, 1920 x 1080 or the narrow 1040 x 1350 - and the veil over the whole viewport; a stamp as wide as its
// text, for "1280 x 720".)
template<class Texture>
inline void drawChoice(ImDrawList& dl, Texture atlas, ImFont* font, ImVec2 topLeft, ImVec2 extent,
                       ImVec2 origin, float s, ImVec2 ref,
                       const ChoiceState& state, const char* title, Id icon, const Choice* choices,
                       int count, Labels labels={}) {
    if(!state.active() || !choices || state.count!=count || !font || !title ||
       extent.x<=0 || extent.y<=0 || s<=0) return;
    const int rows=count<ChoiceState::visible?count:ChoiceState::visible;
    const float h=270.f+rows*123.f;
    const ImVec2 base(origin.x+(ref.x-976)*s/2,origin.y+(ref.y-h)*s/2);
    auto p=[&](float x,float y){return ImVec2(base.x+x*s,base.y+y*s);};
    auto sz=[&](float x,float y){return ImVec2(x*s,y*s);};
    const ImU32 ink=IM_COL32(69,31,34,255),navy=IM_COL32(41,41,68,255),
        wine=IM_COL32(96,29,34,255), white=IM_COL32_WHITE;
    auto text=[&](const char* str,float x,float y,float width,float px,ImU32 color,bool center=false){
        if(!str || !*str) return;
        float fs=px*s;
        auto dim=font->CalcTextSizeA(fs,1.e7f,0,str);
        if(dim.x>width*s) {
            fs*=width*s/dim.x;
            dim=font->CalcTextSizeA(fs,1.e7f,0,str);
        }
        auto pt=p(x,y);
        if(center) pt.x+=(width*s-dim.x)*.5f;
        pt.y-=dim.y*.5f;
        dl.AddText(font,fs,pt,color,str);
    };
    dl.PushClipRect(topLeft,ImVec2(topLeft.x+extent.x,topLeft.y+extent.y),false);
    dl.AddRectFilled(topLeft,ImVec2(topLeft.x+extent.x,topLeft.y+extent.y),IM_COL32(14,19,53,168));
    nine(dl,atlas,Id::Shadow,p(0,12),sz(976,h),s);
    nine(dl,atlas,Id::Card,p(0,0),sz(976,h),s*1.6f,IM_COL32(255,204,6,255));
    for(int y=1;y<3;++y)for(int x=1;x<23;++x)if((x+y)%2==0)
        dl.AddRectFilled(p(8+40*x,40*y),p(48+40*x,40*y+40),IM_COL32(255,236,152,30));
    dl.AddCircleFilled(p(165,71),46*s,wine);
    draw(dl,atlas,icon,p(136,42),sz(58,58));
    text(title,233,71,680,54,ink);
    for(int j=0;j<rows;++j) {
        const int i=state.first+j;
        const float y=150.f+123*j;
        const bool focused=i==state.cursor, saved=i==state.current;
        const auto& opt=choices[i];
        nine(dl,atlas,Id::Shadow,p(48,y+6),sz(880,102),s);
        nine(dl,atlas,focused?Id::TabOn:Id::Tab,p(48,y),sz(880,102),s*1.4f);
        if(focused) dl.AddTriangleFilled(p(81,y+34),p(108,y+51),p(81,y+68),white);
        float right=895;
        if(opt.badge && *opt.badge) {
            const float bw=font->CalcTextSizeA(30*s,1.e7f,0,opt.badge).x/s+32, w=bw<112?112:bw>300?300:bw;
            nine(dl,atlas,Id::Badge,p(896-w,y+21),sz(w,60),s);
            text(opt.badge,896-w+6,y+51,w-12,30,white,true);
            right=870-w;
        }
        if(saved) {
            const ImU32 check=focused?IM_COL32(255,241,142,255):IM_COL32(18,112,41,255);
            const float x=right-162;
            dl.AddLine(p(x,y+51),p(x+12,y+63),check,7*s);
            dl.AddLine(p(x+12,y+63),p(x+37,y+37),check,7*s);
            text(labels.current,x+50,y+51,112,34,check);
            right=x-16;
        }
        text(opt.label,128,y+51,right-128,49,focused?white:ink);
    }
    if(count>rows) {
        const float track=123.f*rows-21, a=150+track*state.first/count;
        dl.AddRectFilled(p(947,150),p(955,150+track),IM_COL32(170,108,2,165),4*s);
        dl.AddRectFilled(p(947,a),p(955,a+track*rows/count),wine,4*s);
    }
    dl.AddLine(p(40,h-104),p(936,h-104),IM_COL32(175,113,7,225),3*s);
    const float y=h-53;
    dl.AddCircleFilled(p(215,y),30*s,navy);
    dl.AddLine(p(201,y-14),p(229,y+14),white,6*s);
    dl.AddLine(p(201,y+14),p(229,y-14),white,6*s);
    text(labels.yes,262,y,228,37,ink);
    dl.AddCircleFilled(p(562,y),30*s,navy);
    dl.AddCircle(p(562,y),16*s,white,32,5*s);
    text(labels.no,609,y,250,37,ink);
    dl.PopClipRect();
}
} // namespace menu_ps5
