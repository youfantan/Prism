#include "../../include/render/camera.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace Prism {
    CineCamera::CineCamera(float aspect) noexcept : aspect_(aspect) {}

    float& CineCamera::Aspect() noexcept { return aspect_; }
    float& CineCamera::SensorWidth() noexcept { return sensor_width_; }
    float& CineCamera::Aperture() noexcept { return aperture_; }
    float& CineCamera::ShutterTime() noexcept { return shutter_time_; }
    float& CineCamera::ISO() noexcept { return iso_; }
    float& CineCamera::FocalLength() noexcept { return focal_length_; }
    float& CineCamera::FocusDistance() noexcept { return focus_distance_; }
    float& CineCamera::ExposureCompensation() noexcept { return exposure_compensation_; }

    float CineCamera::Aspect() const noexcept { return aspect_; }
    float CineCamera::SensorWidth() const noexcept { return sensor_width_; }
    float CineCamera::SensorHeight() const noexcept { return sensor_width_ / aspect_; }
    float CineCamera::Aperture() const noexcept { return aperture_; }
    float CineCamera::ShutterTime() const noexcept { return shutter_time_; }
    float CineCamera::ISO() const noexcept { return iso_; }
    float CineCamera::FocalLength() const noexcept { return focal_length_; }
    float CineCamera::FocusDistance() const noexcept { return focus_distance_; }
    float CineCamera::ExposureCompensation() const noexcept { return exposure_compensation_; }

    void CineCamera::SetFov(float vertical_fov) noexcept {
        focal_length_ = SensorHeight() / (2.0f * std::tan(vertical_fov * 0.5f));
    }

    float CineCamera::Fov() const noexcept {
        return 2.0f * std::atan(SensorHeight() / (2.0f * focal_length_));
    }

    float CineCamera::EV100() const noexcept {
        return std::log2((aperture_ * aperture_) / shutter_time_ * (100.0f / iso_));
    }

    float CineCamera::Exposure() const noexcept {
        return 1.0f / (1.2f * std::exp2(EV100() - exposure_compensation_));
    }

    XMVECTOR FreeCamera::ForwardVec() const noexcept {
        const float cp = std::cos(pitch_);
        return XMVectorSet(cp * std::sin(yaw_), std::sin(pitch_), -cp * std::cos(yaw_), 0.0f);
    }

    XMVECTOR FreeCamera::RightVec(XMVECTOR forward) const noexcept {
        return XMVector3Normalize(XMVector3Cross(forward, XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)));
    }

    FreeCamera::FreeCamera(uint64_t screen_width, uint64_t screen_height) noexcept
        : CineCamera(static_cast<float>(screen_width) / static_cast<float>(screen_height)),
          screen_width_(static_cast<uint32_t>(screen_width)), screen_height_(static_cast<uint32_t>(screen_height)) {}

    FreeCamera::FreeCamera(uint64_t screen_width, uint64_t screen_height, float fov) noexcept
        : FreeCamera(screen_width, screen_height) {
        SetFov(fov);
    }

    void FreeCamera::SetScreenSize(uint32_t width, uint32_t height) noexcept {
        screen_width_ = width;
        screen_height_ = height;
        aspect_ = static_cast<float>(screen_width_) / static_cast<float>(screen_height_);
    }

    void FreeCamera::SetMoveSpeed(float speed) noexcept { move_speed_ = std::max(speed, 0.1f); }
    void FreeCamera::SetMouseSensitivity(float sens) noexcept { mouse_sensitivity_ = sens; }

    void FreeCamera::SetPosition(float x, float y, float z) noexcept {
        position_ = { x, y, z, 1.0f };
    }

    void FreeCamera::SetLookAt(float x, float y, float z) noexcept {
        const float dx = x - position_.x;
        const float dy = y - position_.y;
        const float dz = z - position_.z;
        const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (len < 1e-6f) return;
        pitch_ = std::clamp(std::asin(std::clamp(dy / len, -1.0f, 1.0f)), -kMaxPitch, kMaxPitch);
        yaw_ = std::atan2(dx, -dz);
    }

    void FreeCamera::OnKeyDown(WPARAM vk) noexcept {
        if (vk < 256) keys_[vk] = true;
    }

    void FreeCamera::OnKeyUp(WPARAM vk) noexcept {
        if (vk < 256) keys_[vk] = false;
    }

    void FreeCamera::OnMouseButtonDown(int button, int x, int y) noexcept {
        mouse_dragging_ = true;
        drag_button_ = button;
        last_mouse_x_ = x;
        last_mouse_y_ = y;
    }

    void FreeCamera::OnMouseButtonUp(int button) noexcept {
        if (drag_button_ == button) {
            mouse_dragging_ = false;
            drag_button_ = -1;
        }
    }

    void FreeCamera::OnMouseMove(int x, int y) noexcept {
        if (!mouse_dragging_) return;
        const int dx = x - last_mouse_x_;
        const int dy = y - last_mouse_y_;
        last_mouse_x_ = x;
        last_mouse_y_ = y;
        yaw_ += static_cast<float>(dx) * mouse_sensitivity_;
        pitch_ = std::clamp(pitch_ - static_cast<float>(dy) * mouse_sensitivity_, -kMaxPitch, kMaxPitch);
    }

    void FreeCamera::OnMouseWheel(int delta) noexcept {
        const float factor = delta > 0 ? 1.15f : (1.0f / 1.15f);
        move_speed_ = std::clamp(move_speed_ * factor, 0.25f, 50.0f);
    }

    void FreeCamera::ResetInput() noexcept {
        std::fill(std::begin(keys_), std::end(keys_), false);
        mouse_dragging_ = false;
        drag_button_ = -1;
    }

    void FreeCamera::Update(float dt) noexcept {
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

    XMMATRIX FreeCamera::MakeViewMatrix() const noexcept {
        const XMVECTOR pos = XMLoadFloat4(&position_);
        const XMVECTOR target = XMVectorAdd(pos, ForwardVec());
        return XMMatrixLookAtRH(pos, target, XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
    }

    XMMATRIX FreeCamera::MakePerspectiveMatrix() const noexcept {
        return XMMatrixPerspectiveFovRH(Fov(), aspect_, near_z_, far_z_);
    }

    FreeCamera::CameraInfo FreeCamera::BuildCameraInfo() const noexcept {
        const XMVECTOR pos = XMLoadFloat4(&position_);
        XMFLOAT4 look_at {};
        XMStoreFloat4(&look_at, XMVectorAdd(pos, ForwardVec()));
        const float fov = Fov();
        const float ev100 = EV100();
        const float exposure = 1.0f / (1.2f * std::exp2(ev100 - exposure_compensation_));
        CameraInfo info {
            .vp_matrix = {},
            .inv_vp_matrix = {},
            .camera_pos = { position_.x, position_.y, position_.z, position_.w },
            .lookat_pos = { look_at.x, look_at.y, look_at.z, 1.0f },
            .screen_width = screen_width_,
            .screen_height = screen_height_,
            .aspect = aspect_,
            .fov = fov,
            .ev100 = ev100,
            .exposure = exposure,
            .shutter_time = shutter_time_,
            .iso = iso_,
            .aperture = aperture_,
            .focal_length = focal_length_,
            .focus_distance = focus_distance_,
            .sensor_height = SensorHeight(),
            .nearz = near_z_,
            .farz = far_z_
        };
        const XMMATRIX vp = MakeViewMatrix() * MakePerspectiveMatrix();
        XMStoreFloat4x4(&info.vp_matrix, vp);
        XMStoreFloat4x4(&info.inv_vp_matrix, XMMatrixInverse(nullptr, vp));
        return info;
    }
}
