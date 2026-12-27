#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "../base.h"

namespace Prism {
    class FreeCamera {
        static constexpr float kMaxPitch = 1.55334303f; // ~89 deg

        float fov_;
        uint32_t screen_width_;
        uint32_t screen_height_;
        float aspect_;
        XMFLOAT4 position_ { 0.0f, 0.0f, 0.0f, 1.0f };
        float yaw_ { 0.0f };   // radians; 0 looks along -Z, +yaw turns right (+X)
        float pitch_ { 0.0f }; // radians; +pitch looks up (+Y)

        float move_speed_ { 4.5f };
        float boost_multiplier_ { 2.5f };
        float mouse_sensitivity_ { 0.0025f };

        bool keys_[256] {};
        bool mouse_dragging_ { false };
        int drag_button_ { -1 };
        int last_mouse_x_ {};
        int last_mouse_y_ {};

        XMVECTOR ForwardVec() const noexcept {
            const float cp = std::cos(pitch_);
            return XMVectorSet(cp * std::sin(yaw_), std::sin(pitch_), -cp * std::cos(yaw_), 0.0f);
        }

        XMVECTOR RightVec(XMVECTOR forward) const noexcept {
            return XMVector3Normalize(XMVector3Cross(forward, XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)));
        }

    public:
        FreeCamera(uint64_t screen_width, uint64_t screen_height, float fov)
            : fov_(fov), screen_width_(static_cast<uint32_t>(screen_width)), screen_height_(static_cast<uint32_t>(screen_height)),
              aspect_(static_cast<float>(screen_width_) / static_cast<float>(screen_height_)) {}

        void SetScreenSize(uint32_t width, uint32_t height) noexcept {
            screen_width_ = width;
            screen_height_ = height;
            aspect_ = static_cast<float>(screen_width_) / static_cast<float>(screen_height_);
        }

        void SetFov(float fov) noexcept { fov_ = fov; }
        void SetMoveSpeed(float speed) noexcept { move_speed_ = std::max(speed, 0.1f); }
        void SetMouseSensitivity(float sens) noexcept { mouse_sensitivity_ = sens; }

        void SetPosition(float x, float y, float z) noexcept {
            position_ = { x, y, z, 1.0f };
        }

        void SetLookAt(float x, float y, float z) noexcept {
            const float dx = x - position_.x;
            const float dy = y - position_.y;
            const float dz = z - position_.z;
            const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (len < 1e-6f) return;
            pitch_ = std::clamp(std::asin(std::clamp(dy / len, -1.0f, 1.0f)), -kMaxPitch, kMaxPitch);
            yaw_ = std::atan2(dx, -dz);
        }

        void OnKeyDown(WPARAM vk) noexcept {
            if (vk < 256) keys_[vk] = true;
        }

        void OnKeyUp(WPARAM vk) noexcept {
            if (vk < 256) keys_[vk] = false;
        }

        void OnMouseButtonDown(int button, int x, int y) noexcept {
            mouse_dragging_ = true;
            drag_button_ = button;
            last_mouse_x_ = x;
            last_mouse_y_ = y;
        }

        void OnMouseButtonUp(int button) noexcept {
            if (drag_button_ == button) {
                mouse_dragging_ = false;
                drag_button_ = -1;
            }
        }

        void OnMouseMove(int x, int y) noexcept {
            if (!mouse_dragging_) return;
            const int dx = x - last_mouse_x_;
            const int dy = y - last_mouse_y_;
            last_mouse_x_ = x;
            last_mouse_y_ = y;
            yaw_ += static_cast<float>(dx) * mouse_sensitivity_;
            pitch_ = std::clamp(pitch_ - static_cast<float>(dy) * mouse_sensitivity_, -kMaxPitch, kMaxPitch);
        }

        void OnMouseWheel(int delta) noexcept {
            const float factor = delta > 0 ? 1.15f : (1.0f / 1.15f);
            move_speed_ = std::clamp(move_speed_ * factor, 0.25f, 50.0f);
        }

        void ResetInput() noexcept {
            std::fill(std::begin(keys_), std::end(keys_), false);
            mouse_dragging_ = false;
            drag_button_ = -1;
        }

        void Update(float dt) noexcept {
            if (dt <= 0.0f) return;
            const XMVECTOR forward = ForwardVec();
            const XMVECTOR right = RightVec(forward);
            const XMVECTOR world_up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);

            XMVECTOR move = XMVectorZero();
            if (keys_['W']) move = XMVectorAdd(move, forward);
            if (keys_['S']) move = XMVectorSubtract(move, forward);
            if (keys_['D']) move = XMVectorAdd(move, right);
            if (keys_['A']) move = XMVectorSubtract(move, right);
            if (keys_['E'] || keys_[VK_SPACE]) move = XMVectorAdd(move, world_up);
            if (keys_['Q'] || keys_[VK_CONTROL]) move = XMVectorSubtract(move, world_up);

            const float len_sq = XMVectorGetX(XMVector3LengthSq(move));
            if (len_sq > 1e-6f) {
                const float speed = move_speed_ * (keys_[VK_SHIFT] ? boost_multiplier_ : 1.0f);
                const XMVECTOR delta = XMVectorScale(XMVector3Normalize(move), speed * dt);
                const XMVECTOR pos = XMVectorAdd(XMLoadFloat4(&position_), delta);
                XMStoreFloat4(&position_, pos);
                position_.w = 1.0f;
            }
        }

        XMMATRIX MakeViewMatrix() const noexcept {
            const XMVECTOR pos = XMLoadFloat4(&position_);
            const XMVECTOR target = XMVectorAdd(pos, ForwardVec());
            return XMMatrixLookAtRH(pos, target, XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
        }

        XMMATRIX MakePerspectiveMatrix() const noexcept {
            return XMMatrixPerspectiveFovRH(fov_, aspect_, 0.1f, 200.0f);
        }

        struct CameraInfo {
            XMFLOAT4X4 vp_matrix;
            XMFLOAT4X4 inv_vp_matrix;
            float camera_pos[4];
            float lookat_pos[4];
            uint32_t screen_width;
            uint32_t screen_height;
            float aspect;
            float fov;
        };

        CameraInfo BuildCameraInfo() const noexcept {
            const XMVECTOR pos = XMLoadFloat4(&position_);
            XMFLOAT4 look_at {};
            XMStoreFloat4(&look_at, XMVectorAdd(pos, ForwardVec()));
            CameraInfo info {
                .vp_matrix = {},
                .inv_vp_matrix = {},
                .camera_pos = { position_.x, position_.y, position_.z, position_.w },
                .lookat_pos = { look_at.x, look_at.y, look_at.z, 1.0f },
                .screen_width = screen_width_,
                .screen_height = screen_height_,
                .aspect = aspect_,
                .fov = fov_
            };
            const XMMATRIX vp = MakeViewMatrix() * MakePerspectiveMatrix();
            XMStoreFloat4x4(&info.vp_matrix, vp);
            XMStoreFloat4x4(&info.inv_vp_matrix, XMMatrixInverse(nullptr, vp));
            return info;
        }
    };
}
