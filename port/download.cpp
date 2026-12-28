#include "download.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

#include "settings.hpp"

#ifdef __SWITCH__
#include <curl/curl.h>
#include <switch.h>
#endif

namespace port {
namespace {

constexpr std::size_t kLargest = 32u << 20;  // like MOST_BYTES in tool/src/mods.rs

// The list comes from the net: a name that leads out of the mod's folder is not taken.
bool good_name(const std::string &s, const char *besides) {
    return !s.empty() && s.size() < 120 && s.front() != '/' && s.back() != '/' && s.find("..") == std::string::npos && s.find("//") == std::string::npos &&
           std::all_of(s.begin(), s.end(), [besides](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c && std::strchr(besides, c)); });
}

}  // namespace

std::vector<Offer> read_index(const std::string &text) {
    std::vector<Offer> offers;
    bool takes = false;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        const std::string line = trimmed(text.substr(at, end - at));
        at = end + 1;
        if (line.size() > 2 && line.front() == '[' && line.back() == ']') {
            const std::string id = line.substr(1, line.size() - 2);
            takes = good_name(id, "-");
            if (takes) offers.push_back({{id, "mods/" + id, id, "", "", ""}, {}});
            continue;
        }
        const std::size_t eq = line.find('=');
        if (!takes || line[0] == '#' || eq == std::string::npos) continue;
        Offer &o = offers.back();
        const std::string name = trimmed(line.substr(0, eq)), value = trimmed(line.substr(eq + 1));
        if (name == "name") o.name = value;
        else if (name == "version") o.version = value;
        else if (name == "author") o.author = value;
        else if (name == "about") o.about = value;
        else if (name == "file") {
            char hash[65], file[120];
            unsigned long long size = 0;
            if (std::sscanf(value.c_str(), "%64s %llu %119s", hash, &size, file) == 3 && size <= kLargest && good_name(file, "._-/")) {
                o.files.push_back({hash, file, static_cast<std::size_t>(size)});
            } else {  // half a mod is none
                takes = false;
                offers.pop_back();
            }
        }
    }
    return offers;
}

#ifdef __SWITCH__
namespace {

constexpr char kPlace[] = "https://raw.githubusercontent.com/Bizzerowasnotavailable/Ecstasy-NX-Mods/main/";

class Net {
public:
    Net() {
        if (R_FAILED(socketInitializeDefault())) throw std::runtime_error("the network does not start");
        curl_ = curl_easy_init();
    }
    ~Net() {
        curl_easy_cleanup(curl_);
        socketExit();
    }
    Net(const Net &) = delete;
    Net &operator=(const Net &) = delete;

    // The certificate is checked by the console itself (curl's default, with the system's list of authorities).
    std::string get(const std::string &path, std::size_t most) {
        Taken taken{{}, most};
        char reason[CURL_ERROR_SIZE] = {};
        curl_easy_setopt(curl_, CURLOPT_URL, (kPlace + path).c_str());
        curl_easy_setopt(curl_, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
        curl_easy_setopt(curl_, CURLOPT_FAILONERROR, 1L);
        curl_easy_setopt(curl_, CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(curl_, CURLOPT_LOW_SPEED_LIMIT, 100L);
        curl_easy_setopt(curl_, CURLOPT_LOW_SPEED_TIME, 20L);
        curl_easy_setopt(curl_, CURLOPT_ERRORBUFFER, reason);
        curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &taken);
        curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, +[](char *data, std::size_t size, std::size_t n, void *to) -> std::size_t {
            auto &t = *static_cast<Taken *>(to);
            if (t.data.size() + size * n > t.most) return 0;  // curl stops
            t.data.append(data, size * n);
            return size * n;
        });
        const CURLcode code = curl_easy_perform(curl_);
        if (code != CURLE_OK) throw std::runtime_error(reason[0] ? reason : curl_easy_strerror(code));
        return std::move(taken.data);
    }

private:
    struct Taken {
        std::string data;
        std::size_t most;
    };
    CURL *curl_;
};

std::string sha256(const std::string &data) {
    unsigned char hash[SHA256_HASH_SIZE];
    sha256CalculateHash(hash, data.data(), data.size());
    std::string text;
    char two[3];
    for (const unsigned char b : hash) {
        std::snprintf(two, sizeof two, "%02x", b);
        text += two;
    }
    return text;
}

}  // namespace

std::vector<Offer> offered_mods() {
    Net net;
    return read_index(net.get("index.txt", 1u << 20));
}

void install_mod(const Offer &offer) {
    std::vector<std::string> data;
    std::size_t all = 0;
    {
        Net net;
        for (const Offer::File &f : offer.files) {
            if ((all += f.size) > kLargest) throw std::runtime_error("it is too large");
            data.push_back(net.get("mods/" + offer.id + "/" + f.name, f.size));
            if (sha256(data.back()) != f.hash) throw std::runtime_error(f.name + " is not the file of the list; try again in some minutes");
        }
    }
    // Only now, with everything here, the old one goes: no file of it may stay and run beside the new ones.
    fsdevDeleteDirectoryRecursively(offer.path.c_str());
    for (std::size_t i = 0; i < data.size(); ++i) {
        const std::string path = offer.path + "/" + offer.files[i].name;
        for (std::size_t at = path.find('/'); at != std::string::npos; at = path.find('/', at + 1)) mkdir(path.substr(0, at).c_str(), 0777);
        std::FILE *f = std::fopen(path.c_str(), "wb");
        const bool written = f && std::fwrite(data[i].data(), 1, data[i].size(), f) == data[i].size();
        if (!f || std::fclose(f) != 0 || !written) throw std::runtime_error("cannot write " + path);
    }
}
#else
// a PC has no launcher; this is for tests/screens.cpp
std::vector<Offer> offered_mods() { return read_index(read_whole_file("index.txt")); }
void install_mod(const Offer &) { throw std::runtime_error("on the Switch only"); }
#endif

}  // namespace port
