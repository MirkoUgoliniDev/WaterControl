#pragma once
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cstdio>

namespace watercontrol::provisioning_input {
inline bool ipv6_literal(const char* begin, const char* end)
{
    const char* p = begin;
    unsigned groups = 0;
    bool compressed = false;
    if (p == end) return false;
    if (*p == ':') {
        if (end - p < 2 || p[1] != ':') return false;
        p += 2; compressed = true;
    }
    while (p < end) {
        const char* start = p;
        unsigned digits = 0;
        while (p < end && ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') ||
                           (*p >= 'A' && *p <= 'F'))) { ++p; ++digits; }
        if (p < end && *p == '.') {
            p = start;
            for (unsigned octet = 0; octet < 4; ++octet) {
                unsigned value = 0, count = 0;
                const char* octet_start = p;
                while (p < end && *p >= '0' && *p <= '9') {
                    value = value * 10 + static_cast<unsigned>(*p++ - '0');
                    if (++count > 3 || value > 255) return false;
                }
                if (!count || (count > 1 && *octet_start == '0') ||
                    (octet < 3 && (p == end || *p++ != '.'))) return false;
            }
            if (p != end) return false;
            groups += 2;
            break;
        }
        if (!digits || digits > 4 || ++groups > 8) return false;
        if (p == end) break;
        if (*p++ != ':' || p == end) return false;
        if (*p == ':') {
            if (compressed) return false;
            compressed = true; ++p;
        }
    }
    return compressed ? groups < 8 : groups == 8;
}

// The portal deliberately supports the compiled plain TCP transport only.
// Credentials belong in their separate fields, not in a logged broker URI.
inline bool mqtt_uri(const char* uri, size_t capacity, bool allow_ipv6 = true)
{
    if (!uri || std::strlen(uri) >= capacity || std::strncmp(uri, "mqtt://", 7) != 0) return false;
    const char* host = uri + 7;
    const char* p = host;
    size_t label = 0;
    bool previous_hyphen = false;
    if (*p == '[') {
        const char* close = std::strchr(p, ']');
        if (!allow_ipv6 || !close || !ipv6_literal(p + 1, close)) return false;
        p = close + 1;
    } else {
        for (; *p && *p != ':' && *p != '/'; ++p) {
            const char c = *p;
            if (c == '.') {
                if (!label || previous_hyphen) return false;
                label = 0;
            } else {
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '-')) return false;
                if ((!label && c == '-') || ++label > 63) return false;
            }
            previous_hyphen = c == '-';
        }
        if (p == host || !label || previous_hyphen) return false;
    }
    if (*p == ':') {
        ++p;
        unsigned port = 0;
        size_t digits = 0;
        while (*p >= '0' && *p <= '9') {
            if (++digits > 5) return false;
            port = port * 10 + static_cast<unsigned>(*p++ - '0');
        }
        if (!digits || !port || port > 65535) return false;
    }
    if (*p == '/') ++p;
    return *p == 0;
}

inline bool csrf_token_matches(const char* supplied, const char* expected)
{
    if (!supplied || !expected || std::strlen(supplied) != 64 || std::strlen(expected) != 64) return false;
    unsigned difference = 0;
    for (size_t i = 0; i < 64; ++i) difference |= static_cast<unsigned char>(supplied[i] ^ expected[i]);
    return difference == 0;
}

// This server is HTTP-only. Match the full authority, never a host prefix.
inline bool same_origin(const char* origin, const char* host)
{
    if (!origin || !host || !*host || std::strncmp(origin, "http://", 7) != 0) return false;
    origin += 7;
    size_t a = std::strlen(origin), b = std::strlen(host);
    if (a >= 3 && std::strcmp(origin + a - 3, ":80") == 0) a -= 3;
    if (b >= 3 && std::strcmp(host + b - 3, ":80") == 0) b -= 3;
    if (!a || a != b) return false;
    for (size_t i = 0; i < a; ++i) {
        auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; };
        if (origin[i] == '/' || origin[i] == '@' || origin[i] == '?' || origin[i] == '#' ||
            origin[i] <= ' ' || lower(origin[i]) != lower(host[i])) return false;
    }
    return true;
}
inline bool unsigned_number(const char* text, uint32_t min, uint32_t max, uint32_t& out)
{
    if (!text || !*text) return false;
    for (const char* p = text; *p; ++p) if (*p < '0' || *p > '9') return false;
    errno = 0;
    char* end = nullptr;
    const unsigned long long value = std::strtoull(text, &end, 10);
    if (errno == ERANGE || *end || value < min || value > max) return false;
    out = static_cast<uint32_t>(value);
    return true;
}
inline bool real_number(const char* text, float min, float max, float& out)
{
    if (!text || !*text) return false;
    errno = 0;
    char* end = nullptr;
    const float value = std::strtof(text, &end);
    if (errno == ERANGE || end == text || *end || !std::isfinite(value) || value < min || value > max)
        return false;
    out = value;
    return true;
}
// Bounded encoders, shared with host regression tests. Size includes NUL.
inline bool escape(const char* text, char* out, size_t capacity, bool json)
{
    if (!out || !capacity || !text) return false;
    size_t used = 0;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
        const char* replacement = nullptr;
        char control[7]{};
        if (json) {
            if (*p == '"') replacement = "\\\"";
            else if (*p == '\\') replacement = "\\\\";
            else if (*p < 32) {
                constexpr char hex[] = "0123456789abcdef";
                control[0] = '\\'; control[1] = 'u'; control[2] = control[3] = '0';
                control[4] = hex[*p >> 4]; control[5] = hex[*p & 15];
                replacement = control;
            }
        } else {
            if (*p == '&') replacement = "&amp;";
            else if (*p == '<') replacement = "&lt;";
            else if (*p == '>') replacement = "&gt;";
            else if (*p == '\'') replacement = "&#39;";
            else if (*p == '"') replacement = "&quot;";
        }
        const size_t count = replacement ? std::strlen(replacement) : 1;
        if (used + count >= capacity) { out[0] = 0; return false; }
        if (replacement) std::memcpy(out + used, replacement, count);
        else out[used] = static_cast<char>(*p);
        used += count;
    }
    out[used] = 0;
    return true;
}
inline bool credentials_match(const unsigned char* decoded, size_t length, const char* password)
{
    if (!decoded || !password) return false;
    size_t password_len = 0;
    while (password_len < 64 && password[password_len]) ++password_len;
    if (password_len == 0 || password_len == 64) return false;
    if (length != 6 + password_len || std::memcmp(decoded, "admin:", 6) != 0) return false;
    unsigned char difference = 0;
    for (size_t i = 0; i < password_len; ++i)
        difference |= decoded[6 + i] ^ static_cast<unsigned char>(password[i]);
    return difference == 0;
}

inline int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Decodifica application/x-www-form-urlencoded in place-safe su out.
inline void url_decode(const char* in, size_t in_len, char* out, size_t out_len)
{
    if (!out || !out_len) return;
    if (!in) { out[0] = 0; return; }
    size_t o = 0;
    for (size_t i = 0; i < in_len && o + 1 < out_len; ++i) {
        if (in[i] == '+') {
            out[o++] = ' ';
        } else if (in[i] == '%' && i + 2 < in_len) {
            const int hi = hex_value(in[i + 1]);
            const int lo = hex_value(in[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out[o++] = static_cast<char>((hi << 4) | lo);
                i += 2;
            } else {
                out[o++] = in[i];
            }
        } else {
            out[o++] = in[i];
        }
    }
    out[o] = '\0';
}

// Estrae "key=value" dal corpo del form. Ritorna false se la chiave manca, cosi'
// un campo assente lascia il valore precedente invece di azzerarlo.
inline bool form_field(const char* body, const char* key, char* out, size_t out_len)
{
    if (!body || !key || !out || !out_len || std::strlen(key) > 38) return false;
    char pattern[40];
    std::snprintf(pattern, sizeof(pattern), "%s=", key);

    const char* p = body;
    const size_t pattern_len = std::strlen(pattern);

    while ((p = std::strstr(p, pattern)) != nullptr) {
        // Deve essere a inizio corpo o subito dopo una '&', altrimenti
        // "pass=" combacerebbe dentro "ap_pass=".
        if (p == body || *(p - 1) == '&') {
            const char* value = p + pattern_len;
            const char* end = std::strchr(value, '&');
            const size_t len = (end != nullptr) ? static_cast<size_t>(end - value)
                                                : std::strlen(value);
            url_decode(value, len, out, out_len);
            return true;
        }
        p += pattern_len;
    }
    return false;
}

inline bool valid_form_body(const char* body)
{
    if (!body) return false;
    bool name_seen = false;
    for (const char* p = body; *p;) {
        const char* end = std::strchr(p, '&');
        if (!end) end = p + std::strlen(p);
        const char* equals = static_cast<const char*>(std::memchr(p, '=', end - p));
        if (!equals || equals == p) return false;
        // Keys are literal ASCII names, as emitted by this form. Reject encoded
        // aliases rather than validating one spelling and parsing another.
        for (const char* key = p; key < equals; ++key)
            if (!((*key >= 'a' && *key <= 'z') || (*key >= '0' && *key <= '9') || *key == '_'))
                return false;
        size_t limit = 127;
        const auto field_is = [p, equals](const char* key) {
            return static_cast<size_t>(equals - p) == std::strlen(key) &&
                   std::memcmp(p, key, equals - p) == 0;
        };
        if (field_is("ssid")) limit = 32;
        else if (field_is("devid")) return false; // Hardware identity is immutable.
        else if (field_is("dname")) {
            if (name_seen) return false;
            name_seen = true;
            limit = 47; // Decoded UTF-8 bytes, not browser character count.
        }
        else if (field_is("wpass") || field_is("muri") || field_is("muser") || field_is("mpass")) limit = 63;
        size_t length = 0;
        for (const char* v = equals + 1; v < end; ++v) {
            unsigned char c = static_cast<unsigned char>(*v);
            if (c == '%') {
                if (end - v < 3) return false;
                const int hi = hex_value(v[1]), lo = hex_value(v[2]);
                if (hi < 0 || lo < 0) return false;
                c = static_cast<unsigned char>((hi << 4) | lo);
                v += 2;
            }
            // Encoded NUL/control bytes must not silently truncate passwords or
            // turn a number into a valid prefix before strto* sees the input.
            if (c < 32 || c == 127 || ++length > limit) return false;
        }
        p = *end ? end + 1 : end;
    }
    return true;
}

}
