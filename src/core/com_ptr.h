#pragma once

// Owns one reference to a COM object (Direct3D, DXGI...) and releases it
// automatically.
template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { Reset(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    T* Get() const { return pointer_; }
    T* operator->() const { return pointer_; }
    explicit operator bool() const { return pointer_ != nullptr; }

    // For functions that return an object through a "T**" parameter.
    T** Put() {
        Reset();
        return &pointer_;
    }

    // Gives the object away without releasing it, or takes one over.
    T* Detach() {
        T* pointer = pointer_;
        pointer_ = nullptr;
        return pointer;
    }
    void Attach(T* pointer) {
        Reset();
        pointer_ = pointer;
    }

    void Reset() {
        if (pointer_) {
            pointer_->Release();
            pointer_ = nullptr;
        }
    }

private:
    T* pointer_ = nullptr;
};
