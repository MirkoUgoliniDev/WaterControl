#pragma once
#include <cstddef>

namespace watercontrol {
// Consume only headers; the caller keeps the remaining firmware bytes in its
// I/O buffer. Works across arbitrary TCP segment boundaries without accumulation.
class MultipartHeader {
public:
    enum class Result { More, Complete, TooLong };
    Result consume(char c) {
        if (size_ == 3072) return Result::TooLong;
        ++size_;
        tail_ = (tail_ << 8) | static_cast<unsigned char>(c);
        return size_ >= 4 && tail_ == 0x0d0a0d0a ? Result::Complete : Result::More;
    }
    size_t size() const { return size_; }
private:
    size_t size_ = 0;
    unsigned int tail_ = 0;
};
}
