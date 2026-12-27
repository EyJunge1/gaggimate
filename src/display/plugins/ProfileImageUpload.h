#pragma once

#include <cstddef>
#include <cstdint>

namespace profile_image {

template <class Storage, class Path> bool removeIfPresent(Storage &fs, const Path &path) {
    return !fs.exists(path) || fs.remove(path);
}

template <class Storage, class Path> bool erase(Storage &fs, const Path &path) {
    // Don't leave a backup that could resurrect an explicitly deleted image.
    return removeIfPresent(fs, path + ".bak") && removeIfPresent(fs, path);
}

// Body, request and disconnect callbacks run serially on AsyncTCP. Only the current owner may clean up the slot.
template <class File, class Path> class Upload {
  public:
    bool owns(const void *request) const { return owner == request; }

    template <class Storage> bool begin(Storage &fs, const void *request, const Path &path) {
        cancel(fs, owner);
        owner = request;
        temporary = path;
        file = fs.open(temporary, "w");
        if (file)
            return true;
        cancel(fs, request);
        return false;
    }

    template <class Storage> void cancel(Storage &fs, const void *request) {
        if (!owner || !owns(request))
            return;
        if (file)
            file.close();
        if (temporary.length())
            fs.remove(temporary);
        owner = nullptr;
        written = 0;
    }

    template <class Storage> bool append(Storage &fs, const void *request, size_t index, const uint8_t *data, size_t len) {
        if (!owns(request))
            return false;
        if (index != written || file.write(data, len) != len) {
            cancel(fs, request);
            return false;
        }
        written += len;
        return true;
    }

    template <class Storage> bool finish(Storage &fs, const void *request, const Path &path, size_t expected) {
        if (!owns(request))
            return false;
        file.close();
        const bool ok = written == expected && replace(fs, path);
        cancel(fs, request);
        return ok;
    }

  private:
    template <class Storage> bool replace(Storage &fs, const Path &path) {
        const Path backup = path + ".bak";
        const bool hadImage = fs.exists(path);
        if (hadImage && (!removeIfPresent(fs, backup) || !fs.rename(path, backup)))
            return false;
        if (!fs.rename(temporary, path)) {
            // Keep the backup if rollback itself fails.
            if (hadImage || fs.exists(backup))
                fs.rename(backup, path);
            return false;
        }
        temporary = "";
        return removeIfPresent(fs, backup);
    }

    const void *owner = nullptr;
    File file;
    Path temporary;
    size_t written = 0;
};

} // namespace profile_image
