#pragma once

#include <string_view>

struct NsmbwDiscRevision {
    std::string_view id;
    unsigned revision;
    std::string_view tag;
    const char* label;
};

inline constexpr NsmbwDiscRevision kNsmbwDiscRevisions[] = {
    {"SMNP01", 1, "P1", "Europe (PAL) - revision 1"},
    {"SMNP01", 2, "P2", "Europe (PAL) - revision 2 (experimental)"},
    {"SMNE01", 1, "E1", "USA - revision 1"},
    {"SMNE01", 2, "E2", "USA - revision 2 (experimental)"},
    {"SMNJ01", 1, "J1", "Japan - revision 1 (research only)"},
    {"SMNJ01", 2, "J2", "Japan - revision 2 (experimental)"},
    {"SMNK01", 0, "K", "Korea - revision 0 (research only)"},
    {"SMNW01", 0, "W", "Asia (Taiwan) - revision 0 (research only)"},
};

inline const NsmbwDiscRevision* FindNsmbwDiscRevision(const char (&header)[8]) {
    const std::string_view id(header, 6);
    const auto revision = static_cast<unsigned char>(header[7]);
    for (const auto& supported : kNsmbwDiscRevisions) {
        if (supported.id == id && supported.revision == revision) return &supported;
    }
    return nullptr;
}
