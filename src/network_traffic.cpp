#include "network_traffic.hpp"

#include <algorithm>

namespace plainroot::panel {
namespace {
std::optional<TransferRates> rates(const system_info::NetworkSnapshot &previous,
                                   const system_info::NetworkSnapshot &current) {
  if (current.timestamp_monotonic_ns <= previous.timestamp_monotonic_ns) return {};
  const double seconds = (current.timestamp_monotonic_ns - previous.timestamp_monotonic_ns) * 1e-9;
  TransferRates total;
  bool has_link = false;
  bool measured = false;
  for (const auto &link : current.interfaces) {
    if (link.name == "lo") continue;
    has_link = true;
    const auto old = std::ranges::find_if(previous.interfaces, [&](const auto &entry) {
      return entry.interface_index == link.interface_index && entry.name == link.name;
    });
    if (old == previous.interfaces.end() || old->receive_bytes > link.receive_bytes ||
        old->transmit_bytes > link.transmit_bytes) continue;
    measured = true;
    total.download += (link.receive_bytes - old->receive_bytes) / (seconds * 1'000'000);
    total.upload += (link.transmit_bytes - old->transmit_bytes) / (seconds * 1'000'000);
  }
  if (has_link && !measured) return {};
  return total;
}
} // namespace

bool NetworkTraffic::update(std::optional<system_info::NetworkSnapshot> snapshot) {
  const auto next = snapshot && previous_ ? rates(*previous_, *snapshot) : std::nullopt;
  previous_ = std::move(snapshot);
  if (std::ranges::all_of(history_, [&](const auto &sample) { return sample == next; })) return false;
  std::rotate(history_.begin(), history_.begin() + 1, history_.end());
  history_.back() = next;
  return true;
}

} // namespace plainroot::panel
