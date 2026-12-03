#pragma once

#include "StandardLayout.h"

namespace weasel {
class HorizontalLayout : public StandardLayout {
 public:
  HorizontalLayout(const UIStyle& style,
                   const Context& context,
                   const Status& status,
                   an<D2D>& pD2D,
                   bool bounded)
      : StandardLayout(style, context, status, pD2D), _bounded(bounded) {}
  void DoLayout() override;

 private:
  bool _bounded;
};
};  // namespace weasel
