#pragma once

#include "model.hpp"

#include <string_view>
#include <vector>

namespace cygnus {

// Computes a fuzzy similarity score in [0.0, 100.0] between query and candidate.
// Combines exact/prefix/substring, word-boundary subsequence, and Damerau-Levenshtein distance.
double fuzzy_score(std::string_view query, std::string_view candidate);

// Ranks symbol entries by fuzzy match against query, returning up to `limit` hits >= `min_score`.
std::vector<SearchHit> fuzzy_rank(std::string_view query,
                                  const std::vector<SymbolEntry>& entries,
                                  int limit = 10,
                                  double min_score = 45.0);

// Merges FTS5 apropos results with fuzzy name-match results, deduplicating by symbol id.
std::vector<SearchHit> merge_search_results(const std::vector<SearchHit>& fts_hits,
                                            const std::vector<SearchHit>& fuzzy_hits,
                                            int limit = 20);

} // namespace cygnus
