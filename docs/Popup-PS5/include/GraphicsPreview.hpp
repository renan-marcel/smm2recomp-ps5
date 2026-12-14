#pragma once
#include "ChoicePopup.hpp"
namespace menu_ps5 {
struct CardSpec {
    const char* title;
    Id icon;
    const Choice* options;
    int count;
};
inline constexpr CardSpec cards[]={
    {"Resolução de saída",Id::Display,resolutions,4},
    {"Ampliação de imagem",Id::Upscale,scaling,3},
    {"Geração de quadros",Id::Frames,generation,2},
    {"HDR",Id::Hdr,hdr,2}
};
struct GraphicsPreview {
    int values[4]={1,0,0,1};
    ChoiceState popup;
    const Choice& value(int card) const { return cards[card].options[values[card]]; }
    // Call once per input tick BEFORE handling normal tabs, menu toggle or card navigation.
    Result tick(bool graphicsTab,int& focusedCard,Command event) {
        if(popup.active()) {
            const int origin=popup.origin;
            const auto result=popup.handle(event,values[origin]);
            if(!popup.active()) focusedCard=origin;
            return result;
        }
        if(graphicsTab && event==Command::Confirm && focusedCard>=0 && focusedCard<4 &&
           popup.open(focusedCard,values[focusedCard],cards[focusedCard].count))
            return Result::Captured;
        return Result::Inactive;
    }
    template<class Texture>
    void paint(ImDrawList& list,Texture atlas,ImFont* font,ImVec2 pos,ImVec2 size) const {
        if(!popup.active())return;
        const auto& card=cards[popup.origin];
        drawChoice(list,atlas,font,pos,size,popup,card.title,card.icon,card.options,card.count);
    }
};
} // namespace menu_ps5
