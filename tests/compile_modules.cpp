#include <winsock2.h>
#include "../src/sampling/sampler.hpp"
#include "../src/ui/r30/adapter.hpp"
#include "../src/temperature/hawk.hpp"
// For compilation and linking only. No changes to startup configuration.
int main(){
    const auto img=taskbar::logon::Image();
    return img.empty()?1:0;
}
