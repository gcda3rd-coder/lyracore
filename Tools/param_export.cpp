// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - exports the shared parameter table.
//   param_export json <file>   machine-readable list (MPC skin/plugin.json generation, preset tools)
//   param_export md   <file>   Documentation/PARAMETERS.md
#include "lyricore/params/ParamDefs.h"

#include <cstdio>
#include <cstring>
#include <string>

using namespace lyricore::params;

namespace {

const char* scaleName(Scale s) {
    switch (s) {
        case Scale::Linear: return "linear";
        case Scale::Log: return "log";
        case Scale::Skew: return "skew";
        case Scale::Integer: return "integer";
        case Scale::Bool: return "bool";
        case Scale::Choice: return "choice";
    }
    return "?";
}

std::string jsonEscape(const char* s) {
    std::string o;
    for (; *s; ++s) {
        if (*s == '"' || *s == '\\') o += '\\';
        o += *s;
    }
    return o;
}

std::string mdEscape(const char* s) {
    std::string o;
    for (; *s; ++s) { if (*s == '|') o += '\\'; o += *s; }
    return o;
}

void writeJson(FILE* f) {
    std::fprintf(f, "{\n  \"product\": \"Lyricore Vocal Suite\",\n  \"count\": %d,\n  \"parameters\": [\n", int(kNumParams));
    char buf[64];
    for (int i = 0; i < kNumParams; ++i) {
        const ParamDef& d = kParams[i];
        formatValue(d, d.defaultValue, buf, sizeof buf);
        std::fprintf(f, "    { \"index\": %d, \"id\": \"%s\", \"name\": \"%s\", \"group\": \"%s\", \"scale\": \"%s\", "
                        "\"min\": %g, \"max\": %g, \"default\": %g, \"defaultNormalised\": %.6f, \"defaultText\": \"%s\"",
                     i, d.id, jsonEscape(d.name).c_str(), groupName(d.group), scaleName(d.scale),
                     double(d.minValue), double(d.maxValue), double(d.defaultValue),
                     double(toNormalised(d, d.defaultValue)), jsonEscape(buf).c_str());
        if (d.scale == Scale::Choice) {
            std::fprintf(f, ", \"choices\": [");
            for (int c = 0; c < d.numChoices; ++c) std::fprintf(f, "%s\"%s\"", c ? ", " : "", jsonEscape(d.choices[c]).c_str());
            std::fprintf(f, "]");
        }
        std::fprintf(f, ", \"automatable\": %s, \"desktopOnly\": %s, \"mixModeOnly\": %s, \"morphable\": %s, \"help\": \"%s\" }%s\n",
                     d.has(kAutomatable) ? "true" : "false", d.has(kDesktopOnly) ? "true" : "false",
                     d.has(kMixOnly) ? "true" : "false", d.has(kMorphable) ? "true" : "false",
                     jsonEscape(d.help).c_str(), i + 1 < kNumParams ? "," : "");
    }
    std::fprintf(f, "  ]\n}\n");
}

void writeMarkdown(FILE* f) {
    std::fprintf(f, "# Lyricore Vocal Suite - Parameter Reference\n\n");
    std::fprintf(f, "Generated from `Shared_Parameters/include/lyricore/params/Params.def` by `param_export md`. "
                    "Do not edit by hand.\n\n");
    std::fprintf(f, "%d parameters. Flags: **A** automatable, **M** Sound Morph Wheel can move it, "
                    "**X** paused in Tracking mode (value kept), **D** desktop edition only.\n", int(kNumParams));
    char lo[64], hi[64], df[64];
    int current = -1;
    for (int i = 0; i < kNumParams; ++i) {
        const ParamDef& d = kParams[i];
        if (int(d.group) != current) {
            current = int(d.group);
            std::fprintf(f, "\n## %s\n\n| # | ID | Name | Range | Default | Flags | Description |\n|---|---|---|---|---|---|---|\n",
                         groupName(d.group));
        }
        std::string range;
        if (d.scale == Scale::Choice) {
            for (int c = 0; c < d.numChoices; ++c) { if (c) range += ", "; range += d.choices[c]; }
        } else if (d.scale == Scale::Bool) {
            range = "Off / On";
        } else {
            formatValue(d, d.minValue, lo, sizeof lo);
            formatValue(d, d.maxValue, hi, sizeof hi);
            range = std::string(lo) + " to " + hi;
            if (d.scale == Scale::Log) range += " (log)";
        }
        formatValue(d, d.defaultValue, df, sizeof df);
        std::string flags;
        if (d.has(kAutomatable)) flags += "A";
        if (d.has(kMorphable)) flags += "M";
        if (d.has(kMixOnly)) flags += "X";
        if (d.has(kDesktopOnly)) flags += "D";
        std::fprintf(f, "| %d | `%s` | %s | %s | %s | %s | %s |\n", i, d.id, mdEscape(d.name).c_str(),
                     mdEscape(range.c_str()).c_str(), mdEscape(df).c_str(), flags.empty() ? "-" : flags.c_str(),
                     mdEscape(d.help).c_str());
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3 || (std::strcmp(argv[1], "json") != 0 && std::strcmp(argv[1], "md") != 0)) {
        std::fprintf(stderr, "usage: %s json|md <output-file>\n", argv[0]);
        return 2;
    }
    FILE* f = std::fopen(argv[2], "w");
    if (!f) { std::perror(argv[2]); return 1; }
    if (std::strcmp(argv[1], "json") == 0) writeJson(f); else writeMarkdown(f);
    std::fclose(f);
    return 0;
}
