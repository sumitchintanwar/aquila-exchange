#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>
#include <string>

class FuzzedDataProvider {
public:
    FuzzedDataProvider(const uint8_t* data, size_t size) : data_(data), size_(size), offset_(0) {}

    template<typename T>
    T ConsumeIntegral() {
        if (offset_ + sizeof(T) <= size_) {
            T val = *reinterpret_cast<const T*>(data_ + offset_);
            offset_ += sizeof(T);
            return val;
        }
        return T{};
    }

    template<typename T>
    T ConsumeIntegralInRange(T min, T max) {
        T val = ConsumeIntegral<T>();
        if (max > min) {
            return min + (val % (max - min + 1));
        }
        return min;
    }

    bool ConsumeBool() {
        return ConsumeIntegralInRange<uint8_t>(0, 1) == 1;
    }

    std::string ConsumeRandomLengthString(size_t max_length) {
        size_t len = ConsumeIntegralInRange<size_t>(0, max_length);
        if (offset_ + len <= size_) {
            std::string s(reinterpret_cast<const char*>(data_ + offset_), len);
            offset_ += len;
            return s;
        }
        return "";
    }

    std::vector<uint8_t> ConsumeRemainingBytes() {
        std::vector<uint8_t> v(data_ + offset_, data_ + size_);
        offset_ = size_;
        return v;
    }

    size_t remaining_bytes() const { return size_ - offset_; }

private:
    const uint8_t* data_;
    size_t size_;
    size_t offset_;
};
