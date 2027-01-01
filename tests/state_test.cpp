#include "PlaybackState.h"
#include <iostream>
#define CHECK(x) do {if(!(x)) { std::cerr<<#x<<" line "<<__LINE__<<'\n'; return 1; }} while(false)
int main(){
    PlaybackState s;
    auto a=s.begin(false);
    s.reply(a,20); s.started=20; s.loaded=true;
    CHECK(s.ready(a));
    auto b=s.begin(false);
    CHECK(!s.end(20,false) && !s.ready(a));
    s.reply(a,20); s.started=21; CHECK(!s.active());
    s.reply(b,21); CHECK(s.active() && !s.ready(b));
    s.loaded=true; CHECK(s.ready(b) && !s.ready(a));
    CHECK(s.end(21,true)); CHECK(!s.end(21,true));
    s.begin(true); CHECK(s.software);
    for(int i=0;i<200;i++)s.begin(false);
    s.reply(b,22);s.started=22; CHECK(!s.active());
    s.reply(s.generation,223);s.started=223;CHECK(s.end(223,false));
    CHECK(s.phase==PlaybackState::Ended);
    s.stop();CHECK(!s.active() && s.phase==PlaybackState::Empty);
    std::cout<<"generation / duplicate EOF / fallback / 200 superseded requests passed\n";
}
