#pragma once

#include <cstdint>
#include "../base.h"

namespace Prism {
    class CineCamera {
    protected:
        float aspect_ { 3.0f / 2.0f };
        float sensor_width_ { 36.0f };
        float aperture_ { 4.0f };
        float shutter_time_ { 1.0f / 200.0f };
        float iso_ { 100.0f };
        float focal_length_ { 50.0f };
        float focus_distance_ { 5.0f };
        float exposure_compensation_ { 0.0f };

    public:
        CineCamera() noexcept = default;
        explicit CineCamera(float aspect) noexcept;

        float& Aspect() noexcept;
        float& SensorWidth() noexcept;
        float& Aperture() noexcept;
        float& ShutterTime() noexcept;
        float& ISO() noexcept;
        float& FocalLength() noexcept;
        float& FocusDistance() noexcept;
        float& ExposureCompensation() noexcept;

        float Aspect() const noexcept;
        float SensorWidth() const noexcept;
        float SensorHeight() const noexcept;
        float Aperture() const noexcept;
        float ShutterTime() const noexcept;
        float ISO() const noexcept;
        float FocalLength() const noexcept;
        float FocusDistance() const noexcept;
        float ExposureCompensation() const noexcept;

        void SetFov(float vertical_fov) noexcept;
        float Fov() const noexcept;
        float EV100() const noexcept;
        float Exposure() const noexcept;
    };

    class FreeCamera : public CineCamera {
        static constexpr float kMaxPitch = 1.55334303f; // ~89 deg
        float far_z_ { 200.0f };
        float near_z_ { 0.1f };
        uint32_t screen_width_;
        uint32_t screen_height_;
        XMFLOAT4 position_ { 0.0f, 0.0f, 0.0f, 1.0f };
        float yaw_ { 0.0f };
        float pitch_ { 0.0f };

        float move_speed_ { 4.5f };
        float boost_multiplier_ { 2.5f };
        float mouse_sensitivity_ { 0.0025f };

        bool keys_[256] {};
        bool mouse_dragging_ { false };
        int drag_button_ { -1 };
        int last_mouse_x_ {};
        int last_mouse_y_ {};

        XMVECTOR ForwardVec() const noexcept;
        XMVECTOR RightVec(XMVECTOR forward) const noexcept;

    public:
        FreeCamera(uint64_t screen_width, uint64_t screen_height) noexcept;
        FreeCamera(uint64_t screen_width, uint64_t screen_height, float fov) noexcept;

        void SetFarZ(float far_z) {
            far_z_ = far_z;
        }

        void SetNearZ(float near_z) {
            far_z_ = near_z;
        }

        float GetFarZ() const {
            return far_z_;
        }

        float GetNearZ() const {
            return near_z_;
        }

        void SetScreenSize(uint32_t width, uint32_t height) noexcept;
        void SetMoveSpeed(float speed) noexcept;
        void SetMouseSensitivity(float sens) noexcept;
        void SetPosition(float x, float y, float z) noexcept;
        void SetLookAt(float x, float y, float z) noexcept;
        void OnKeyDown(WPARAM vk) noexcept;
        void OnKeyUp(WPARAM vk) noexcept;
        void OnMouseButtonDown(int button, int x, int y) noexcept;
        void OnMouseButtonUp(int button) noexcept;
        void OnMouseMove(int x, int y) noexcept;
        void OnMouseWheel(int delta) noexcept;
        void ResetInput() noexcept;
        void Update(float dt) noexcept;
        XMMATRIX MakeViewMatrix() const noexcept;
        XMMATRIX MakePerspectiveMatrix() const noexcept;

        struct CameraInfo {
            XMFLOAT4X4 vp_matrix;
            XMFLOAT4X4 inv_vp_matrix;
            float camera_pos[4];
            float lookat_pos[4];
            uint32_t screen_width;
            uint32_t screen_height;
            float aspect;
            float fov;
            float ev100;
            float exposure;
            float shutter_time;
            float iso;
            float aperture;
            float focal_length;
            float focus_distance;
            float sensor_height;
            float nearz;
            float farz;
        };

        CameraInfo BuildCameraInfo() const noexcept;
    };
}
