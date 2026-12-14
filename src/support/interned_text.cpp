// SPDX-License-Identifier: Apache-2.0
#include "fsim/support/interned_text.hpp"

#include <mutex>
#include <shared_mutex>
#include <unordered_set>

namespace fsim::support {
namespace {

struct TextHash {
    using is_transparent = void;
    [[nodiscard]] std::size_t operator()(const std::string_view text) const noexcept
    {
        return std::hash<std::string_view> { }(text);
    }
};

struct TextEqual {
    using is_transparent = void;
    [[nodiscard]] bool operator()(
        const std::string_view left, const std::string_view right) const noexcept
    {
        return left == right;
    }
};

// Never destroyed: records holding text may outlive static destruction.
struct Pool {
    std::shared_mutex mutex;
    // Node-based: a string's address stays put while others are added.
    std::unordered_set<std::string, TextHash, TextEqual> texts;
};

[[nodiscard]] Pool& pool()
{
    static auto* const instance = new Pool;
    return *instance;
}

[[nodiscard]] const std::string* intern(const std::string_view text)
{
    auto& shared = pool();
    {
        const std::shared_lock lock { shared.mutex };
        if (const auto found = shared.texts.find(text); found != shared.texts.end()) {
            return &*found;
        }
    }
    const std::unique_lock lock { shared.mutex };
    return &*shared.texts.emplace(text).first;
}

[[nodiscard]] const std::string* empty_text()
{
    static const std::string* const empty = intern(std::string_view { });
    return empty;
}

} // namespace

InternedText::InternedText() noexcept
    : text_ { empty_text() }
{
}

InternedText::InternedText(const std::string_view text)
    : text_ { text.empty() ? empty_text() : intern(text) }
{
}

InternedText& InternedText::operator=(const std::string_view text)
{
    text_ = text.empty() ? empty_text() : intern(text);
    return *this;
}

} // namespace fsim::support
