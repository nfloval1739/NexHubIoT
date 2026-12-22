// Offline history (PROTOCOL.md §5): while the server cannot be reached, keep a
// timestamped copy of the number and on/off values; send them, oldest first,
// once a server that lists "history" answers again.
#include "NexHubIoT.h"

#include <math.h>

void NexHubIoT::setHistoryInterval(uint32_t intervalMs) {
  _historyIntervalMs = (intervalMs > 0 && intervalMs < 10000) ? 10000 : intervalMs;
}

void NexHubIoT::_snapshotHistory(uint32_t now) {
  if (_historyIntervalMs == 0 || _stateCount == 0) return;
  uint32_t unixNow = _unixTime();
  if (unixNow == 0) return;  // a reading without a real date would land in 1970
  if (_lastSnapshotMs != 0 && (now - _lastSnapshotMs) < _historyIntervalMs) return;

  HistoryEntry entry;
  entry.t = unixNow;
  for (uint8_t i = 0; i < _stateCount; i++) {
    const StateSlot& s = _state[i];
    if (s.kind == ValueKind::NUMBER) {
      float value = static_cast<float>(s.numVal);
      if (!isfinite(value)) continue;  // no reading this time
      entry.present |= (1UL << i);
      entry.values[i] = value;
    } else if (s.kind == ValueKind::BOOL) {
      entry.present |= (1UL << i);
      entry.isBool |= (1UL << i);
      if (s.boolVal) entry.boolBits |= (1UL << i);
      entry.values[i] = 0.0f;
    }
  }
  _lastSnapshotMs = now ? now : 1;
  if (entry.present == 0) return;

  uint8_t slot = (_historyHead + _historyCount) % NEXHUB_IOT_HISTORY_SIZE;
  if (_historyCount == NEXHUB_IOT_HISTORY_SIZE) {
    slot = _historyHead;  // full: the newest replaces the oldest
    _historyHead = (_historyHead + 1) % NEXHUB_IOT_HISTORY_SIZE;
  } else {
    _historyCount++;
  }
  _history[slot] = entry;
  _log("Saved a reading for later (" + String(_historyCount) + " waiting)");
}

// Adds as many of the oldest entries as fit in `budget` bytes. Returns how many.
uint8_t NexHubIoT::_addHistory(JsonDocument& doc, size_t budget) {
  // The rest of the request is too big this time (many acks, long texts): send
  // no history now, but keep it for a later request.
  if (measureJson(doc) + 16 > budget) return 0;

  JsonArray arr = doc["history"].to<JsonArray>();
  uint8_t added = 0;
  uint8_t limit = _historyBatch < 20 ? _historyBatch : 20;  // the protocol allows 20 per request
  for (uint8_t n = 0; n < _historyCount && added < limit; n++) {
    const HistoryEntry& e = _history[(_historyHead + n) % NEXHUB_IOT_HISTORY_SIZE];
    JsonObject item = arr.add<JsonObject>();
    item["t"] = e.t;
    JsonObject st = item["state"].to<JsonObject>();
    for (uint8_t i = 0; i < _stateCount; i++) {
      if (!(e.present & (1UL << i))) continue;
      if (e.isBool & (1UL << i)) {
        st[_state[i].key] = (e.boolBits & (1UL << i)) != 0;
      } else {
        st[_state[i].key] = e.values[i];
      }
    }
    if (measureJson(doc) > budget) {
      arr.remove(arr.size() - 1);
      break;
    }
    added++;
  }
  if (added == 0) {
    doc.remove("history");
    // Without acks the request is as small as it gets, so a reading that does not
    // fit now never will: drop it instead of retrying it for ever. With acks on
    // board, keep it and try again once they are delivered.
    if (_historyCount > 0 && _ackCount == 0) {
      _log("Saved reading too large for the server's max_body; dropping it");
      _dropHistory(1);
    }
  }
  return added;
}

void NexHubIoT::_dropHistory(uint8_t count) {
  if (count >= _historyCount) {
    _historyHead = 0;
    _historyCount = 0;
    return;
  }
  _historyHead = (_historyHead + count) % NEXHUB_IOT_HISTORY_SIZE;
  _historyCount -= count;
}
