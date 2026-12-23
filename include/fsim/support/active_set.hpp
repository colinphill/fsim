// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace fsim::support {

/// The values a recursive walk is inside of right now. `enter` fails when a
/// value is already active (the walk has come back to itself); an `Entry`
/// leaves the value when it goes out of scope.
template <typename Value>
class ActiveSet {
public:
    [[nodiscard]] bool enter(const Value& value)
    {
        if (std::ranges::find(values_, value) != values_.end()) {
            return false;
        }
        values_.push_back(value);
        return true;
    }

    /// Leaves the value entered last.
    void leave() { values_.pop_back(); }

    class Entry {
    public:
        explicit Entry(ActiveSet& set) noexcept : set_ { &set } { }
        Entry(const Entry&) = delete;
        Entry& operator=(const Entry&) = delete;
        ~Entry() { set_->leave(); }

    private:
        ActiveSet* set_;
    };

private:
    std::vector<Value> values_;
};

/// One level of a walk that may be `limit` levels deep. Once it was deeper,
/// it is false until the walk's outermost level ends: a walk that branches at
/// every level would otherwise try each way to the limit.
class BoundedNesting {
public:
    struct Walk {
        std::size_t depth { };
        bool exceeded { };
    };

    BoundedNesting(Walk& walk, const std::size_t limit) noexcept
        : walk_ { walk }
    {
        walk_.exceeded = walk_.exceeded || walk_.depth >= limit;
        ++walk_.depth;
    }
    BoundedNesting(const BoundedNesting&) = delete;
    BoundedNesting& operator=(const BoundedNesting&) = delete;
    ~BoundedNesting()
    {
        if (--walk_.depth == 0U) walk_.exceeded = false;
    }

    [[nodiscard]] explicit operator bool() const noexcept
    {
        return !walk_.exceeded;
    }

private:
    Walk& walk_;
};

} // namespace fsim::support
