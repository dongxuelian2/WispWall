#include "pendulum.h"
#include <cstdio>
using namespace physics;

// Reference equations from the supplied equal-mass HTML simulation.
// Keep the unsimplified expression independent of the native implementation.
static State reference(State p, double g) {
    const double s = sin(p.a-p.b), c = cos(p.a-p.b), d = 3-cos(2*p.a-2*p.b);
    return {p.u,p.v,(-3*g*sin(p.a)-g*sin(p.a-2*p.b)-2*s*(p.v*p.v+p.u*p.u*c))/d-.012*p.u,
            (2*s*(2*p.u*p.u+2*g*cos(p.a)+p.v*p.v*c))/d-.012*p.v};
}

int main() {
    constexpr double gravity = 1750./260;
    State p = initial();
    for (int i = 0; i < 180 * 300; ++i) {
        const State a = derivative(p,gravity), b = reference(p,gravity);
        if (!std::isfinite(a.u+a.v) || fabs(a.u-b.u) > 1e-10 || fabs(a.v-b.v) > 1e-10) {
            std::fprintf(stderr, "Acceleration mismatch at step %d\n",i);
            return 1;
        }
        step(p, gravity);
        if (fabs(p.u) > 40 || fabs(p.v) > 40) return 2;
    }
    State rest{};
    step(rest,gravity);
    if (rest.a || rest.b || rest.u || rest.v) return 3;
    std::puts("54,000 physics steps matched the reference accelerations.");
    return 0;
}
