#include "../src/ui/r30/history_scale.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <vector>

namespace {
using taskbar::history_scale::Mode;
using taskbar::history_scale::Scale;
using Bytes = std::uint64_t;
constexpr Mode modes[] = {Mode::Linear, Mode::Logarithmic, Mode::Balanced};
int checks{}, failures{};

void check(bool ok, const char* name) {
    ++checks;
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAIL %s\n", name);
    }
}
void near(double actual, double expected, const char* name) {
    const bool ok = std::isfinite(actual) &&
                    std::abs(actual - expected) <= 1e-11 * std::abs(expected);
    if (!ok) std::fprintf(stderr, "  actual %.17g, expected %.17g\n", actual, expected);
    check(ok, name);
}

void boundaries() {
    const Scale empty{std::vector<Bytes>{}};
    const Scale zero{{0,0,0}};
    const Scale single{{0,1,0}};
    const Scale equal{{100,0,100,100}};
    for (auto m : modes) {
        check(empty.fraction(0,m) == 0 && zero.fraction(0,m) == 0, "empty and all-zero input");
        check(single.fraction(1,m) == 1 && single.fraction(0,m) == 0, "single positive row");
        check(equal.fraction(100,m) == 1 && equal.fraction(0,m) == 0, "equal positive rows");
    }
    constexpr auto top = (std::numeric_limits<Bytes>::max)();
    const std::vector<Bytes> extremes{0,1,1024,Bytes{1} << 42,Bytes{1} << 60,top-1,top};
    const Scale scale{extremes};
    for (auto m : modes) {
        double prev = 0;
        for (auto v : extremes) {
            const double f = scale.fraction(v,m);
            // The top two uint64 values can round to the same double.
            check(std::isfinite(f) && f >= prev && f <= 1 && (v ? f > 0 : f == 0),
                  "uint64 extremes monotone and bounded");
            prev = f;
        }
        check(prev == 1, "uint64 maximum occupies the full bar");
    }
    // Middle operands multiply to 2^102. Integer multiplication would overflow.
    const double exponent = .2 + .6 / (1 + .5 * std::log2(double(top) / std::ldexp(1.,51)));
    near(scale.fraction(1,Mode::Balanced),std::pow(1./double(top),exponent),"large even median");
}

void distributions() {
    constexpr Bytes MiB = 1ULL << 20, GiB = 1ULL << 30;
    const Bytes values[]{10*MiB,100*MiB,GiB,10*GiB};
    const double balanced[]{.07618835338777971,.17919139851210591,.425178630338289,1.};
    const Scale scale{{values[2],0,values[3],values[0],0,values[1],0}};
    const Scale unitless{{10,100,1024,10240}};
    std::puts("MiB        linear       log1p    balanced  (% of bar)");
    for (unsigned i=0;i<4;++i) {
        const auto v = values[i];
        const double l=scale.fraction(v,Mode::Linear), g=scale.fraction(v,Mode::Logarithmic);
        const double b=scale.fraction(v,Mode::Balanced);
        near(l,double(v)/values[3],"legacy linear ratio");
        near(g,std::log1p(double(v))/std::log1p(double(values[3])),"legacy log1p in bytes");
        near(b,balanced[i],"geometric median of positive rows");
        near(b,unitless.fraction(v/MiB,Mode::Balanced),"scale, order and zero invariance");
        if (i<3) check(l < b && b < g, "middle ground on mixed traffic");
        std::printf("%5u %11.2f %11.2f %11.2f\n",unsigned(v/MiB),100*l,100*g,100*b);
    }
    const Scale close{{100,90,95}};
    near(close.fraction(90,Mode::Balanced),.9212416979241139,"nearby totals preserve contrast");
    near(close.fraction(95,Mode::Balanced),.9608504078920681,"odd median");
    const Scale skew{{1,2,4,4,1024}};
    near(skew.fraction(4,Mode::Balanced),.16957554093095897,"repeated rows and one outlier");
    const Scale pair{{256,1}};
    near(pair.fraction(1,Mode::Balanced),.1088188204120155,"two positive rows");
}

void manyRows() {
    constexpr unsigned count = 100000;
    std::vector<Bytes> values;
    values.reserve(count);
    for (unsigned i=0;i<count;++i) values.push_back(1+(i*7919u)%count);
    const auto begin = std::chrono::steady_clock::now();
    const Scale scale{values};
    double last=0;
    bool ordered=true;
    for (Bytes i=1;i<=count;++i) {
        const double f=scale.fraction(i,Mode::Balanced);
        ordered &= std::isfinite(f) && f>last && f<=1;
        last=f;
    }
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
    check(ordered && last==1,"100000 unsorted totals and strictly increasing output");
    // Report time without a machine-dependent pass/fail threshold.
    std::printf("Scale + %u fractions: %.2f ms\n",count,ms);
}
}

int main() {
    boundaries();
    distributions();
    manyRows();
    std::printf("%d checks, %d failures\n",checks,failures);
    return failures ? 1 : 0;
}
