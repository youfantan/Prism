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

using Microsoft::WRL::ComPtr;
using namespace DirectX;

constexpr D3D12_RESOURCE_STATES D3D12_RESOURCE_STATE_INVALID = static_cast<D3D12_RESOURCE_STATES>(0xFFFFFFFFul);