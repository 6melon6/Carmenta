#pragma once
#include <cstdint>

// Only a matching command reply AND start-file event can accept media events.
struct PlaybackState {
    using Id = std::int64_t;
    using Serial = std::uint64_t;
    enum Phase { Empty, Opening, Playing, Paused, Ended, Failed };
    Phase phase = Empty;
    Serial generation = 0;
    Id wanted = -1, started = -1;
    bool software = false, loaded = false;
    Serial begin(bool sw) {
        phase = Opening;
        loaded = false;
        software = sw;
        wanted = -1;
        return ++generation;
    }
    void stop() { begin(false); phase = Empty; }
    void reply(Serial serial, Id id) { if (serial == generation) wanted = id; }
    bool accepts(Id id) const { return id >= 0 && wanted == id && started == id && phase != Empty && phase != Failed; }
    bool active() const { return accepts(started); }
    bool ready(Serial serial) const { return generation == serial && active() && loaded; }
    bool end(Id entry, bool error) {
        if (!accepts(entry)) return false;
        phase = error ? Failed : Ended;
        loaded = false;
        wanted = -1;
        return true;
    }
};
