#pragma once
#include <cstddef>
namespace menu_ps5 {
struct Choice { const char* label; const char* badge=nullptr; };
enum class Command { None, Up, Down, Confirm, Cancel, Toggle };
enum class Result { Inactive, Captured, Accepted, Cancelled, CloseMenu };
struct ChoiceState {
    static constexpr int visible=4;
    int origin=-1, current=0, cursor=0, first=0, count=0;
    bool active() const { return origin>=0; }
    bool open(int cardId,int saved,int n) {
        if(active() || cardId<0 || n<1 || saved<0 || saved>=n) return false;
        origin=cardId; current=cursor=saved; count=n;
        first=(saved>=visible)?saved-visible+1:0;
        return true;
    }
    // Supply one edge event per tick. Only Accepted commits a value.
    Result handle(Command command, int& previewValue) {
        if(!active()) return Result::Inactive;
        switch(command) {
            case Command::Toggle: origin=-1;return Result::CloseMenu;
            case Command::Cancel: origin=-1;return Result::Cancelled;
            case Command::Confirm: previewValue=cursor;origin=-1;return Result::Accepted;
            case Command::Up: if(cursor>0)--cursor;break;
            case Command::Down: if(cursor<count-1)++cursor;break;
            default:break;
        }
        if(cursor<first) first=cursor;
        if(cursor-first>=visible) first=cursor-visible+1;
        return Result::Captured;
    }
};
inline constexpr Choice resolutions[]={
    {"1280 × 720","HD"},{"1920 × 1080","FHD"},{"2560 × 1440","QHD"},{"3840 × 2160","4K"}
};
inline constexpr Choice scaling[]={{"Bilinear"},{"Vizinho mais próximo"},{"Bicúbica"}};
inline constexpr Choice generation[]={{"Desativada"},{"Ativada"}};
inline constexpr Choice hdr[]={{"Desativado"},{"Ativado"}};
} // namespace menu_ps5
