// The mods' own repository on GitHub: its index.txt (made by `ecstasy mod index`) says what there is and which files belong to it.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "mods.hpp"

namespace port {

struct Offer : Mod {
    struct File {
        std::string hash, name;  // SHA-256; the place in the mod's folder
        std::size_t size;
    };
    std::vector<File> files;
};

// Both ask the net, on a Switch only, and throw std::runtime_error with the reason.
std::vector<Offer> offered_mods();
void install_mod(const Offer &offer);  // into mods/, in place of the one that is there

std::vector<Offer> read_index(const std::string &text);
std::string body_of(const std::string &answer);  // what comes with an answer of the net; throws if it is an error or not whole

}  // namespace port
