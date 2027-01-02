#pragma once
#include <array>
namespace spcanal {
enum Link { Closed, Coast, River, Canal };
struct Pair { int a=0,b=3; };
inline Pair choose(const std::array<Link,6>& links) {
    Pair best;
    int high=-1;
    for(int a=0;a<6;++a) for(int b=a+2;b<6 && b<=a+4;++b) {
        const int rank[]={0,10,11,40};
        const int score=rank[links[a]]+rank[links[b]]+(b-a==3?3:0);
        if(score>high) { best={a,b}; high=score; }
    }
    return best;
}
}
