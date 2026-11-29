#pragma once

#include "ILogSink.h"
#include <BML/Mod.hpp>
#include <cstdarg>
#include <cstdio>

/**
 * @brief Adapter that forwards ILogSink calls to the Mod's logging context.
 *
 * This is the only place in the codebase that bridges the pure-C++ logging
 * abstraction with the BML SDK, keeping tas_core free of SDK headers.
 */
class BMLLogSink final : public ILogSink {
public:
    explicit BMLLogSink(BML::Mod::Context context) : m_Context(context) {}

    void Info(const char *fmt, ...) override {
        char buf[4096];
        va_list args;
        va_start(args, fmt);
        vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        (void)m_Context.LogInfo(buf);
    }

    void Warn(const char *fmt, ...) override {
        char buf[4096];
        va_list args;
        va_start(args, fmt);
        vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        (void)m_Context.LogWarn(buf);
    }

    void Error(const char *fmt, ...) override {
        char buf[4096];
        va_list args;
        va_start(args, fmt);
        vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        (void)m_Context.LogError(buf);
    }

private:
    BML::Mod::Context m_Context;
};
