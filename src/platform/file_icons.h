#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace bruma::platform {

// A file's icon or thumbnail as premultiplied BGRA pixels. Not always square (a thumbnail keeps
// the picture's proportions). `id` is unique for the life of the process, so a painter can key
// its GPU bitmaps by it.
struct FileImage {
    std::uint64_t id = 0;
    int width = 0;
    int height = 0;
    std::vector<unsigned char> bgra;
};

// Fetches the shell's icons and thumbnails for the explorer on a few worker threads, so painting
// never waits on the shell (the first icon of a type can take a second). Painting calls Get(): it
// answers from the cache at once, and when the image is missing it queues it and answers null;
// `onReady` runs on a worker whenever something arrived, and the painter asks again.
//
// The newest request is served first (what scrolled into view last is what is on screen), and
// Cancel() drops everything still queued when the folder changes.
class FileIcons {
public:
    FileIcons() = default;
    ~FileIcons() { Stop(); }
    FileIcons(const FileIcons&) = delete;
    FileIcons& operator=(const FileIcons&) = delete;

    void Start(std::function<void()> onReady, int workers = 3);
    void Stop();

    // `thumbnail` asks for the picture itself for types that have one; the plain icon otherwise.
    // `stamp` is the file's modified time: a changed file gets a new thumbnail.
    std::shared_ptr<const FileImage> Get(const std::wstring& path, bool dir, int px, bool thumbnail,
                                         long long stamp);
    void Cancel();

private:
    struct Job {
        std::wstring key;
        std::wstring path;
        int px = 0;
        bool thumbnail = false;
        bool dir = false;
    };
    void Work();

    std::function<void()> onReady_;
    std::vector<std::thread> workers_;
    std::mutex lock_;
    std::condition_variable wake_;
    std::deque<Job> queue_; // newest at the back, served from the back
    std::unordered_set<std::wstring> queued_;
    std::unordered_map<std::wstring, int> failures_;
    std::unordered_map<std::wstring, std::shared_ptr<const FileImage>> cache_;
    bool stopping_ = false;
    std::atomic<std::uint64_t> nextId_{1};
};

// The cache key for a file: types whose icon depends on the file itself (programs, shortcuts,
// icons) key by path, thumbnails by path and time, everything else by extension, so a folder
// of a thousand .txt files asks the shell once. Exposed for the tests.
std::wstring IconKey(const std::wstring& path, bool dir, int px, bool thumbnail, long long stamp);

} // namespace bruma::platform
