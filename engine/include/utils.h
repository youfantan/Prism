#pragma once

#include <charconv>
#include <chrono>
#include <concepts>
#include <deque>
#include <format>
#include <functional>
#include <map>
#include <source_location>
#include <string_view>
#include "base.h"
#include "microtrace.h"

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
#define RUNTIME_ASSERT(expr) if (!(expr)) LFATAL("Runtime Assert '" #expr "' Failed")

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

constexpr static size_t kInplaceFunctionDefaultSize = 128;
constexpr static size_t kInplaceFunctionDefaultAlignment = alignof(std::max_align_t) > 16 ? alignof(std::max_align_t) : 16;

template<typename F, size_t Size = kInplaceFunctionDefaultSize, size_t Alignment = kInplaceFunctionDefaultAlignment>
class InplaceFunction;

template<typename R, typename... Args, size_t Size, size_t Alignment>
class InplaceFunction<R(Args...), Size, Alignment> {
    alignas(Alignment) uint8_t storage_[Size];
    struct functions {
        R (*invoke)(void* obj, Args&&...);
        void (*move)(void* obj, void* to) noexcept;
        void (*deconstruct)(void* obj) noexcept;
    };

    template<typename F>
    struct LambdaFns {
        static R Invoke(void* obj, Args&&... args) {
            auto& fn = *std::launder(static_cast<F*>(obj));
            if constexpr (std::is_void_v<R>) { std::invoke(fn, std::forward<Args>(args)...); }
            else { return std::invoke(fn, std::forward<Args>(args)...); }
        }

        static void Move(void* obj, void* to) noexcept {
            auto* src = std::launder(static_cast<F*>(obj));
            ::new (to) F(std::move(*src));
            std::destroy_at(src);
        }

        static void Deconstruct(void* obj) noexcept {
            std::destroy_at(std::launder(static_cast<F*>(obj)));
        }

        constexpr static functions fns = {
            .invoke = &Invoke,
            .move = &Move,
            .deconstruct = &Deconstruct
        };
    };

    const functions* fns_ { nullptr };
public:
    InplaceFunction() noexcept = default;

    template<typename Lambda, typename F = std::decay_t<Lambda>>
    requires (
        !std::is_same_v<F, InplaceFunction> &&
        sizeof(F) <= Size && alignof(F) <= Alignment &&
        std::is_invocable_r_v<R, F&, Args...> &&
        std::is_constructible_v<F, Lambda&&> &&
        std::is_nothrow_move_constructible_v<F>
    )
    InplaceFunction(Lambda&& t) noexcept(std::is_nothrow_constructible_v<F, Lambda&&>) : fns_(&LambdaFns<F>::fns) {
        ::new (static_cast<void*>(storage_)) F(std::forward<Lambda>(t));
    }

    InplaceFunction(const InplaceFunction&) = delete;
    InplaceFunction& operator=(const InplaceFunction&) = delete;

    InplaceFunction(InplaceFunction&& other) noexcept : fns_(other.fns_) {
        if (fns_) {
            fns_->move(other.storage_, storage_);
            other.fns_ = nullptr;
        }
    }

    InplaceFunction& operator=(InplaceFunction&& other) noexcept {
        if (this != &other) {
            if (fns_) { fns_->deconstruct(storage_); }
            fns_ = other.fns_;
            if (fns_) {
                fns_->move(other.storage_, storage_);
                other.fns_ = nullptr;
            }
        }
        return *this;
    }

    R operator()(Args... args) {
        return fns_->invoke(storage_, std::forward<Args>(args)...);
    }

    explicit operator bool() const noexcept { return fns_ != nullptr; }

    ~InplaceFunction() {
        if (fns_) { fns_->deconstruct(storage_); }
    }
};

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

class PerformanceMonitor {
    using Clock = std::chrono::steady_clock;

    Clock::time_point last_frame_time_;
    double update_interval_sec_;
    double accum_sec_ { 0.0 };
    uint32_t accum_frames_ { 0 };
    float delta_time_ { 0.0f };
    float fps_ { 0.0f };
    float frame_time_ms_ { 0.0f };

public:
    explicit PerformanceMonitor(double update_interval_sec = 0.25) noexcept
        : last_frame_time_(Clock::now()), update_interval_sec_(update_interval_sec) {}

    bool Tick() noexcept {
        const auto now = Clock::now();
        const double dt = std::chrono::duration<double>(now - last_frame_time_).count();
        last_frame_time_ = now;
        delta_time_ = static_cast<float>(dt);
        accum_sec_ += dt;
        ++accum_frames_;
        if (accum_sec_ >= update_interval_sec_) {
            fps_ = static_cast<float>(static_cast<double>(accum_frames_) / accum_sec_);
            frame_time_ms_ = static_cast<float>((accum_sec_ * 1000.0) / static_cast<double>(accum_frames_));
            accum_sec_ = 0.0;
            accum_frames_ = 0;
            return true;
        }
        return false;
    }

    float CountFPS() noexcept {
        Tick();
        return fps_;
    }

    template<typename WindowType>
    bool UpdateWindowTitle(WindowType& window, std::string_view base_title = "Prism Renderer") {
        if (!Tick()) return false;
        window.SetTitle(std::format("{} | FPS: {:.1f} ({:.2f} ms)", base_title, fps_, frame_time_ms_));
        return true;
    }

    float DeltaTime() const noexcept { return delta_time_; }
    float FPS() const noexcept { return fps_; }
    float FrameTimeMs() const noexcept { return frame_time_ms_; }
};

class ParametersResolver {
    int argc_;
    char** argv_;

    struct ParameterTarget {
        void* dst;
        bool (*parse)(void*, std::string_view);
        bool necessary;
        std::string errmsg;
    };

    std::map<std::string, ParameterTarget, std::less<>> targets_;

    template<typename T>
    static constexpr bool kSupportedParamType =
        std::same_as<T, const char*> || std::same_as<T, std::string_view> || std::same_as<T, std::string> ||
        std::same_as<T, int32_t> || std::same_as<T, uint32_t> || std::same_as<T, int64_t> || std::same_as<T, uint64_t> ||
        std::same_as<T, float> || std::same_as<T, double> || std::same_as<T, bool>;

    template<typename T>
    static bool ParseValue(void* dst, std::string_view v) {
        if constexpr (std::same_as<T, const char*>) {
            *static_cast<const char**>(dst) = v.data();
            return true;
        } else if constexpr (std::same_as<T, std::string_view>) {
            *static_cast<std::string_view*>(dst) = v;
            return true;
        } else if constexpr (std::same_as<T, std::string>) {
            *static_cast<std::string*>(dst) = std::string(v);
            return true;
        } else if constexpr (std::same_as<T, bool>) {
            if (v == "true" || v == "1") { *static_cast<bool*>(dst) = true; return true; }
            if (v == "false" || v == "0") { *static_cast<bool*>(dst) = false; return true; }
            return false;
        } else {
            T val {};
            const auto [ptr, ec] = std::from_chars(v.data(), v.data() + v.size(), val);
            if (ec != std::errc{} || ptr != v.data() + v.size()) return false;
            *static_cast<T*>(dst) = val;
            return true;
        }
    }

public:
    ParametersResolver(int argc, char** argv) : argc_(argc), argv_(argv) {}

    template<typename T>
    requires kSupportedParamType<T>
    void BindResolveTarget(T& target, std::string_view prefix, bool necessary, std::string error_msg = "invalid value") {
        if (targets_.contains(prefix)) {
            LFATAL("Cannot call ParametersResolver::BindResolveTarget: prefix '{}' already exists", prefix);
        }
        targets_.try_emplace(std::string(prefix), ParameterTarget {
            .dst = &target,
            .parse = &ParseValue<T>,
            .necessary = necessary,
            .errmsg = std::move(error_msg)
        });
    }

    void Resolve() {
        if (argc_ <= 1 || argc_ % 2 == 0) {
            LFATAL("Cannot call ParametersResolver::Resolve: parameters count '{}' is invalid", argc_ > 0 ? argc_ - 1 : 0);
        }
        for (int i = 1; i < argc_; i += 2) {
            const std::string_view k(argv_[i]);
            const std::string_view v(argv_[i + 1]);
            const auto it = targets_.find(k);
            if (it == targets_.end()) {
                LFATAL("Cannot resolve parameter '{} {}': unknown parameter", k, v);
            }
            if (!it->second.parse(it->second.dst, v)) {
                LFATAL("Cannot resolve parameter '{} {}': {}", k, v, it->second.errmsg);
            }
            targets_.erase(it);
        }
        for (const auto& pair : targets_) {
            if (pair.second.necessary) {
                LFATAL("Need parameter {}: {}", pair.first, pair.second.errmsg);
            }
        }
    }
};

template<typename T>
class Tree {
    struct Node {
        T t {};
        Node* parent {};
        std::vector<Node*> children {};
    };
    std::deque<Node> allocator_;
public:
    struct Accessor {
        Accessor(Tree* tree, Node* node) : tree(tree), node(node) {}
        Accessor(const Accessor& other) : tree(other.tree), node(other.node) {}
        Accessor(Accessor&&) = delete;
        Accessor& operator=(const Accessor& other) {
            if (this == &other) return *this;
            tree = other.tree;
            node = other.node;
            return *this;
        }
        Accessor& operator=(Accessor&&) = delete;

        Accessor AddChild(const T& t) {
            auto& child = tree->allocator_.emplace_back(t, node);
            node->children.push_back(&child);
            return { tree, child };
        }

        std::vector<Accessor> GetChildren() {
            std::vector<Accessor> accessors;
            accessors.reserve(node->children.size());
            for (auto* c : node->children) accessors.emplace_back(tree, c);
            return accessors;
        }

        std::optional<Accessor> GetParent() {
            if (node->parent == nullptr) return std::nullopt;
            return Accessor { tree, node->parent };
        }

        T& GetData() {
            return node->t;
        }
    private:
        Tree* tree;
        Node* node;
    };

    Tree() {
        allocator_.emplace_back();
    }

    Accessor Root() {
        return { this, &allocator_.front() };
    }

};