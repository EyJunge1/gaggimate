#pragma once
#include <memory>
#include <mutex>
#include <utility>

// Readers retain the old version across selection changes, without holding a lock during rendering.
template <class T> class ProfileSnapshot {
  public:
    std::shared_ptr<const T> read() const {
        std::lock_guard<std::mutex> guard(mutex);
        return current;
    }

    void replace(T &&value) {
        auto next = std::make_shared<T>(std::move(value));
        std::lock_guard<std::mutex> guard(mutex);
        current = std::move(next);
    }

    // Only edit the profile here; never call plugins or perform I/O under this lock.
    template <class Edit> void update(Edit edit) {
        std::lock_guard<std::mutex> guard(mutex);
        auto next = std::make_shared<T>(*current);
        edit(*next);
        current = std::move(next);
    }

  private:
    mutable std::mutex mutex;
    std::shared_ptr<const T> current = std::make_shared<T>();
};
