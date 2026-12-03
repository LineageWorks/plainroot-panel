#pragma once

#include <plainroot/system_info/system_info.hpp>

#include <array>
#include <optional>

namespace plainroot::panel {

struct TransferRates {
  double download = 0;
  double upload = 0;
  bool operator==(const TransferRates &) const = default;
};

class NetworkTraffic final {
 public:
  using History = std::array<std::optional<TransferRates>, 30>;
  const History &history() const { return history_; }
  bool update(std::optional<system_info::NetworkSnapshot> snapshot);

 private:
  std::optional<system_info::NetworkSnapshot> previous_;
  History history_{};
};

} // namespace plainroot::panel
