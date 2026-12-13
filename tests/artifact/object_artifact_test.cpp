// SPDX-License-Identifier: Apache-2.0
#include "fsim/artifact/object.hpp"

#include "fsim/support/sha256.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

std::string checksum(const std::string_view bytes) {
  return fsim::support::Sha256::hex(fsim::support::Sha256::digest(bytes));
}

void store_u32(
    std::string& bytes, const std::size_t offset, const std::uint32_t value)
{
    assert(offset + 4U <= bytes.size());
    for (std::size_t byte = 0; byte < 4U; ++byte) {
        bytes[offset + byte] = static_cast<char>((value >> (byte * 8U)) & 0xffU);
    }
}

void store_u64(
    std::string& bytes, const std::size_t offset, const std::uint64_t value)
{
    assert(offset + 8U <= bytes.size());
    for (std::size_t byte = 0; byte < 8U; ++byte) {
        bytes[offset + byte] = static_cast<char>((value >> (byte * 8U)) & 0xffU);
    }
}

std::uint64_t load_u64(const std::string& bytes, std::size_t offset)
{
    assert(offset + 8U <= bytes.size());
    std::uint64_t value = 0U;
    for (std::size_t byte = 0; byte < 8U; ++byte) {
        value |= static_cast<std::uint64_t>(
            static_cast<unsigned char>(bytes[offset + byte])) << (byte * 8U);
    }
    return value;
}

std::size_t skip_string(const std::string& bytes, std::size_t offset)
{
    const auto size = load_u64(bytes, offset);
    assert(size <= bytes.size() - offset - 8U);
    return offset + 8U + static_cast<std::size_t>(size);
}

std::size_t skip_string_sequence(
    const std::string& bytes, std::size_t offset, const std::size_t fields_per_item)
{
    const auto count = load_u64(bytes, offset);
    offset += 8U;
    assert(count <= bytes.size());
    for (std::uint64_t item = 0U; item < count; ++item) {
        for (std::size_t field = 0U; field < fields_per_item; ++field)
            offset = skip_string(bytes, offset);
    }
    return offset;
}

std::size_t object_unit_name_form_offset(
    const std::string& bytes, const std::size_t target_unit)
{
    std::size_t offset = 20U;
    for (std::size_t field = 0U; field < 11U; ++field)
        offset = skip_string(bytes, offset);
    offset += 5U;
    offset = skip_string(bytes, offset);
    offset = skip_string(bytes, offset);
    offset = skip_string_sequence(bytes, offset, 1U);
    // The default timescale.
    offset = skip_string(bytes, offset);
    offset = skip_string_sequence(bytes, offset, 1U);
    offset = skip_string_sequence(bytes, offset, 5U);
    offset = skip_string_sequence(bytes, offset, 6U);
    // Source coverage facts: bytes, control error and an empty exclusion list.
    const auto coverage_count = load_u64(bytes, offset);
    offset += 8U + static_cast<std::size_t>(coverage_count) * 20U;
    const auto unit_count = load_u64(bytes, offset);
    offset += 8U;
    assert(target_unit < unit_count);
    for (std::size_t unit = 0U; unit < unit_count; ++unit) {
        for (std::size_t field = 0U; field < 9U; ++field)
            offset = skip_string(bytes, offset);
        if (unit == target_unit)
            return offset;
        offset += 8U;
    }
    assert(false);
    return 0U;
}

}  // namespace

int main() {
    static_assert(fsim::artifact::kObjectFormatVersion == 11U);
    static_assert(fsim::library::kPortableSchemaVersion == 16U);
    static_assert(fsim::library::kCompiledHirSchemaVersion == 16U);
    const std::string source_bytes = "module child; endmodule\n";
    const std::string compiled_hir_bytes = "compiled-hir";
    fsim::artifact::ObjectMetadata metadata;
    metadata.code_coverage
        = fsim::artifact::make_code_coverage_artifact_identity(false).identity;
    metadata.compiled_hir_artifact = "compiled/design.fsimhir";
    metadata.compiled_hir_checksum = checksum(compiled_hir_bytes);
    metadata.producer = "fsim test";
    metadata.language = "systemverilog";
    metadata.standard = "2017";
    metadata.library = "work";
    metadata.compilation_unit = "source-set";
    metadata.uvm_release = "1.2";
    metadata.defines = { "WIDTH=8", "TRACE" };
    metadata.include_roots = { "includes/00000000" };
    // Sources are referenced by workspace-relative path and digest; the
    // object carries no source text.
    metadata.sources.push_back({ "rtl/child.sv", { },
        checksum(source_bytes), "systemverilog", metadata.standard,
        metadata.compatibility_profile });
    metadata.source_coverage.push_back({ source_bytes.size(),
        fsim::frontend::CoverageSourceControlError::None, { } });
    metadata.units.push_back({ "systemverilog", "module", "child", { }, { },
        { }, { }, metadata.standard,
        metadata.compatibility_profile });
    metadata.units.push_back({ "systemverilog", "primitive", "invert",
        { }, { }, { }, { }, metadata.standard,
        metadata.compatibility_profile });
    metadata.units.push_back({ "systemverilog", "class",
        "work::$unit@fixture::Packet", "fixture", { }, { }, { },
        metadata.standard, metadata.compatibility_profile });
    metadata.compilation_digest = fsim::artifact::compute_object_compilation_digest(metadata);

    const auto encoded = fsim::artifact::serialize_object_metadata(metadata);
    assert(encoded.size() >= 20U);
    assert(static_cast<unsigned char>(encoded[16U]) == 16U);
    assert(static_cast<unsigned char>(encoded[17U]) == 0U);
    assert(static_cast<unsigned char>(encoded[18U]) == 0U);
    assert(static_cast<unsigned char>(encoded[19U]) == 0U);
    for (std::size_t length = 0U; length < 20U; ++length) {
        fsim::diagnostic::Engine truncated_diagnostics;
        assert(!fsim::artifact::deserialize_object_metadata(
            encoded.substr(0U, length), "truncated-prefix",
            truncated_diagnostics));
        assert(truncated_diagnostics.has_error());
    }
    assert(encoded == fsim::artifact::serialize_object_metadata(metadata));
    fsim::diagnostic::Engine decode_diagnostics;
    const auto decoded = fsim::artifact::deserialize_object_metadata(
        encoded, "object", decode_diagnostics);
    assert(decoded == metadata);
    assert(decoded->units.back().kind == "class");
    assert(decoded->units.back().artifact.empty());
    assert(decoded->units.back().checksum.empty());
    assert(!decode_diagnostics.has_error());
    assert(encoded == fsim::artifact::serialize_object_metadata(*decoded));
    assert(encoded.starts_with(std::string_view { "FSIMOBJ\0", 8U }));
    auto legacy_class_metadata = metadata;
    legacy_class_metadata.units.push_back({ "systemverilog",
        "class-runtime-adapter", "fixture", { }, { },
        "units/fixture.fsimclass", std::string(64, 'b'), metadata.standard,
        metadata.compatibility_profile });
    legacy_class_metadata.compilation_digest
        = fsim::artifact::compute_object_compilation_digest(
            legacy_class_metadata);
    fsim::diagnostic::Engine legacy_class_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(legacy_class_metadata),
        "legacy-class", legacy_class_diagnostics));
    auto enabled_metadata = metadata;
    enabled_metadata.code_coverage
        = fsim::artifact::make_code_coverage_artifact_identity(true).identity;
    enabled_metadata.compilation_digest
        = fsim::artifact::compute_object_compilation_digest(enabled_metadata);
    assert(enabled_metadata.compilation_digest != metadata.compilation_digest);
    auto stale_coverage = metadata;
    stale_coverage.code_coverage.schema = 2U;
    fsim::diagnostic::Engine stale_coverage_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(stale_coverage),
        "stale-coverage", stale_coverage_diagnostics));
    assert(std::ranges::any_of(
        stale_coverage_diagnostics.diagnostics(), [](const auto& diagnostic) {
          return diagnostic.code
              == fsim::artifact::kCodeCoverageArtifactDiagnostic;
        }));

    const auto expect_metadata_rejection = [&](std::string bytes,
                                               const char* source) {
        fsim::diagnostic::Engine diagnostics;
        assert(!fsim::artifact::deserialize_object_metadata(
            bytes, source, diagnostics));
        assert(diagnostics.has_error());
    };
    const auto expect_identity_rejection = [&](std::string bytes,
                                               const char* source,
                                               const std::string& found) {
        fsim::diagnostic::Engine diagnostics;
        assert(!fsim::artifact::deserialize_object_metadata(
            bytes, source, diagnostics));
        const auto expected = "unsupported .fsimobj identity: found " + found
            + "; required format 11, portable-unit schema 16, and compiled-HIR "
              "schema 16; regenerate "
              ".fsimobj with this fsim build";
        assert(std::ranges::any_of(
            diagnostics.diagnostics(), [&](const auto& diagnostic) {
                return diagnostic.code == "FSIM-ART-0001"
                    && diagnostic.message == expected;
            }));
    };
    auto corrupt_magic = encoded;
    corrupt_magic[0] = 'X';
    expect_metadata_rejection(std::move(corrupt_magic), "corrupt-magic");
    for (std::uint32_t format = 0;
        format < fsim::artifact::kObjectFormatVersion; ++format) {
        auto noncurrent_header = encoded.substr(0, 20U);
        store_u32(noncurrent_header, 8U, format);
        expect_identity_rejection(
            std::move(noncurrent_header), "stale-format",
            "format " + std::to_string(format)
                + ", portable-unit schema 16, and compiled-HIR schema 16");
    }
    auto v2_header = encoded.substr(0, 20U);
    store_u32(v2_header, 8U, 6U);
    store_u32(v2_header, 12U, 10U);
    expect_identity_rejection(
        v2_header, "v2-object",
        "format 6, portable-unit schema 10, and compiled-HIR schema 16");
    expect_identity_rejection(
        std::move(v2_header), "v2-object-repeat",
        "format 6, portable-unit schema 10, and compiled-HIR schema 16");
    auto future_format = encoded.substr(0, 20U);
    store_u32(
        future_format, 8U, fsim::artifact::kObjectFormatVersion + 1U);
    expect_identity_rejection(
        std::move(future_format), "future-format",
        "format 12, portable-unit schema 16, and compiled-HIR schema 16");
    for (std::uint32_t schema = 0;
        schema < fsim::library::kPortableSchemaVersion; ++schema) {
        auto noncurrent_header = encoded.substr(0, 20U);
        store_u32(noncurrent_header, 12U, schema);
        expect_identity_rejection(
            std::move(noncurrent_header), "stale-portable-schema",
            "format 11, portable-unit schema " + std::to_string(schema)
                + ", and compiled-HIR schema 16");
    }
    auto future_portable_schema = encoded.substr(0, 20U);
    store_u32(
        future_portable_schema, 12U,
        fsim::library::kPortableSchemaVersion + 1U);
    expect_identity_rejection(
        std::move(future_portable_schema), "future-portable-schema",
        "format 11, portable-unit schema 17, and compiled-HIR schema 16");
    auto stale_compiled_hir_schema = encoded.substr(0, 20U);
    store_u32(stale_compiled_hir_schema, 16U, 0U);
    expect_identity_rejection(
        std::move(stale_compiled_hir_schema), "stale-compiled-hir-schema",
        "format 11, portable-unit schema 16, and compiled-HIR schema 0");
    auto prior_compiled_hir_schema = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema, 16U, 1U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema), "prior-compiled-hir-schema",
        "format 11, portable-unit schema 16, and compiled-HIR schema 1");
    auto prior_compiled_hir_schema_v2 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v2, 16U, 2U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v2),
        "prior-compiled-hir-schema-v2",
        "format 11, portable-unit schema 16, and compiled-HIR schema 2");
    auto prior_compiled_hir_schema_v3 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v3, 16U, 3U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v3),
        "prior-compiled-hir-schema-v3",
        "format 11, portable-unit schema 16, and compiled-HIR schema 3");
    auto prior_compiled_hir_schema_v4 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v4, 16U, 4U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v4),
        "prior-compiled-hir-schema-v4",
        "format 11, portable-unit schema 16, and compiled-HIR schema 4");
    auto prior_compiled_hir_schema_v5 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v5, 16U, 5U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v5),
        "prior-compiled-hir-schema-v5",
        "format 11, portable-unit schema 16, and compiled-HIR schema 5");
    auto prior_compiled_hir_schema_v6 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v6, 16U, 6U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v6),
        "prior-compiled-hir-schema-v6",
        "format 11, portable-unit schema 16, and compiled-HIR schema 6");
    auto prior_compiled_hir_schema_v7 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v7, 16U, 7U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v7),
        "prior-compiled-hir-schema-v7",
        "format 11, portable-unit schema 16, and compiled-HIR schema 7");
    auto prior_compiled_hir_schema_v8 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v8, 16U, 8U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v8),
        "prior-compiled-hir-schema-v8",
        "format 11, portable-unit schema 16, and compiled-HIR schema 8");
    auto prior_compiled_hir_schema_v9 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v9, 16U, 9U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v9),
        "prior-compiled-hir-schema-v9",
        "format 11, portable-unit schema 16, and compiled-HIR schema 9");
    auto prior_compiled_hir_schema_v10 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v10, 16U, 10U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v10),
        "prior-compiled-hir-schema-v10",
        "format 11, portable-unit schema 16, and compiled-HIR schema 10");
    auto prior_compiled_hir_schema_v11 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v11, 16U, 11U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v11),
        "prior-compiled-hir-schema-v11",
        "format 11, portable-unit schema 16, and compiled-HIR schema 11");
    auto prior_compiled_hir_schema_v12 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v12, 16U, 12U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v12),
        "prior-compiled-hir-schema-v12",
        "format 11, portable-unit schema 16, and compiled-HIR schema 12");
    auto prior_compiled_hir_schema_v13 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v13, 16U, 13U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v13),
        "prior-compiled-hir-schema-v13",
        "format 11, portable-unit schema 16, and compiled-HIR schema 13");
    auto prior_compiled_hir_schema_v14 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v14, 16U, 14U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v14),
        "prior-compiled-hir-schema-v14",
        "format 11, portable-unit schema 16, and compiled-HIR schema 14");
    auto prior_compiled_hir_schema_v15 = encoded.substr(0, 20U);
    store_u32(prior_compiled_hir_schema_v15, 16U, 15U);
    expect_identity_rejection(
        std::move(prior_compiled_hir_schema_v15),
        "prior-compiled-hir-schema-v15",
        "format 11, portable-unit schema 16, and compiled-HIR schema 15");
    auto future_compiled_hir_schema = encoded.substr(0, 20U);
    store_u32(future_compiled_hir_schema, 16U, 17U);
    expect_identity_rejection(
        std::move(future_compiled_hir_schema), "future-compiled-hir-schema",
        "format 11, portable-unit schema 16, and compiled-HIR schema 17");
    expect_metadata_rejection(encoded.substr(0, 19U), "truncated-header");
    auto oversized_root = encoded;
    store_u64(oversized_root, 20U, UINT64_MAX);
    expect_metadata_rejection(std::move(oversized_root), "oversized-root");

    auto vhdl_metadata = metadata;
    vhdl_metadata.language = "vhdl";
    vhdl_metadata.standard = "1993";
    vhdl_metadata.compatibility_profile = "fsim-synopsys-ieee-compat-v2";
    vhdl_metadata.uvm_release = "none";
    vhdl_metadata.sources.front().language = "vhdl";
    vhdl_metadata.sources.front().standard = vhdl_metadata.standard;
    vhdl_metadata.sources.front().compatibility_profile
        = vhdl_metadata.compatibility_profile;
    vhdl_metadata.units.front().language = "vhdl";
    vhdl_metadata.units.front().name_form
        = fsim::library::VhdlIdentifierForm::extended;
    vhdl_metadata.units.front().standard = vhdl_metadata.standard;
    vhdl_metadata.units.front().compatibility_profile
        = vhdl_metadata.compatibility_profile;
    vhdl_metadata.units.resize(1);
    vhdl_metadata.vhdl_package_dependencies = { { "1993", "ieee-1076-standard:1993:fsim-v3",
        "ieee.std_logic_unsigned",
        "synopsys-legacy-ieee:1990-1992:fsim-synopsys-ieee-compat-v2",
        checksum("synopsys-unsigned-source") } };
    vhdl_metadata.compilation_digest = fsim::artifact::compute_object_compilation_digest(vhdl_metadata);
    fsim::diagnostic::Engine vhdl_decode_diagnostics;
    const auto vhdl_encoded
        = fsim::artifact::serialize_object_metadata(vhdl_metadata);
    const auto vhdl_decoded = fsim::artifact::deserialize_object_metadata(
        vhdl_encoded, "vhdl-object", vhdl_decode_diagnostics);
    assert(vhdl_decoded == std::optional { vhdl_metadata });
    assert(vhdl_decoded->units.front().name_form
        == fsim::library::VhdlIdentifierForm::extended);
    auto changed_form = vhdl_metadata;
    changed_form.units.front().name_form
        = fsim::library::VhdlIdentifierForm::basic;
    changed_form.compilation_digest
        = fsim::artifact::compute_object_compilation_digest(changed_form);
    assert(changed_form.compilation_digest != vhdl_metadata.compilation_digest);

    assert(!vhdl_decode_diagnostics.has_error());

    const auto expect_direct_serializer_identity_rejection = [](
        fsim::artifact::ObjectMetadata invalid) {
        invalid.compilation_digest
            = fsim::artifact::compute_object_compilation_digest(invalid);
        bool rejected = false;
        try {
            static_cast<void>(fsim::artifact::serialize_object_metadata(invalid));
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        assert(rejected);
    };
    const auto expect_non_vhdl_form_deserialize_rejection = [](
        fsim::artifact::ObjectMetadata invalid) {
        invalid.compilation_digest
            = fsim::artifact::compute_object_compilation_digest(invalid);
        const auto bytes = fsim::artifact::serialize_object_metadata(invalid);
        fsim::diagnostic::Engine diagnostics;
        assert(!fsim::artifact::deserialize_object_metadata(
            bytes, "invalid-non-vhdl-identifier-form", diagnostics));
        assert(std::ranges::any_of(
            diagnostics.diagnostics(), [](const auto& item) {
                return item.code == "FSIM-ART-0002"
                    && item.message.find(
                        "object unit identifier-form metadata is invalid")
                        != std::string::npos;
            }));
    };
    auto non_vhdl_name_form = metadata;
    non_vhdl_name_form.units.front().name_form
        = fsim::library::VhdlIdentifierForm::basic;
    expect_non_vhdl_form_deserialize_rejection(non_vhdl_name_form);
    auto non_vhdl_primary_form = metadata;
    non_vhdl_primary_form.units.front().primary_name_form
        = fsim::library::VhdlIdentifierForm::basic;
    expect_non_vhdl_form_deserialize_rejection(non_vhdl_primary_form);
    auto mismatched_legacy_schema = metadata;
    mismatched_legacy_schema.format = 8U;
    mismatched_legacy_schema.portable_schema = 14U;
    expect_direct_serializer_identity_rejection(mismatched_legacy_schema);
    auto current_format_old_schema = metadata;
    current_format_old_schema.portable_schema = 15U;
    expect_direct_serializer_identity_rejection(current_format_old_schema);
    auto old_format_current_schema = metadata;
    old_format_current_schema.format = 8U;
    expect_direct_serializer_identity_rejection(old_format_current_schema);
    auto previous_identity = metadata;
    previous_identity.format = 8U;
    previous_identity.portable_schema = 15U;
    expect_direct_serializer_identity_rejection(previous_identity);
    auto future_metadata_format = metadata;
    future_metadata_format.format = fsim::artifact::kObjectFormatVersion + 1U;
    expect_direct_serializer_identity_rejection(future_metadata_format);
    auto stale_compiled_hir_identity = metadata;
    stale_compiled_hir_identity.compiled_hir_schema
        = fsim::library::kCompiledHirSchemaVersion - 1U;
    expect_direct_serializer_identity_rejection(stale_compiled_hir_identity);
    auto invalid_form_bytes = vhdl_encoded;
    store_u32(invalid_form_bytes,
        object_unit_name_form_offset(invalid_form_bytes, 0U), 3U);
    fsim::diagnostic::Engine invalid_form_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        invalid_form_bytes, "invalid-identifier-form", invalid_form_diagnostics));
    assert(std::ranges::any_of(
        invalid_form_diagnostics.diagnostics(), [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0001"
                && diagnostic.message.find(
                    "invalid object VHDL identifier-form value")
                    != std::string::npos;
        }));
    auto stale_vhdl_metadata = vhdl_metadata;
    stale_vhdl_metadata.vhdl_package_dependencies.front().source_digest = checksum("stale-source");
    stale_vhdl_metadata.compilation_digest = fsim::artifact::compute_object_compilation_digest(stale_vhdl_metadata);
    assert(stale_vhdl_metadata.compilation_digest
        != vhdl_metadata.compilation_digest);
    auto inconsistent_digest = metadata;
    inconsistent_digest.compilation_digest.front() = inconsistent_digest.compilation_digest.front() == '0' ? '1' : '0';
    fsim::diagnostic::Engine inconsistent_digest_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(inconsistent_digest),
        "inconsistent-digest", inconsistent_digest_diagnostics));

    auto truncated = encoded;
    truncated.pop_back();
    fsim::diagnostic::Engine truncated_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        truncated, "truncated", truncated_diagnostics));
    auto trailing = encoded;
    trailing.push_back('\0');
    fsim::diagnostic::Engine trailing_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        trailing, "trailing", trailing_diagnostics));
    auto invalid = metadata;
    invalid.sources.front().logical_name = "/producer/child.sv";
    fsim::diagnostic::Engine invalid_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(invalid),
        "invalid", invalid_diagnostics));
    // A source outside the workspace keeps its relative spelling.
    auto outside = metadata;
    outside.sources.front().logical_name = "../shared/child.sv";
    outside.compilation_digest
        = fsim::artifact::compute_object_compilation_digest(outside);
    fsim::diagnostic::Engine outside_diagnostics;
    assert(fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(outside),
        "outside", outside_diagnostics));
#if defined(_WIN32)
    // A source on another drive or share has no relative path and keeps its
    // absolute one.
    for (const auto* name : { "D:/shared/child.sv", "//server/share/child.sv" }) {
        auto elsewhere = metadata;
        elsewhere.sources.front().logical_name = name;
        elsewhere.compilation_digest
            = fsim::artifact::compute_object_compilation_digest(elsewhere);
        fsim::diagnostic::Engine elsewhere_diagnostics;
        assert(fsim::artifact::deserialize_object_metadata(
            fsim::artifact::serialize_object_metadata(elsewhere),
            "elsewhere", elsewhere_diagnostics));
    }
#endif
    // A source with a payload (copied source text) is refused.
    auto carried = metadata;
    carried.sources.front().artifact = "sources/child.sv";
    carried.compilation_digest
        = fsim::artifact::compute_object_compilation_digest(carried);
    fsim::diagnostic::Engine carried_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(carried),
        "carried", carried_diagnostics));
    auto uncovered = metadata;
    uncovered.source_coverage.clear();
    uncovered.compilation_digest
        = fsim::artifact::compute_object_compilation_digest(uncovered);
    fsim::diagnostic::Engine uncovered_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(uncovered),
        "uncovered", uncovered_diagnostics));
    auto invalid_release = metadata;
    invalid_release.uvm_release = "2020.4";
    invalid_release.compilation_digest = fsim::artifact::compute_object_compilation_digest(invalid_release);
    fsim::diagnostic::Engine invalid_release_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(invalid_release),
        "invalid-release", invalid_release_diagnostics));
    auto stale_source_profile = metadata;
    stale_source_profile.sources.front().compatibility_profile
        = "implicit-net";
    stale_source_profile.compilation_digest = fsim::artifact::compute_object_compilation_digest(stale_source_profile);
    fsim::diagnostic::Engine stale_source_profile_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(stale_source_profile),
        "stale-source-profile", stale_source_profile_diagnostics));
    auto omitted_unit_profile = metadata;
    omitted_unit_profile.units.front().compatibility_profile.clear();
    omitted_unit_profile.compilation_digest = fsim::artifact::compute_object_compilation_digest(omitted_unit_profile);
    fsim::diagnostic::Engine omitted_unit_profile_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(omitted_unit_profile),
        "omitted-unit-profile", omitted_unit_profile_diagnostics));
    auto duplicate_source = metadata;
    duplicate_source.sources.push_back(duplicate_source.sources.front());
    duplicate_source.source_coverage.push_back(
        duplicate_source.source_coverage.front());
    duplicate_source.compilation_digest = fsim::artifact::compute_object_compilation_digest(duplicate_source);
    fsim::diagnostic::Engine duplicate_source_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(duplicate_source),
        "duplicate-source", duplicate_source_diagnostics));
    auto legacy_udp_payload = metadata;
    legacy_udp_payload.units.back().artifact = "units/invert.fsimudp";
    legacy_udp_payload.units.back().checksum = checksum("portable-udp");
    legacy_udp_payload.compilation_digest
        = fsim::artifact::compute_object_compilation_digest(
            legacy_udp_payload);
    fsim::diagnostic::Engine legacy_udp_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(legacy_udp_payload),
        "legacy-udp-payload", legacy_udp_diagnostics));
    auto legacy_unit_payload = metadata;
    legacy_unit_payload.units.front().artifact = "units/child.fsimir";
    legacy_unit_payload.units.front().checksum = checksum("portable-unit");
    legacy_unit_payload.compilation_digest
        = fsim::artifact::compute_object_compilation_digest(
            legacy_unit_payload);
    fsim::diagnostic::Engine legacy_unit_diagnostics;
    assert(!fsim::artifact::deserialize_object_metadata(
        fsim::artifact::serialize_object_metadata(legacy_unit_payload),
        "legacy-unit-payload", legacy_unit_diagnostics));

    const auto directory = std::filesystem::temp_directory_path()
        / ("fsim-object-artifact-test-"
            + std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    const auto object = directory / "child.fsimobj";
    const std::vector<fsim::library::PortablePayload> payloads {
        { metadata.compiled_hir_artifact, compiled_hir_bytes }
    };
    auto stale_publication_metadata = metadata;
    stale_publication_metadata.format = 9U;
    stale_publication_metadata.portable_schema = 15U;
    for (auto& unit : stale_publication_metadata.units) {
        unit.name_form = fsim::library::VhdlIdentifierForm::unknown;
        unit.primary_name_form = fsim::library::VhdlIdentifierForm::unknown;
    }
    stale_publication_metadata.compilation_digest
        = fsim::artifact::compute_object_compilation_digest(
            stale_publication_metadata);
    const auto stale_publication = directory / "stale-publication.fsimobj";
    fsim::diagnostic::Engine stale_publication_diagnostics;
    assert(!fsim::artifact::publish_object(
        stale_publication, stale_publication_metadata, payloads,
        stale_publication_diagnostics));
    assert(stale_publication_diagnostics.has_error());
    assert(std::ranges::any_of(
        stale_publication_diagnostics.diagnostics(), [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0001"
                && diagnostic.message.find(".fsimobj publication")
                    != std::string::npos;
        }));
    assert(!std::filesystem::exists(stale_publication));
    // A source payload is not part of an object's payload set.
    auto with_source = payloads;
    with_source.push_back({ "sources/child.sv", source_bytes });
    fsim::diagnostic::Engine with_source_diagnostics;
    assert(!fsim::artifact::publish_object(
        object, metadata, with_source, with_source_diagnostics));
    assert(!std::filesystem::exists(object));

    fsim::diagnostic::Engine publish_diagnostics;
    assert(fsim::artifact::publish_object(
        object, metadata, payloads, publish_diagnostics));
    assert(!publish_diagnostics.has_error());
    // One writable file and no temporary files beside it.
    assert(std::filesystem::is_regular_file(object));
    assert((std::filesystem::status(object).permissions()
               & std::filesystem::perms::owner_write)
        != std::filesystem::perms::none);
    assert(std::distance(std::filesystem::directory_iterator { directory },
               std::filesystem::directory_iterator { }) == 1);
    fsim::diagnostic::Engine load_diagnostics;
    assert(fsim::artifact::load_object_metadata(object, load_diagnostics)
        == metadata);
    assert(!load_diagnostics.has_error());
    {
        fsim::diagnostic::Engine payload_diagnostics;
        assert(fsim::artifact::read_object_payload(object,
                   metadata.compiled_hir_artifact, metadata.compiled_hir_checksum,
                   1024U, payload_diagnostics)
            == compiled_hir_bytes);
        fsim::diagnostic::Engine wrong_checksum_diagnostics;
        assert(!fsim::artifact::read_object_payload(object,
            metadata.compiled_hir_artifact, checksum("other"), 1024U,
            wrong_checksum_diagnostics));
        fsim::diagnostic::Engine budget_diagnostics;
        assert(!fsim::artifact::read_object_payload(object,
            metadata.compiled_hir_artifact, metadata.compiled_hir_checksum,
            compiled_hir_bytes.size() - 1U, budget_diagnostics));
    }
    // The source text is not stored anywhere in the object file.
    {
        std::ifstream input(object, std::ios::binary);
        const std::string bytes { std::istreambuf_iterator<char> { input },
            std::istreambuf_iterator<char> { } };
        assert(bytes.find(source_bytes) == std::string::npos);
    }

    // Publishing again replaces the object in place.
    auto replacement = metadata;
    replacement.defines = { "WIDTH=16" };
    replacement.compilation_digest
        = fsim::artifact::compute_object_compilation_digest(replacement);
    fsim::diagnostic::Engine overwrite_diagnostics;
    assert(fsim::artifact::publish_object(
        object, replacement, payloads, overwrite_diagnostics));
    fsim::diagnostic::Engine replaced_diagnostics;
    assert(fsim::artifact::load_object_metadata(
        object, replaced_diagnostics) == replacement);

    auto mismatched_payloads = payloads;
    mismatched_payloads.front().bytes.push_back('x');
    const auto mismatch = directory / "mismatch.fsimobj";
    fsim::diagnostic::Engine mismatch_diagnostics;
    assert(!fsim::artifact::publish_object(
        mismatch, metadata, mismatched_payloads, mismatch_diagnostics));
    assert(!std::filesystem::exists(mismatch));

    std::error_code cleanup_error;
    std::filesystem::remove_all(directory, cleanup_error);
    assert(!cleanup_error);
  return 0;
}
