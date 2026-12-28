#include "download.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

#include "settings.hpp"

#ifdef __SWITCH__
#include <arpa/inet.h>
#include <mbedtls/error.h>
#include <mbedtls/ssl.h>
#include <netdb.h>
#include <poll.h>
#include <switch.h>
#include <sys/socket.h>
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

std::string body_of(const std::string &answer) {
    const std::size_t end = answer.find("\r\n\r\n");
    if (end == std::string::npos || answer.compare(0, 5, "HTTP/") != 0) throw std::runtime_error("GitHub's answer makes no sense");
    if (answer.compare(8, 5, " 200 ") != 0) throw std::runtime_error("GitHub says " + answer.substr(9, answer.find('\r') - 9));
    std::string head = answer.substr(0, end + 2);
    std::transform(head.begin(), head.end(), head.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    constexpr char kLength[] = "\r\ncontent-length:";
    const std::size_t at = head.find(kLength);
    if (at == std::string::npos || std::strtoull(head.c_str() + at + sizeof kLength - 1, nullptr, 10) != answer.size() - end - 4) throw std::runtime_error("only a part of it came");
    return answer.substr(end + 4);
}

#ifdef __SWITCH__
namespace {

constexpr char kHost[] = "raw.githubusercontent.com", kPlace[] = "/Bizzerowasnotavailable/Ecstasy-NX-Mods/main/";
constexpr unsigned char kRoots[] = {
#embed "roots.pem"
    , 0};

void need(int result, const char *what) {
    if (result >= 0) return;
    char why[120];
    mbedtls_strerror(result, why, sizeof why);
    throw std::runtime_error(std::string(what) + ": " + why);
}

struct Network {
    Network() {
        if (R_FAILED(socketInitializeDefault())) throw std::runtime_error("the network does not start");
    }
    ~Network() { socketExit(); }
};

struct Socket {
    int fd = -1;
    ~Socket() {
        if (fd >= 0) close(fd);
    }
};

struct Tls {
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config how;
    mbedtls_x509_crt roots;
    Tls() {
        mbedtls_ssl_init(&ssl);
        mbedtls_ssl_config_init(&how);
        mbedtls_x509_crt_init(&roots);
    }
    ~Tls() {
        mbedtls_ssl_free(&ssl);
        mbedtls_ssl_config_free(&how);
        mbedtls_x509_crt_free(&roots);
    }
};

// One file of the mods' repository. With an encryption and a list of authorities of our own: the console's list is as old as its system, and Eden's
// ssl service cannot connect at all (it gives its socket away in SetSocketDescriptor and misses it afterwards; seen in db6678994b).
std::string fetch(const std::string &path, std::size_t most) {
    Socket s;
    {
        addrinfo hints{}, *found = nullptr;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(kHost, "443", &hints, &found) != 0) throw std::runtime_error("no way to GitHub; is there internet?");
        s.fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        const int connected = connect(s.fd, found->ai_addr, found->ai_addrlen);
        freeaddrinfo(found);
        if (connected != 0) throw std::runtime_error("GitHub does not answer");
    }
    Tls t;
    need(mbedtls_x509_crt_parse(&t.roots, kRoots, sizeof kRoots), "certificates");
    need(mbedtls_ssl_config_defaults(&t.how, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT), "encryption");
    mbedtls_ssl_conf_authmode(&t.how, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&t.how, &t.roots, nullptr);
    mbedtls_ssl_conf_rng(&t.how, [](void *, unsigned char *to, std::size_t n) { return randomGet(to, n), 0; }, nullptr);
    need(mbedtls_ssl_setup(&t.ssl, &t.how), "encryption");
    need(mbedtls_ssl_set_hostname(&t.ssl, kHost), "encryption");
    mbedtls_ssl_set_bio(
        &t.ssl, &s.fd,
        [](void *fd, const unsigned char *data, std::size_t n) {
            const auto sent = send(*static_cast<int *>(fd), data, n, 0);
            return sent < 0 ? MBEDTLS_ERR_SSL_TIMEOUT : static_cast<int>(sent);
        },
        [](void *fd, unsigned char *to, std::size_t n) {
            pollfd wait{*static_cast<int *>(fd), POLLIN, 0};  // not SO_RCVTIMEO: Eden takes its seconds for milliseconds
            const auto came = poll(&wait, 1, 20000) > 0 ? recv(wait.fd, to, n, 0) : -1;
            return came < 0 ? MBEDTLS_ERR_SSL_TIMEOUT : static_cast<int>(came);
        },
        nullptr);
    need(mbedtls_ssl_handshake(&t.ssl), "GitHub's certificate");

    const std::string ask = "GET " + (kPlace + path) + " HTTP/1.1\r\nHost: " + kHost + "\r\nUser-Agent: Ecstasy-NX\r\nConnection: close\r\n\r\n";
    for (std::size_t sent = 0; sent < ask.size();) {
        const int n = mbedtls_ssl_write(&t.ssl, reinterpret_cast<const unsigned char *>(ask.data()) + sent, ask.size() - sent);
        need(n, "asking");
        sent += static_cast<std::size_t>(n);
    }
    std::string answer;
    static unsigned char block[16384];
    for (int n; (n = mbedtls_ssl_read(&t.ssl, block, sizeof block)) != 0 && n != MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY;) {
        need(n, "loading");
        answer.append(reinterpret_cast<const char *>(block), static_cast<std::size_t>(n));
        if (answer.size() > most + sizeof block) throw std::runtime_error("more came than was told");
    }
    return body_of(answer);
}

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
    const Network network;
    return read_index(fetch("index.txt", 1u << 20));
}

void install_mod(const Offer &offer) {
    std::vector<std::string> data;
    std::size_t all = 0;
    {
        const Network network;
        for (const Offer::File &f : offer.files) {
            if ((all += f.size) > kLargest) throw std::runtime_error("it is too large");
            data.push_back(fetch("mods/" + offer.id + "/" + f.name, f.size));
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
