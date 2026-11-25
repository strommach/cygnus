#include "fuzzy.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <unordered_map>

namespace cygnus {

namespace {

std::string to_lower(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return out;
}

bool is_boundary(char c) noexcept {
    return c == '_' || c == ':' || c == '/' || c == '-' || c == ' ';
}

// Optimal String Alignment (restricted Damerau-Levenshtein) distance with early-exit band.
int damerau_levenshtein(std::string_view a, std::string_view b, int max_dist) {
    const size_t n = a.size();
    const size_t m = b.size();
    if (n == 0) return static_cast<int>(m);
    if (m == 0) return static_cast<int>(n);

    const int len_diff = static_cast<int>(n > m ? n - m : m - n);
    if (len_diff > max_dist) return max_dist + 1;

    std::vector<int> prev2(m + 1, 0);
    std::vector<int> prev1(m + 1, 0);
    std::vector<int> curr(m + 1, 0);

    for (size_t j = 0; j <= m; ++j) prev1[j] = static_cast<int>(j);

    for (size_t i = 1; i <= n; ++i) {
        curr[0] = static_cast<int>(i);
        int row_min = curr[0];

        for (size_t j = 1; j <= m; ++j) {
            int cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            int del_cost = prev1[j] + 1;
            int ins_cost = curr[j - 1] + 1;
            int sub_cost = prev1[j - 1] + cost;
            int best = std::min({del_cost, ins_cost, sub_cost});

            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                best = std::min(best, prev2[j - 2] + 1);
            }

            curr[j] = best;
            if (best < row_min) row_min = best;
        }

        if (row_min > max_dist) return max_dist + 1;

        prev2.swap(prev1);
        prev1.swap(curr);
    }

    return prev1[m];
}

// Subsequence match favoring word boundaries and consecutive runs.
double subsequence_score(std::string_view q, std::string_view c) {
    if (q.empty() || q.size() > c.size()) return 0.0;

    size_t qi = 0;
    size_t last_match = std::string::npos;
    int consecutive = 0;
    int boundary_hits = 0;
    int total_gap = 0;

    for (size_t ci = 0; ci < c.size() && qi < q.size(); ++ci) {
        if (c[ci] == q[qi]) {
            if (ci == 0 || is_boundary(c[ci - 1])) {
                ++boundary_hits;
            }
            if (last_match != std::string::npos) {
                if (ci == last_match + 1) {
                    ++consecutive;
                } else {
                    total_gap += static_cast<int>(ci - last_match - 1);
                }
            }
            last_match = ci;
            ++qi;
        }
    }

    if (qi != q.size()) return 0.0;

    double coverage = static_cast<double>(q.size()) / static_cast<double>(c.size());
    double boundary_ratio = static_cast<double>(boundary_hits) / static_cast<double>(q.size());
    double consec_ratio = q.size() > 1
        ? static_cast<double>(consecutive) / static_cast<double>(q.size() - 1)
        : 1.0;
    double gap_penalty = std::min(15.0, static_cast<double>(total_gap) * 0.7);

    double score = 42.0 + 18.0 * coverage + 14.0 * boundary_ratio + 10.0 * consec_ratio - gap_penalty;
    return std::clamp(score, 0.0, 78.0);
}

double score_normalized(std::string_view q, std::string_view c) {
    if (q.empty() || c.empty()) return 0.0;

    // 1. Exact match
    if (q == c) return 100.0;

    double best = 0.0;

    // 2. Prefix match
    if (c.size() > q.size() && c.compare(0, q.size(), q) == 0) {
        double ratio = static_cast<double>(q.size()) / static_cast<double>(c.size());
        best = std::max(best, 88.0 + 10.0 * ratio);
    }

    // 3. Substring match
    if (auto pos = c.find(q); pos != std::string_view::npos) {
        double ratio = static_cast<double>(q.size()) / static_cast<double>(c.size());
        double boundary_bonus = (pos == 0 || is_boundary(c[pos - 1])) ? 6.0 : 0.0;
        best = std::max(best, 70.0 + 10.0 * ratio + boundary_bonus);
    }

    // 4. Subsequence match (for queries of length >= 2)
    if (q.size() >= 2) {
        best = std::max(best, subsequence_score(q, c));
    }

    // 5. Damerau-Levenshtein typo tolerance (for queries of length >= 3)
    if (q.size() >= 3) {
        int max_dist = std::clamp(static_cast<int>(q.size()) / 3 + 1, 1, 3);
        int dist = damerau_levenshtein(q, c, max_dist);
        if (dist <= max_dist) {
            double max_len = static_cast<double>(std::max(q.size(), c.size()));
            double edit_score = 86.0 * (1.0 - static_cast<double>(dist) / max_len);
            best = std::max(best, edit_score);
        }
    }

    return best;
}

} // namespace

double fuzzy_score(std::string_view query, std::string_view candidate) {
    if (query.empty() || candidate.empty()) return 0.0;

    std::string q = to_lower(query);
    std::string c = to_lower(candidate);

    double score = score_normalized(q, c);

    // Also match against unqualified C++ name (strip leading "std::" or "std::ranges::")
    if (c.rfind("std::", 0) == 0 && q.rfind("std::", 0) != 0) {
        std::string_view unqual(c.data() + 5, c.size() - 5);
        // Slight -0.5 tiebreaker so exact "std::..." query still prefers exact match
        score = std::max(score, score_normalized(q, unqual) - 0.5);
    }

    return std::max(0.0, score);
}

std::vector<SearchHit> fuzzy_rank(std::string_view query,
                                  const std::vector<SymbolEntry>& entries,
                                  int limit,
                                  double min_score) {
    if (query.empty() || limit <= 0) return {};

    std::vector<SearchHit> hits;
    hits.reserve(64);

    for (const auto& entry : entries) {
        double s = fuzzy_score(query, entry.name);
        if (s >= min_score) {
            SearchHit hit;
            hit.id      = entry.id;
            hit.name    = entry.name;
            hit.source  = entry.source;
            hit.header  = entry.header;
            hit.summary = entry.summary;
            hit.score   = s;
            hits.push_back(std::move(hit));
        }
    }

    std::sort(hits.begin(), hits.end(), [](const SearchHit& a, const SearchHit& b) {
        if (std::abs(a.score - b.score) > 1e-6) return a.score > b.score;
        if (a.name.size() != b.name.size()) return a.name.size() < b.name.size();
        return a.name < b.name;
    });

    if (static_cast<int>(hits.size()) > limit) {
        hits.resize(static_cast<size_t>(limit));
    }
    return hits;
}

std::vector<SearchHit> merge_search_results(const std::vector<SearchHit>& fts_hits,
                                            const std::vector<SearchHit>& fuzzy_hits,
                                            int limit) {
    if (limit <= 0) return {};

    // Normalize FTS BM25 scores into [0, 85] relative to best FTS hit so they blend cleanly with fuzzy [0, 100].
    double max_fts = 0.0;
    for (const auto& h : fts_hits) {
        if (h.score > max_fts) max_fts = h.score;
    }

    std::unordered_map<int64_t, SearchHit> merged;
    merged.reserve(fts_hits.size() + fuzzy_hits.size());

    for (const auto& h : fts_hits) {
        SearchHit copy = h;
        copy.score = (max_fts > 0.0) ? (82.0 * (h.score / max_fts)) : 50.0;
        merged[copy.id] = std::move(copy);
    }

    for (const auto& h : fuzzy_hits) {
        auto it = merged.find(h.id);
        if (it == merged.end()) {
            merged[h.id] = h;
        } else {
            // Boost symbols matched by both FTS5 and fuzzy name search
            it->second.score = std::max(it->second.score, h.score) + 12.0;
        }
    }

    std::vector<SearchHit> out;
    out.reserve(merged.size());
    for (auto& [id, hit] : merged) {
        out.push_back(std::move(hit));
    }

    std::sort(out.begin(), out.end(), [](const SearchHit& a, const SearchHit& b) {
        if (std::abs(a.score - b.score) > 1e-6) return a.score > b.score;
        return a.name < b.name;
    });

    if (static_cast<int>(out.size()) > limit) {
        out.resize(static_cast<size_t>(limit));
    }
    return out;
}

} // namespace cygnus
