#ifndef PDQHASH_FILE_HASHING_H
#define PDQHASH_FILE_HASHING_H

#include <cstddef>
#include <pdq/cpp/common/pdqhashtypes.h>

namespace pdqhash {

bool file_io_enabled();
std::size_t max_image_file_bytes();

// Write one hash or eight dihedral hashes in the same order as the array API.
void hash_encoded_image(
    const unsigned char* data,
    std::size_t size,
    facebook::pdq::hashing::Hash256* hashes,
    int& quality,
    bool dihedral);

} // namespace pdqhash

#endif
