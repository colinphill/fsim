// SPDX-License-Identifier: Apache-2.0
#include "simir_internal.hpp"
#include "fsim/runtime/simir_interpreter.hpp"

#include <charconv>
#include <cstdint>
#include <limits>

namespace fsim::runtime::simir {
namespace {

std::optional<std::size_t> direction(
    const Logic9 previous,
    const Logic9 current) noexcept {
  const auto before = vital_x01_ordinal(previous);
  const auto after = vital_x01_ordinal(current);
  if (before == 1U && after == 2U) return 0U;
  if (before == 2U && after == 1U) return 1U;
  return std::nullopt;
}

bool no_vital_path_input_event(const SimulationTick age) noexcept {
  constexpr auto time_high = static_cast<SimulationTick>(
      std::numeric_limits<std::int64_t>::max());
  return age == time_high
      || age == std::numeric_limits<SimulationTick>::max();
}

bool too_soon(
    const std::optional<SimulationTick> previous,
    const SimulationTick now,
    const SimulationTick limit) noexcept {
  return limit != 0 && previous && now >= *previous
      && now - *previous < limit;
}

SimulationTick level_limit(
    const Logic9 value,
    const SimulationTick high,
    const SimulationTick low) noexcept {
  const auto level = vital_x01_ordinal(value);
  if (level == 2U) return high;
  if (level == 1U) return low;
  return std::max(high, low);
}

SimulationTick vital_transition_delay(
    const Logic9 previous,
    const Logic9 current,
    const VitalDelayShape shape,
    const std::array<SimulationTick, 6>& delays) noexcept {
  if (shape == VitalDelayShape::single) return delays[0];
  const auto before = vital_x01_ordinal(previous);
  const auto after = vital_x01_ordinal(current);
  const bool before_z = previous == Logic9::z;
  const bool after_z = current == Logic9::z;
  const auto rise = delays[0];
  const auto fall = delays[1];
  if (shape == VitalDelayShape::delay01) {
    if (after == 1U) return fall;
    if (after == 2U) return rise;
    if (before == 1U) return rise;
    if (before == 2U) return fall;
    if (before_z) return std::min(rise, fall);
    return std::max(rise, fall);
  }
  if (before == 1U && after == 2U) return rise;
  if (before == 2U && after == 1U) return fall;
  if (before == 1U && after_z) return delays[2];
  if (before_z && after == 2U) return delays[3];
  if (before == 2U && after_z) return delays[4];
  if (before_z && after == 1U) return delays[5];
  if (before == 1U) return after == 1U ? fall : std::min(rise, delays[2]);
  if (before == 2U) return after == 2U ? rise : std::min(fall, delays[4]);
  if (before_z) {
    if (after == 1U) return delays[5];
    if (after == 2U) return delays[3];
    return std::min(delays[3], delays[5]);
  }
  if (after == 1U) return std::max(fall, delays[5]);
  if (after == 2U) return std::max(rise, delays[3]);
  if (after_z) return std::max(delays[2], delays[4]);
  return std::max(rise, fall);
}

PackedLogic4 vital_scalar(const Logic9 value) {
  PackedLogic4 result(1U);
  result.fill(value);
  return result;
}

bool same_logic_value(
    const PackedLogic4& left,
    const PackedLogic4& right) {
  if (left.width() != right.width()) return false;
  for (std::size_t bit = 0; bit < left.width(); ++bit) {
    if (left.get_logic9(bit) != right.get_logic9(bit)) return false;
  }
  return true;
}

std::optional<std::uint16_t> memory_edge_symbol(const char symbol) {
  constexpr std::string_view symbols{"/\\PNrfpnRF^vEAD*"};
  const auto index = symbols.find(symbol);
  return index == std::string_view::npos
      ? std::nullopt
      : std::optional<std::uint16_t>{
            static_cast<std::uint16_t>(std::uint16_t{1U} << index)};
}

std::optional<bool> memory_control_matches(
    const char symbol,
    const Logic9 previous,
    const Logic9 current) {
  if (const auto selected = memory_edge_symbol(symbol)) {
    return vital_edge_symbol_matches(previous, current, *selected);
  }
  const auto before = vital_x01_ordinal(previous);
  const auto after = vital_x01_ordinal(current);
  switch (symbol) {
    case 'X': return after == 0U;
    case '0': return after == 1U;
    case '1': return after == 2U;
    case '-': return true;
    case 'B': return after != 0U;
    case 'S': return before == after && after != 0U;
    case 'Z': return std::nullopt;
    default: return std::nullopt;
  }
}

char memory_state_symbol(const VitalMemoryAddressState state) {
  switch (state) {
    case VitalMemoryAddressState::good: return 'g';
    case VitalMemoryAddressState::unknown: return 'u';
    case VitalMemoryAddressState::invalid: return 'i';
    case VitalMemoryAddressState::good_transition: return 'G';
    case VitalMemoryAddressState::unknown_transition: return 'U';
    case VitalMemoryAddressState::invalid_transition: return 'I';
  }
  return 'u';
}

std::optional<bool> memory_flag_matches(
    const char symbol,
    const VitalMemoryAddressState state) {
  const auto flag = memory_state_symbol(state);
  switch (symbol) {
    case 'g': case 'u': case 'i':
    case 'G': case 'U': case 'I': return symbol == flag;
    case '-': return true;
    case '*': return flag == 'G' || flag == 'U' || flag == 'I';
    case 'S': return flag == 'g' || flag == 'u' || flag == 'i';
    default: return std::nullopt;
  }
}

PackedLogic4 word_corruption_mask(
    const char action,
    const std::size_t word_width) {
  PackedLogic4 result{word_width, Logic4::zero};
  constexpr std::string_view corrupting{"cldeCLDE"};
  if (corrupting.find(action) != std::string_view::npos) {
    result.fill(Logic4::x);
  }
  return result;
}

PackedLogic4 subword_corruption_mask(
    const char action,
    const std::size_t word_width,
    const std::size_t subword_width,
    const std::size_t subword) {
  constexpr std::string_view whole_word{"clde"};
  if (whole_word.find(action) != std::string_view::npos) {
    return word_corruption_mask(action, word_width);
  }
  PackedLogic4 result{word_width, Logic4::zero};
  constexpr std::string_view partial{"CLDE"};
  if (partial.find(action) == std::string_view::npos) return result;
  const auto low = subword * subword_width;
  const auto high = std::min(word_width, low + subword_width);
  for (auto bit = low; bit < high; ++bit) result.set(bit, Logic4::x);
  return result;
}

VitalMemoryAddressState decode_vital_memory_data_slice(
    const PackedLogic4& previous,
    const PackedLogic4& current,
    const std::size_t low,
    const std::size_t high) {
  bool unknown{};
  bool transitioned{};
  for (auto bit = low; bit < high; ++bit) {
    const auto value = current.get_logic9(bit);
    unknown = unknown || (value != Logic9::zero && value != Logic9::one);
    transitioned = transitioned
        || previous.get_logic9(bit) != value;
  }
  if (unknown) {
    return transitioned ? VitalMemoryAddressState::unknown_transition
                        : VitalMemoryAddressState::unknown;
  }
  return transitioned ? VitalMemoryAddressState::good_transition
                      : VitalMemoryAddressState::good;
}

void fill_logic_range(
    PackedLogic4& value,
    const std::size_t low,
    const std::size_t high,
    const Logic9 fill) {
  for (auto bit = low; bit < high; ++bit) value.set_logic9(bit, fill);
}

void copy_logic_range(
    PackedLogic4& destination,
    const PackedLogic4& source,
    const std::size_t low,
    const std::size_t high) {
  for (auto bit = low; bit < high; ++bit) {
    destination.set_logic9(bit, source.get_logic9(bit));
  }
}

void apply_corruption_mask(
    PackedLogic4& value,
    const PackedLogic4& mask,
    const std::size_t low,
    const std::size_t high) {
  for (auto bit = low; bit < high; ++bit) {
    if (mask.get(bit) != Logic4::zero) value.set_logic9(bit, Logic9::x);
  }
}

bool all_exact_z(const PackedLogic4& value) {
  for (std::size_t bit = 0; bit < value.width(); ++bit) {
    if (value.get_logic9(bit) != Logic9::z) return false;
  }
  return true;
}

bool memory_writing(const VitalMemoryPortFlag& flag) {
  return flag.memory_current == VitalMemoryPortState::write
      || flag.memory_current == VitalMemoryPortState::corrupt;
}

bool memory_reading(const VitalMemoryPortFlag& flag) {
  return flag.memory_current == VitalMemoryPortState::read
      || flag.output_disable;
}

}  // namespace

VitalMemoryState make_vital_memory(
    const std::uint64_t word_count,
    const std::uint64_t word_width,
    const std::uint64_t subword_width) {
  if (word_count == 0U || word_width == 0U || subword_width == 0U) {
    throw std::invalid_argument{
        "VITAL memory geometry requires positive words and widths"};
  }
  if (subword_width > word_width) {
    throw std::invalid_argument{
        "VITAL memory subword width exceeds its word width"};
  }
  if (word_width > std::numeric_limits<std::uint32_t>::max()
      || word_count > std::numeric_limits<std::size_t>::max()) {
    throw std::length_error{
        "VITAL memory geometry exceeds the host representation"};
  }
  const auto chunks = (word_width + 63U) / 64U;
  constexpr auto overhead = sizeof(PackedLogic4);
  if (chunks > (std::numeric_limits<std::size_t>::max() - overhead)
          / sizeof(Logic9Word)) {
    throw std::length_error{"VITAL memory storage size overflows"};
  }
  const auto bytes_per_word = overhead
      + static_cast<std::size_t>(chunks) * sizeof(Logic9Word);
  if (bytes_per_word > maximum_container_storage_bytes) {
    throw std::length_error{
        "one VITAL memory word exceeds the 256 MiB host-storage budget"};
  }
  VitalMemoryState result;
  result.word_count = static_cast<std::size_t>(word_count);
  result.word_width = static_cast<std::uint32_t>(word_width);
  result.subword_width = static_cast<std::uint32_t>(subword_width);
  result.bits_per_enable = static_cast<std::uint32_t>(
      (word_width - 1U) / subword_width + 1U);
  PackedLogic4 initial{static_cast<std::size_t>(word_width)};
  initial.fill(Logic9::u);
  result.default_word = initial;
  constexpr std::size_t eager_storage_target = 1024U * 1024U;
  if (word_count <= eager_storage_target / bytes_per_word) {
    result.words.assign(static_cast<std::size_t>(word_count), initial);
  }
  return result;
}

const PackedLogic4& vital_memory_word(
    const VitalMemoryState& memory,
    const std::size_t address) {
  if (address >= memory.word_count) {
    throw std::out_of_range{"VITAL memory address is outside its depth"};
  }
  if (!memory.words.empty()) return memory.words[address];
  const auto found = memory.sparse_words.find(address);
  return found == memory.sparse_words.end()
      ? memory.default_word : found->second;
}

PackedLogic4& vital_memory_word(
    VitalMemoryState& memory,
    const std::size_t address) {
  if (address >= memory.word_count) {
    throw std::out_of_range{"VITAL memory address is outside its depth"};
  }
  if (!memory.words.empty()) return memory.words[address];
  const auto chunks = (static_cast<std::size_t>(memory.word_width) + 63U) / 64U;
  const auto bytes_per_word = sizeof(PackedLogic4) + chunks * sizeof(Logic9Word);
  const auto maximum_sparse_words =
      maximum_container_storage_bytes / bytes_per_word;
  auto found = memory.sparse_words.find(address);
  if (found != memory.sparse_words.end()) return found->second;
  if (memory.sparse_words.size() >= maximum_sparse_words) {
    throw std::length_error{
        "VITAL memory sparse materialization exceeds the host-storage budget"};
  }
  return memory.sparse_words.emplace(address, memory.default_word)
      .first->second;
}

void load_vital_memory_text(
    VitalMemoryState& memory,
    const std::string_view text,
    const bool binary) {
  if (text.size() > maximum_memory_file_bytes) {
    throw std::length_error{
        "VITAL memory load file exceeds the 1 MiB input budget"};
  }
  std::vector<std::string> tokens;
  std::string token;
  bool comment{};
  for (std::size_t index = 0; index < text.size(); ++index) {
    const auto character = text[index];
    const auto next = index + 1U < text.size() ? text[index + 1U] : '\0';
    if (comment) {
      if (character == '\n') comment = false;
      continue;
    }
    if ((character == '-' && next == '-') || character == '#') {
      if (!token.empty()) {
        tokens.push_back(std::move(token));
        token.clear();
      }
      comment = true;
      if (character == '-') ++index;
      continue;
    }
    if (std::isspace(static_cast<unsigned char>(character)) != 0) {
      if (!token.empty()) {
        tokens.push_back(std::move(token));
        token.clear();
      }
      continue;
    }
    token.push_back(character);
  }
  if (!token.empty()) tokens.push_back(std::move(token));

  std::size_t address{};
  const auto logic = [](const char character) -> char {
    switch (character) {
    case '0': case 'l': case 'L': return '0';
    case '1': case 'h': case 'H': return '1';
    case 'u': case 'U': return 'U';
    case 'x': case 'X': case 'z': case 'Z': case 'w': case 'W': case '-':
      return 'X';
    default: return '\0';
    }
  };
  std::vector<std::pair<std::size_t, PackedLogic4>> updates;
  for (auto value : tokens) {
    value.erase(std::remove(value.begin(), value.end(), '_'), value.end());
    if (value.empty()) continue;
    if (value.front() == '@') {
      if (value.size() == 1U) {
        throw std::invalid_argument{
            "VITAL memory load address is empty"};
      }
      std::uint64_t parsed{};
      const auto* begin = value.data() + 1;
      const auto* end = value.data() + value.size();
      const auto conversion = std::from_chars(begin, end, parsed, 16);
      if (conversion.ec != std::errc{} || conversion.ptr != end
          || parsed > std::numeric_limits<std::size_t>::max()) {
        throw std::invalid_argument{
            "VITAL memory load address is not valid hexadecimal"};
      }
      address = static_cast<std::size_t>(parsed);
      continue;
    }
    std::string bits;
    if (binary) {
      bits.reserve(value.size());
      for (const auto character : value) {
        const auto converted = logic(character);
        if (converted == '\0') {
          throw std::invalid_argument{
              "VITAL binary memory data contains an invalid digit"};
        }
        bits.push_back(converted);
      }
    } else {
      bits.reserve(value.size() * 4U);
      for (const auto character : value) {
        const auto unknown = logic(character);
        if (unknown == 'U' || unknown == 'X') {
          bits.append(4U, unknown);
          continue;
        }
        unsigned nibble{};
        if (character >= '0' && character <= '9') {
          nibble = static_cast<unsigned>(character - '0');
        } else if (character >= 'a' && character <= 'f') {
          nibble = static_cast<unsigned>(character - 'a' + 10);
        } else if (character >= 'A' && character <= 'F') {
          nibble = static_cast<unsigned>(character - 'A' + 10);
        } else {
          throw std::invalid_argument{
              "VITAL hexadecimal memory data contains an invalid digit"};
        }
        for (unsigned shift = 4U; shift-- > 0U;) {
          bits.push_back((nibble & (1U << shift)) != 0U ? '1' : '0');
        }
      }
    }
    if (address >= memory.word_count) {
      throw std::out_of_range{
          "VITAL memory load address is outside the declared memory"};
    }
    if (bits.size() > memory.word_width) {
      const auto excess = bits.size() - memory.word_width;
      if (std::ranges::any_of(
              bits.begin(), bits.begin() + static_cast<std::ptrdiff_t>(excess),
              [](const char bit) { return bit != '0'; })) {
        throw std::invalid_argument{
            "VITAL memory load word does not fit the declared width"};
      }
      bits.erase(0, excess);
    }
    bits.insert(bits.begin(), memory.word_width - bits.size(), '0');
    updates.emplace_back(
        address++, PackedLogic4::from_logic9_msb_string(bits));
  }

  if (memory.words.empty() && !updates.empty()) {
    std::vector<std::size_t> new_addresses;
    new_addresses.reserve(updates.size());
    for (const auto& [update_address, ignored] : updates) {
      (void)ignored;
      if (!memory.sparse_words.contains(update_address)) {
        new_addresses.push_back(update_address);
      }
    }
    std::ranges::sort(new_addresses);
    const auto unique_end = std::ranges::unique(new_addresses).begin();
    new_addresses.erase(unique_end, new_addresses.end());
    const auto chunks =
        (static_cast<std::size_t>(memory.word_width) + 63U) / 64U;
    const auto bytes_per_word =
        sizeof(PackedLogic4) + chunks * sizeof(Logic9Word);
    const auto maximum_sparse_words =
        maximum_container_storage_bytes / bytes_per_word;
    if (new_addresses.size() > maximum_sparse_words
            - std::min(memory.sparse_words.size(), maximum_sparse_words)) {
      throw std::length_error{
          "VITAL memory load exceeds the sparse host-storage budget"};
    }
    memory.sparse_words.reserve(
        memory.sparse_words.size() + new_addresses.size());
  }
  for (auto& [update_address, value] : updates) {
    vital_memory_word(memory, update_address) = std::move(value);
  }
}

VitalMemoryAddress decode_vital_memory_address(
    const PackedLogic4& previous,
    const PackedLogic4& current,
    const std::size_t word_count) {
  if (previous.width() != current.width()) {
    throw std::invalid_argument{
        "VITAL previous/current address widths differ"};
  }
  if (word_count == 0U) {
    throw std::invalid_argument{
        "VITAL address decoding requires a nonempty memory"};
  }
  const bool transitioned = !same_logic_value(previous, current);
  std::size_t address{};
  bool unknown{};
  bool invalid{};
  for (std::size_t position = current.width(); position-- > 0U;) {
    const auto bit = current.get_logic9(position);
    if (bit != Logic9::zero && bit != Logic9::one) {
      unknown = true;
      continue;
    }
    if (invalid || unknown) continue;
    const auto digit = bit == Logic9::one ? std::size_t{1U} : 0U;
    const auto maximum = word_count - 1U;
    if (address > maximum / 2U
        || (address == maximum / 2U && digit > maximum % 2U)) {
      invalid = true;
    } else {
      address = address * 2U + digit;
    }
  }
  if (unknown) {
    return {
        transitioned ? VitalMemoryAddressState::unknown_transition
                     : VitalMemoryAddressState::unknown,
        std::nullopt};
  }
  if (invalid) {
    return {
        transitioned ? VitalMemoryAddressState::invalid_transition
                     : VitalMemoryAddressState::invalid,
        std::nullopt};
  }
  return {
      transitioned ? VitalMemoryAddressState::good_transition
                   : VitalMemoryAddressState::good,
      address};
}

VitalMemoryTableResult lookup_vital_memory_table(
    const std::vector<VitalMemoryTableRow>& rows,
    const PackedLogic4& previous_controls,
    const PackedLogic4& controls,
    const VitalMemoryAddressState address_state,
    const VitalMemoryAddressState data_state,
    const std::size_t word_width) {
  if (previous_controls.width() != controls.width()) {
    throw std::invalid_argument{
        "VITAL memory table control widths differ"};
  }
  if (word_width == 0U) {
    throw std::invalid_argument{
        "VITAL memory table word width must be positive"};
  }
  VitalMemoryTableResult result{
      's', 'S', PackedLogic4{word_width, Logic4::zero},
      PackedLogic4{word_width, Logic4::zero}, std::nullopt, false};
  for (std::size_t row_index = 0; row_index < rows.size(); ++row_index) {
    const auto& row = rows[row_index];
    if (!row.enables.empty()) {
      throw std::invalid_argument{
          "word-wide VITAL memory table rows cannot contain enable symbols"};
    }
    if (row.controls.size() != controls.width()) {
      throw std::invalid_argument{
          "VITAL memory table row width does not match its controls"};
    }
    bool match = true;
    for (std::size_t position = 0; position < controls.width(); ++position) {
      const auto offset = controls.width() - position - 1U;
      const auto control_match = memory_control_matches(
          row.controls[position],
          previous_controls.get_logic9(offset),
          controls.get_logic9(offset));
      if (!control_match) {
        result.invalid_input_symbol = true;
        return result;
      }
      if (!*control_match) {
        match = false;
        break;
      }
    }
    if (!match) continue;
    const auto address_match = memory_flag_matches(
        row.address, address_state);
    if (!address_match) {
      result.invalid_input_symbol = true;
      return result;
    }
    if (!*address_match) continue;
    const auto data_match = memory_flag_matches(row.data, data_state);
    if (!data_match) {
      result.invalid_input_symbol = true;
      return result;
    }
    if (!*data_match) continue;
    result.memory_action = row.memory_action;
    result.data_action = row.data_action;
    result.memory_corrupt_mask = word_corruption_mask(
        row.memory_action, word_width);
    result.data_corrupt_mask = word_corruption_mask(
        row.data_action, word_width);
    result.matched_row = row_index;
    return result;
  }
  return result;
}

VitalMemorySubwordTableResult lookup_vital_memory_subword_table(
    const std::vector<VitalMemoryTableRow>& rows,
    const PackedLogic4& previous_controls,
    const PackedLogic4& controls,
    const std::vector<PackedLogic4>& previous_enables,
    const std::vector<PackedLogic4>& enables,
    const PackedLogic4& previous_data,
    const PackedLogic4& data,
    const VitalMemoryAddressState address_state,
    const std::size_t word_width,
    const std::size_t subword_width) {
  if (word_width == 0U || subword_width == 0U
      || subword_width > word_width) {
    throw std::invalid_argument{
        "VITAL subword table geometry is invalid"};
  }
  if (previous_controls.width() != controls.width()
      || previous_data.width() != word_width || data.width() != word_width
      || previous_enables.size() != enables.size()) {
    throw std::invalid_argument{
        "VITAL subword table bus dimensions differ"};
  }
  const auto subwords = (word_width - 1U) / subword_width + 1U;
  for (std::size_t index = 0; index < enables.size(); ++index) {
    if (previous_enables[index].width() != subwords
        || enables[index].width() != subwords) {
      throw std::invalid_argument{
          "VITAL enable width does not match the subword count"};
    }
  }
  VitalMemorySubwordTableResult result;
  result.subwords.reserve(subwords);
  for (std::size_t subword = 0; subword < subwords; ++subword) {
    VitalMemoryTableResult selected{
        's', 'S', PackedLogic4{word_width, Logic4::zero},
        PackedLogic4{word_width, Logic4::zero}, std::nullopt, false};
    const auto low = subword * subword_width;
    const auto high = std::min(word_width, low + subword_width);
    const auto data_state = decode_vital_memory_data_slice(
        previous_data, data, low, high);
    for (std::size_t row_index = 0; row_index < rows.size(); ++row_index) {
      const auto& row = rows[row_index];
      if (row.controls.size() != controls.width()
          || row.enables.size() != enables.size()) {
        throw std::invalid_argument{
            "VITAL subword table row width does not match its inputs"};
      }
      bool match = true;
      for (std::size_t position = 0;
           position < controls.width(); ++position) {
        const auto offset = controls.width() - position - 1U;
        const auto control_match = memory_control_matches(
            row.controls[position],
            previous_controls.get_logic9(offset),
            controls.get_logic9(offset));
        if (!control_match) {
          selected.invalid_input_symbol = true;
          break;
        }
        if (!*control_match) {
          match = false;
          break;
        }
      }
      if (selected.invalid_input_symbol) break;
      if (!match) continue;
      for (std::size_t enable = 0; enable < enables.size(); ++enable) {
        const auto enable_match = memory_control_matches(
            row.enables[enable],
            previous_enables[enable].get_logic9(subword),
            enables[enable].get_logic9(subword));
        if (!enable_match) {
          selected.invalid_input_symbol = true;
          break;
        }
        if (!*enable_match) {
          match = false;
          break;
        }
      }
      if (selected.invalid_input_symbol) break;
      if (!match) continue;
      const auto address_match = memory_flag_matches(
          row.address, address_state);
      const auto data_match = memory_flag_matches(row.data, data_state);
      if (!address_match || !data_match) {
        selected.invalid_input_symbol = true;
        break;
      }
      if (!*address_match || !*data_match) continue;
      selected.memory_action = row.memory_action;
      selected.data_action = row.data_action;
      selected.memory_corrupt_mask = subword_corruption_mask(
          row.memory_action, word_width, subword_width, subword);
      selected.data_corrupt_mask = subword_corruption_mask(
          row.data_action, word_width, subword_width, subword);
      selected.matched_row = row_index;
      break;
    }
    result.subwords.push_back(std::move(selected));
  }
  return result;
}

void apply_vital_memory_table_actions(
    VitalMemoryState& memory,
    PackedLogic4& data_output,
    const PackedLogic4& data_input,
    const std::optional<std::size_t> address,
    const std::size_t low_bit,
    const std::size_t high_bit,
    const VitalMemoryTableResult& actions,
    VitalMemoryPortFlag& port_flag) {
  if (data_output.width() != memory.word_width
      || data_input.width() != memory.word_width
      || actions.memory_corrupt_mask.width() != memory.word_width
      || actions.data_corrupt_mask.width() != memory.word_width
      || low_bit >= high_bit || high_bit > memory.word_width) {
    throw std::invalid_argument{
        "VITAL memory action dimensions are invalid"};
  }
  const auto valid_address = address && *address < memory.word_count;
  const auto read_word = [&]() -> const PackedLogic4* {
    return valid_address
        ? &vital_memory_word(
              static_cast<const VitalMemoryState&>(memory), *address)
        : nullptr;
  };

  switch (actions.data_action) {
    case 'l':
      data_output.fill(Logic9::x);
      port_flag.data_current = VitalMemoryPortState::corrupt;
      break;
    case 'd':
      apply_corruption_mask(
          data_output, actions.data_corrupt_mask, 0U, memory.word_width);
      port_flag.data_current = VitalMemoryPortState::corrupt;
      break;
    case 'e':
      if (const auto* word = read_word(); word != nullptr) {
        data_output = *word;
        if (!same_logic_value(*word, data_input)) {
          data_output.fill(Logic9::x);
        }
      }
      port_flag.data_current = VitalMemoryPortState::corrupt;
      break;
    case 'L':
      if (const auto* word = read_word(); word != nullptr) data_output = *word;
      apply_corruption_mask(
          data_output, actions.data_corrupt_mask, low_bit, high_bit);
      port_flag.data_current = VitalMemoryPortState::corrupt;
      break;
    case 'D':
      apply_corruption_mask(
          data_output, actions.data_corrupt_mask, low_bit, high_bit);
      port_flag.data_current = VitalMemoryPortState::corrupt;
      break;
    case 'E':
      if (const auto* word = read_word(); word != nullptr) {
        data_output = *word;
        bool differs{};
        for (auto bit = low_bit; bit < high_bit; ++bit) {
          differs = differs
              || word->get_logic9(bit) != data_input.get_logic9(bit);
        }
        if (differs) {
          fill_logic_range(data_output, low_bit, high_bit, Logic9::x);
        }
      }
      port_flag.data_current = VitalMemoryPortState::corrupt;
      break;
    case 'M':
      port_flag.data_current = VitalMemoryPortState::read;
      break;
    case 'm':
      if (const auto* word = read_word(); word != nullptr) data_output = *word;
      port_flag.data_current = VitalMemoryPortState::read;
      break;
    case 't':
      data_output = data_input;
      port_flag.data_current = VitalMemoryPortState::read;
      break;
    case '0': case '1': case 'Z':
      fill_logic_range(
          data_output, low_bit, high_bit,
          actions.data_action == '0' ? Logic9::zero
              : actions.data_action == '1' ? Logic9::one : Logic9::z);
      port_flag.data_current = actions.data_action == 'Z'
          ? VitalMemoryPortState::high_z
          : VitalMemoryPortState::read;
      break;
    case 'S':
      port_flag.output_disable = true;
      break;
    default:
      port_flag.data_current = VitalMemoryPortState::undefined;
      break;
  }

  const auto corrupt_word = [&](PackedLogic4& word, const bool partial) {
    apply_corruption_mask(
        word, actions.memory_corrupt_mask,
        partial ? low_bit : 0U,
        partial ? high_bit : memory.word_width);
  };
  switch (actions.memory_action) {
    case 'w':
      if (valid_address) {
        copy_logic_range(
            vital_memory_word(memory, *address),
            data_input, low_bit, high_bit);
      }
      port_flag.memory_current = VitalMemoryPortState::write;
      break;
    case 's':
      port_flag.memory_current = VitalMemoryPortState::read;
      break;
    case 'c':
      if (!memory.words.empty()) {
        for (auto& word : memory.words) word.fill(Logic9::x);
      } else {
        memory.default_word.fill(Logic9::x);
        memory.sparse_words.clear();
      }
      port_flag.memory_current = VitalMemoryPortState::corrupt;
      break;
    case 'l':
      if (valid_address) vital_memory_word(memory, *address).fill(Logic9::x);
      port_flag.memory_current = VitalMemoryPortState::corrupt;
      break;
    case 'd':
      if (valid_address) corrupt_word(vital_memory_word(memory, *address), false);
      port_flag.memory_current = VitalMemoryPortState::corrupt;
      break;
    case 'e':
      if (valid_address
          && !same_logic_value(
              vital_memory_word(
                  static_cast<const VitalMemoryState&>(memory), *address),
              data_input)) {
        vital_memory_word(memory, *address).fill(Logic9::x);
      }
      port_flag.memory_current = VitalMemoryPortState::corrupt;
      break;
    case 'C':
      if (!memory.words.empty()) {
        for (auto& word : memory.words) corrupt_word(word, true);
      } else {
        corrupt_word(memory.default_word, true);
        for (auto& [ignored, word] : memory.sparse_words) {
          (void)ignored;
          corrupt_word(word, true);
        }
      }
      port_flag.memory_current = VitalMemoryPortState::corrupt;
      break;
    case 'L': case 'D':
      if (valid_address) corrupt_word(vital_memory_word(memory, *address), true);
      port_flag.memory_current = VitalMemoryPortState::corrupt;
      break;
    case 'E':
      if (valid_address) {
        bool differs{};
        for (auto bit = low_bit; bit < high_bit; ++bit) {
          differs = differs
              || vital_memory_word(
                     static_cast<const VitalMemoryState&>(memory), *address)
                     .get_logic9(bit)
                  != data_input.get_logic9(bit);
        }
        if (differs) corrupt_word(vital_memory_word(memory, *address), true);
      }
      port_flag.memory_current = VitalMemoryPortState::corrupt;
      break;
    case '0': case '1': case 'Z':
      if (valid_address) {
        fill_logic_range(
            vital_memory_word(memory, *address), low_bit, high_bit,
            actions.memory_action == '0' ? Logic9::zero
                : actions.memory_action == '1' ? Logic9::one : Logic9::z);
      }
      port_flag.memory_current = VitalMemoryPortState::write;
      break;
    default:
      port_flag.memory_current = VitalMemoryPortState::undefined;
      break;
  }
}

VitalMemoryAddress execute_vital_memory_word_table(
    VitalMemoryState& memory,
    VitalMemoryTableState& state,
    PackedLogic4& data_output,
    const PackedLogic4& controls,
    const PackedLogic4& data_input,
    const PackedLogic4& address_bus,
    const std::vector<VitalMemoryTableRow>& rows) {
  if (data_input.width() != memory.word_width
      || data_output.width() != memory.word_width) {
    throw std::invalid_argument{
        "VITAL word-table data width does not match memory"};
  }
  const bool first_call = !state.initialized;
  if (first_call) {
    state.initialized = true;
    state.previous_controls = controls;
    state.previous_data = data_input;
    state.previous_address = address_bus;
    state.port_flags.assign(1U, VitalMemoryPortFlag{});
  } else if (state.port_flags.size() != 1U
      || state.previous_controls.width() != controls.width()
      || state.previous_data.width() != data_input.width()
      || state.previous_address.width() != address_bus.width()) {
    throw std::invalid_argument{
        "VITAL word-table call-site dimensions changed"};
  }
  auto& flag = state.port_flags.front();
  const bool unchanged = !first_call
      && same_logic_value(state.previous_controls, controls)
      && same_logic_value(state.previous_data, data_input)
      && same_logic_value(state.previous_address, address_bus)
      && flag.memory_current == flag.memory_previous
      && flag.data_current == flag.data_previous;
  const auto decoded = decode_vital_memory_address(
      state.previous_address, address_bus, memory.word_count);
  if (unchanged) {
    flag.output_disable = true;
    return decoded;
  }
  flag.data_previous = flag.data_current;
  flag.memory_previous = flag.memory_current;
  flag.output_disable = false;
  const auto data_state = decode_vital_memory_data_slice(
      state.previous_data, data_input, 0U, memory.word_width);
  const auto actions = lookup_vital_memory_table(
      rows, state.previous_controls, controls, decoded.state,
      data_state, memory.word_width);
  apply_vital_memory_table_actions(
      memory, data_output, data_input, decoded.value,
      0U, memory.word_width, actions, flag);
  if (actions.data_action == 'S'
      || (flag.data_current == VitalMemoryPortState::high_z
          && flag.data_current == flag.data_previous)) {
    flag.output_disable = true;
  }
  state.previous_controls = controls;
  state.previous_data = data_input;
  state.previous_address = address_bus;
  return decoded;
}

VitalMemoryAddress execute_vital_memory_subword_table(
    VitalMemoryState& memory,
    VitalMemoryTableState& state,
    PackedLogic4& data_output,
    const PackedLogic4& controls,
    const std::vector<PackedLogic4>& enables,
    const PackedLogic4& data_input,
    const PackedLogic4& address_bus,
    const std::vector<VitalMemoryTableRow>& rows) {
  if (data_input.width() != memory.word_width
      || data_output.width() != memory.word_width
      || enables.empty()) {
    throw std::invalid_argument{
        "VITAL subword-table data or enable dimensions are invalid"};
  }
  const auto subwords = static_cast<std::size_t>(memory.bits_per_enable);
  const bool first_call = !state.initialized;
  if (first_call) {
    state.initialized = true;
    state.previous_controls = controls;
    state.previous_enables = enables;
    state.previous_data = data_input;
    state.previous_address = address_bus;
    state.port_flags.assign(subwords, VitalMemoryPortFlag{});
  } else if (state.port_flags.size() != subwords
      || state.previous_controls.width() != controls.width()
      || state.previous_data.width() != data_input.width()
      || state.previous_address.width() != address_bus.width()
      || state.previous_enables.size() != enables.size()) {
    throw std::invalid_argument{
        "VITAL subword-table call-site dimensions changed"};
  }
  bool unchanged = !first_call
      && same_logic_value(state.previous_controls, controls)
      && same_logic_value(state.previous_data, data_input)
      && same_logic_value(state.previous_address, address_bus);
  for (std::size_t index = 0; index < enables.size(); ++index) {
    unchanged = unchanged
        && same_logic_value(state.previous_enables[index], enables[index]);
  }
  unchanged = unchanged && std::ranges::all_of(
      state.port_flags, [](const auto& flag) {
        return flag.memory_current == flag.memory_previous
            && flag.data_current == flag.data_previous;
      });
  const auto decoded = decode_vital_memory_address(
      state.previous_address, address_bus, memory.word_count);
  if (unchanged) {
    for (auto& flag : state.port_flags) flag.output_disable = true;
    return decoded;
  }
  auto actions = lookup_vital_memory_subword_table(
      rows, state.previous_controls, controls,
      state.previous_enables, enables,
      state.previous_data, data_input, decoded.state,
      memory.word_width, memory.subword_width);
  for (std::size_t subword = 0; subword < subwords; ++subword) {
    auto& flag = state.port_flags[subword];
    flag.data_previous = flag.data_current;
    flag.memory_previous = flag.memory_current;
    flag.output_disable = false;
    const auto low = subword * memory.subword_width;
    const auto high = std::min<std::size_t>(
        memory.word_width, low + memory.subword_width);
    apply_vital_memory_table_actions(
        memory, data_output, data_input, decoded.value,
        low, high, actions.subwords[subword], flag);
    if (actions.subwords[subword].data_action == 'S'
        || (flag.data_current == VitalMemoryPortState::high_z
            && flag.data_current == flag.data_previous)) {
      flag.output_disable = true;
    }
  }
  state.previous_controls = controls;
  state.previous_enables = enables;
  state.previous_data = data_input;
  state.previous_address = address_bus;
  return decoded;
}

void apply_vital_memory_cross_ports(
    VitalMemoryState& memory,
    PackedLogic4& data_output,
    std::vector<VitalMemoryPortFlag>& same_port_flags,
    const std::optional<std::size_t> same_port_address,
    const std::vector<VitalMemoryCrossPort>& cross_ports,
    const VitalMemoryCrossPortMode mode) {
  const auto subwords = static_cast<std::size_t>(memory.bits_per_enable);
  if (data_output.width() != memory.word_width
      || same_port_flags.size() != subwords) {
    throw std::invalid_argument{
        "VITAL cross-port same-port dimensions are invalid"};
  }
  for (const auto& port : cross_ports) {
    if (port.flags.size() != subwords) {
      throw std::invalid_argument{
          "VITAL cross-port flag dimensions are inconsistent"};
    }
  }
  if (all_exact_z(data_output) || !same_port_address
      || *same_port_address >= memory.word_count) {
    return;
  }
  auto memory_value = vital_memory_word(
      static_cast<const VitalMemoryState&>(memory), *same_port_address);
  bool memory_changed{};
  for (std::size_t subword = 0; subword < subwords; ++subword) {
    const auto low = subword * memory.subword_width;
    const auto high = std::min<std::size_t>(
        memory.word_width, low + memory.subword_width);
    auto& same = same_port_flags[subword];
    for (const auto& cross : cross_ports) {
      if (!cross.address || *cross.address >= memory.word_count
          || *cross.address != *same_port_address) {
        continue;
      }
      const auto& other = cross.flags[subword];
      const bool write_contention =
          (mode == VitalMemoryCrossPortMode::write_contention
           || mode
               == VitalMemoryCrossPortMode::cross_read_and_write_contention)
          && memory_writing(same) && memory_writing(other);
      const bool cross_read =
          (mode == VitalMemoryCrossPortMode::cross_read
           || mode
               == VitalMemoryCrossPortMode::cross_read_and_write_contention)
          && memory_reading(same) && memory_writing(other);
      const bool corrupt_contention =
          mode == VitalMemoryCrossPortMode::read_write_contention
          && memory_reading(same) && memory_writing(other);
      const bool read_write_contention =
          mode == VitalMemoryCrossPortMode::cross_read_and_read_contention
          && memory_reading(same) && memory_writing(other);
      if (write_contention || corrupt_contention) {
        fill_logic_range(memory_value, low, high, Logic9::x);
        fill_logic_range(data_output, low, high, Logic9::x);
        same.memory_current = VitalMemoryPortState::corrupt;
        same.data_current = VitalMemoryPortState::corrupt;
        same.output_disable = false;
        memory_changed = true;
        break;
      }
      if (cross_read) {
        copy_logic_range(data_output, memory_value, low, high);
        same.memory_current = VitalMemoryPortState::read;
        same.data_current = VitalMemoryPortState::read;
        same.output_disable = false;
        break;
      }
      if (read_write_contention) {
        fill_logic_range(data_output, low, high, Logic9::x);
        same.data_current = VitalMemoryPortState::corrupt;
        same.output_disable = false;
        break;
      }
    }
  }
  if (memory_changed) {
    vital_memory_word(memory, *same_port_address) = std::move(memory_value);
  }
}

void apply_vital_memory_write_contention(
    VitalMemoryState& memory,
    const std::vector<VitalMemoryCrossPort>& cross_ports) {
  const auto subwords = static_cast<std::size_t>(memory.bits_per_enable);
  for (const auto& port : cross_ports) {
    if (port.flags.size() != subwords) {
      throw std::invalid_argument{
          "VITAL write-contention flag dimensions are inconsistent"};
    }
  }
  for (std::size_t subword = 0; subword < subwords; ++subword) {
    const auto low = subword * memory.subword_width;
    const auto high = std::min<std::size_t>(
        memory.word_width, low + memory.subword_width);
    for (std::size_t first = 0; first < cross_ports.size(); ++first) {
      const auto& left = cross_ports[first];
      if (!left.address || *left.address >= memory.word_count) continue;
      bool contention{};
      for (std::size_t second = first + 1U;
           second < cross_ports.size(); ++second) {
        const auto& right = cross_ports[second];
        if (!right.address || *right.address >= memory.word_count) continue;
        const auto& left_flag = left.flags[subword];
        const auto& right_flag = right.flags[subword];
        const bool both_write =
            left_flag.memory_current == VitalMemoryPortState::write
            && right_flag.memory_current == VitalMemoryPortState::write
            && *left.address == *right.address;
        const bool involves_corruption =
            memory_writing(left_flag) && memory_writing(right_flag)
            && (left_flag.memory_current == VitalMemoryPortState::corrupt
                || right_flag.memory_current
                    == VitalMemoryPortState::corrupt);
        if (both_write || involves_corruption) {
          contention = true;
          break;
        }
      }
      if (contention) {
        fill_logic_range(
            vital_memory_word(memory, *left.address), low, high, Logic9::x);
      }
    }
  }
}

VitalMemoryViolationResult lookup_vital_memory_violation(
    const std::vector<VitalMemoryTableRow>& rows,
    const PackedLogic4& scalar_flags,
    const PackedLogic4& vector_flags,
    const std::vector<std::size_t>& vector_flag_sizes,
    const std::size_t word_width,
    const std::size_t subword_width,
    const bool message_on) {
  if (word_width == 0U || subword_width == 0U
      || subword_width > word_width) {
    throw std::invalid_argument{
        "VITAL violation-table geometry is invalid"};
  }
  std::size_t vector_size{};
  for (const auto size : vector_flag_sizes) {
    if (size > vector_flags.width() - vector_size) {
      throw std::invalid_argument{
          "VITAL violation vector sizes exceed their input"};
    }
    vector_size += size;
  }
  if (vector_size != vector_flags.width()) {
    throw std::invalid_argument{
        "VITAL violation vector sizes do not cover their input"};
  }
  const auto zero_mask = [&] {
    return PackedLogic4{word_width, Logic4::zero};
  };
  VitalMemoryViolationResult result{
      {'s', 'S', zero_mask(), zero_mask(), std::nullopt, false},
      false, false};
  const auto flag_is_x = [](const Logic9 value) {
    return vital_x01_ordinal(value) == 0U;
  };
  const auto violation_match = [](
      const char symbol, const bool is_x, const bool is_zero)
      -> std::optional<bool> {
    if (symbol == '-') return true;
    if (symbol == 'X') return is_x;
    if (symbol == '0') return is_zero;
    return std::nullopt;
  };
  for (std::size_t row_index = 0; row_index < rows.size(); ++row_index) {
    const auto& row = rows[row_index];
    if (row.controls.size() != scalar_flags.width()
        || row.enables.size() != vector_flag_sizes.size()) {
      throw std::invalid_argument{
          "VITAL violation table row width does not match its flags"};
    }
    bool match = true;
    for (std::size_t position = 0;
         position < scalar_flags.width(); ++position) {
      const auto flag = scalar_flags.get_logic9(
          scalar_flags.width() - position - 1U);
      const auto matched = violation_match(
          row.controls[position], flag_is_x(flag),
          vital_x01_ordinal(flag) == 1U);
      if (!matched) {
        result.actions.invalid_input_symbol = true;
        return result;
      }
      if (!*matched) {
        match = false;
        break;
      }
    }
    if (!match) continue;
    std::size_t vector_position{};
    for (std::size_t group = 0;
         group < vector_flag_sizes.size(); ++group) {
      bool group_x{};
      for (std::size_t bit = 0; bit < vector_flag_sizes[group]; ++bit) {
        group_x = group_x || flag_is_x(
            vector_flags.get_logic9(vector_position + bit));
      }
      vector_position += vector_flag_sizes[group];
      const auto matched = violation_match(
          row.enables[group], group_x, !group_x);
      if (!matched) {
        result.actions.invalid_input_symbol = true;
        return result;
      }
      if (!*matched) {
        match = false;
        break;
      }
    }
    if (!match) continue;

    PackedLogic4 raw_mask{word_width, Logic4::zero};
    for (std::size_t position = 0;
         position < scalar_flags.width(); ++position) {
      if (row.controls[position] == 'X'
          && flag_is_x(scalar_flags.get_logic9(
              scalar_flags.width() - position - 1U))) {
        raw_mask.set(0U, Logic4::x);
      }
    }
    vector_position = 0U;
    for (std::size_t group = 0;
         group < vector_flag_sizes.size(); ++group) {
      if (row.enables[group] == 'X') {
        for (std::size_t bit = 0;
             bit < vector_flag_sizes[group] && bit < word_width; ++bit) {
          if (flag_is_x(vector_flags.get_logic9(vector_position + bit))) {
            raw_mask.set(bit, Logic4::x);
          }
        }
      }
      vector_position += vector_flag_sizes[group];
    }
    const auto action_mask = [&](const char action) {
      constexpr std::string_view whole{"cle"};
      if (whole.find(action) != std::string_view::npos) {
        return PackedLogic4{word_width, Logic4::x};
      }
      if (action == 'd') return raw_mask;
      PackedLogic4 expanded{word_width, Logic4::zero};
      if (std::string_view{"CLDE"}.find(action)
          == std::string_view::npos) {
        return expanded;
      }
      const auto subwords = (word_width - 1U) / subword_width + 1U;
      for (std::size_t subword = 0; subword < subwords; ++subword) {
        if (subword < raw_mask.width()
            && raw_mask.get(subword) != Logic4::zero) {
          fill_logic_range(
              expanded, subword * subword_width,
              std::min(word_width, (subword + 1U) * subword_width),
              Logic9::x);
        }
      }
      return expanded;
    };
    result.actions.memory_action = row.memory_action;
    result.actions.data_action = row.data_action;
    result.actions.memory_corrupt_mask = action_mask(row.memory_action);
    result.actions.data_corrupt_mask = action_mask(row.data_action);
    result.actions.matched_row = row_index;
    result.violation = true;
    result.message_requested = message_on;
    return result;
  }
  return result;
}

VitalMemoryViolationResult apply_vital_memory_violation(
    VitalMemoryState& memory,
    PackedLogic4& data_output,
    std::vector<VitalMemoryPortFlag>& port_flags,
    const PackedLogic4& data_input,
    const std::optional<std::size_t> address,
    const PackedLogic4& scalar_flags,
    const PackedLogic4& vector_flags,
    const std::vector<std::size_t>& vector_flag_sizes,
    const std::vector<VitalMemoryTableRow>& rows,
    const VitalMemoryPortType port_type,
    const bool message_on) {
  if (!address || *address >= memory.word_count) {
    return {
        {'s', 'S', PackedLogic4{memory.word_width, Logic4::zero},
         PackedLogic4{memory.word_width, Logic4::zero}, std::nullopt, false},
        false, false};
  }
  if (port_flags.size() != memory.bits_per_enable) {
    throw std::invalid_argument{
        "VITAL violation port-flag width is inconsistent"};
  }
  auto result = lookup_vital_memory_violation(
      rows, scalar_flags, vector_flags, vector_flag_sizes,
      memory.word_width, memory.subword_width, message_on);
  auto actions = result.actions;
  const bool reads = port_type == VitalMemoryPortType::read
      || port_type == VitalMemoryPortType::read_write;
  const bool writes = port_type == VitalMemoryPortType::write
      || port_type == VitalMemoryPortType::read_write;
  if (!reads) actions.data_action = 'S';
  if (!writes) actions.memory_action = 's';
  auto flag = port_flags.front();
  apply_vital_memory_table_actions(
      memory, data_output, data_input, address,
      0U, memory.word_width, actions, flag);
  if (reads && result.actions.data_action != 'S') {
    flag.output_disable = false;
    for (auto& destination : port_flags) destination = flag;
  }
  return result;
}

VitalMemoryVectorTimingResult evaluate_vital_memory_setup_hold(
    VitalMemoryVectorTimingState& state,
    const SimulationTick now,
    const PackedLogic4& test,
    const PackedLogic4& reference,
    const std::vector<VitalMemorySetupHoldEntry>& entries,
    const VitalMemoryTimingArc arc,
    const std::size_t bits_per_subword,
    const std::uint16_t reference_edges,
    const std::array<bool, 4> direction_enables,
    const bool x_on,
    const bool message_on,
    const VitalMemoryMessageFormat message_format) {
  if (test.empty() || reference.empty() || bits_per_subword == 0U) {
    throw std::invalid_argument{
        "VITAL vector setup/hold dimensions are invalid"};
  }
  std::vector<std::pair<std::size_t, std::size_t>> checks;
  if (arc == VitalMemoryTimingArc::cross) {
    if (test.width() > maximum_container_storage_bytes / reference.width()) {
      throw std::length_error{
          "VITAL cross-arc timing matrix exceeds the resource budget"};
    }
    checks.reserve(test.width() * reference.width());
    for (std::size_t test_bit = 0; test_bit < test.width(); ++test_bit) {
      for (std::size_t reference_bit = 0;
           reference_bit < reference.width(); ++reference_bit) {
        checks.emplace_back(test_bit, reference_bit);
      }
    }
  } else {
    if (arc == VitalMemoryTimingArc::parallel
        && test.width() != reference.width()) {
      throw std::invalid_argument{
          "VITAL parallel timing arcs require equal vector widths"};
    }
    const auto required_references = arc == VitalMemoryTimingArc::subword
        ? (test.width() - 1U) / bits_per_subword + 1U
        : test.width();
    if (reference.width() < required_references) {
      throw std::invalid_argument{
          "VITAL subword timing reference vector is too short"};
    }
    checks.reserve(test.width());
    for (std::size_t test_bit = 0; test_bit < test.width(); ++test_bit) {
      checks.emplace_back(
          test_bit,
          arc == VitalMemoryTimingArc::subword
              ? test_bit / bits_per_subword : test_bit);
    }
  }
  if (entries.empty()
      || (entries.size() != 1U && entries.size() != checks.size())) {
    throw std::invalid_argument{
        "VITAL setup/hold profile count does not match its arcs"};
  }
  if (state.elements.empty()) {
    state.elements.resize(checks.size());
  } else if (state.elements.size() != checks.size()) {
    throw std::invalid_argument{
        "VITAL setup/hold call-site dimensions changed"};
  }

  PackedLogic4 test_violations{test.width()};
  test_violations.fill(Logic9::zero);
  PackedLogic4 reference_violations{reference.width()};
  reference_violations.fill(Logic9::zero);
  VitalMemoryVectorTimingResult result{
      std::move(test_violations), std::move(reference_violations),
      false, false, {}};
  for (std::size_t index = 0; index < checks.size(); ++index) {
    const auto [test_bit, reference_bit] = checks[index];
    const auto test_value = test.get_logic9(test_bit);
    const auto reference_value = reference.get_logic9(reference_bit);
    auto& element_state = state.elements[index];
    const bool test_event = element_state.initialized
        && element_state.test != test_value;
    const bool reference_event = element_state.initialized
        && element_state.reference != reference_value;
    const auto& entry = entries.size() == 1U ? entries.front()
                                             : entries[index];
    VitalTimingCheck operation;
    operation.kind = VitalTimingCheckKind::setup_hold;
    operation.limits = entry.limits;
    operation.reference_edges = reference_edges;
    operation.check_enabled = entry.check_enabled;
    operation.enables = direction_enables;
    operation.x_on = x_on;
    operation.message_on = message_on;
    // The standard uses element delays to normalize diagnostic observation
    // time; detection itself operates on the recorded source event times.
    static_cast<void>(entry.test_delay);
    static_cast<void>(entry.reference_delay);
    static_cast<void>(evaluate_vital_timing_check(
        operation, element_state, now, test_value, test_event,
        reference_value, reference_event, false));
    if (!element_state.last_violation) continue;
    result.violation = true;
    result.message_requested = result.message_requested || message_on;
    result.violated_checks.push_back(index);
    if (x_on) {
      result.test_violations.set_logic9(test_bit, Logic9::x);
      result.reference_violations.set_logic9(reference_bit, Logic9::x);
    }
  }
  static_cast<void>(message_format);
  return result;
}

PackedLogic4 aggregate_vital_memory_violations(
    const PackedLogic4& violations,
    const std::size_t group_size) {
  if (group_size == 0U) {
    throw std::invalid_argument{
        "VITAL violation aggregation group must be positive"};
  }
  const auto groups = violations.empty()
      ? 0U : (violations.width() - 1U) / group_size + 1U;
  PackedLogic4 result{groups};
  result.fill(Logic9::zero);
  for (std::size_t bit = 0; bit < violations.width(); ++bit) {
    if (vital_x01_ordinal(violations.get_logic9(bit)) == 0U) {
      result.set_logic9(bit / group_size, Logic9::x);
    }
  }
  return result;
}

VitalMemoryVectorTimingResult evaluate_vital_memory_period_pulse(
    VitalMemoryVectorTimingState& state,
    const SimulationTick now,
    const PackedLogic4& test,
    const std::vector<VitalMemoryPeriodPulseEntry>& entries,
    const bool x_on,
    const bool message_on,
    const VitalMemoryMessageFormat message_format) {
  if (test.empty() || entries.empty()
      || (entries.size() != 1U && entries.size() != test.width())) {
    throw std::invalid_argument{
        "VITAL vector period/pulse profile count is invalid"};
  }
  if (state.elements.empty()) {
    state.elements.resize(test.width());
  } else if (state.elements.size() != test.width()) {
    throw std::invalid_argument{
        "VITAL period/pulse call-site dimensions changed"};
  }
  PackedLogic4 violations{test.width()};
  violations.fill(Logic9::zero);
  VitalMemoryVectorTimingResult result{
      std::move(violations), PackedLogic4{}, false, false, {}};
  for (std::size_t bit = 0; bit < test.width(); ++bit) {
    auto& element_state = state.elements[bit];
    const auto value = test.get_logic9(bit);
    const bool event = element_state.initialized
        && element_state.test != value;
    const auto& entry = entries.size() == 1U ? entries.front()
                                             : entries[bit];
    VitalTimingCheck operation;
    operation.kind = VitalTimingCheckKind::period_pulse;
    operation.limits = {
        entry.period, entry.pulse_width_high,
        entry.pulse_width_low, 0U};
    operation.check_enabled = entry.check_enabled;
    operation.x_on = x_on;
    operation.message_on = message_on;
    static_cast<void>(entry.test_delay);
    static_cast<void>(evaluate_vital_timing_check(
        operation, element_state, now, value, event,
        Logic9::u, false, false));
    if (!element_state.last_violation) continue;
    result.violation = true;
    result.message_requested = result.message_requested || message_on;
    result.violated_checks.push_back(bit);
    if (x_on) result.test_violations.set_logic9(bit, Logic9::x);
  }
  static_cast<void>(message_format);
  return result;
}

namespace {

// To_X01Z classes: 0 X, 1 '0' (and L), 2 '1' (and H), 3 'Z'.
std::size_t vital_x01z_class(const Logic9 value) noexcept {
  return value == Logic9::z ? 3U : vital_x01_ordinal(value);
}

// VitalSetupHoldCheck (IEEE 1076.4-2000 body 10355-10453, scalar test signal)
// and VitalRecoveryRemovalCheck (10612-10717, the same machinery with the
// limits (Recovery, 0, 0, Removal) active low or (0, Recovery, Removal, 0)
// active high), over InternalTimingCheck (10177-10342). The check keeps its
// own last values (TimingData.TestLast/RefLast) and recognizes reference
// edges and test changes by comparing them with the values at this call, so a
// call that is not made on a signal event (a polling process) sees every
// change since the previous call, with NOW of this call as its time.
Logic9 evaluate_vital_setup_hold(
    const VitalTimingCheck& operation,
    VitalTimingState& state,
    const SimulationTick now,
    const Logic9 test,
    const Logic9 reference) {
  if (!state.initialized) {
    // NotFirstFlag = FALSE: TestLast := To_X01(TestSignal), RefLast :=
    // To_X01(RefSignal) (:10398-10402), and the call goes on: the reference
    // compares equal (no edge), but TestEvent compares TestLast with
    // To_X01Z(TestSignal) (:10414), so a 'Z' test signal is a test event of
    // the first call.
    state.initialized = true;
    const auto ordinal = vital_x01_ordinal(test);
    state.test = ordinal == 1U ? Logic9::zero
        : ordinal == 2U ? Logic9::one : Logic9::x;
    state.reference = reference;
  }
  // Detect reference edges and record the time of the last edge (:10404-10412).
  const bool reference_edge = vital_edge_symbol_matches(
      state.reference, reference, operation.reference_edges);
  state.reference = reference;
  if (reference_edge) {
    state.reference_event = now;
    state.setup_enabled = state.setup_enabled && operation.enables[1];
    state.hold_enabled = operation.enables[2];
  }
  // Detect test (data) changes (:10414-10420): TestEvent := TestLast /=
  // To_X01Z(TestSignal).
  const bool test_event =
      vital_x01z_class(state.test) != vital_x01z_class(test);
  state.test = test;
  if (test_event) {
    state.test_event = now;
    state.setup_enabled = operation.enables[0];
    state.hold_enabled = state.hold_enabled && operation.enables[3];
  }
  state.last_violation = false;
  if (!operation.check_enabled) return Logic9::zero;

  // (SetupHigh, SetupLow, HoldHigh, HoldLow) as InternalTimingCheck takes them.
  std::array<SimulationTick, 4> limits{};
  if (operation.kind == VitalTimingCheckKind::setup_hold) {
    limits = operation.limits;
  } else if (operation.active_low) {
    limits = {operation.limits[0], 0, 0, operation.limits[1]};
  } else {
    limits = {0, operation.limits[0], operation.limits[1], 0};
  }
  const auto setup_high = limits[0];
  const auto setup_low = limits[1];
  const auto hold_high = limits[2];
  const auto hold_low = limits[3];
  const auto state_class = vital_x01_ordinal(test);
  bool violation = false;
  if (reference_edge) {
    if (state.setup_enabled) {
      // :10196-10231; BC is the opposite (hold) limit for this level.
      const auto observed = now - state.test_event.value_or(0);
      const auto expected = state_class == 1U ? setup_low
          : state_class == 2U ? setup_high : std::max(setup_high, setup_low);
      const auto bc = state_class == 1U ? hold_high
          : state_class == 2U ? hold_low : std::max(hold_high, hold_low);
      violation = observed < expected && !(observed == bc && bc == 0);
      state.setup_enabled = false;
    }
  } else if (test_event) {
    if (state.hold_enabled) {
      // :10236-10272.
      const auto observed = now - state.reference_event.value_or(0);
      const auto expected = state_class == 1U ? hold_high
          : state_class == 2U ? hold_low : std::max(hold_high, hold_low);
      const auto bc = state_class == 1U ? setup_low
          : state_class == 2U ? setup_high : std::max(setup_high, setup_low);
      violation = observed < expected && !(observed == bc && bc == 0);
      state.hold_enabled = !violation;
    }
  }
  state.last_violation = violation;
  return violation && operation.x_on ? Logic9::x : Logic9::zero;
}

}  // namespace

Logic9 evaluate_vital_timing_check(
    const VitalTimingCheck& operation,
    VitalTimingState& state,
    const SimulationTick now,
    const Logic9 test,
    const bool test_event,
    const Logic9 reference,
    const bool reference_event,
    const bool trigger_event) {
  state.trigger_request.reset();
  if (!operation.check_enabled) {
    state.last_violation = false;
    state.test = test;
    state.reference = reference;
    return Logic9::zero;
  }
  if (!state.initialized) {
    state.initialized = true;
    state.last_violation = false;
    state.test = test;
    state.reference = reference;
    if (test_event) state.test_event = now;
    if (reference_event) state.reference_event = now;
    return Logic9::zero;
  }

  bool violation{};
  const auto test_direction = direction(state.test, test);
  const auto reference_direction = direction(state.reference, reference);
  const bool selected_reference_event = reference_event
      && vital_edge_symbol_matches(
          state.reference, reference, operation.reference_edges);

  switch (operation.kind) {
    case VitalTimingCheckKind::setup_hold: {
      if (selected_reference_event) {
        state.setup_enabled =
            state.setup_enabled && operation.enables[1];
        state.hold_enabled = operation.enables[2];
      }
      if (test_event) {
        state.setup_enabled = operation.enables[0];
        state.hold_enabled =
            state.hold_enabled && operation.enables[3];
      }
      if (selected_reference_event) {
        if (test_event) state.test_event = now;
        if (state.setup_enabled) {
          violation = violation || too_soon(
              state.test_event, now,
              level_limit(test, operation.limits[0], operation.limits[1]));
        }
        state.setup_enabled = false;
        state.reference_event = now;
      } else if (test_event) {
        if (state.hold_enabled) {
          const auto hold_limit = vital_x01_ordinal(test) == 1U
              ? operation.limits[2]
              : vital_x01_ordinal(test) == 2U
                  ? operation.limits[3]
                  : std::max(operation.limits[2], operation.limits[3]);
          violation = violation || too_soon(
              state.reference_event, now, hold_limit);
        }
        state.hold_enabled = !violation;
        state.test_event = now;
      }
      break;
    }
    case VitalTimingCheckKind::recovery_removal: {
      if (selected_reference_event) {
        state.setup_enabled =
            state.setup_enabled && operation.enables[1];
        state.hold_enabled = operation.enables[2];
      }
      if (test_event) {
        state.setup_enabled = operation.enables[0];
        state.hold_enabled =
            state.hold_enabled && operation.enables[3];
      }
      const bool inactive = operation.active_low
          ? vital_x01_ordinal(test) == 2U
          : vital_x01_ordinal(test) == 1U;
      if (selected_reference_event) {
        if (test_event) state.test_event = now;
        if (state.setup_enabled && inactive) {
          violation = violation || too_soon(
              state.test_event, now, operation.limits[0]);
        }
        state.setup_enabled = false;
        state.reference_event = now;
      } else if (test_event) {
        if (state.hold_enabled && inactive) {
          violation = violation ||
              too_soon(state.reference_event, now, operation.limits[1]);
        }
        state.hold_enabled = !violation;
        state.test_event = now;
      }
      break;
    }
    case VitalTimingCheckKind::period_pulse: {
      if (test_event) {
        const auto edges = vital_edge_symbol_mask(state.test, test);
        const bool starts_high = (edges & (std::uint16_t{1U} << 2U)) != 0U;
        const bool starts_low = (edges & (std::uint16_t{1U} << 3U)) != 0U;
        const bool ends_low = (edges & (std::uint16_t{1U} << 6U)) != 0U;
        const bool ends_high = (edges & (std::uint16_t{1U} << 7U)) != 0U;
        if (starts_high) {
          violation = violation || too_soon(
              state.test_direction[0], now, operation.limits[0]);
          state.test_direction[0] = now;
        } else if (starts_low) {
          violation = violation || too_soon(
              state.test_direction[1], now, operation.limits[0]);
          state.test_direction[1] = now;
        }
        if (ends_low) {
          violation = violation || too_soon(
              state.test_direction[1], now, operation.limits[2]);
        } else if (ends_high) {
          violation = violation || too_soon(
              state.test_direction[0], now, operation.limits[1]);
        }
        if (edges != 0U) state.test_event = now;
      }
      break;
    }
    case VitalTimingCheckKind::in_phase_skew:
    case VitalTimingCheckKind::out_phase_skew: {
      const auto test_target = test_direction
          ? std::optional<std::size_t>{*test_direction}
          : std::nullopt;
      const auto reference_target = reference_direction
          ? std::optional<std::size_t>{2U + *reference_direction}
          : std::nullopt;
      if (test_target) state.skew_deadlines[*test_target].reset();
      if (reference_target) {
        state.skew_deadlines[*reference_target].reset();
      }

      if (trigger_event && state.scheduled_trigger
          && now >= *state.scheduled_trigger) {
        state.scheduled_trigger.reset();
      }
      for (auto& deadline : state.skew_deadlines) {
        if (deadline && now >= *deadline) {
          violation = true;
          deadline.reset();
        }
      }

      const bool opposite =
          operation.kind == VitalTimingCheckKind::out_phase_skew;
      const auto schedule = [&](const std::size_t target,
                                const SimulationTick limit) {
        if (limit == std::numeric_limits<SimulationTick>::max()) return;
        const auto deadline = limit <=
                std::numeric_limits<SimulationTick>::max() - now
            ? now + limit
            : std::numeric_limits<SimulationTick>::max();
        state.skew_deadlines[target] = deadline;
      };
      if (test_direction) {
        const auto selected = *test_direction;
        const auto target_direction = opposite ? 1U - selected : selected;
        const auto target = 2U + target_direction;
        if (!reference_direction
            || *reference_direction != target_direction) {
          schedule(target, operation.limits[selected == 0U ? 0U : 2U]);
        }
        state.test_direction[selected] = now;
        state.test_event = now;
      }
      if (reference_direction) {
        const auto selected = *reference_direction;
        const auto target_direction = opposite ? 1U - selected : selected;
        const auto target = target_direction;
        if (!test_direction || *test_direction != target_direction) {
          schedule(target, operation.limits[selected == 0U ? 1U : 3U]);
        }
        state.reference_direction[selected] = now;
        state.reference_event = now;
      }

      std::optional<SimulationTick> earliest;
      for (const auto deadline : state.skew_deadlines) {
        if (deadline && (!earliest || *deadline < *earliest)) {
          earliest = deadline;
        }
      }
      if (earliest
          && (!state.scheduled_trigger
              || *earliest < *state.scheduled_trigger)) {
        state.scheduled_trigger = earliest;
        state.trigger_request = earliest;
      }
      break;
    }
  }

  state.test = test;
  state.reference = reference;
  state.last_violation = violation;
  return violation && operation.x_on ? Logic9::x : Logic9::zero;
}

VitalTimingCheckStep step_vital_timing_check(
    const VitalTimingCheck& operation,
    VitalTimingState& state,
    const VitalTimingCheckInputs& inputs,
    const SimulationTick now,
    const std::uint64_t delta) {
  VitalTimingCheckStep step;
  // An event of the current time that the check has not seen yet: the
  // VITAL procedures compare event times, not delta cycles, so a test
  // event one delta before the reference event is simultaneous with it.
  const auto unseen_event = [&](
      const std::optional<std::pair<SimulationTick, std::uint64_t>>& stamp,
      auto& seen) {
    if (!stamp || stamp->first != now || seen == stamp) {
      return false;
    }
    seen = stamp;
    return true;
  };
  const bool trigger_event = inputs.trigger_stamp
      && inputs.trigger_stamp->first == now
      && inputs.trigger_stamp->second == delta;
  const bool pair_check = operation.kind == VitalTimingCheckKind::setup_hold
      || operation.kind == VitalTimingCheckKind::recovery_removal;
  // The setup/hold and recovery/removal procedures recognize edges and
  // changes from the values they last saw, not from signal events (body
  // :10398-10420), so a call made by a polling process works too.
  if (pair_check) {
    step.result = evaluate_vital_setup_hold(
        operation, state, now, inputs.test, inputs.reference);
  } else {
    const bool test_event =
        unseen_event(inputs.test_stamp, state.seen_test_event);
    const bool reference_event = operation.reference_signal
        && unseen_event(inputs.reference_stamp, state.seen_reference_event);
    step.result = simir::evaluate_vital_timing_check(
        operation,
        state,
        now,
        inputs.test,
        test_event,
        inputs.reference,
        reference_event,
        operation.trigger_signal && trigger_event);
  }
  if (operation.trigger_signal && state.trigger_request) {
    state.trigger_level = !state.trigger_level;
    step.trigger_value = state.trigger_level ? Logic9::one : Logic9::zero;
    step.trigger_delay = *state.trigger_request - now;
  }
  step.report = state.last_violation && operation.message_on;
  return step;
}

VitalTimingCheckInputs Interpreter::Impl::vital_timing_inputs(
    const VitalTimingCheck& operation) {
  VitalTimingCheckInputs inputs;
  const auto reference_signal =
      operation.reference_signal.value_or(operation.test_signal);
  inputs.test = get_signal(operation.test_signal)
                    .initial_value.get_logic9(operation.test_offset);
  inputs.reference = get_signal(reference_signal)
                         .initial_value.get_logic9(operation.reference_offset);
  inputs.test_stamp = signal_events[operation.test_signal];
  inputs.reference_stamp = signal_events[reference_signal];
  if (operation.trigger_signal) {
    (void)get_signal(*operation.trigger_signal);
    inputs.trigger_stamp = signal_events[*operation.trigger_signal];
  }
  return inputs;
}

Logic9 Interpreter::Impl::execute_vital_timing_check(
    const ProcessId process,
    const InstructionIndex instruction,
    const VitalTimingCheck& operation) {
  auto& state
      = get_process(process).cold().ensure_vital_state().timing[instruction];
  const auto now = scheduler.now();
  const auto delta = scheduler.delta();
  const auto step = step_vital_timing_check(
      operation, state, vital_timing_inputs(operation), now, delta);
  if (step.trigger_value) {
    PackedLogic4 trigger(1U);
    trigger.fill(*step.trigger_value);
    schedule_delayed_update(DelayedUpdateKind::whole, process,
        *operation.trigger_signal, std::move(trigger), { }, 0U,
        step.trigger_delay);
  }
  if (step.report && report_hook) {
    report_hook(
        process,
        operation.message,
        operation.severity,
        operation.source,
        now,
        delta);
  }
  return step.result;
}

// The concurrent logic primitives of VITAL_Primitives (IEEE 1076.4-2000
// 13.4 package body :18049-24409). Every rule cites the printed body.
namespace {

using PTime = std::int64_t;
using PSched = VitalPrimitiveSched;
constexpr PTime p_high = std::numeric_limits<PTime>::max();

PTime p_add(const PTime left, const PTime right) noexcept {
  if (right > 0 && left > p_high - right) return p_high;
  if (right < 0 && left < std::numeric_limits<PTime>::min() - right) {
    return std::numeric_limits<PTime>::min();
  }
  return left + right;
}

PTime p_sub(const PTime left, const PTime right) noexcept {
  if (right < 0 && left > p_high + right) return p_high;
  if (right > 0 && left < std::numeric_limits<PTime>::min() + right) {
    return std::numeric_limits<PTime>::min();
  }
  return left - right;
}

// std_logic_1164 value classes (the standard's UX01 conversions and tables).
bool p_zero(const Logic9 value) noexcept {
  return value == Logic9::zero || value == Logic9::l;
}
bool p_one(const Logic9 value) noexcept {
  return value == Logic9::one || value == Logic9::h;
}

Logic9 p_to_x01(const Logic9 value) noexcept {
  return p_zero(value) ? Logic9::zero : p_one(value) ? Logic9::one : Logic9::x;
}
Logic9 p_to_ux01(const Logic9 value) noexcept {
  return value == Logic9::u ? Logic9::u : p_to_x01(value);
}
Logic9 p_to_x01z(const Logic9 value) noexcept {
  return value == Logic9::z ? Logic9::z : p_to_x01(value);
}
Logic9 p_to_ux01z(const Logic9 value) noexcept {
  return value == Logic9::u ? Logic9::u : p_to_x01z(value);
}
Logic9 p_not(const Logic9 value) noexcept {
  if (value == Logic9::u) return Logic9::u;
  return p_zero(value) ? Logic9::one : p_one(value) ? Logic9::zero : Logic9::x;
}
Logic9 p_and(const Logic9 left, const Logic9 right) noexcept {
  if (p_zero(left) || p_zero(right)) return Logic9::zero;
  if (left == Logic9::u || right == Logic9::u) return Logic9::u;
  return p_one(left) && p_one(right) ? Logic9::one : Logic9::x;
}
Logic9 p_or(const Logic9 left, const Logic9 right) noexcept {
  if (p_one(left) || p_one(right)) return Logic9::one;
  if (left == Logic9::u || right == Logic9::u) return Logic9::u;
  return p_zero(left) && p_zero(right) ? Logic9::zero : Logic9::x;
}
Logic9 p_xor(const Logic9 left, const Logic9 right) noexcept {
  if (left == Logic9::u || right == Logic9::u) return Logic9::u;
  const auto x01_left = p_to_x01(left);
  const auto x01_right = p_to_x01(right);
  if (x01_left == Logic9::x || x01_right == Logic9::x) return Logic9::x;
  return x01_left == x01_right ? Logic9::zero : Logic9::one;
}
// VitalSame: the common UX01 value, else 'X'.
Logic9 p_same(const Logic9 left, const Logic9 right) noexcept {
  return p_to_ux01(left) == p_to_ux01(right) ? p_to_ux01(left) : Logic9::x;
}

// LogicToEdge / InitialEdge (body :18152-18190).
char p_logic_to_edge(const Logic9 previous, const Logic9 current) noexcept {
  static constexpr const char table[9][10] = {
      "UxFRxxFRx", "xXFRxXFRX", "rr0/rr0/r", "ff\\1ff\\1f", "xXFRXxFRx",
      "xXFRxXFRX", "rr0/rr0/r", "ff\\1ff\\1f", "xXFRxXFRX"};
  return table[static_cast<std::size_t>(previous)]
              [static_cast<std::size_t>(current)];
}
char p_initial_edge(const Logic9 value) noexcept {
  return p_one(value) ? 'R' : p_zero(value) ? 'F' : 'x';
}

// GlitchMinTime (body :18444-18467).
PTime p_glitch_min(const PTime time1, const PTime time2,
                   const PTime now) noexcept {
  if (time1 >= now) return time2 >= now ? std::min(time1, time2) : time1;
  return time2 >= now ? time2 : 0;
}

// BufPath / InvPath (body :19320-19470); tpd = tr01, tr10.
void p_buf_path(PSched& s, const char edge, const std::array<PTime, 6>& tpd,
                const PTime now, const bool inverted) noexcept {
  const auto rise = inverted ? tpd[1] : tpd[0];
  const auto fall = inverted ? tpd[0] : tpd[1];
  switch (edge) {
  case '/':
  case 'R':
    s.inp0 = p_high;
    s.inp1 = p_add(now, rise);
    s.glch1 = s.inp1;
    s.inpx = s.inp1;
    break;
  case '\\':
  case 'F':
    s.inp1 = p_high;
    s.inp0 = p_add(now, fall);
    s.glch0 = s.inp0;
    s.inpx = s.inp0;
    break;
  case 'r':
    s.inp1 = p_high;
    s.inp0 = p_high;
    s.inpx = p_add(now, rise);
    break;
  case 'f':
    s.inp0 = p_high;
    s.inp1 = p_high;
    s.inpx = p_add(now, fall);
    break;
  case 'x':
    s.inp1 = p_high;
    s.inp0 = p_high;
    s.inpx = p_add(now, std::min(tpd[1], tpd[0]));
    break;
  default:
    break;
  }
}

// BufEnab / InvEnab (body :19513-19610); tpd = tr01, tr10, tr0z, trz1, tr1z,
// trz0.
void p_enable_path(PSched& s1, PSched& s0, const char edge,
                   const std::array<PTime, 6>& tpd, const PTime now,
                   const bool inverted) noexcept {
  const auto rise1 = inverted ? tpd[4] : tpd[3];
  const auto rise0 = inverted ? tpd[2] : tpd[5];
  const auto fall1 = inverted ? tpd[3] : tpd[4];
  const auto fall0 = inverted ? tpd[5] : tpd[2];
  const auto edge_rise = [&](PSched& s, const PTime delay) {
    s.inp0 = p_high;
    s.inp1 = p_add(now, delay);
    s.glch1 = s.inp1;
    s.inpx = s.inp1;
  };
  const auto edge_fall = [&](PSched& s, const PTime delay) {
    s.inp1 = p_high;
    s.inp0 = p_add(now, delay);
    s.glch0 = s.inp0;
    s.inpx = s.inp0;
  };
  const auto unknown_to = [&](PSched& s, const PTime delay) {
    s.inp0 = p_high;
    s.inp1 = p_high;
    s.inpx = p_add(now, delay);
  };
  switch (edge) {
  case '/':
  case 'R':
    edge_rise(s1, rise1);
    edge_rise(s0, rise0);
    break;
  case '\\':
  case 'F':
    edge_fall(s1, fall1);
    edge_fall(s0, fall0);
    break;
  case 'r':
    unknown_to(s1, rise1);
    unknown_to(s0, rise0);
    break;
  case 'f':
    unknown_to(s1, fall1);
    unknown_to(s0, fall0);
    break;
  case 'x':
    unknown_to(s1, std::min(tpd[1], tpd[0]));
    unknown_to(s0, std::min(tpd[1], tpd[0]));
    break;
  default:
    break;
  }
}

// The delay-selection operators on SchedType (body :19760-19990).
PSched s_not(const PSched& a) noexcept {
  PSched z;
  z.inp1 = a.inp0;
  z.inp0 = a.inp1;
  z.inpx = a.inpx;
  z.glch1 = a.glch0;
  z.glch0 = a.glch1;
  return z;
}
PSched s_and(const PSched& a, const PSched& b, const PTime now) noexcept {
  PSched z;
  z.inp1 = std::max(a.inp1, b.inp1);
  z.inp0 = std::min(a.inp0, b.inp0);
  z.inpx = p_glitch_min(a.inpx, b.inpx, now);
  z.glch1 = std::max(a.glch1, b.glch1);
  z.glch0 = p_glitch_min(a.glch0, b.glch0, now);
  return z;
}
PSched s_or(const PSched& a, const PSched& b, const PTime now) noexcept {
  PSched z;
  z.inp0 = std::max(a.inp0, b.inp0);
  z.inp1 = std::min(a.inp1, b.inp1);
  z.inpx = p_glitch_min(a.inpx, b.inpx, now);
  z.glch0 = std::max(a.glch0, b.glch0);
  z.glch1 = p_glitch_min(a.glch1, b.glch1, now);
  return z;
}
PSched s_xor2(const PSched& ab, const PSched& ai, const PSched& bb,
              const PSched& bi, const PTime now) noexcept {
  PSched z;
  z.inp1 = std::max(std::min(ai.inp0, bi.inp0), std::min(ab.inp1, bb.inp1));
  z.inp0 = std::min(std::max(ai.inp1, bi.inp1), std::max(ab.inp0, bb.inp0));
  z.inpx = std::max(std::max(ai.inpx, bi.inpx), std::max(ab.inpx, bb.inpx));
  z.glch1 = std::max(p_glitch_min(ai.glch0, bi.glch0, now),
                     p_glitch_min(ab.glch1, bb.glch1, now));
  z.glch0 = p_glitch_min(std::max(ai.glch1, bi.glch1),
                         std::max(ab.glch0, bb.glch0), now);
  return z;
}
PSched s_xnor2(const PSched& ab, const PSched& ai, const PSched& bb,
               const PSched& bi, const PTime now) noexcept {
  PSched z;
  z.inp0 = std::max(std::min(ab.inp0, bb.inp0), std::min(ai.inp1, bi.inp1));
  z.inp1 = std::min(std::max(ab.inp1, bb.inp1), std::max(ai.inp0, bi.inp0));
  z.inpx = std::max(std::max(ab.inpx, bb.inpx), std::max(ai.inpx, bi.inpx));
  z.glch0 = std::max(p_glitch_min(ab.glch0, bb.glch0, now),
                     p_glitch_min(ai.glch1, bi.glch1, now));
  z.glch1 = p_glitch_min(std::max(ab.glch1, bb.glch1),
                         std::max(ai.glch0, bi.glch0), now);
  return z;
}
// The N-bit VitalXOR / VitalXNOR (body :19990-20023): positions 1..Leng.
// The printed recursion evaluates VitalXOR(B, I) and VitalXOR(I, B) of every
// prefix again at every level (2^Leng calls). Both prefixes are carried
// instead: with X_k = VitalXOR(B(1 TO k), I(1 TO k)) and Y_k = VitalXOR(
// I(1 TO k), B(1 TO k)), the body gives X_2 = VitalXOR2(B1, I1, B2, I2),
// Y_2 = VitalXOR2(I1, B1, I2, B2), X_k = VitalXOR2(X_{k-1}, Y_{k-1}, Bk, Ik)
// and Y_k = VitalXOR2(Y_{k-1}, X_{k-1}, Ik, Bk); VitalXNOR(B, I) is
// VitalXNOR2(X_{Leng-1}, Y_{Leng-1}, B(Leng), I(Leng)) (VitalXNOR2 of B1, I1,
// B2, I2 for Leng = 2). Same results, Leng - 1 steps.
std::pair<PSched, PSched> s_xor_prefix(const std::vector<PSched>& b,
                                       const std::vector<PSched>& i,
                                       const std::size_t length,
                                       const PTime now) {
  // X_length and Y_length, length >= 2.
  auto x = s_xor2(b[0], i[0], b[1], i[1], now);
  auto y = s_xor2(i[0], b[0], i[1], b[1], now);
  for (std::size_t k = 2U; k < length; ++k) {
    auto next_x = s_xor2(x, y, b[k], i[k], now);
    auto next_y = s_xor2(y, x, i[k], b[k], now);
    x = next_x;
    y = next_y;
  }
  return {x, y};
}
PSched s_xor_n(const std::vector<PSched>& b, const std::vector<PSched>& i,
               const std::size_t length, const PTime now) {
  if (length < 2U || length > b.size() || length > i.size()) {
    throw std::logic_error{"VITAL XOR schedule needs at least two inputs"};
  }
  return s_xor_prefix(b, i, length, now).first;
}
PSched s_xnor_n(const std::vector<PSched>& b, const std::vector<PSched>& i,
                const std::size_t length, const PTime now) {
  if (length < 2U || length > b.size() || length > i.size()) {
    throw std::logic_error{"VITAL XNOR schedule needs at least two inputs"};
  }
  if (length == 2U) return s_xnor2(b[0], i[0], b[1], i[1], now);
  const auto [x, y] = s_xor_prefix(b, i, length - 1U, now);
  return s_xnor2(x, y, b[length - 1U], i[length - 1U], now);
}

// VitalMUX2/4/8 and VInterMux on schedules (body :20033-20135). d[0] is the
// rightmost data element; sb/si index 0 is the least significant select. The
// n > 3 branch pairs the low half with sb(sMsb), exactly as printed.
PSched s_mux2(const PSched& d1, const PSched& d0, const PSched& sb,
              const PSched& si, const PTime now) noexcept {
  return s_or(s_and(d1, sb, now), s_and(d0, s_not(si), now), now);
}
PSched s_mux4(const PSched* d, const PSched* sb, const PSched* si,
              const PTime now) noexcept {
  return s_or(
      s_and(sb[1], s_mux2(d[3], d[2], sb[0], si[0], now), now),
      s_and(s_not(si[1]), s_mux2(d[1], d[0], sb[0], si[0], now), now), now);
}
PSched s_mux8(const PSched* d, const PSched* sb, const PSched* si,
              const PTime now) noexcept {
  return s_or(s_and(sb[2], s_mux4(d + 4, sb, si, now), now),
              s_and(s_not(si[2]), s_mux4(d, sb, si, now), now), now);
}
PSched s_inter_mux(const PSched* d, const std::size_t length,
                   const PSched* sb, const PSched* si,
                   const std::size_t select_count, const PTime now) {
  if (select_count == 1U) return s_mux2(d[1], d[0], sb[0], si[0], now);
  if (select_count == 2U) return s_mux4(d, sb, si, now);
  if (select_count == 3U) return s_mux8(d, sb, si, now);
  const auto half = length / 2U;
  const auto msb = select_count - 1U;
  return s_or(
      s_and(sb[msb], s_inter_mux(d, half, sb, si, select_count - 1U, now),
            now),
      s_and(s_not(si[msb]),
            s_inter_mux(d + half, length - half, sb, si, select_count - 1U,
                        now),
            now),
      now);
}

// VInterMux / VitalMUX2 / VitalMUX4 on values (body :20626-20760).
Logic9 v_mux_inter(const Logic9* d, const std::size_t length,
                   const Logic9* s, const std::size_t select_count) {
  if (select_count == 1U) {
    const auto select = p_to_x01(s[0]);
    if (select == Logic9::zero) return p_to_ux01(d[0]);
    if (select == Logic9::one) return p_to_ux01(d[1]);
    return p_same(d[1], d[0]);
  }
  if (select_count == 2U) {
    const auto high = p_to_x01(s[1]);
    const auto low = p_to_x01(s[0]);
    if (high == Logic9::zero && low == Logic9::zero) return p_to_ux01(d[0]);
    if (high == Logic9::zero && low == Logic9::one) return p_to_ux01(d[1]);
    if (high == Logic9::one && low == Logic9::zero) return p_to_ux01(d[2]);
    if (high == Logic9::one && low == Logic9::one) return p_to_ux01(d[3]);
    if (high == Logic9::zero) return p_same(d[1], d[0]);
    if (high == Logic9::one) return p_same(d[2], d[3]);
    if (low == Logic9::zero) return p_same(d[2], d[0]);
    if (low == Logic9::one) return p_same(d[3], d[1]);
    return p_same(p_same(d[3], d[2]), p_same(d[1], d[0]));
  }
  const auto half = length / 2U;
  const auto msb = select_count - 1U;
  const auto select = p_to_x01(s[msb]);
  if (select == Logic9::zero) {
    return v_mux_inter(d, half, s, select_count - 1U);
  }
  if (select == Logic9::one) {
    return v_mux_inter(d + half, length - half, s, select_count - 1U);
  }
  return p_same(v_mux_inter(d, half, s, select_count - 1U),
                v_mux_inter(d + half, length - half, s, select_count - 1U));
}

// The 3-state tables BufIf0/BufIf1/InvIf0/InvIf1 (body :18163-18225).
Logic9 p_three_state(const Logic9 enable, const Logic9 data,
                     const bool enable_high, const bool inverting) noexcept {
  if (enable == Logic9::u) return Logic9::u;
  const bool on = enable_high ? p_one(enable) : p_zero(enable);
  const bool off = enable_high ? p_zero(enable) : p_one(enable);
  if (off) return Logic9::z;
  if (!on) return Logic9::x;
  if (data == Logic9::u) return Logic9::u;
  if (p_one(data)) return inverting ? Logic9::zero : Logic9::one;
  if (p_zero(data)) return inverting ? Logic9::one : Logic9::zero;
  return Logic9::x;
}

// The index of a UX01[Z] value in a VitalResultMapType / VitalResultZMapType.
// The primitives' functions return UX01 (UX01Z for the 3-state ones and
// IDENT), so 'W', 'L', 'H' and '-' never reach a result map.
std::size_t p_map_index(const Logic9 value) {
  switch (value) {
  case Logic9::u: return 0U;
  case Logic9::x: return 1U;
  case Logic9::zero: return 2U;
  case Logic9::one: return 3U;
  case Logic9::z: return 4U;
  default:
    throw std::logic_error{
        "VITAL result map index of a value outside UX01Z"};
  }
}

struct PrimitiveAction {
  std::size_t element{};
  Logic9 value{Logic9::u};
  PTime delay{};
  bool transport{};
};

using PrimitiveMessage = VitalPrimitiveMessage;

struct PrimitiveStep {
  std::vector<PrimitiveAction> actions;
  std::vector<PrimitiveMessage> messages;
};

// CurValue (body :19198-19225).
Logic9 p_current_value(const VitalPrimitiveGlitch& glitch,
                       const PTime now) noexcept {
  if (now >= glitch.sched_time) return glitch.sched_value;
  if (now >= glitch.glitch_time) return Logic9::x;
  return glitch.current_value;
}

// GetSchedDelay (body :19649-19690): the delay of the new value and the
// delay of the start of a glitch (negative: none).
void p_sched_delay(const Logic9 new_value, const Logic9 current,
                   const PSched& s, const PTime now, PTime& delay,
                   PTime& glitch) noexcept {
  PTime time;
  PTime glch;
  const auto value = p_to_ux01(new_value);
  if (value == Logic9::zero) {
    time = s.inp0;
    glch = s.glch1;
  } else if (value == Logic9::one) {
    time = s.inp1;
    glch = s.glch0;
  } else {
    time = s.inpx;
    glch = -1;
  }
  if (current != new_value) glch = -1;
  delay = p_sub(time, now);
  glitch = glch < 0 ? glch : p_sub(glch, now);
}

// GetSchedDelay of a 3-state output (body :19731-19810).
void p_sched_delay_three_state(const Logic9 new_value, const Logic9 current,
                               const PSched& data, const PSched& en1,
                               const PSched& en0, const PTime now,
                               PTime& delay, PTime& glitch) noexcept {
  const auto cur = p_to_x01z(current);
  const auto val = p_to_x01z(new_value);
  const auto z = Logic9::z;
  const auto zero = Logic9::zero;
  const auto one = Logic9::one;
  const auto x = Logic9::x;
  PTime time;
  PTime glch;
  const auto is = [&](const Logic9 c, const Logic9 n) {
    return cur == c && val == n;
  };
  if (is(zero, zero)) {
    time = std::max(data.inp0, en0.inp1);
    glch = p_glitch_min(data.glch1, en0.glch0, now);
  } else if (is(zero, one)) {
    time = std::max(data.inp1, en1.inp1);
    glch = en1.glch0;
  } else if (is(zero, z)) {
    time = en0.inp0;
    glch = data.glch1;
  } else if (is(zero, x)) {
    time = std::max(data.inpx, en1.inpx);
    glch = 0;
  } else if (is(one, zero)) {
    time = std::max(data.inp0, en0.inp1);
    glch = en0.glch0;
  } else if (is(one, one)) {
    time = std::max(data.inp1, en1.inp1);
    glch = p_glitch_min(data.glch0, en1.glch0, now);
  } else if (is(one, z)) {
    time = en1.inp0;
    glch = data.glch0;
  } else if (is(one, x)) {
    time = std::max(data.inpx, en0.inpx);
    glch = 0;
  } else if (is(z, zero)) {
    time = std::max(data.inp0, en0.inp1);
    glch = data.glch0 > now ? std::max(data.glch1, en1.inp1) : 0;
  } else if (is(z, one)) {
    time = std::max(data.inp1, en1.inp1);
    glch = data.glch1 > now ? std::max(data.glch0, en0.inp1) : 0;
  } else if (is(z, x)) {
    time = std::max(data.inpx, en1.inpx);
    glch = 0;
  } else if (is(z, z)) {
    time = std::max(en1.inpx, en0.inpx);
    glch = 0;
  } else if (is(x, zero)) {
    time = std::max(data.inp0, en0.inp1);
    glch = 0;
  } else if (is(x, one)) {
    time = std::max(data.inp1, en1.inp1);
    glch = 0;
  } else if (is(x, z)) {
    time = std::max(en1.inpx, en0.inpx);
    glch = 0;
  } else {
    time = std::max(data.inpx, en1.inpx);
    glch = 0;
  }
  delay = p_sub(time, now);
  glitch = glch < 0 ? glch : p_sub(glch, now);
}

// VitalGlitchOnEvent with PrimGlitchMode = XOnly (body :18654-18747; the
// vector form :18748-18870 is the same per element). `element` names the
// output element of an array output.
void p_glitch_on_event(VitalPrimitiveGlitch& data, const std::size_t element,
                       const Logic9 value, const PTime delay_in,
                       const PTime glitch_delay, const PTime now,
                       PrimitiveStep& step) {
  if (delay_in < 0) {
    if (value != data.sched_value) {
      step.messages.push_back({"VitalGlitchOnEvent: Negative delay. New "
                               "output value not scheduled. Output signal "
                               "is: q",
          AssertionSeverity::warning});
    }
    return;
  }
  bool no_glitch = false;
  bool old_glitch = false;
  PTime delay = delay_in;
  if (data.sched_time <= now) {
    data.current_value = data.sched_value;
    if (glitch_delay <= 0) {
      if (value == data.sched_value) return;
      no_glitch = true;
    }
  } else if (data.glitch_time <= now) {
    data.current_value = Logic9::x;
    old_glitch = true;
    if (data.sched_value == value) {
      delay = std::min(p_sub(data.sched_time, now), delay_in);
    }
  } else if (data.sched_value == value && data.sched_time == data.glitch_time
             && glitch_delay <= 0) {
    no_glitch = true;
    delay = std::min(p_sub(data.sched_time, now), delay_in);
  }
  data.sched_time = p_add(now, delay);
  if (old_glitch) {
    step.actions.push_back({element, value, delay, false});
  } else if (no_glitch) {
    data.glitch_time = p_add(now, delay);
    step.actions.push_back({element, value, delay, false});
  } else {
    data.glitch_time = p_glitch_min(
        data.glitch_time, p_add(now, glitch_delay), now);
    // XOnly: no message; 'X' from the glitch time, then the value.
    step.actions.push_back(
        {element, Logic9::x, p_sub(data.glitch_time, now), false});
    step.actions.push_back({element, value, delay, true});
  }
  data.sched_value = value;
}

// The working arrays of one evaluation (a MUX's data and selects on values
// and on schedules, a DECODER's outputs), reused from call to call so an
// event allocates nothing once they have grown. They hold no state between
// evaluations: VitalPrimitiveState is the run state's ("process.vital",
// every field saved), so the arrays live beside it, one set per thread.
struct PrimitiveScratch {
  std::vector<Logic9> data;
  std::vector<Logic9> select;
  std::vector<Logic9> decoded;
  std::vector<PSched> sched_data;
  std::vector<PSched> sched_b;
  std::vector<PSched> sched_i;
};
PrimitiveScratch& primitive_scratch() {
  thread_local PrimitiveScratch scratch;
  return scratch;
}

// One evaluation of a primitive call: the body of the procedure's LOOP, or
// its all-zero-delay model.
PrimitiveStep evaluate_vital_primitive(
    VitalPrimitiveState& state, const VitalPrimitiveCall& call,
    const std::vector<Logic9>& values,
    const std::vector<std::array<PTime, 6>>& delays,
    const std::array<Logic9, 5>& map, const PTime now) {
  PrimitiveStep step;
  const auto count = call.inputs.size();
  const bool first = !state.started;
  const auto function = call.function;
  if (first) {
    // The bodies' SchedType variables start at TIME'LEFT (PSched {}), but
    // the scalar VitalDECODER2's Enable_Schd, declared := DefSchedType
    // (body :23706; DefSchedType = (TIME'HIGH, TIME'HIGH, 0 ns, 0 ns, 0 ns),
    // :18124), which BufPath keeps in the fields its edge does not assign.
    // (VitalINVIF0's ne1_schd and ne0_schd, also := DefSchedType at :23215,
    // are assigned before every use.) VitalDECODER2 is the decoder call
    // with a scalar Data: one data input, not in vector form.
    state.last.assign(count, Logic9::u);
    state.sched.assign(2U * count, PSched {});
    state.glitch.assign(call.output_count, VitalPrimitiveGlitch {});
    if (function == vital_primitive_decoder && call.vector_form == 0U
        && call.data_count == 1U && 2U * call.data_count < state.sched.size()) {
      auto& enable = state.sched[2U * call.data_count];
      enable.inp0 = p_high;
      enable.inp1 = p_high;
      enable.inpx = 0;
      enable.glch0 = 0;
      enable.glch1 = 0;
    }
  }
  const auto mapped = [&](const Logic9 value) {
    return map[p_map_index(value)];
  };
  const auto finish = [&] {
    state.last = values;
    state.started = true;
    return step;
  };

  // All-zero-delay simple model: q <= f(inputs) on every event of an input.
  bool all_zero = true;
  for (std::size_t index { }; index < count && all_zero; ++index) {
    for (std::size_t slot { }; slot < call.inputs[index].delay_count; ++slot) {
      if (delays[index][slot] != 0) {
        all_zero = false;
        break;
      }
    }
  }

  // The function of the inputs, with the std_ulogic operators of the body.
  Logic9 value = Logic9::u;
  auto& scratch = primitive_scratch();
  auto& decoded = scratch.decoded;
  decoded.clear();
  const std::size_t data_count = call.data_count;
  switch (function) {
  case vital_primitive_and:
  case vital_primitive_nand:
    value = Logic9::one;
    for (const auto input : values) value = p_and(value, input);
    if (function == vital_primitive_nand) value = p_not(value);
    break;
  case vital_primitive_or:
  case vital_primitive_nor:
    value = Logic9::zero;
    for (const auto input : values) value = p_or(value, input);
    if (function == vital_primitive_nor) value = p_not(value);
    break;
  case vital_primitive_xor:
  case vital_primitive_xnor:
    value = Logic9::zero;
    for (const auto input : values) value = p_xor(value, input);
    if (function == vital_primitive_xnor) value = p_not(value);
    break;
  case vital_primitive_buf:
    value = p_to_ux01(values[0]);
    break;
  case vital_primitive_inv:
    value = p_not(values[0]);
    break;
  case vital_primitive_ident:
    value = p_to_ux01z(values[0]);
    break;
  case vital_primitive_bufif0:
    value = p_three_state(values[1], values[0], false, false);
    break;
  case vital_primitive_bufif1:
    value = p_three_state(values[1], values[0], true, false);
    break;
  case vital_primitive_invif0:
    value = p_three_state(values[1], values[0], false, true);
    break;
  case vital_primitive_invif1:
    value = p_three_state(values[1], values[0], true, true);
    break;
  case vital_primitive_mux: {
    // VitalMUX (body :20738-20760): 2**select elements, padded with 'X'; a
    // longer Data keeps its low 2**select elements.
    const std::size_t select_count = call.select_count;
    const std::size_t length = std::size_t { 1U } << select_count;
    auto& data = scratch.data;
    auto& select = scratch.select;
    data.assign(length, Logic9::x);
    select.assign(select_count, Logic9::u);
    for (std::size_t k { }; k < std::min(length, data_count); ++k) {
      data[k] = values[data_count - 1U - k];
    }
    for (std::size_t j { }; j < select_count; ++j) {
      select[j] = values[data_count + select_count - 1U - j];
    }
    value = v_mux_inter(data.data(), length, select.data(), select_count);
    break;
  }
  case vital_primitive_decoder: {
    // VitalDECODER (body :20772-20868): ResultMap(Enable AND the literals).
    const auto enable = values[data_count];
    decoded.resize(std::size_t { 1U } << data_count);
    for (std::size_t k { }; k < decoded.size(); ++k) {
      auto result = enable;
      for (std::size_t position { }; position < data_count; ++position) {
        const auto bit = data_count - 1U - position;
        const auto literal = ((k >> bit) & 1U) != 0U
            ? values[position] : p_not(values[position]);
        result = p_and(result, literal);
      }
      decoded[k] = mapped(result);
    }
    break;
  }
  default:
    break;
  }

  if (all_zero) {
    if (function == vital_primitive_decoder) {
      for (std::size_t k { }; k < decoded.size(); ++k) {
        step.actions.push_back({k, decoded[k], 0, false});
      }
    } else {
      step.actions.push_back({0U, mapped(value), 0, false});
    }
    return finish();
  }

  const auto edge_of = [&](const std::size_t index) {
    const auto previous = first
        ? (call.inputs[index].from_unknown != 0U ? Logic9::u : values[index])
        : state.last[index];
    return p_logic_to_edge(previous, values[index]);
  };
  auto& sched = state.sched;
  // The initialization of the schedules (InitialEdge) and then the edge of
  // every path, as the body's two passes; `apply` is the path procedure.
  const auto drive_paths = [&](const auto& apply) {
    if (first) {
      for (std::size_t index { }; index < count; ++index) {
        apply(index, p_initial_edge(values[index]));
      }
    }
    for (std::size_t index { }; index < count; ++index) {
      apply(index, edge_of(index));
    }
  };
  auto& glitch = state.glitch;
  const auto schedule_output = [&](const Logic9 new_value,
                                   const PSched& new_sched) {
    PTime delay;
    PTime glch;
    p_sched_delay(new_value, p_current_value(glitch[0], now), new_sched, now,
                  delay, glch);
    p_glitch_on_event(glitch[0], 0U, mapped(new_value), delay, glch, now,
                      step);
  };

  switch (function) {
  case vital_primitive_and:
  case vital_primitive_or:
  case vital_primitive_nand:
  case vital_primitive_nor: {
    const bool inverted = function == vital_primitive_nand
        || function == vital_primitive_nor;
    const bool conjunction = function == vital_primitive_and
        || function == vital_primitive_nand;
    drive_paths([&](const std::size_t index, const char edge) {
      p_buf_path(sched[2U * index], edge, delays[index], now, inverted);
    });
    const auto combine = [&](const PSched& left, const PSched& right) {
      return conjunction ? s_and(left, right, now) : s_or(left, right, now);
    };
    PSched total;
    if (call.vector_form != 0U) {
      // new_schd := Data_Schd(LEFT), then every element, LEFT again first.
      total = sched[0];
      for (std::size_t index { }; index < count; ++index) {
        total = combine(total, sched[2U * index]);
      }
    } else if (count == 4U && inverted) {
      // (a AND b) NAND (c AND d), (a OR b) NOR (c OR d).
      total = combine(combine(sched[0], sched[2]),
                      combine(sched[4], sched[6]));
    } else {
      total = sched[0];
      for (std::size_t index { 1U }; index < count; ++index) {
        total = combine(total, sched[2U * index]);
      }
    }
    if (inverted) total = s_not(total);
    schedule_output(value, total);
    break;
  }
  case vital_primitive_xor:
  case vital_primitive_xnor: {
    drive_paths([&](const std::size_t index, const char edge) {
      p_buf_path(sched[2U * index], edge, delays[index], now, false);
      p_buf_path(sched[2U * index + 1U], edge, delays[index], now, true);
    });
    auto& b = scratch.sched_b;
    auto& i = scratch.sched_i;
    b.clear();
    i.clear();
    for (std::size_t index { }; index < count; ++index) {
      b.push_back(sched[2U * index]);
      i.push_back(sched[2U * index + 1U]);
    }
    const bool negated = function == vital_primitive_xnor;
    PSched total;
    if (count == 2U) {
      total = negated ? s_xnor2(b[0], i[0], b[1], i[1], now)
                      : s_xor2(b[0], i[0], b[1], i[1], now);
    } else if (count == 3U && call.vector_form == 0U) {
      const auto ab = s_xor2(b[0], i[0], b[1], i[1], now);
      const auto ai = s_xor2(i[0], b[0], i[1], b[1], now);
      total = negated ? s_xnor2(ab, ai, b[2], i[2], now)
                      : s_xor2(ab, ai, b[2], i[2], now);
    } else if (count == 4U && call.vector_form == 0U) {
      const auto ab = s_xor2(b[0], i[0], b[1], i[1], now);
      const auto ai = s_xor2(i[0], b[0], i[1], b[1], now);
      const auto cb = s_xor2(b[2], i[2], b[3], i[3], now);
      const auto ci = s_xor2(i[2], b[2], i[3], b[3], now);
      total = negated ? s_xnor2(ab, ai, cb, ci, now)
                      : s_xor2(ab, ai, cb, ci, now);
    } else {
      total = negated ? s_xnor_n(b, i, count, now)
                      : s_xor_n(b, i, count, now);
    }
    schedule_output(value, total);
    break;
  }
  case vital_primitive_buf:
  case vital_primitive_inv: {
    // Body :22813-22866 and :23077-23125: the delay of the input's edge,
    // on-event glitch handling with the default GlitchDelay (-1 ns).
    const auto edge = edge_of(0U);
    const auto& tpd = delays[0];
    const bool inverting = function == vital_primitive_inv;
    PTime delay;
    if (edge == '1' || edge == '/' || edge == 'R' || edge == 'r') {
      delay = inverting ? tpd[1] : tpd[0];
    } else if (edge == '0' || edge == '\\' || edge == 'F' || edge == 'f') {
      delay = inverting ? tpd[0] : tpd[1];
    } else {
      delay = std::min(tpd[0], tpd[1]);
    }
    p_glitch_on_event(glitch[0], 0U, mapped(value), delay, -1, now, step);
    break;
  }
  case vital_primitive_ident: {
    // Body :22940-23076: the delay of the change from the previous
    // NewValue (UX01Z variable, initially 'U') to the input.
    const auto& tpd = delays[0];
    const auto previous = p_to_x01z(state.ident_value);
    const auto current = p_to_x01z(values[0]);
    const auto is = [&](const Logic9 p, const Logic9 c) {
      return previous == p && current == c;
    };
    const auto x = Logic9::x;
    const auto z = Logic9::z;
    const auto zero = Logic9::zero;
    const auto one = Logic9::one;
    PTime delay;
    if (is(zero, zero)) delay = tpd[1];
    else if (is(zero, one)) delay = tpd[0];
    else if (is(zero, z)) delay = tpd[2];
    else if (is(zero, x)) delay = tpd[0];
    else if (is(one, zero)) delay = tpd[1];
    else if (is(one, one)) delay = tpd[0];
    else if (is(one, z)) delay = tpd[4];
    else if (is(one, x)) delay = tpd[1];
    else if (is(z, zero)) delay = tpd[5];
    else if (is(z, one)) delay = tpd[3];
    else if (is(z, z)) delay = 0;
    else if (is(z, x)) delay = std::min(tpd[3], tpd[5]);
    else if (is(x, zero)) delay = tpd[1];
    else if (is(x, one)) delay = tpd[0];
    else if (is(x, z)) delay = std::min(tpd[2], tpd[4]);
    else delay = std::min(tpd[0], tpd[1]);
    state.ident_value = value;
    p_glitch_on_event(glitch[0], 0U, mapped(value), delay, -1, now, step);
    break;
  }
  case vital_primitive_bufif0:
  case vital_primitive_bufif1:
  case vital_primitive_invif0:
  case vital_primitive_invif1: {
    // Body :22867-22939, :23126-23288.
    const bool data_inverted = function == vital_primitive_invif0
        || function == vital_primitive_invif1;
    const bool enable_low = function == vital_primitive_bufif0
        || function == vital_primitive_invif0;
    drive_paths([&](const std::size_t index, const char edge) {
      if (index == 0U) {
        p_buf_path(sched[0], edge, delays[0], now, data_inverted);
      } else {
        p_enable_path(sched[2], sched[3], edge, delays[1], now, enable_low);
      }
    });
    auto en1 = sched[2];
    auto en0 = sched[3];
    if (enable_low) {
      en1 = s_not(en1);
      en0 = s_not(en0);
    }
    const auto data = data_inverted ? s_not(sched[0]) : sched[0];
    PTime delay;
    PTime glch;
    p_sched_delay_three_state(value, p_current_value(glitch[0], now), data,
                              en1, en0, now, delay, glch);
    p_glitch_on_event(glitch[0], 0U, mapped(value), delay, glch, now, step);
    break;
  }
  case vital_primitive_mux: {
    // Body :23289-23692.
    const std::size_t select_count = call.select_count;
    drive_paths([&](const std::size_t index, const char edge) {
      p_buf_path(sched[2U * index], edge, delays[index], now, false);
      if (index >= data_count) {
        p_buf_path(sched[2U * index + 1U], edge, delays[index], now, true);
      }
    });
    const std::size_t length = std::size_t { 1U } << select_count;
    // DefSchedAnd = (TIME'HIGH, 0 ns, 0 ns, TIME'HIGH, 0 ns).
    PSched padding;
    padding.inp0 = p_high;
    padding.inp1 = 0;
    padding.inpx = 0;
    padding.glch0 = p_high;
    padding.glch1 = 0;
    auto& data = scratch.sched_data;
    auto& sb = scratch.sched_b;
    auto& si = scratch.sched_i;
    data.assign(length, padding);
    sb.assign(select_count, PSched {});
    si.assign(select_count, PSched {});
    for (std::size_t k { }; k < std::min(length, data_count); ++k) {
      data[k] = sched[2U * (data_count - 1U - k)];
    }
    for (std::size_t j { }; j < select_count; ++j) {
      const auto index = data_count + select_count - 1U - j;
      sb[j] = sched[2U * index];
      si[j] = sched[2U * index + 1U];
    }
    schedule_output(value,
        s_inter_mux(data.data(), length, sb.data(), si.data(), select_count,
                    now));
    break;
  }
  case vital_primitive_decoder: {
    // Body :23693-24060.
    const auto enable_index = data_count;
    drive_paths([&](const std::size_t index, const char edge) {
      p_buf_path(sched[2U * index], edge, delays[index], now, false);
      if (index < data_count) {
        p_buf_path(sched[2U * index + 1U], edge, delays[index], now, true);
      }
    });
    for (std::size_t k { }; k < decoded.size(); ++k) {
      auto total = sched[2U * enable_index];
      for (std::size_t position { }; position < data_count; ++position) {
        const auto bit = data_count - 1U - position;
        const auto literal = ((k >> bit) & 1U) != 0U
            ? sched[2U * position] : s_not(sched[2U * position + 1U]);
        total = s_and(total, literal, now);
      }
      PTime delay;
      PTime glch;
      p_sched_delay(decoded[k], p_current_value(glitch[k], now), total, now,
                    delay, glch);
      p_glitch_on_event(glitch[k], k, decoded[k], delay, glch, now, step);
    }
    break;
  }
  default:
    break;
  }
  return finish();
}

}  // namespace

VitalDelayStep step_vital_primitive(
    const VitalPrimitiveCall& call,
    VitalPrimitiveState& state,
    const VitalPrimitiveRuntimeValues& values,
    const SimulationTick now) {
  // A concurrent VITAL primitive call (body 13.4): evaluate it with its own
  // per-call state, then schedule what the body schedules.
  auto primitive = evaluate_vital_primitive(state, call, values.inputs,
      values.delays, values.result_map, static_cast<PTime>(now));
  VitalDelayStep step;
  step.messages = std::move(primitive.messages);
  const bool array_output = call.function == vital_primitive_decoder;
  step.waveforms.reserve(primitive.actions.size());
  for (const auto& action : primitive.actions) {
    const auto delay = static_cast<SimulationTick>(action.delay);
    if (delay > std::numeric_limits<SimulationTick>::max() - now) {
      throw std::overflow_error{
          "simulation time overflow while scheduling a VITAL delay"};
    }
    VitalScheduledWaveform waveform;
    waveform.elements.emplace_back(action.value, delay);
    waveform.rejection = action.transport ? 0U : delay;
    waveform.mode = action.transport ? ProjectedDelayMode::transport
                                     : ProjectedDelayMode::inertial;
    if (array_output) {
      waveform.element = action.element;
    }
    step.waveforms.push_back(std::move(waveform));
  }
  return step;
}

VitalPrimitiveRuntimeValues read_vital_primitive_values(
    const VitalPrimitiveCall& call, const VitalRegisterReader& read) {
  VitalPrimitiveRuntimeValues values;
  values.inputs.reserve(call.inputs.size());
  values.delays.reserve(call.inputs.size());
  for (const auto& input : call.inputs) {
    values.inputs.push_back(read(input.value).get_logic9(0U));
    std::array<PTime, 6> delays{};
    for (std::size_t slot = 0; slot < input.delay_count && slot < 6U;
         ++slot) {
      const auto word = read(input.delays[slot]).low_word();
      if (word.bval != 0U) {
        throw std::invalid_argument{
            "VITAL delay contains an unknown time value"};
      }
      delays[slot] = static_cast<PTime>(word.aval);
    }
    values.delays.push_back(delays);
  }
  const auto& map = read(call.result_map);
  for (std::size_t ordinal = 0;
       ordinal < call.result_map_size && ordinal < 5U; ++ordinal) {
    values.result_map[ordinal]
        = map.get_logic9(call.result_map_size - 1U - ordinal);
  }
  return values;
}

VitalDelayStep step_vital_delay(
    const VitalDelay& operation,
    VitalDelayState& state,
    const VitalDelayRuntimeValues& values,
    const SimulationTick now) {
  VitalDelayStep step;
  step.to_mirrors = true;
  // VitalWireDelay uses VitalCalcDelay(InSig, InSig'LAST_VALUE, twire) (body
  // :10108-10118): before the signal's first event 'LAST_VALUE is its
  // current value, so the call at time zero sees OldVal = NewVal.
  if (operation.kind == VitalDelayKind::wire && !state.initialized) {
    state.last_value = values.source;
  }
  auto delay = vital_transition_delay(
      state.last_value, values.source,
      operation.shape, values.default_delays);
  // The multiple source mode (IEEE 1076.4-2000 6.4.1): each changed source
  // delays the new value by VitalCalcDelay of its location, and the minimum
  // is the delay of the transport assignment.
  if (!values.source_delays.empty()) {
    delay = vital_transition_delay(
        state.last_value, values.source,
        operation.shape, values.source_delays.front());
    for (std::size_t index = 1; index < values.source_delays.size(); ++index) {
      delay = std::min(
          delay,
          vital_transition_delay(
              state.last_value, values.source,
              operation.shape, values.source_delays[index]));
    }
  }
  // VitalSelectPathDelay (IEEE 1076.4-2000 body 9493-9561): of the enabled
  // paths the most recent input event selects the delay (the smallest
  // InputChangeTime, an age); paths whose input changed at the same time
  // contribute the minimum of their transition delays (9520-9553). The
  // chosen delay is reduced by the age of that input, and the default delay
  // applies when the age exceeds it (9548-9557); with no enabled path the
  // delay is TIME'HIGH, which IgnoreDefaultDelay keeps and otherwise becomes
  // the default delay (prose 4795-4797, owner ruling).
  constexpr auto time_high = std::numeric_limits<SimulationTick>::max();
  SimulationTick input_age = time_high;
  SimulationTick prop_delay = time_high;
  for (const auto& path : values.paths) {
    if (!path.condition) continue;
    const auto age = no_vital_path_input_event(path.input_change_time)
        ? time_high : path.input_change_time;
    if (age > input_age) continue;
    const auto path_delay = vital_transition_delay(
        state.last_value, values.source, operation.shape, path.delays);
    if (age < input_age) {
      prop_delay = path_delay;
    } else if (path_delay < prop_delay) {
      prop_delay = path_delay;
    }
    input_age = age;
  }
  const bool selected = prop_delay != time_high;
  if (selected && input_age <= prop_delay) delay = prop_delay - input_age;
  if (operation.kind == VitalDelayKind::path && !selected
      && operation.ignore_default_delay) {
    state.last_value = values.source;
    return step;
  }
  if (delay > std::numeric_limits<SimulationTick>::max() - now) {
    throw std::overflow_error{
        "simulation time overflow while scheduling a VITAL delay"};
  }
  auto output = values.source;
  if (operation.shape == VitalDelayShape::delay01z) {
    const auto ordinal = static_cast<std::size_t>(values.source);
    if (ordinal >= values.output_map.size()) {
      throw std::invalid_argument{"VITAL output map index is outside its range"};
    }
    output = values.output_map[ordinal];
  }
  // VitalPathDelay schedules nothing when no transaction is pending and the
  // new value is the one last scheduled (initially 'U', so the
  // initialization call with an all-'U' result schedules nothing).
  if (operation.kind == VitalDelayKind::path && state.scheduled_time <= now
      && output == state.scheduled_value) {
    state.initialized = true;
    state.last_value = values.source;
    return step;
  }
  const auto target = now + delay;
  const bool glitch = operation.kind == VitalDelayKind::path
      && state.initialized && output != state.scheduled_value
      && now < state.scheduled_time;
  state.last_glitch = glitch;
  if (glitch) state.glitch_time = now;
  step.report = glitch && operation.message_on;
  if (glitch && operation.reject_fast_path && target < state.scheduled_time) {
    state.last_value = values.source;
    return step;
  }
  // A call on one element of a bus writes that element of the output and of
  // every mirror (the call is one expansion of a generate over the bus).
  VitalScheduledWaveform waveform;
  if (operation.wire->output_offset) {
    waveform.element = *operation.wire->output_offset;
  }
  if (glitch && !operation.negative_preemption
      && target < state.scheduled_time) {
    delay = state.scheduled_time - now;
  }
  if (glitch && operation.x_on
      && operation.mode == VitalGlitchMode::on_detect) {
    waveform.elements.emplace_back(Logic9::x, SimulationTick{});
    if (delay != 0U) waveform.elements.emplace_back(output, delay);
    waveform.mode = ProjectedDelayMode::transport;
    state.scheduled_value = delay == 0U ? Logic9::x : output;
    state.scheduled_time = now + delay;
  } else if (glitch && operation.x_on
             && operation.mode == VitalGlitchMode::on_event) {
    const auto event_delay = state.scheduled_time - now;
    waveform.elements.emplace_back(Logic9::x, std::min(event_delay, delay));
    if (delay > event_delay) waveform.elements.emplace_back(output, delay);
    waveform.mode = ProjectedDelayMode::transport;
    state.scheduled_value = delay > event_delay ? output : Logic9::x;
    state.scheduled_time = now + delay;
  } else {
    waveform.mode = operation.mode == VitalGlitchMode::inertial
        ? ProjectedDelayMode::inertial : ProjectedDelayMode::transport;
    waveform.elements.emplace_back(output, delay);
    waveform.rejection =
        waveform.mode == ProjectedDelayMode::inertial ? delay : 0U;
    state.scheduled_value = output;
    state.scheduled_time = now + delay;
  }
  step.waveforms.push_back(std::move(waveform));
  state.initialized = true;
  state.last_value = values.source;
  return step;
}

VitalDelayRuntimeValues read_vital_delay_values(
    const VitalDelay& operation, const VitalRegisterReader& read) {
  const auto tick = [&](const RegisterId id) {
    const auto word = read(id).low_word();
    if (word.bval != 0U) {
      throw std::invalid_argument{"VITAL delay contains an unknown time value"};
    }
    return static_cast<SimulationTick>(word.aval);
  };
  VitalDelayRuntimeValues values;
  values.source = read(operation.source).get_logic9(0U);
  for (std::size_t index = 0; index < 6U; ++index) {
    values.default_delays[index] = tick(operation.default_delays[index]);
  }
  if (operation.shape == VitalDelayShape::delay01z) {
    const auto& map = read(operation.output_map);
    for (std::size_t index = 0; index < 9U; ++index) {
      values.output_map[index] = map.get_logic9(8U - index);
    }
  }
  values.paths.reserve(operation.paths.size());
  for (const auto& path : operation.paths) {
    VitalPathRuntimeValue value;
    value.input_change_time = tick(path.input_change_time);
    const auto condition = read(path.condition).low_word();
    if (condition.bval != 0U) {
      throw std::invalid_argument{
          "VITAL path condition contains an unknown value"};
    }
    value.condition = (condition.aval & 1U) != 0U;
    for (std::size_t index = 0; index < 6U; ++index) {
      value.delays[index] = tick(path.delays[index]);
    }
    values.paths.push_back(value);
  }
  return values;
}

std::vector<std::array<SimulationTick, 6>>
Interpreter::Impl::vital_wire_source_delays(const VitalDelay& operation) {
  // On every event on the actual of InSig, the sources that changed in
  // this delta cycle are those whose shadow had an event in it. The
  // initialization of the call, and a change that no source made (a
  // deposit or a force), select every source.
  // A call on one element of a bus tells the sources apart by the element:
  // a shadow is a bus, and its event in this delta cycle counts when the
  // element changed in it.
  const auto event = [&](const SignalId signal) {
    (void)get_signal(signal);
    const auto& stamp = signal_events[signal];
    const bool now_event = stamp && stamp->first == scheduler.now()
        && stamp->second == scheduler.delta();
    return now_event
        && (!operation.wire->input_offset
            || sensitivity_range_changed(signal_last_values[signal],
                get_signal(signal).initial_value,
                *operation.wire->input_offset, 1U));
  };
  std::vector<const VitalWireSource*> changed;
  for (const auto& wire_source : operation.wire->wire_sources) {
    if (event(wire_source.shadow)) changed.push_back(&wire_source);
  }
  if (changed.empty()) {
    for (const auto& wire_source : operation.wire->wire_sources) {
      changed.push_back(&wire_source);
    }
  }
  std::vector<std::array<SimulationTick, 6>> delays;
  delays.reserve(changed.size());
  for (const auto* wire_source : changed) {
    delays.push_back(wire_source->delays);
  }
  return delays;
}

VitalDelayStep Interpreter::Impl::evaluate_vital_delay_call(
    const VitalDelay& operation,
    VitalDelayState& state,
    const VitalRegisterReader& read,
    const SimulationTick now) {
  if (operation.kind == VitalDelayKind::primitive) {
    const auto& call = operation.wire->primitive;
    return step_vital_primitive(
        call, state.primitive, read_vital_primitive_values(call, read), now);
  }
  auto values = read_vital_delay_values(operation, read);
  if (!operation.wire->wire_sources.empty()) {
    values.source_delays = vital_wire_source_delays(operation);
  }
  return step_vital_delay(operation, state, values, now);
}

void Interpreter::Impl::apply_vital_delay_step(
    const ProcessId process,
    const VitalDelay& operation,
    const VitalDelayStep& step) {
  const auto now = scheduler.now();
  if (report_hook) {
    if (step.report) {
      report_hook(
          process, operation.message, operation.severity,
          operation.source_location, now, scheduler.delta());
    }
    for (const auto& message : step.messages) {
      report_hook(process, message.text, message.severity,
          operation.source_location, now, scheduler.delta());
    }
  }
  for (const auto& scheduled : step.waveforms) {
    std::vector<ProjectedWaveformValue> waveform;
    waveform.reserve(scheduled.elements.size());
    for (const auto& [value, delay] : scheduled.elements) {
      waveform.push_back({vital_scalar(value), delay});
    }
    schedule_projected_waveform(
        process, operation.output, waveform, scheduled.element,
        scheduled.rejection, scheduled.mode);
    if (step.to_mirrors) {
      for (const auto mirror : operation.wire->mirrors) {
        schedule_projected_waveform(
            process, mirror, waveform, scheduled.element,
            scheduled.rejection, scheduled.mode);
      }
    }
  }
}

void Interpreter::Impl::execute_vital_delay(
    const ProcessId process,
    const InstructionIndex instruction,
    const VitalDelay& operation,
    const VitalDelayRuntimeValues& values) {
  auto& state
      = get_process(process).cold().ensure_vital_state().delay[instruction];
  apply_vital_delay_step(process, operation,
      step_vital_delay(operation, state, values, scheduler.now()));
}

void Interpreter::Impl::execute_vital_delay_operation(
    const ProcessId process_id,
    ProcessState& process,
    const InstructionIndex instruction,
    const VitalDelay& operation) {
  auto& state = get_process(process_id).cold().ensure_vital_state()
                    .delay[instruction];
  const auto step = evaluate_vital_delay_call(operation, state,
      [&](const RegisterId id) -> const PackedLogic4& {
        return get_register(process, id);
      },
      scheduler.now());
  apply_vital_delay_step(process_id, operation, step);
}

VitalMemoryState declare_vital_memory(
    const VitalMemoryDeclare& operation,
    const bool load,
    const std::string_view text) {
  auto memory = make_vital_memory(
      operation.word_count, operation.word_width,
      operation.subword_width);
  if (operation.embedded_load) {
    load_vital_memory_text(
        memory, operation.embedded_load_text, operation.binary);
  } else if (load) {
    load_vital_memory_text(memory, text, operation.binary);
  }
  return memory;
}

VitalMemoryState Interpreter::Impl::make_declared_vital_memory(
    const ProcessId process,
    const VitalMemoryDeclare& operation,
    const std::string& path) {
  // VitalDeclareMemory (IEEE.VITAL_Memory): an embedded load, else the file
  // the MemoryLoadFile actual names, read whole within the 1 MiB input
  // budget (as Interpreter::Impl::execute_container reads it).
  if (operation.embedded_load || path.empty()) {
    return declare_vital_memory(operation, false, { });
  }
  const auto handle = open_file(process, path, "r");
  std::string text;
  try {
    while (!file_end_of_file(process, handle)) {
      std::uint32_t count { };
      auto line = read_file_line(process, handle, count);
      if (text.size() + line.size() > maximum_memory_file_bytes) {
        throw std::length_error {
            "VITAL memory load file exceeds the 1 MiB input budget"
        };
      }
      text += line;
    }
    close_file(process, handle);
  } catch (...) {
    try {
      close_file(process, handle);
    } catch (...) {
    }
    throw;
  }
  return declare_vital_memory(operation, true, text);
}

}  // namespace fsim::runtime::simir
