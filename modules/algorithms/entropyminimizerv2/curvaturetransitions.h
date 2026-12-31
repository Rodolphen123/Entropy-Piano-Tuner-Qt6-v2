#pragma once

#include <algorithm>
#include <string>

namespace entropyminimizerv2
{
// A boundary is the index of the first key after the transition.
struct CurvatureTransitions
{
    int main;
    int first;
    int second;
    double alpha;

    double weight(int center) const
    {
        const auto crosses = [center](int boundary)
        { return boundary > 0 && (center == boundary - 1 || center == boundary); };
        return crosses(main) || crosses(first) || crosses(second)
            ? std::max(0.0, std::min(1.0, alpha)) : 1.0;
    }
};

inline CurvatureTransitions makeCurvatureTransitions(int main, int mode,
    int first, int second, double alpha)
{
    return {main, (mode == 1 || mode == 3) ? first : 0,
        (mode == 2 || mode == 3) ? second : 0, alpha};
}

inline int curvatureTransitionMode(const std::string& mode)
{
    return mode == "first" ? 1 : mode == "second" ? 2 : mode == "both" ? 3 : 0;
}
}
