#include "ChoiceState.hpp"
#include <cassert>
int main(){
 using namespace menu_ps5;
 ChoiceState s;
 int v=1;
 assert(!s.open(0,v,0) && !s.open(0,-1,4));
 assert(s.open(0,v,4) && !s.open(1,0,2));
 assert(s.handle(Command::Down,v)==Result::Captured && s.cursor==2 && v==1);
 assert(s.handle(Command::Cancel,v)==Result::Cancelled && v==1 && !s.active());
 assert(s.open(0,v,4) && s.cursor==1);
 s.handle(Command::Down,v);
 assert(s.handle(Command::Confirm,v)==Result::Accepted && v==2);
 assert(s.open(0,v,4));
 s.handle(Command::Up,v);
 assert(s.handle(Command::Toggle,v)==Result::CloseMenu && v==2);
 assert(s.open(2,7,8) && s.first==4);
 for(int i=0;i<12;++i)s.handle(Command::Up,v);
 assert(s.cursor==0 && s.first==0);
 for(int i=0;i<12;++i)s.handle(Command::Down,v);
 assert(s.cursor==7 && s.first==4);
 assert(s.handle(Command::Cancel,v)==Result::Cancelled && v==2);
}
