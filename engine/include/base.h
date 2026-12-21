#pragma once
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

        VecMatAccessor() = default;
        VecMatAccessor(const std::initializer_list<T>& list) {
            for (uint64_t i = 0; i < list.size(); ++i) {
                (*this)[i] = list.data()[i];
            }
        }
    };

    template<typename T>
    struct Vec2D : VecMatAccessor<T> {
        T x {};
        T y {};

        Vec2D() = default;
        Vec2D(std::initializer_list<T> list) : VecMatAccessor<T>(list) {}
    };

    template<typename T>
    struct Vec3D : VecMatAccessor<T> {
        T x {};
        T y {};
        T z {};

        Vec3D() = default;
        Vec3D(std::initializer_list<T> list) : VecMatAccessor<T>(list) {}
    };

    template<typename T>
    struct Vec4D : VecMatAccessor<T> {
        T x {};
        T y {};
        T z {};
        T w {};

        Vec4D() = default;
        Vec4D(std::initializer_list<T> list) : VecMatAccessor<T>(list) {}
    };

    template<typename T>
    struct Mat3D : VecMatAccessor<T> {
        T x0 {}; T x1 {}; T x2 {};
        T y0 {}; T y1 {}; T y2 {};
        T z0 {}; T z1 {}; T z2 {};

        Mat3D() = default;
        Mat3D(std::initializer_list<T> list) : VecMatAccessor<T>(list) {}

    };

    template<typename T>
    struct Mat4D : VecMatAccessor<T> {
        T x0 {}; T x1 {}; T x2 {}; T x3 {};
        T y0 {}; T y1 {}; T y2 {}; T y3 {};
        T z0 {}; T z1 {}; T z2 {}; T z3 {};
        T w0 {}; T w1 {}; T w2 {}; T w3 {};

        Mat4D() = default;
        Mat4D(std::initializer_list<T> list) : VecMatAccessor<T>(list) {}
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
#pragma pack(pop)

}