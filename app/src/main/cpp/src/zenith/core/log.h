#pragma once

#include "engine.h"

namespace ZenithVK::Core {
    enum class Level {
        Info,
        Warning,
        Error,
        Debug
    };
    class Log {
    public:
        template<typename... Args>
        static void Logger(Level level, Args&&... args) {
            std::ostringstream oss;
            (oss << ... << args);

            auto Print = [](Level lvl, const std::string& message) {
                int prio = ANDROID_LOG_DEFAULT;
                switch (lvl) {
                    case Level::Info:    prio = ANDROID_LOG_INFO; break;
                    case Level::Warning: prio = ANDROID_LOG_WARN; break;
                    case Level::Error:   prio = ANDROID_LOG_ERROR; break;
                    case Level::Debug:   prio = ANDROID_LOG_DEBUG; break;
                }

                __android_log_print(prio, "Engine", "%s", message.c_str());
            };

            Print(level, oss.str());
        }
    };
}