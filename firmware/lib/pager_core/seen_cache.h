// Список уже побачених пакетів (адреса відправника + ID): не дає пакету ходити колами
// і відкидає повтор перехопленого запису (replay), поки ID не випав із буфера.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace pager {

class SeenCache {
public:
    static constexpr size_t SIZE = 256;

    bool contains(uint16_t src, uint32_t id) const {
        for (size_t i = 0; i < count_; ++i)
            if (e_[i].src == src && e_[i].id == id) return true;
        return false;
    }
    void insert(uint16_t src, uint32_t id) {
        e_[head_] = {src, id};
        head_ = (head_ + 1) % SIZE;
        if (count_ < SIZE) ++count_;
    }
    // true — пакет новий (і тепер записаний), false — уже був.
    bool checkAndInsert(uint16_t src, uint32_t id) {
        if (contains(src, id)) return false;
        insert(src, id);
        return true;
    }

private:
    struct Entry {
        uint16_t src;
        uint32_t id;
    };
    Entry e_[SIZE] = {};
    size_t head_ = 0;
    size_t count_ = 0;
};

}  // namespace pager
