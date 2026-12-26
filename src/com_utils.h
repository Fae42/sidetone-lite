#pragma once

#include <windows.h>
#include <objbase.h>

#include <cstdio>
#include <cwchar>
#include <string>

template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { Reset(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    ComPtr(ComPtr&& other) noexcept : value_(other.value_) { other.value_ = nullptr; }
    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != &other) {
            Reset();
            value_ = other.value_;
            other.value_ = nullptr;
        }
        return *this;
    }

    T* Get() const noexcept { return value_; }

    class Address {
    public:
        explicit Address(ComPtr* owner) noexcept : owner_(owner) {}
        operator T**() const noexcept { return &owner_->value_; }
        operator void**() const noexcept { return reinterpret_cast<void**>(&owner_->value_); }

    private:
        ComPtr* owner_;
    };

    Address AddressOf() noexcept {
        Reset();
        return Address(this);
    }

    T* operator->() const noexcept { return value_; }
    explicit operator bool() const noexcept { return value_ != nullptr; }

    void Attach(T* ptr) noexcept {
        Reset();
        value_ = ptr;
    }

    T* Detach() noexcept {
        T* ptr = value_;
        value_ = nullptr;
        return ptr;
    }

    void Reset() noexcept {
        if (value_) {
            value_->Release();
            value_ = nullptr;
        }
    }

private:
    T* value_ = nullptr;
};

class ComApartment {
public:
    explicit ComApartment(DWORD concurrency = COINIT_APARTMENTTHREADED) noexcept {
        result_ = CoInitializeEx(nullptr, concurrency);
        uninitialize_ = SUCCEEDED(result_);
    }
    ~ComApartment() noexcept {
        if (uninitialize_) {
            CoUninitialize();
        }
    }
    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;

    bool usable() const noexcept { return SUCCEEDED(result_) || result_ == RPC_E_CHANGED_MODE; }
    HRESULT result() const noexcept { return result_; }

private:
    HRESULT result_ = E_FAIL;
    bool uninitialize_ = false;
};

class UniqueHandle {
public:
    UniqueHandle() noexcept = default;
    explicit UniqueHandle(HANDLE handle) noexcept : handle_(handle) {}
    ~UniqueHandle() noexcept { Reset(); }
    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;

    UniqueHandle(UniqueHandle&& other) noexcept : handle_(other.handle_) { other.handle_ = nullptr; }
    UniqueHandle& operator=(UniqueHandle&& other) noexcept {
        if (this != &other) {
            Reset();
            handle_ = other.handle_;
            other.handle_ = nullptr;
        }
        return *this;
    }

    HANDLE Get() const noexcept { return handle_; }
    explicit operator bool() const noexcept { return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE; }

    void Reset(HANDLE handle = nullptr) noexcept {
        if (handle_ && handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
        handle_ = handle;
    }

private:
    HANDLE handle_ = nullptr;
};

template <typename T>
class CoTaskMemPtr {
public:
    CoTaskMemPtr() noexcept = default;
    explicit CoTaskMemPtr(T* ptr) noexcept : ptr_(ptr) {}
    ~CoTaskMemPtr() noexcept { Reset(); }
    CoTaskMemPtr(const CoTaskMemPtr&) = delete;
    CoTaskMemPtr& operator=(const CoTaskMemPtr&) = delete;

    CoTaskMemPtr(CoTaskMemPtr&& other) noexcept : ptr_(other.ptr_) { other.ptr_ = nullptr; }
    CoTaskMemPtr& operator=(CoTaskMemPtr&& other) noexcept {
        if (this != &other) {
            Reset();
            ptr_ = other.ptr_;
            other.ptr_ = nullptr;
        }
        return *this;
    }

    T* Get() const noexcept { return ptr_; }
    T** AddressOf() noexcept {
        Reset();
        return &ptr_;
    }
    T* operator->() const noexcept { return ptr_; }
    T& operator*() const noexcept { return *ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

    void Reset(T* ptr = nullptr) noexcept {
        if (ptr_) {
            CoTaskMemFree(ptr_);
        }
        ptr_ = ptr;
    }

private:
    T* ptr_ = nullptr;
};

inline std::wstring HresultText(HRESULT result) {
    wchar_t text[32];
    _snwprintf(text, 31, L"0x%08lX", static_cast<unsigned long>(result));
    text[31] = L'\0';
    return text;
}

inline std::wstring MakeError(const wchar_t* operation, HRESULT result) {
    return std::wstring(operation) + L"（" + HresultText(result) + L"）";
}
