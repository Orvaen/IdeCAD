#pragma once

#include <windows.h>
#include <d3d11.h>

#include "core/com_ptr.h"

// The Direct3D 11 device and the surfaces of one window.
//
// The 3D scene is drawn in an off-screen image with antialiasing, then
// copied to the image shown on screen, where the 2D interface is added.
class GraphicsDevice {
public:
    bool Initialize(HWND hwnd, UINT width, UINT height);
    void Release();
    bool IsReady() const { return static_cast<bool>(device_); }

    // Antialiasing of the 3D scene, on by default. Whoever draws the
    // interface must let go of the screen image before changing it.
    bool SetAntialiasing(bool enabled);

    // Whoever draws the interface must let go of the screen image first.
    bool Resize(UINT width, UINT height);

    // Clears the scene image and makes it the drawing destination.
    void BeginScene(const float clearColor[4]);
    // Restricts the 3D drawing to a rectangle of the window, in pixels.
    void SetViewport(int x, int y, int width, int height);
    // Keeps what is drawn so far (colors and depths), and puts it back in a
    // later frame instead of drawing it again.
    bool SaveScene();
    bool HasSavedScene() const { return static_cast<bool>(savedScene_); }
    void RestoreScene();
    // Copies the finished scene to the screen image.
    void EndScene();
    // The screen image, for the 2D interface drawn on top of the scene.
    bool ScreenSurface(IDXGISurface** surface);
    // Shows the image. Returns false when the device was lost (driver update,
    // remote session...): everything must then be released and rebuilt.
    bool Present();

    ID3D11Device* Device() const { return device_.Get(); }
    ID3D11DeviceContext* Context() const { return context_.Get(); }

private:
    bool CreateDeviceAndSwapChain(HWND hwnd);
    bool CreateTargets();
    void ChooseSampleCount();
    void ReleaseTargets();

    UINT width_ = 0;
    UINT height_ = 0;
    UINT sampleCount_ = 1;
    bool antialiasing_ = true;
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGISwapChain> swapChain_;
    ComPtr<ID3D11Texture2D> screen_;
    ComPtr<ID3D11Texture2D> scene_;
    ComPtr<ID3D11RenderTargetView> sceneView_;
    ComPtr<ID3D11Texture2D> savedScene_;
    ComPtr<ID3D11Texture2D> savedDepth_;
    ComPtr<ID3D11DepthStencilView> depthView_;
    ComPtr<ID3D11RasterizerState> rasterizer_;
};
