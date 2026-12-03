#pragma once

#include <WeaselUI.h>
#include <rime_api.h>

#include <string_view>

namespace weasel {
inline std::wstring WidenRimeText(std::string_view text) {
  if (text.empty())
    return {};
  const auto size = static_cast<int>(text.size());
  std::wstring result(
      MultiByteToWideChar(CP_UTF8, 0, text.data(), size, nullptr, 0), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), size, result.data(),
                      static_cast<int>(result.size()));
  return result;
}

// Rime owns the source buffers. The projected page owns unescaped text and
// preserves the order used by select_candidate_on_current_page.
inline CandidateInfo ProjectRimeCandidates(const RimeContext& source) {
  CandidateInfo page;
  const auto& menu = source.menu;
  page.highlighted = menu.highlighted_candidate_index;
  page.currentPage = menu.page_no;
  page.is_last_page = menu.is_last_page;
  const std::string_view keys = menu.select_keys ? menu.select_keys : "";
  for (int i = 0; i < menu.num_candidates; ++i) {
    const auto& item = menu.candidates[i];
    page.candies.emplace_back(WidenRimeText(item.text));
    page.comments.emplace_back(item.comment ? WidenRimeText(item.comment)
                                            : L"");
    if (RIME_STRUCT_HAS_MEMBER(source, source.select_labels) &&
        source.select_labels && source.select_labels[i]) {
      page.labels.emplace_back(WidenRimeText(source.select_labels[i]));
    } else if (static_cast<size_t>(i) < keys.size()) {
      page.labels.emplace_back(WidenRimeText(keys.substr(i, 1)));
    } else {
      page.labels.emplace_back(std::to_wstring((i + 1) % 10));
    }
  }
  return page;
}

inline Context ProjectRimeContext(const RimeContext& source) {
  Context result;
  const auto& composition = source.composition;
  if (composition.length && composition.preedit) {
    const std::string_view preedit(composition.preedit);
    result.preedit.str = WidenRimeText(preedit);
    if (composition.sel_start < composition.sel_end) {
      const auto offset = [&](int bytes) {
        return MultiByteToWideChar(CP_UTF8, 0, preedit.data(), bytes, nullptr,
                                   0);
      };
      result.preedit.attributes.emplace_back(offset(composition.sel_start),
                                             offset(composition.sel_end),
                                             HIGHLIGHTED);
    }
  }
  result.cinfo = ProjectRimeCandidates(source);
  return result;
}
}  // namespace weasel
