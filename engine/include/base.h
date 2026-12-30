#pragma once

#include <dxgi.h>
#include <d3d12.h>
#include <cstdint>
#include <dxgi1_6.h>
#include <dxcapi.h>
#include <DirectXMath.h>
#include <wrl.h>
#include <windows.h>
#include <bcrypt.h>

#include <fstream>
#include <initializer_list>
#include <type_traits>
#include <vector>
#include <map>
#include <string>

using Microsoft::WRL::ComPtr;
using namespace DirectX;

constexpr D3D12_RESOURCE_STATES D3D12_RESOURCE_STATE_INVALID = static_cast<D3D12_RESOURCE_STATES>(0xFFFFFFFFul);

namespace Prism {
#pragma pack(push, 1)
    template<typename T>
    struct VecMatAccessor {
        T& operator[](uint64_t i) {
            return reinterpret_cast<T*>(this)[i];
        }

        const T& operator[](uint64_t i) const {
            return reinterpret_cast<const T*>(this)[i];
        }
    };

    template<typename T>
    struct Vec2D : VecMatAccessor<T> {
        T x {};
        T y {};

        Vec2D() = default;
        constexpr Vec2D(std::initializer_list<T> list) {
            const T* src = list.begin();
            const size_t n = list.size();
            if (n > 0) x = src[0];
            if (n > 1) y = src[1];
        }
    };

    template<typename T>
    struct Vec3D : VecMatAccessor<T> {
        T x {};
        T y {};
        T z {};

        Vec3D() = default;
        constexpr Vec3D(std::initializer_list<T> list) {
            const T* src = list.begin();
            const size_t n = list.size();
            if (n > 0) x = src[0];
            if (n > 1) y = src[1];
            if (n > 2) z = src[2];
        }
    };

    template<typename T>
    struct Vec4D : VecMatAccessor<T> {
        T x {};
        T y {};
        T z {};
        T w {};

        Vec4D() = default;
        constexpr Vec4D(std::initializer_list<T> list) {
            const T* src = list.begin();
            const size_t n = list.size();
            if (n > 0) x = src[0];
            if (n > 1) y = src[1];
            if (n > 2) z = src[2];
            if (n > 3) w = src[3];
        }
    };

    template<typename T>
    struct Mat3D : VecMatAccessor<T> {
        T x0 {}; T x1 {}; T x2 {};
        T y0 {}; T y1 {}; T y2 {};
        T z0 {}; T z1 {}; T z2 {};

        Mat3D() = default;
        constexpr Mat3D(std::initializer_list<T> list) {
            T* const dst[9] { &x0, &x1, &x2, &y0, &y1, &y2, &z0, &z1, &z2 };
            const T* src = list.begin();
            const size_t n = list.size() < 9 ? list.size() : 9;
            for (size_t i = 0; i < n; ++i) *dst[i] = src[i];
        }
    };

    template<typename T>
    struct Mat4D : VecMatAccessor<T> {
        T x0 {}; T x1 {}; T x2 {}; T x3 {};
        T y0 {}; T y1 {}; T y2 {}; T y3 {};
        T z0 {}; T z1 {}; T z2 {}; T z3 {};
        T w0 {}; T w1 {}; T w2 {}; T w3 {};

        Mat4D() = default;
        constexpr Mat4D(std::initializer_list<T> list) {
            T* const dst[16] {
                &x0, &x1, &x2, &x3,
                &y0, &y1, &y2, &y3,
                &z0, &z1, &z2, &z3,
                &w0, &w1, &w2, &w3
            };
            const T* src = list.begin();
            const size_t n = list.size() < 16 ? list.size() : 16;
            for (size_t i = 0; i < n; ++i) *dst[i] = src[i];
        }
    };

    using Vec2DFP32 = Vec2D<float>;
    using Vec3DFP32 = Vec3D<float>;
    using Vec4DFP32 = Vec4D<float>;
    using Mat3DFP32 = Mat3D<float>;
    using Mat4DFP32 = Mat4D<float>;

    using Vec2DU32 = Vec2D<uint32_t>;
    using Vec3DU32 = Vec3D<uint32_t>;
    using Vec4DU32 = Vec4D<uint32_t>;
    using Mat3DU32 = Mat3D<uint32_t>;
    using Mat4DU32 = Mat4D<uint32_t>;

    static_assert(sizeof(Vec2DFP32) == 8 && sizeof(Vec3DFP32) == 12 && sizeof(Vec4DFP32) == 16);
    static_assert(sizeof(Mat3DFP32) == 36 && sizeof(Mat4DFP32) == 64);
    static_assert(std::is_trivially_copyable_v<Vec4DFP32> && std::is_trivially_copyable_v<Mat4DFP32>);
#pragma pack(pop)

    enum class UniDataFormat {
        R16_FLOAT,
        R32_FLOAT,
        D32_FLOAT,
        R8G8B8A8_UNORM,
        R8G8B8A8_UNORM_SRGB,
        R8G8B8A8_UINT,
        R16G16B16A16_FLOAT,
        BC4_UNORM,
        BC5_UNORM,
        BC7_UNORM,
        BC7_UNORM_SRGB,
        R32G32B32A32_FLOAT,
        BC6H_UF16,
    };
}