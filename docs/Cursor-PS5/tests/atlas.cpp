#include "MenuAtlas.hpp"
#include <cassert>
using namespace menu_ps5;
static_assert(Count==42);
static_assert(static_cast<int>(Id::SegmentOff)==35);
static_assert(static_cast<int>(Id::CursorArrow)==36);
static_assert(ByteSize==4194304);
int main(){
 for(auto r:Regions){
  assert(r.x>=4&&r.y>=4&&r.x+r.w+4<=Width&&r.y+r.h+4<=Height);
 }
}
