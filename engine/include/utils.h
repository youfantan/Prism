#pragma once

#include "base.h"
#include "microtrace.h"
#include "io/buffer.h"

template<typename T>
requires (!std::is_reference_v<T> && !std::is_void_v<T>)
class lazy {
    enum class state_t : int8_t {
        unconstructed = -1,
        constructed = 0,
        taken = 1,
        deconstructed = 2,
    };

    alignas(T) uint8_t storage_[sizeof(T)] {};
    state_t state_ { state_t::unconstructed };

    T* ptr() noexcept {
        return std::launder(reinterpret_cast<T*>(storage_));
    }

    const T* ptr() const noexcept {
        return std::launder(reinterpret_cast<const T*>(storage_));
    }

    void destroy() {
        ptr()->~T();
    }


public:
    lazy() = default;

    lazy(const lazy& other) requires std::is_copy_constructible_v<T>
    : state_(other.state_) {
        if (other.state_ == state_t::constructed) {
            ::new (static_cast<void*>(storage_)) T(*other.ptr());
        }
    }

    lazy(lazy&& other) noexcept(std::is_nothrow_move_constructible_v<T>) requires std::is_move_constructible_v<T>
    : state_(other.state_) {
        if (other.state_ == state_t::constructed) {
            ::new (static_cast<void*>(storage_)) T(std::move(*other.ptr()));
            other.destroy();
            other.state_ = state_t::taken;
        }
    }

    lazy& operator=(const lazy& other) = delete;
    lazy& operator=(lazy&& other) = delete;

    template<typename... Args>
    void construct(Args&&... args) requires std::is_constructible_v<T, Args...> {
        if (state_ != state_t::unconstructed) {
            LFATAL("cannot construct lazy<{}>, object is not unconstructed", typeid(T).name());
        }
        ::new (static_cast<void*>(storage_)) T(std::forward<Args>(args)...);
        state_ = state_t::constructed;
    }

    bool available() const noexcept {
        return state_ == state_t::constructed;
    }

    explicit operator bool() const noexcept {
        return available();
    }

    T& get() {
        if (state_ == state_t::unconstructed) {
            LFATAL("cannot get the reference of lazy<{}>, object not constructed yet", typeid(T).name());
        } else if (state_ == state_t::taken) {
            LFATAL("cannot get the reference of lazy<{}>, object has been taken", typeid(T).name());
        } else if (state_ == state_t::deconstructed) {
            LFATAL("cannot get the reference of lazy<{}>, object has been deconstructed", typeid(T).name());
        }
        return *ptr();
    }

    const T& get() const {
        if (state_ == state_t::unconstructed) {
            LFATAL("cannot get the reference of lazy<{}>, object not constructed yet", typeid(T).name());
        } else if (state_ == state_t::taken) {
            LFATAL("cannot get the reference of lazy<{}>, object has been taken", typeid(T).name());
        } else if (state_ == state_t::deconstructed) {
            LFATAL("cannot get the reference of lazy<{}>, object has been deconstructed", typeid(T).name());
        }
        return *ptr();
    }

    T* operator->() {
        return &get();
    }

    const T* operator->() const {
        return &get();
    }

    T take() requires std::is_move_constructible_v<T> {
        if (state_ == state_t::unconstructed) {
            LFATAL("cannot take lazy<{}>, object not constructed yet", typeid(T).name());
        } else if (state_ == state_t::taken) {
            LFATAL("cannot take lazy<{}>, object has been taken", typeid(T).name());
        } else if (state_ == state_t::deconstructed) {
            LFATAL("cannot take lazy<{}>, object has been deconstructed", typeid(T).name());
        }
        T moved(std::move(*ptr()));
        std::destroy_at(ptr());
        state_ = state_t::taken;
        return moved;
    }

    ~lazy() {
        if (state_ == state_t::constructed) {
            std::destroy_at(ptr());
            state_ = state_t::deconstructed;
        }
    }
};

#define DXASSERT(callexpr) dx_assert(#callexpr, (callexpr), std::source_location::current())

static void dx_assert(const char* callexpr, HRESULT result, const std::source_location& loc) {
    if (!SUCCEEDED(result)) {
        microtrace::basic_logger::output<microtrace::log_level::FATAL>(loc, "D3D12 API call assert failed: expr '{}' failed", callexpr);
    }
}

#define NO_COPY_MOVE(cls) \
    cls(const cls&) = delete; \
    cls(cls&&) = delete; \
    cls& operator=(const cls&) = delete; \
    cls& operator=(cls&&) = delete;

#define NO_COPY_MOVE_ASSIGNOP(cls) \
    cls& operator=(const cls&) = delete; \
    cls& operator=(cls&&) = delete;

template<size_t N>
    struct fixed_string_view {
    char value[N] {};

    constexpr fixed_string_view(const char (&str)[N]) {
        std::copy_n(str, N, value);
    }

    constexpr const char* c_str() const {
        return value;
    }

    constexpr std::string_view view() const {
        return { value, N > 0 ? N - 1 : 0 };
    }
};

template<typename Container>
struct stl_container_apply {
    explicit stl_container_apply(Container& container)
        : container_ref(container), it(container_ref.begin()) {}
    NO_COPY_MOVE(stl_container_apply)

    decltype(auto) operator()() {
        return *(it++);
    }
private:
    Container& container_ref;
    decltype(container_ref.begin()) it;
};

template <typename T, template <typename...> class Compare>
struct is_specialization_of : std::false_type {};

template <template <typename...> class Compare, typename... Args>
struct is_specialization_of<Compare<Args...>, Compare> : std::true_type {};

template <typename T, template <typename...> class Compare>
inline constexpr bool is_specialization_of_v = is_specialization_of<std::remove_cv_t<std::remove_reference_t<T>>, Compare>::value;

template<typename Signature>
class MoveOnlyFunction;

template<typename R, typename... Args>
class MoveOnlyFunction<R(Args...)> {
    struct Concept {
        virtual R Invoke(Args&&... args) = 0;
        virtual ~Concept() = default;
    };
    template<typename F>
    struct Model final : Concept {
        F fn;
        explicit Model(F&& f) : fn(std::move(f)) {}
        R Invoke(Args&&... args) override { return fn(std::forward<Args>(args)...); }
    };
    std::unique_ptr<Concept> impl_;
public:
    MoveOnlyFunction() = default;
    template<typename F>
    requires (!std::is_same_v<std::remove_cvref_t<F>, MoveOnlyFunction> && std::is_invocable_r_v<R, std::decay_t<F>&, Args...>)
    MoveOnlyFunction(F&& f) : impl_(std::make_unique<Model<std::decay_t<F>>>(std::forward<F>(f))) {}
    MoveOnlyFunction(const MoveOnlyFunction&) = delete;
    MoveOnlyFunction& operator=(const MoveOnlyFunction&) = delete;
    MoveOnlyFunction(MoveOnlyFunction&&) noexcept = default;
    MoveOnlyFunction& operator=(MoveOnlyFunction&&) noexcept = default;
    R operator()(Args... args) const { return impl_->Invoke(std::forward<Args>(args)...); }
    explicit operator bool() const noexcept { return impl_ != nullptr; }
};

static uint64_t ReadFileLength(std::ifstream& fin) {
    uint64_t now = fin.tellg();
    fin.seekg(0, std::ios::end);
    uint64_t len = fin.tellg();
    fin.seekg(now, std::ios::beg);
    return len;
}

template<typename Allocator>
static std::optional<Prism::ByteBuffer> ReadFileIntoBuffer(Allocator& alloc, const std::string& path) {
    std::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in) return std::nullopt;
    auto len = ReadFileLength(in);
    Prism::ByteBuffer buffer(alloc, len, len);
    in.read(reinterpret_cast<char*>(buffer.Data()), static_cast<std::streamsize>(len));
    return buffer;
}

inline std::wstring StringToWString(const std::string& str) {
    if (str.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, str.data(), static_cast<int>(str.size()), nullptr, 0);
    if (len <= 0) {
        LFATAL("MultiByteToWideChar failed to calculate length, error code: {}", GetLastError());
        return {};
    }
    std::wstring wstr(static_cast<size_t>(len), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, str.data(), static_cast<int>(str.size()), wstr.data(), len) == 0) {
        LFATAL("MultiByteToWideChar failed to convert string, error code: {}", GetLastError());
        return {};
    }
    return wstr;
}