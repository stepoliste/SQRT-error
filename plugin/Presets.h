#pragma once
#include <utility>
#include <vector>

// Factory programs: parameter id -> value in real units (choices by index); what is not listed goes
// back to its default. Patterns: { pattern 0-7, lane, cells }, see PatternBank::setLane.
struct Preset
{
    struct Row { int pattern, lane; const char* cells; };
    const char* name;
    std::vector<std::pair<const char*, float>> values;
    std::vector<Row> rows;
};

const std::vector<Preset>& presets();
