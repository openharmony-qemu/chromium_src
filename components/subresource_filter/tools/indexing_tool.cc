// Copyright 2018 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "components/subresource_filter/tools/indexing_tool.h"

#include <utility>

#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/numerics/safe_conversions.h"
#include "base/rand_util.h"
#include "base/strings/stringprintf.h"
#include "components/subresource_filter/core/common/copying_file_stream.h"
#include "components/subresource_filter/core/common/indexed_ruleset.h"
#include "components/subresource_filter/core/common/unindexed_ruleset.h"
#include "components/url_pattern_index/proto/rules.pb.h"

#if BUILDFLAG(ARKWEB_ADBLOCK)
#include "base/logging.h"
#endif

namespace subresource_filter {

bool IndexAndWriteRuleset(const base::FilePath& unindexed_path,
                          const base::FilePath& indexed_path,
                          int* out_checksum,
                          std::optional<uint64_t> ruleset_id) {
  if (!base::PathExists(unindexed_path) ||
      !base::DirectoryExists(indexed_path.DirName())) {
    return false;
  }

  base::File unindexed_file(base::MakeAbsoluteFilePath(unindexed_path),
                            base::File::FLAG_OPEN | base::File::FLAG_READ);

  #if BUILDFLAG(ARKWEB_ADBLOCK)
  subresource_filter::ArkWebRulesetIndexerExt indexer;
#else
  subresource_filter::RulesetIndexer indexer(
      ruleset_id.value_or(base::RandUint64()));
#endif

  CopyingFileInputStream copying_stream(std::move(unindexed_file));
  google::protobuf::io::CopyingInputStreamAdaptor zero_copy_stream_adaptor(
      &copying_stream, 4096 /* buffer_size */);
  UnindexedRulesetReader reader(&zero_copy_stream_adaptor);

#if BUILDFLAG(ARKWEB_ADBLOCK)
  size_t num_supported_url_rules = 0;
  size_t num_supported_css_rules = 0;
  size_t num_unsupported_rules = 0;
  size_t num_unsupported_css_rules = 0;
#endif

  url_pattern_index::proto::FilteringRules ruleset_chunk;

  while (reader.ReadNextChunk(&ruleset_chunk)) {
    for (const auto& rule : ruleset_chunk.url_rules()) {
#if BUILDFLAG(ARKWEB_ADBLOCK)
      if (!indexer.AddUrlRule(rule)) {
        ++num_unsupported_rules;
      } else {
        ++num_supported_url_rules;
      }
#else
      indexer.AddUrlRule(rule);
#endif
    }
    for (const auto& rule : ruleset_chunk.style_rules()) {
      indexer.AddStyleRuleFromProto(rule);
    }
#if BUILDFLAG(ARKWEB_ADBLOCK)
    for (const auto& rule : ruleset_chunk.style_rules()) {
      if (!indexer.AddCssRule(rule)) {
        ++num_unsupported_css_rules;
      } else {
        ++num_supported_css_rules;
      }
    }
#endif
  }

  indexer.Finish();

  base::WriteFile(indexed_path, indexer.data());

#if BUILDFLAG(ARKWEB_ADBLOCK)
  LOG(INFO) << "[AdBlock]reader.num bytes read=" << reader.num_bytes_read()
            << ",num unsupported url rules=" << num_unsupported_rules
            << "num unsupported_css_rules=" << num_unsupported_css_rules
            << "num supported_url rules=" << num_supported_url_rules
            << ", num_supported_css_rules=" << num_supported_css_rules;
#endif

  if (out_checksum) {
    *out_checksum = indexer.GetChecksum();
  }

  return true;
}

void WriteVersionMetadata(const base::FilePath& path,
                          const std::string& content_version,
                          int checksum) {
  static constexpr char kVersionFormat[] = R"({
  "subresource_filter": {
    "ruleset_version": {
      "content": "%s",
      "format": %d,
      "checksum": %d
    }
  }
})";
  std::string version = base::StringPrintf(
      kVersionFormat, content_version.c_str(),
      subresource_filter::RulesetIndexer::kIndexedFormatVersion, checksum);
  base::WriteFile(path, version);
}

}  // namespace subresource_filter
