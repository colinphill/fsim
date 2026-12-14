// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <compare>
#include <cstddef>
#include <functional>
#include <ostream>
#include <string>
#include <string_view>

// Text that many records share and few distinct values make up (a source
// span's logical file name: uvvm_util holds 81,353 spans over 25 names). One
// pointer to a process-wide, append-only pool of distinct strings, so a
// record holds no string of its own (analysis plan C3). It reads as a
// `const std::string&` or `std::string_view` (implicitly; str() or view()
// where a target takes both) and is made from text explicitly or by
// assignment; equality compares pointers,
// ordering compares the text, so containers order it as they ordered the
// string. Not an aggregate: pfr walks (link relocation) skip it, as they
// skip a std::string. Thread-safe: spans are interned from parallel parses.
namespace fsim::support {

class InternedText {
public:
    InternedText() noexcept;
    explicit InternedText(std::string_view text);
    explicit InternedText(const std::string& text)
        : InternedText(std::string_view { text })
    {
    }
    explicit InternedText(const char* text)
        : InternedText(std::string_view { text })
    {
    }

    InternedText& operator=(std::string_view text);
    InternedText& operator=(const std::string& text)
    {
        return *this = std::string_view { text };
    }
    InternedText& operator=(const char* text)
    {
        return *this = std::string_view { text };
    }

    [[nodiscard]] const std::string& str() const noexcept { return *text_; }
    [[nodiscard]] operator const std::string&() const noexcept { return *text_; }
    [[nodiscard]] operator std::string_view() const noexcept { return *text_; }
    [[nodiscard]] std::string_view view() const noexcept { return *text_; }

    [[nodiscard]] bool empty() const noexcept { return text_->empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return text_->size(); }
    [[nodiscard]] const char* data() const noexcept { return text_->data(); }
    [[nodiscard]] const char* c_str() const noexcept { return text_->c_str(); }
    [[nodiscard]] auto begin() const noexcept { return text_->begin(); }
    [[nodiscard]] auto end() const noexcept { return text_->end(); }

    [[nodiscard]] friend bool operator==(
        const InternedText& left, const InternedText& right) noexcept
    {
        return left.text_ == right.text_;
    }
    [[nodiscard]] friend bool operator==(
        const InternedText& left, const std::string& right) noexcept
    {
        return *left.text_ == right;
    }
    [[nodiscard]] friend bool operator==(
        const InternedText& left, const std::string_view right) noexcept
    {
        return *left.text_ == right;
    }
    [[nodiscard]] friend bool operator==(
        const InternedText& left, const char* right) noexcept
    {
        return *left.text_ == right;
    }
    [[nodiscard]] friend std::strong_ordering operator<=>(
        const InternedText& left, const InternedText& right) noexcept
    {
        if (left.text_ == right.text_) {
            return std::strong_ordering::equal;
        }
        return left.text_->compare(*right.text_) <=> 0;
    }
    [[nodiscard]] friend std::strong_ordering operator<=>(
        const InternedText& left, const std::string_view right) noexcept
    {
        return std::string_view { *left.text_ }.compare(right) <=> 0;
    }

    friend std::ostream& operator<<(std::ostream& out, const InternedText& text)
    {
        return out << *text.text_;
    }

private:
    const std::string* text_;
};

} // namespace fsim::support

template <>
struct std::hash<fsim::support::InternedText> {
    [[nodiscard]] std::size_t operator()(
        const fsim::support::InternedText& text) const noexcept
    {
        return std::hash<std::string_view> { }(text.view());
    }
};
