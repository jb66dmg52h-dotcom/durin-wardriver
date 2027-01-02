#pragma once

#include "trip_summary.h"
#include <esp_crc.h>
#include <stdint.h>
#include <string.h>

namespace triplog {

// Four recent trips, with two alternating checkpoints per slot. Internal trip
// numbers order the ring without storing a clock, route or device identifier.
class Archive {
    static constexpr size_t capacity = 4;
    struct Record {
        Summary values;
        uint64_t id = 0;
        uint32_t sequence = 0;
        uint8_t side = 1;  // First write goes to A.
    };

    // Little-endian, independent of struct layout. Bytes 0..5 identify the
    // format, 6 flags, 7 reserved, 8 trip number, 16 checkpoint, 20..59
    // aggregate counters, 60 CRC-32 over all preceding bytes.
    struct Frame {
        static constexpr uint8_t header[] = {'D', 'T', 'R', 'P', 1, 64};
        static constexpr uint32_t Summary::*fields[] = {
            &Summary::seconds, &Summary::meters, &Summary::ap, &Summary::bt,
            &Summary::nodes, &Summary::mesh, &Summary::duplicates,
            &Summary::rows, &Summary::gpsRows, &Summary::files
        };
        uint8_t bytes[64] = {};

        void put(size_t pos, uint64_t value, size_t length = 4) {
            for (size_t i = 0; i < length; ++i, value >>= 8)
                bytes[pos + i] = uint8_t(value);
        }
        uint64_t get(size_t pos, size_t length = 4) const {
            uint64_t value = 0;
            while (length)
                value = (value << 8) | bytes[pos + --length];
            return value;
        }
        void encode(const Record &record) {
            memcpy(bytes, header, sizeof(header));
            const auto &s = record.values;
            bytes[6] = uint8_t(s.writeError) | (uint8_t(s.complete) << 1);
            put(8, record.id, 8);
            put(16, record.sequence);
            size_t pos = 20;
            for (auto field : fields) {
                put(pos, s.*field);
                pos += 4;
            }
            put(60, esp_crc32_le(0, bytes, 60));
        }
        bool decode(size_t slot, Record &record) const {
            record.id = get(8, 8);
            record.sequence = uint32_t(get(16));
            auto &s = record.values;
            s.writeError = bytes[6] & 1;
            s.complete = bytes[6] & 2;
            size_t pos = 20;
            for (auto field : fields) {
                s.*field = uint32_t(get(pos));
                pos += 4;
            }
            return !bytes[7] && bytes[6] <= 3 && record.id && (record.id - 1) % capacity == slot &&
                   record.sequence && !(record.sequence == 1 && s.complete) && s.gpsRows <= s.rows;
        }
    };

    Record slots_[capacity];
    uint8_t order_[capacity] = {};
    size_t count_ = 0;
    bool active_ = false, damaged_ = false, blocked_ = false;

    struct Path {
        char name[13] = "/DURIN0A.TRP";
        Path(size_t slot, uint8_t side) {
            name[6] += char(slot);
            name[7] += char(side);
        }
    };

    enum class Read { Missing, Torn, Unsafe, Valid };

    template <class Card>
    static Read read(Card &card, size_t slot, uint8_t side, Record &out) {
        const Path path(slot, side);
        if (!card.exists(path.name)) return Read::Missing;
        auto file = card.open(path.name, "r");
        if (!file) return Read::Unsafe;
        Frame data;
        size_t n = file.size();
        bool readAll = n <= sizeof(data.bytes) && (!n || file.read(data.bytes, n) == n);
        file.close();
        if (!readAll || memcmp(data.bytes, Frame::header,
                               n < sizeof(Frame::header) ? n : sizeof(Frame::header)))
            return Read::Unsafe;
        if (n != sizeof(data.bytes) || data.get(60) != esp_crc32_le(0, data.bytes, 60))
            return Read::Torn;
        out.side = side;
        return data.decode(slot, out) ? Read::Valid : Read::Unsafe;
    }

    // Two readable copies must represent consecutive checkpoints, or the
    // first checkpoint after ring rollover beside the previous trip.
    void conflict() { blocked_ = damaged_ = true; }

    template <class Card>
    void inspect(Card &card, size_t slot) {
        Record a, b;
        const auto first = read(card, slot, 0, a);
        const auto second = read(card, slot, 1, b);
        if (first == Read::Unsafe || second == Read::Unsafe) conflict();
        if (first == Read::Torn || second == Read::Torn) damaged_ = true;
        auto &current = slots_[slot];
        if (first == Read::Valid && second == Read::Valid) {
            if (a.id < b.id || (a.id == b.id && a.sequence < b.sequence)) {
                Record tmp = a;
                a = b;
                b = tmp;
            }
            if (a.id == b.id ? (a.sequence - b.sequence != 1 || b.values.complete)
                             : (a.id - b.id != capacity || a.sequence != 1)) {
                conflict();
                return;
            }
            current = a;
        } else if (first == Read::Valid || second == Read::Valid) {
            current = first == Read::Valid ? a : b;
            if (current.sequence > 1) damaged_ = true;
        } else if (first == Read::Torn && second == Read::Torn) {
            conflict();
        } else if (second == Read::Torn) {
            current.side = 0;
        }
    }

    void index() {
        count_ = 0;
        for (uint8_t slot = 0; slot < capacity; ++slot) {
            if (!slots_[slot].id) continue;
            size_t pos = count_++;
            while (pos && slots_[order_[pos - 1]].id < slots_[slot].id) {
                order_[pos] = order_[pos - 1];
                --pos;
            }
            order_[pos] = slot;
        }
        if (count_ && slots_[order_[0]].id - slots_[order_[count_ - 1]].id >= capacity)
            conflict();
    }

    static bool same(const Record &a, const Record &b) {
        Frame left, right;
        left.encode(a);
        right.encode(b);
        return a.side == b.side && !memcmp(left.bytes, right.bytes, sizeof(left.bytes));
    }

    template <class Card>
    static bool write(Card &card, size_t slot, const Record &next) {
        Frame data;
        data.encode(next);
        const Path path(slot, next.side);
        auto file = card.open(path.name, "w");
        if (!file) return false;
        size_t n = file.write(data.bytes, sizeof(data.bytes));
        file.close();
        Record verified;
        return n == sizeof(data.bytes) && read(card, slot, next.side, verified) == Read::Valid &&
               same(verified, next);
    }

    bool fail() {
        damaged_ = true;
        active_ = false;
        return false;
    }

public:
    size_t count() const { return count_; }
    const Summary &at(size_t age) const {
        static const Summary empty{};
        return age < count_ ? slots_[order_[age]].values : empty;
    }
    bool damaged() const { return damaged_; }

    template <class Card>
    void load(Card &card) {
        *this = Archive{};
        for (size_t slot = 0; slot < capacity; ++slot)
            inspect(card, slot);
        index();
    }

    template <class Card>
    bool begin(Card &card, const Summary &initial) {
        // Stage the new session separately so a failed mount or first write
        // cannot discard the last verified summaries from RAM.
        Archive disk;
        disk.load(card);
        // A transient directory lookup failure must not rewind the ring and
        // replace a previously verified copy. A remount resets this baseline.
        for (size_t i = 0; i < capacity; ++i)
            if (slots_[i].id && !same(slots_[i], disk.slots_[i])) return fail();
        uint64_t latest = disk.count_ ? disk.slots_[disk.order_[0]].id : 0;
        if (disk.blocked_ || latest == UINT64_MAX || initial.gpsRows > initial.rows)
            return fail();
        size_t slot = latest % capacity;
        Record next{initial, latest + 1, 1, uint8_t(disk.slots_[slot].side ^ 1)};
        next.values.complete = false;
        if (!write(card, slot, next)) return fail();
        disk.slots_[slot] = next;
        disk.index();
        disk.active_ = true;
        *this = disk;
        return true;
    }

    template <class Card>
    bool save(Card &card, const Summary &s) {
        if (!active_) return false;
        const size_t slot = order_[0];
        auto &current = slots_[slot];
        // Recheck the pair before truncating either file. Refuse changed
        // media, hidden previous writes and any ambiguity about the winner.
        Archive disk;
        disk.inspect(card, slot);
        if (disk.blocked_ || !same(current, disk.slots_[slot]) ||
            current.sequence == UINT32_MAX || s.gpsRows > s.rows)
            return fail();
        Record next{s, current.id, current.sequence + 1, uint8_t(current.side ^ 1)};
        if (!write(card, slot, next)) return fail();
        current = next;
        active_ = !s.complete;
        damaged_ |= disk.damaged_;
        return true;
    }
};

} // namespace triplog
