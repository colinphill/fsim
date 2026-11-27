// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/project/project.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fsim::project {

// The configuration a session builds from its Tcl configuration scripts:
// defaults for command options (`fsim::config set KEY VALUE`) and the
// settings only a script can give (coverage FSM hints and exclusions,
// instance bindings). The per-user script runs first, then the workspace
// script; a Tcl session may change both afterwards. An explicit option of
// a command always wins over a default.

enum class ConfigLayer : std::uint8_t {
    user,
    workspace,
    session,
};

[[nodiscard]] std::string_view to_string(ConfigLayer layer) noexcept;

// Where a setting was made: a script file and line, or an interactive
// command (empty file).
struct ConfigOrigin {
    ConfigLayer layer { ConfigLayer::session };
    std::filesystem::path file;
    std::uint32_t line {};

    friend bool operator==(const ConfigOrigin&, const ConfigOrigin&) = default;
};

[[nodiscard]] std::string describe(const ConfigOrigin& origin);
// As describe(origin), naming a script inside `root` relative to it, so a
// record of the origin does not depend on where the project lies.
[[nodiscard]] std::string describe(
    const ConfigOrigin& origin, const std::filesystem::path& root);

enum class ConfigValueKind : std::uint8_t {
    text,
    integer,
    boolean,
    list,
};

struct ConfigKey {
    std::string_view name;
    ConfigValueKind kind;
    std::string_view default_value;
    std::string_view summary;
};

// Every key `fsim::config` accepts, sorted by name.
[[nodiscard]] std::span<const ConfigKey> config_keys() noexcept;
[[nodiscard]] const ConfigKey* find_config_key(std::string_view name) noexcept;

// The closest documented key, for an unknown key's diagnostic.
[[nodiscard]] std::optional<std::string_view> closest_config_key(
    std::string_view name) noexcept;

// The key spelling of a language in `command.<language>.option` keys.
[[nodiscard]] std::string_view config_language(Language language) noexcept;

struct ConfigSetting {
    // A scalar holds one element.
    std::vector<std::string> values;
    ConfigOrigin origin;
};

struct ConfigFsmHint {
    CoverageFsmHintEntry entry;
    ConfigOrigin origin;
};

struct ConfigExclusion {
    std::string id;
    CoverageExclusionEntry entry;
    ConfigOrigin origin;
};

struct ConfigBinding {
    Binding entry;
    ConfigOrigin origin;
};

enum class ConfigChange : std::uint8_t {
    added,
    replaced,
};

[[nodiscard]] std::string_view to_string(ConfigChange change) noexcept;

// The resolver a project binding (`fsim::bind add ... -resolver R`) gives
// the boundary nets of its instance: fsim's binding vocabulary, not a VHDL
// or SystemVerilog name. The keyword is parsed once, here; every reader
// decides by the enumerator.
enum class BindingResolver : std::uint8_t {
    // The STD_LOGIC resolution table of IEEE.STD_LOGIC_1164 RESOLVED (IEEE
    // 1076-2019 16.7); keyword `std_logic`.
    std_logic,
    // The resolution of a SystemVerilog wire (IEEE 1800-2023 6.6.1);
    // keyword `sv_wire`.
    sv_wire,
};

// The resolver a keyword names, or nothing for any other text.
[[nodiscard]] std::optional<BindingResolver> parse_binding_resolver(
    std::string_view keyword) noexcept;
// The keyword of a resolver, as a binding is written.
[[nodiscard]] std::string_view to_string(BindingResolver resolver) noexcept;

// Validation shared by the configuration commands. Each returns the
// diagnostic text of the first problem, or nothing.
[[nodiscard]] std::optional<std::string> validate_time_resolution(
    std::string_view value);
// UNIT/PRECISION of a `timescale (IEEE 1800-2023 22.7): each 1, 10 or 100
// followed by s, ms, us, ns, ps or fs, the precision no coarser than the unit.
[[nodiscard]] std::optional<std::string> validate_default_timescale(
    std::string_view value);
[[nodiscard]] std::optional<std::string> validate_fsm_hint(
    const CoverageFsmHintEntry& hint);
[[nodiscard]] std::optional<std::string> validate_exclusion(
    const CoverageExclusionEntry& exclusion);
[[nodiscard]] std::optional<std::string> validate_binding(
    const Binding& binding);

class Configuration {
public:
    // Validates the value against the key and records it in the origin's
    // layer. An error leaves the configuration unchanged.
    [[nodiscard]] std::optional<std::string> set(std::string_view key,
        std::vector<std::string> values, ConfigOrigin origin);
    // Removes the key from one layer; the value of a lower layer, or the
    // built-in default, applies again. False when that layer has no value.
    [[nodiscard]] bool unset(std::string_view key, ConfigLayer layer);
    // The value in force: the highest layer that sets the key.
    [[nodiscard]] const ConfigSetting* find(std::string_view key) const;
    // `command.<language>.option`, else `command.option`.
    [[nodiscard]] const ConfigSetting* find(std::string_view command,
        Language language, std::string_view option) const;
    // Every key in force, sorted by key.
    [[nodiscard]] std::vector<std::pair<std::string, ConfigSetting>>
    effective() const;

    // Keyed by instance and current-state object.
    [[nodiscard]] std::optional<std::string> put_fsm_hint(
        CoverageFsmHintEntry hint, ConfigOrigin origin, ConfigChange& change);
    // Every hint of the instance, or only the one of `current_state`.
    [[nodiscard]] std::size_t remove_fsm_hints(std::string_view instance,
        std::optional<std::string_view> current_state);
    [[nodiscard]] const std::vector<ConfigFsmHint>& fsm_hints() const noexcept
    {
        return fsm_hints_;
    }
    void clear_fsm_hints() noexcept { fsm_hints_.clear(); }

    // Keyed by the given id, or by a generated `xN` when none is given.
    [[nodiscard]] std::optional<std::string> put_exclusion(
        std::optional<std::string> id, CoverageExclusionEntry exclusion,
        ConfigOrigin origin, ConfigChange& change, std::string& assigned_id);
    [[nodiscard]] bool remove_exclusion(std::string_view id);
    [[nodiscard]] const std::vector<ConfigExclusion>& exclusions()
        const noexcept
    {
        return exclusions_;
    }
    void clear_exclusions() noexcept { exclusions_.clear(); }

    // Keyed by the instance path exactly as written: put_binding replaces
    // only a binding of the same string, so paths differing only in case are
    // separate bindings. Which elaborated instance a binding names is
    // decided at elaboration, where the language of each part is known
    // (support::binding_path_part_names).
    [[nodiscard]] std::optional<std::string> put_binding(Binding binding,
        ConfigOrigin origin, ConfigChange& change);
    [[nodiscard]] bool remove_binding(std::string_view instance);
    // The binding of exactly this instance path, or nullptr.
    [[nodiscard]] const ConfigBinding* find_binding(
        std::string_view instance) const;
    [[nodiscard]] const std::vector<ConfigBinding>& bindings() const noexcept
    {
        return bindings_;
    }
    void clear_bindings() noexcept
    {
        bindings_.clear();
        binding_positions_.clear();
    }

    // The scripts that were run, in order.
    [[nodiscard]] const std::vector<std::filesystem::path>& scripts()
        const noexcept
    {
        return scripts_;
    }
    void add_script(std::filesystem::path script)
    {
        scripts_.push_back(std::move(script));
    }

    // Puts the project bindings (fsim::bind) into `config`, replacing its
    // bindings. Compile applies them so that name analysis sees the bindings
    // elaboration applies (IEEE 1076-2019 6.5.6.2 box defaults of retargeted
    // direct entity instances); elaborate applies them with the rest of its
    // settings.
    void apply_bindings(Config& config) const;

    // Puts the script-only settings into an elaboration configuration:
    // the FSM hints, exclusions and bindings in key order, and
    // `elaborate.time_resolution`; records elaboration_record() in it.
    void apply_elaboration_settings(Config& config) const;

    // Every `elaborate.*` key in force and every keyed entry, sorted by
    // key, as a snapshot records them; a script inside `root` (the
    // workspace) is named relative to it (describe).
    [[nodiscard]] std::vector<RecordedSetting> elaboration_record(
        const std::filesystem::path& root = { }) const;

private:
    std::map<std::string, ConfigSetting, std::less<>> layers_[3];
    std::vector<ConfigFsmHint> fsm_hints_;
    std::vector<ConfigExclusion> exclusions_;
    std::uint64_t next_exclusion_ { 1 };
    std::vector<ConfigBinding> bindings_;
    // By instance path as written: the position of its binding in
    // bindings_.
    std::unordered_map<std::string, std::size_t> binding_positions_;
    std::vector<std::filesystem::path> scripts_;
};

// The keys whose values differ between two records, or that only one has,
// sorted.
[[nodiscard]] std::vector<std::string> differing_settings(
    std::span<const RecordedSetting> recorded,
    std::span<const RecordedSetting> current);

}  // namespace fsim::project
