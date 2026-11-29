#pragma once
#include <cstddef>
#include <cstring>

namespace watercontrol::manifest {
inline void whitespace(const char*& p) {
    while (*p == ' ' || *p == '\r' || *p == '\n' || *p == '\t') ++p;
}
inline int hex(char c) {
    if (c >= '0' && c <= '9') return c-'0';
    if (c >= 'a' && c <= 'f') return c-'a'+10;
    if (c >= 'A' && c <= 'F') return c-'A'+10;
    return -1;
}
inline bool string(const char*& p, char* out, size_t capacity) {
    if (*p++ != '"') return false;
    size_t size = 0;
    auto byte = [&](unsigned c) {
        if (c == 0 || size + 1 >= capacity) return false;
        out[size++] = static_cast<char>(c); return true;
    };
    while (*p && *p != '"') {
        unsigned char c = *p++;
        if (c < 32) return false;
        if (c != '\\') { if (!byte(c)) return false; continue; }
        switch (*p++) {
            case '"': if (!byte('"')) return false; break;
            case '\\': if (!byte('\\')) return false; break;
            case '/': if (!byte('/')) return false; break;
            case 'b': if (!byte('\b')) return false; break;
            case 'f': if (!byte('\f')) return false; break;
            case 'n': if (!byte('\n')) return false; break;
            case 'r': if (!byte('\r')) return false; break;
            case 't': if (!byte('\t')) return false; break;
            case 'u': {
                unsigned code = 0;
                for (int i=0; i<4; ++i) {
                    const int digit = hex(*p);
                    if (digit < 0) return false;
                    ++p; code = (code << 4) | digit;
                }
                // Surrogate pairs are outside the version/URL contract.
                if (code >= 0xd800 && code <= 0xdfff) return false;
                if (code < 0x80) { if (!byte(code)) return false; }
                else if (code < 0x800) {
                    if (!byte(0xc0 | (code >> 6)) || !byte(0x80 | (code & 63))) return false;
                } else if (!byte(0xe0 | (code >> 12)) || !byte(0x80 | ((code >> 6) & 63)) ||
                           !byte(0x80 | (code & 63))) return false;
                break;
            }
            default: return false;
        }
    }
    if (*p != '"') return false;
    ++p; out[size] = 0; return true;
}

// Flat JSON object with string fields. Unknown string fields are allowed;
// duplicate required keys, malformed JSON and truncation are rejected.
inline bool parse(const char* p, char* version, size_t version_size, char* url, size_t url_size) {
    if (!p || !version || !url || version_size == 0 || url_size == 0) return false;
    bool have_version = false, have_url = false;
    whitespace(p); if (*p++ != '{') return false;
    while (true) {
        whitespace(p);
        char key[64], value[512];
        if (!string(p, key, sizeof(key))) return false;
        whitespace(p); if (*p++ != ':') return false; whitespace(p);
        if (!string(p, value, sizeof(value))) return false;
        if (std::strcmp(key, "version") == 0) {
            if (have_version || !*value || std::strlen(value) >= version_size) return false;
            std::strcpy(version, value); have_version = true;
        } else if (std::strcmp(key, "url") == 0) {
            if (have_url || !*value || std::strlen(value) >= url_size) return false;
            std::strcpy(url, value); have_url = true;
        }
        whitespace(p);
        if (*p == '}') { ++p; break; }
        if (*p++ != ',') return false;
    }
    whitespace(p);
    if (*p || !have_version || !have_url) return false;
    if (std::strncmp(url, "http://", 7) != 0 && std::strncmp(url, "https://", 8) != 0) return false;
    for (const unsigned char* c = reinterpret_cast<const unsigned char*>(url); *c; ++c)
        if (*c <= 32) return false;
    return true;
}
}
