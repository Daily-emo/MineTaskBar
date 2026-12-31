#include "../src/ui/launch_mode.hpp"
#include <cassert>
#include <cstdio>
using namespace tb::launch;
int main(){
    assert(parse(L"")==Route::manual);
    assert(parse(L"--logon-normal")==Route::normal);
    assert(parse(L"--logon-admin")==Route::confirm);
    assert(parse(L"--confirmed-logon")==Route::confirmedLogon);
    assert(parse(L"--scheduled-admin")==Route::scheduled);
    assert(parse(L"--confirmed-admin")==Route::confirmed);
    assert(parse(L"--verify-isolated")==Route::isolated);
    assert(parse(L"--scheduled-admin --other")==Route::reject);
    assert(requiresHigh(Route::scheduled));
    assert(!requiresHigh(Route::confirm));
    assert(requiresHigh(Route::confirmedLogon));
    assert(takeover(Route::scheduled,true));
    assert(!takeover(Route::scheduled,false));
    assert(!takeover(Route::normal,true));
    assert(!takeover(Route::isolated,true));
    assert(takeover(Route::confirmedLogon,true));
    puts("PASS 16 launch / single-instance assertions");
}
