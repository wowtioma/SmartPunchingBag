#pragma once
#include <algorithm>


struct ImpactFilter {
    float previous = 0, older = 0;
    float window[5]{};
    unsigned index = 0;
    float update(float x) {
        window[index] = std::clamp(x, std::min(previous, older), std::max(previous, older));
        older = previous;
        previous = x;
        index = (index + 1) % 5;
        float sum = 0;
        for (float value : window) sum += value;
        return sum / 5;
    }
};
