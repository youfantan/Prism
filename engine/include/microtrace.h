#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <io.h>
#include <algorithm>
#include <climits>
#undef ERROR // wingdi.h defines ERROR as a macro.

#pragma comment(lib, "dbghelp.lib")
#elif defined(__linux__)
#include <execinfo.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#endif

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <memory>
#include <mutex>
#include <source_location>
#include <string>
#include <string_view>

namespace microtrace
{
#ifdef _WIN32
    using handle = HANDLE;
#elif defined(__linux__)
    using handle = int;
#endif

    enum class log_level {
        TRACE,
        DEBUG,
        INFO,
        WARN,
        ERROR,
        FATAL
    };

    template<log_level lv>
    constexpr std::string_view log_level_to_string() {
        if constexpr (lv == log_level::TRACE) {
            return "TRACE";
        } else if (lv == log_level::DEBUG) {
            return "DEBUG";
        } else if (lv == log_level::INFO) {
            return "INFO";
        } else if (lv == log_level::WARN) {
            return "WARN";
        } else if (lv == log_level::ERROR) {
            return "ERROR";
        } else if (lv == log_level::FATAL) {
            return "FATAL";
        } else {
            return "UNEXPECTED";
        }
    }

    struct log_context {
        const std::string& formatted_string;
        const std::chrono::system_clock::time_point& tp;
        const std::source_location& loc;
        uint64_t tid;
        uint64_t pid;

        log_context(const std::chrono::system_clock::time_point& tp, const std::source_location& loc, const std::string& formatted_string)
            : formatted_string(formatted_string), tp(tp), loc(loc), tid(0), pid(0) {

        }
    };

    template<typename log_format_trait>
    concept is_log_format_trait = requires(const log_context& ctx) {
        { log_format_trait::template format_string<log_level::FATAL>(ctx) } -> std::same_as<std::string>;
    };

    template<typename output_trait>
    concept is_output_trait = requires(const std::string& logstr)
    {
        { output_trait::template output_log_string<log_level::FATAL>(logstr) };
    };

    template<typename log_format_trait, typename output_trait>
    requires is_log_format_trait<log_format_trait> && is_output_trait<output_trait>
    struct logger {
        template<log_level lv, typename... Args>
        static void output(const std::source_location& loc, const std::string& fmt, Args&&... fmt_args) {
            std::string fmtted = std::vformat(fmt, std::make_format_args(fmt_args...));
            const auto now = std::chrono::system_clock::now();
            log_context ctx(now, loc, fmtted);
#ifdef _WIN32
            ctx.tid = GetCurrentThreadId();
            ctx.pid = GetCurrentProcessId();
#elif defined(__linux__)
            ctx.tid = pthread_self();
            ctx.pid = getpid();
#endif
            std::string logstr = log_format_trait::template format_string<lv>(ctx);
            output_trait::template output_log_string<lv>(logstr);
            if constexpr(lv == log_level::FATAL) {
#ifndef NDEBUG
                __debugbreak();
#endif
                exit(EXIT_FAILURE);
            }
        }
    };

    template<typename stack_trace_trait>
    concept is_stack_trace_trait = requires
    {
        { stack_trace_trait::make_stack_trace() } -> std::same_as<std::string>;
    };

    struct common_stack_trace_trait {
        static std::string make_stack_trace() {
            constexpr int max_frames = 64;
            void* frames[max_frames];
#ifdef _WIN32
            const int count = CaptureStackBackTrace(0, max_frames, frames, nullptr);
#elif defined(__linux__)
            const int count = backtrace(frames, max_frames);
#endif
            std::string trace = "StackTrace\n";
            if (count <= 0) {
                return trace + "  <unavailable>\n";
            }
#ifdef _WIN32
            static std::mutex mtx;
            std::lock_guard guard(mtx);
            struct symbol_session {
                HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, GetCurrentProcessId());
                bool ready = process && SymInitialize(process, nullptr, TRUE);

                ~symbol_session() {
                    if (ready) {
                        SymCleanup(process);
                    }
                    if (process) {
                        CloseHandle(process);
                    }
                }
            } symbols;
            SYMBOL_INFO_PACKAGE symbol {};
            symbol.si.SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol.si.MaxNameLen = MAX_SYM_NAME;
            for (int i = 1; i < count; ++i) {
                if (symbols.ready && SymFromAddr(symbols.process, reinterpret_cast<DWORD64>(frames[i]), nullptr, &symbol.si)) {
                    trace += std::format("  {}: {}\n", i - 1, symbol.si.Name);
                } else {
                    trace += std::format("  {}: {}\n", i - 1, frames[i]);
                }
            }
#elif defined(__linux__)
            auto** symbols = backtrace_symbols(frames, count);
            for (int i = 1; i < count; ++i) {
                if (symbols) {
                    trace += std::format("  {}: {}\n", i - 1, symbols[i]);
                } else {
                    trace += std::format("  {}: {}\n", i - 1, frames[i]);
                }
            }
            free(symbols);
#endif
            return trace;
        }
    };

    template<typename stack_trace_trait>
    requires is_stack_trace_trait<stack_trace_trait>
    struct common_log_format_trait {
        template<log_level lv>
        static std::string format_string(const log_context& ctx) {
            std::string logstr(std::format("[{}][{}][{}:{}] {}\n", log_level_to_string<lv>(), std::format("{:%F %T}", std::chrono::floor<std::chrono::seconds>(ctx.tp)), ctx.loc.file_name(), ctx.loc.line(), ctx.formatted_string));
            if constexpr (lv == log_level::FATAL) {
                logstr += stack_trace_trait::make_stack_trace();
            }
            return logstr;
        }
    };

    struct common_output_trait_with_console_and_file {
        constexpr static void configure(int ffd, int cfd) {
            file_fd = ffd;
            console_fd = cfd;
#ifdef _WIN32
            if (cfd >= 0) {
                HANDLE console = reinterpret_cast<HANDLE>(_get_osfhandle(cfd));
                DWORD mode;
                if (GetConsoleMode(console, &mode)) {
                    SetConsoleMode(console, mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
                }
            }
#endif
        }

        template<log_level lv>
        static void output_log_string(const std::string& logstr) {
            std::lock_guard guard(mtx);
            constexpr auto ansi_prefix = get_ansi_prefix<lv>();
            constexpr std::string_view ansi_appendix = "\033[39m";
            write_all(console_fd, ansi_prefix.data(), ansi_prefix.size());
            write_all(console_fd, logstr.c_str(), logstr.size());
            write_all(console_fd, ansi_appendix.data(), ansi_appendix.size());
            write_all(file_fd, logstr.c_str(), logstr.size());
        }
    private:
        static int file_fd;
        static int console_fd;
        static std::mutex mtx;

        static void write_all(int fd, const void* data, size_t remaining) {
            if (fd < 0) return;
            const auto* ptr = static_cast<const char*>(data);
            while (remaining > 0) {
#ifdef _WIN32
                const int written = _write(fd, ptr, static_cast<unsigned>(std::min<size_t>(remaining, INT_MAX)));
#elif defined(__linux__)
                ssize_t written = write(fd, ptr, remaining);
#endif
                if (written > 0) {
                    ptr += written;
                    remaining -= static_cast<size_t>(written);
                } else if (written == -1 && errno == EINTR) {
                    continue;
                } else {
                    exit(EXIT_FAILURE);
                }
            }
        }

        template<log_level lv>
        constexpr static std::string_view get_ansi_prefix() {
            if constexpr (lv == log_level::TRACE) {
                return "\033[92m";
            } else if (lv == log_level::DEBUG) {
                return "\033[94m";
            } else if (lv == log_level::INFO) {
                return "\033[39m";
            } else if (lv == log_level::WARN) {
                return "\033[93m";
            } else if (lv == log_level::ERROR) {
                return "\033[91m";
            } else if (lv == log_level::FATAL) {
                return "\033[31m";
            }
            return "UNEXPECTED";
        }
    };

    inline int common_output_trait_with_console_and_file::file_fd = -1;
    inline int common_output_trait_with_console_and_file::console_fd = -1;
    inline std::mutex common_output_trait_with_console_and_file::mtx {};

    using basic_logger = logger<common_log_format_trait<common_stack_trace_trait>, common_output_trait_with_console_and_file>;
}

#if defined(_MSVC_TRADITIONAL) && _MSVC_TRADITIONAL
#define MICROTRACE_DETAIL_OPTIONAL_ARGS(...) , __VA_ARGS__
#else
#define MICROTRACE_DETAIL_OPTIONAL_ARGS(...) __VA_OPT__(,) __VA_ARGS__
#endif

#define LTRACE(fmt, ...) microtrace::basic_logger::output<microtrace::log_level::TRACE>(std::source_location::current(), fmt MICROTRACE_DETAIL_OPTIONAL_ARGS(__VA_ARGS__))
#define LDEBUG(fmt, ...) microtrace::basic_logger::output<microtrace::log_level::DEBUG>(std::source_location::current(), fmt MICROTRACE_DETAIL_OPTIONAL_ARGS(__VA_ARGS__))
#define LINFO(fmt, ...) microtrace::basic_logger::output<microtrace::log_level::INFO>(std::source_location::current(), fmt MICROTRACE_DETAIL_OPTIONAL_ARGS(__VA_ARGS__))
#define LWARN(fmt, ...) microtrace::basic_logger::output<microtrace::log_level::WARN>(std::source_location::current(), fmt MICROTRACE_DETAIL_OPTIONAL_ARGS(__VA_ARGS__))
#define LERROR(fmt, ...) microtrace::basic_logger::output<microtrace::log_level::ERROR>(std::source_location::current(), fmt MICROTRACE_DETAIL_OPTIONAL_ARGS(__VA_ARGS__))
#define LFATAL(fmt, ...) microtrace::basic_logger::output<microtrace::log_level::FATAL>(std::source_location::current(), fmt MICROTRACE_DETAIL_OPTIONAL_ARGS(__VA_ARGS__))
