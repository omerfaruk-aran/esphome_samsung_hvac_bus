#pragma once
// Fake Log for Local Testing

#include <cstdarg>
#include <cstdio>
#include <functional>
#include <string>

namespace esphome
{

inline std::function<void(const char *, const char *, const std::string &)> test_log_sink;

// Keep printf-style compile-time checking at the call sites when available.
#if defined(__GNUC__) || defined(__clang__)
inline void write_test_log(const char *level, const char *tag, const char *format, ...)
    __attribute__((format(printf, 3, 4)));
#endif

inline void write_test_log(const char *level, const char *tag, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    va_list copy;
    va_copy(copy, args);
    const int length = std::vsnprintf(nullptr, 0, format, copy);
    va_end(copy);
    if (length < 0)
    {
        va_end(args);
        return;
    }

    // Reserve the terminator explicitly, then discard it for the sink.
    std::string line(static_cast<std::size_t>(length) + 1, '\0');
    const int written = std::vsnprintf(line.data(), line.size(), format, args);
    va_end(args);
    if (written != length)
        return;
    line.resize(static_cast<std::size_t>(length));

    if (test_log_sink)
        test_log_sink(level, tag, line);
    else
    {
        // Never use a dynamically composed string as printf's format.
        std::printf("[%s] ", level);
        std::fwrite(line.data(), 1, line.size(), stdout);
        std::fputc('\n', stdout);
    }
}

#define ESP_LOG(level, TAG, ...) ::esphome::write_test_log(level, TAG, __VA_ARGS__)

#define ESP_LOGD(TAG, ...) ESP_LOG("DEBUG", TAG, __VA_ARGS__)
#define ESP_LOGE(TAG, ...) ESP_LOG("ERROR", TAG, __VA_ARGS__)
#define ESP_LOGW(TAG, ...) ESP_LOG("WARN", TAG, __VA_ARGS__)
#define ESP_LOGV(TAG, ...) ESP_LOG("VERBOSE", TAG, __VA_ARGS__)
#define ESP_LOGI(TAG, ...) ESP_LOG("INFO", TAG, __VA_ARGS__)

} // namespace esphome
