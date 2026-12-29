#pragma once
#include <cmath>

namespace physics {
constexpr double dt = 1.0 / 180;
constexpr double pi = 3.141592653589793;
struct State {
    double a, b, u, v;
    State add(State k, double h) const {
        return {a + h*k.a, b + h*k.b, u + h*k.u, v + h*k.v};
    }
};
inline State initial() { return {.55*pi, .60*pi + .02, 0, 0}; }
inline double clamp(double x, double low, double high) {
    return x < low ? low : (x > high ? high : x);
}

// Equal masses, equal rods. Angles measured toward +X from the downward
// vertical in screen coordinates. g is gravity divided by the rod length.
inline State derivative(State p, double g) {
    const double s = sin(p.a - p.b), c = cos(p.a - p.b);
    const double d = 1 + s*s;
    const double f = -2*g*sin(p.a) - s*p.v*p.v;
    const double h = -g*sin(p.b) + s*p.u*p.u;
    return {p.u, p.v, (f - c*h)/d - .012*p.u, (2*h - c*f)/d - .012*p.v};
}
inline void step(State& p, double g) {
    const State k1 = derivative(p, g);
    const State k2 = derivative(p.add(k1, dt/2), g);
    const State k3 = derivative(p.add(k2, dt/2), g);
    const State k4 = derivative(p.add(k3, dt), g);
    p = p.add(k1, dt/6).add(k2, dt/3).add(k3, dt/3).add(k4, dt/6);
    p.u = clamp(p.u, -40, 40);
    p.v = clamp(p.v, -40, 40);
}
} // namespace physics
