// c++ -std=c++17 -I firmware/src tools/test_cheats.cpp -o /tmp/tc && /tmp/tc
#include "cheats_parse.h"
#include <assert.h>
#include <stdio.h>
int main() {
    std::vector<int> bad;
    auto l = cheats_parse("# off line\n0000ABCD 000A\n1000ABCD 0007\n32001234 0063\n83000100 03E7\n02000010:FF\n03000020:1234\n\n"
                          "92001234 0063\n02000011:1234\n08000000:01\nzz\n", &bad);
    assert(l.size() == 4);
    assert(l[0].address == 0x02001234 && l[0].value == 0x63 && l[0].size == 1);
    assert(l[1].address == 0x03000100 && l[1].value == 0x03E7 && l[1].size == 2);
    assert(l[2].address == 0x02000010 && l[2].value == 0xFF && l[2].size == 1);
    assert(l[3].address == 0x03000020 && l[3].value == 0x1234 && l[3].size == 2);
    assert((bad == std::vector<int>{9, 10, 11, 12}));  // encrypted, odd halfword, ROM, garbage
    puts("cheats ok");
}
