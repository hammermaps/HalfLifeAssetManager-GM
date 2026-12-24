#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace pak
{
/**
*	@brief PXLZ containers: LZ4 blocks with a size table and checksums.
*	Used for PXPK entries with compression method 2 and for packed PrimeXT .bsp maps.
*	The layout is documented in PrimeXT's common/lz4_container.h.
*/
bool IsLz4Container(const void* data, std::size_t size);

bool CompressLz4(const std::vector<std::byte>& input, std::vector<std::byte>& output, std::string* error = nullptr);

bool DecompressLz4(const std::vector<std::byte>& input, std::vector<std::byte>& output, std::string* error = nullptr);
}
