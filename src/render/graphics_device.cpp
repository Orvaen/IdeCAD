#include "render/graphics_device.h"

#include <initializer_list>

namespace {

// Antialiasing of the scene: each pixel is sampled this many times (MSAA).
const UINT kPreferredSampleCount = 4;

// The format Direct2D needs to draw the interface on the same image.
const DXGI_FORMAT kColorFormat = DXGI_FORMAT_B8G8R8A8_UNORM;

}  // namespace

bool GraphicsDevice::Initialize(HWND hwnd, UINT width, UINT height) {
    Release();
    width_ = width;
    height_ = height;

    if (!CreateDeviceAndSwapChain(hwnd)) {
        Release();
        return false;
    }

    ChooseSampleCount();

    // The application handles full screen itself: no Alt+Enter mode switch.
    ComPtr<IDXGIFactory> factory;
    if (SUCCEEDED(swapChain_->GetParent(__uuidof(IDXGIFactory),
                                        reinterpret_cast<void**>(factory.Put())))) {
        factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    }

    D3D11_RASTERIZER_DESC rasterizer = {};
    rasterizer.FillMode = D3D11_FILL_SOLID;
    rasterizer.CullMode = D3D11_CULL_NONE;
    rasterizer.DepthClipEnable = TRUE;
    rasterizer.MultisampleEnable = TRUE;
    if (FAILED(device_->CreateRasterizerState(&rasterizer, rasterizer_.Put())) ||
        !CreateTargets()) {
        Release();
        return false;
    }
    return true;
}

// Without antialiasing if it is switched off or the graphics card refuses it.
void GraphicsDevice::ChooseSampleCount() {
    UINT qualityLevels = 0;
    const bool supported = SUCCEEDED(device_->CheckMultisampleQualityLevels(
                               kColorFormat, kPreferredSampleCount, &qualityLevels)) &&
                           qualityLevels > 0;
    sampleCount_ = (antialiasing_ && supported) ? kPreferredSampleCount : 1;
}

bool GraphicsDevice::SetAntialiasing(bool enabled) {
    antialiasing_ = enabled;
    if (!IsReady()) {
        return true;  // taken into account when the device is created
    }
    ReleaseTargets();
    ChooseSampleCount();
    return CreateTargets();
}

bool GraphicsDevice::CreateDeviceAndSwapChain(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC description = {};
    description.BufferCount = 1;
    description.BufferDesc.Width = width_;
    description.BufferDesc.Height = height_;
    description.BufferDesc.Format = kColorFormat;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.OutputWindow = hwnd;
    description.SampleDesc.Count = 1;
    description.Windowed = TRUE;
    description.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    // The graphics card first, then the software renderer (WARP) as a fallback.
    for (const D3D_DRIVER_TYPE driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        device_.Reset();
        context_.Reset();
        swapChain_.Reset();
        // BGRA support is what lets Direct2D share the device.
        if (SUCCEEDED(D3D11CreateDeviceAndSwapChain(
                nullptr, driver, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                D3D11_SDK_VERSION, &description, swapChain_.Put(), device_.Put(), nullptr,
                context_.Put()))) {
            return true;
        }
    }
    return false;
}

bool GraphicsDevice::CreateTargets() {
    if (FAILED(swapChain_->GetBuffer(0, __uuidof(ID3D11Texture2D),
                                     reinterpret_cast<void**>(screen_.Put())))) {
        return false;
    }

    D3D11_TEXTURE2D_DESC scene = {};
    scene.Width = width_;
    scene.Height = height_;
    scene.MipLevels = 1;
    scene.ArraySize = 1;
    scene.Format = kColorFormat;
    scene.SampleDesc.Count = sampleCount_;
    scene.Usage = D3D11_USAGE_DEFAULT;
    scene.BindFlags = D3D11_BIND_RENDER_TARGET;

    D3D11_TEXTURE2D_DESC depth = scene;
    depth.Format = DXGI_FORMAT_D32_FLOAT;
    depth.BindFlags = D3D11_BIND_DEPTH_STENCIL;

    ComPtr<ID3D11Texture2D> depthBuffer;
    return SUCCEEDED(device_->CreateTexture2D(&scene, nullptr, scene_.Put())) &&
           SUCCEEDED(device_->CreateRenderTargetView(scene_.Get(), nullptr, sceneView_.Put())) &&
           SUCCEEDED(device_->CreateTexture2D(&depth, nullptr, depthBuffer.Put())) &&
           SUCCEEDED(device_->CreateDepthStencilView(depthBuffer.Get(), nullptr, depthView_.Put()));
}

void GraphicsDevice::ReleaseTargets() {
    if (context_) {
        context_->OMSetRenderTargets(0, nullptr, nullptr);
    }
    depthView_.Reset();
    savedScene_.Reset();
    savedDepth_.Reset();
    sceneView_.Reset();
    scene_.Reset();
    screen_.Reset();
}

void GraphicsDevice::Release() {
    if (context_) {
        context_->ClearState();
    }
    ReleaseTargets();
    rasterizer_.Reset();
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();
}

bool GraphicsDevice::Resize(UINT width, UINT height) {
    width_ = width;
    height_ = height;
    if (!IsReady()) {
        return false;
    }
    // The screen image cannot be resized while it is still referenced.
    ReleaseTargets();
    if (FAILED(swapChain_->ResizeBuffers(1, width, height, DXGI_FORMAT_UNKNOWN, 0))) {
        return false;
    }
    return CreateTargets();
}

bool GraphicsDevice::SaveScene() {
    if (!scene_ || !depthView_) {
        return false;
    }
    ComPtr<ID3D11Resource> depth;
    depthView_->GetResource(depth.Put());
    if (!savedScene_ || !savedDepth_) {
        savedScene_.Reset();
        savedDepth_.Reset();
        D3D11_TEXTURE2D_DESC color = {};
        scene_->GetDesc(&color);
        color.BindFlags = D3D11_BIND_RENDER_TARGET;
        D3D11_TEXTURE2D_DESC depths = color;
        depths.Format = DXGI_FORMAT_D32_FLOAT;
        depths.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        if (FAILED(device_->CreateTexture2D(&color, nullptr, savedScene_.Put())) ||
            FAILED(device_->CreateTexture2D(&depths, nullptr, savedDepth_.Put()))) {
            savedScene_.Reset();
            savedDepth_.Reset();
            return false;
        }
    }
    context_->CopyResource(savedScene_.Get(), scene_.Get());
    context_->CopyResource(savedDepth_.Get(), depth.Get());
    return true;
}

void GraphicsDevice::RestoreScene() {
    if (!savedScene_ || !savedDepth_ || !depthView_) {
        return;
    }
    ComPtr<ID3D11Resource> depth;
    depthView_->GetResource(depth.Put());
    context_->CopyResource(scene_.Get(), savedScene_.Get());
    context_->CopyResource(depth.Get(), savedDepth_.Get());
}

void GraphicsDevice::BeginScene(const float clearColor[4]) {
    context_->ClearRenderTargetView(sceneView_.Get(), clearColor);
    context_->ClearDepthStencilView(depthView_.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

    ID3D11RenderTargetView* sceneView = sceneView_.Get();
    context_->OMSetRenderTargets(1, &sceneView, depthView_.Get());
    context_->RSSetState(rasterizer_.Get());
    SetViewport(0, 0, static_cast<int>(width_), static_cast<int>(height_));
}

void GraphicsDevice::SetViewport(int x, int y, int width, int height) {
    D3D11_VIEWPORT viewport = {};
    viewport.TopLeftX = static_cast<float>(x);
    viewport.TopLeftY = static_cast<float>(y);
    viewport.Width = static_cast<float>(width);
    viewport.Height = static_cast<float>(height);
    viewport.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &viewport);
}

void GraphicsDevice::EndScene() {
    context_->OMSetRenderTargets(0, nullptr, nullptr);
    if (sampleCount_ > 1) {
        // Averages the samples of each pixel: this is where edges get smooth.
        context_->ResolveSubresource(screen_.Get(), 0, scene_.Get(), 0, kColorFormat);
    } else {
        context_->CopyResource(screen_.Get(), scene_.Get());
    }
}

bool GraphicsDevice::ScreenSurface(IDXGISurface** surface) {
    return SUCCEEDED(swapChain_->GetBuffer(0, __uuidof(IDXGISurface),
                                           reinterpret_cast<void**>(surface)));
}

bool GraphicsDevice::Present() {
    const HRESULT result = swapChain_->Present(1, 0);  // 1: wait for the screen refresh
    return result != DXGI_ERROR_DEVICE_REMOVED && result != DXGI_ERROR_DEVICE_RESET;
}
