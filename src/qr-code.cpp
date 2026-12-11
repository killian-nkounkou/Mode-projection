#include "qr-code.hpp"

#include <algorithm>
#include <cstdint>

namespace {

const int ECC_PER_BLOCK[11] = {0, 7, 10, 15, 20, 26, 18, 20, 24, 30, 18};
const int NUM_BLOCKS[11] = {0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 4};
const std::vector<int> ALIGNMENT[11] = {{},         {},          {6, 18},     {6, 22},     {6, 26}, {6, 30},
					{6, 34},    {6, 22, 38}, {6, 24, 42}, {6, 26, 46}, {6, 28, 50}};

int rawModules(int version)
{
	int result = (16 * version + 128) * version + 64;
	if (version >= 2) {
		const int count = version / 7 + 2;
		result -= (25 * count - 10) * count - 55;
		if (version >= 7) {
			result -= 36;
		}
	}
	return result;
}

int dataCodewords(int version)
{
	return rawModules(version) / 8 - ECC_PER_BLOCK[version] * NUM_BLOCKS[version];
}

uint8_t multiply(int x, int y)
{
	int z = 0;
	for (int i = 7; i >= 0; --i) {
		z = (z << 1) ^ ((z >> 7) * 0x11D);
		z ^= ((y >> i) & 1) * x;
	}
	return static_cast<uint8_t>(z);
}

std::vector<uint8_t> divisor(int degree)
{
	std::vector<uint8_t> result(static_cast<size_t>(degree), 0);
	result.back() = 1;
	uint8_t root = 1;
	for (int i = 0; i < degree; ++i) {
		for (size_t j = 0; j < result.size(); ++j) {
			result[j] = multiply(result[j], root);
			if (j + 1 < result.size()) {
				result[j] ^= result[j + 1];
			}
		}
		root = multiply(root, 2);
	}
	return result;
}

std::vector<uint8_t> remainder(const std::vector<uint8_t> &data, const std::vector<uint8_t> &generator)
{
	std::vector<uint8_t> result(generator.size(), 0);
	for (uint8_t b : data) {
		const uint8_t factor = b ^ result.front();
		result.erase(result.begin());
		result.push_back(0);
		for (size_t i = 0; i < result.size(); ++i) {
			result[i] ^= multiply(generator[i], factor);
		}
	}
	return result;
}

class Grid {
public:
	explicit Grid(int version) : size(version * 4 + 17), modules(static_cast<size_t>(size), std::vector<bool>(static_cast<size_t>(size), false)), reserved(modules) {}

	void set(int x, int y, bool dark)
	{
		modules[static_cast<size_t>(y)][static_cast<size_t>(x)] = dark;
		reserved[static_cast<size_t>(y)][static_cast<size_t>(x)] = true;
	}

	int size;
	std::vector<std::vector<bool>> modules;
	std::vector<std::vector<bool>> reserved;
};

void finder(Grid &grid, int cx, int cy)
{
	for (int dy = -4; dy <= 4; ++dy) {
		for (int dx = -4; dx <= 4; ++dx) {
			const int distance = std::max(std::abs(dx), std::abs(dy));
			const int x = cx + dx;
			const int y = cy + dy;
			if (x >= 0 && x < grid.size && y >= 0 && y < grid.size) {
				grid.set(x, y, distance != 2 && distance != 4);
			}
		}
	}
}

void alignment(Grid &grid, int cx, int cy)
{
	for (int dy = -2; dy <= 2; ++dy) {
		for (int dx = -2; dx <= 2; ++dx) {
			grid.set(cx + dx, cy + dy, std::max(std::abs(dx), std::abs(dy)) != 1);
		}
	}
}

bool bit(int value, int index)
{
	return ((value >> index) & 1) != 0;
}

void formatBits(Grid &grid, int mask)
{
	const int data = (1 << 3) | mask; /* low error correction */
	int rem = data;
	for (int i = 0; i < 10; ++i) {
		rem = (rem << 1) ^ ((rem >> 9) * 0x537);
	}
	const int bits = ((data << 10) | rem) ^ 0x5412;
	for (int i = 0; i <= 5; ++i) {
		grid.set(8, i, bit(bits, i));
	}
	grid.set(8, 7, bit(bits, 6));
	grid.set(8, 8, bit(bits, 7));
	grid.set(7, 8, bit(bits, 8));
	for (int i = 9; i < 15; ++i) {
		grid.set(14 - i, 8, bit(bits, i));
	}
	for (int i = 0; i < 8; ++i) {
		grid.set(grid.size - 1 - i, 8, bit(bits, i));
	}
	for (int i = 8; i < 15; ++i) {
		grid.set(8, grid.size - 15 + i, bit(bits, i));
	}
	grid.set(8, grid.size - 8, true);
}

void versionBits(Grid &grid, int version)
{
	if (version < 7) {
		return;
	}
	int rem = version;
	for (int i = 0; i < 12; ++i) {
		rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
	}
	const int bits = (version << 12) | rem;
	for (int i = 0; i < 18; ++i) {
		const bool dark = bit(bits, i);
		const int a = grid.size - 11 + i % 3;
		const int b = i / 3;
		grid.set(a, b, dark);
		grid.set(b, a, dark);
	}
}

} // namespace

std::vector<std::vector<bool>> neraQrModules(const std::string &text)
{
	int version = 0;
	for (int v = 1; v <= 10; ++v) {
		const int countBits = v < 10 ? 8 : 16;
		if (4 + countBits + 8 * static_cast<int>(text.size()) <= dataCodewords(v) * 8) {
			version = v;
			break;
		}
	}
	if (version == 0) {
		return {};
	}

	/* The message as bits: mode, length, bytes, end, padding. */
	std::vector<bool> bits;
	const auto append = [&bits](int value, int count) {
		for (int i = count - 1; i >= 0; --i) {
			bits.push_back(bit(value, i));
		}
	};
	append(4, 4);
	append(static_cast<int>(text.size()), version < 10 ? 8 : 16);
	for (char c : text) {
		append(static_cast<uint8_t>(c), 8);
	}
	const size_t capacity = static_cast<size_t>(dataCodewords(version)) * 8;
	for (int i = 0; i < 4 && bits.size() < capacity; ++i) {
		bits.push_back(false);
	}
	while (bits.size() % 8 != 0) {
		bits.push_back(false);
	}
	std::vector<uint8_t> data(bits.size() / 8, 0);
	for (size_t i = 0; i < bits.size(); ++i) {
		if (bits[i]) {
			data[i / 8] = static_cast<uint8_t>(data[i / 8] | (0x80 >> (i % 8)));
		}
	}
	for (uint8_t pad = 0xEC; data.size() < static_cast<size_t>(dataCodewords(version)); pad ^= 0xEC ^ 0x11) {
		data.push_back(pad);
	}

	/* Error correction, block by block, then interleaved. */
	const size_t blocks = static_cast<size_t>(NUM_BLOCKS[version]);
	const size_t eccLength = static_cast<size_t>(ECC_PER_BLOCK[version]);
	const size_t rawCodewords = static_cast<size_t>(rawModules(version) / 8);
	const size_t shortBlocks = blocks - rawCodewords % blocks;
	const size_t shortLength = rawCodewords / blocks;
	const std::vector<uint8_t> generator = divisor(static_cast<int>(eccLength));
	std::vector<std::vector<uint8_t>> parts;
	size_t offset = 0;
	for (size_t i = 0; i < blocks; ++i) {
		const size_t length = shortLength - eccLength + (i < shortBlocks ? 0 : 1);
		std::vector<uint8_t> block(data.begin() + static_cast<std::ptrdiff_t>(offset),
					   data.begin() + static_cast<std::ptrdiff_t>(offset + length));
		offset += length;
		const std::vector<uint8_t> ecc = remainder(block, generator);
		if (i < shortBlocks) {
			block.push_back(0);
		}
		block.insert(block.end(), ecc.begin(), ecc.end());
		parts.push_back(block);
	}
	std::vector<uint8_t> all;
	for (size_t i = 0; i < parts[0].size(); ++i) {
		for (size_t j = 0; j < parts.size(); ++j) {
			if (i != shortLength - eccLength || j >= shortBlocks) {
				all.push_back(parts[j][i]);
			}
		}
	}

	/* The fixed patterns, then the data in the free modules. */
	Grid grid(version);
	for (int i = 0; i < grid.size; ++i) {
		grid.set(6, i, i % 2 == 0);
		grid.set(i, 6, i % 2 == 0);
	}
	finder(grid, 3, 3);
	finder(grid, grid.size - 4, 3);
	finder(grid, 3, grid.size - 4);
	const std::vector<int> &positions = ALIGNMENT[version];
	for (size_t i = 0; i < positions.size(); ++i) {
		for (size_t j = 0; j < positions.size(); ++j) {
			const bool corner = (i == 0 && j == 0) || (i == 0 && j + 1 == positions.size()) ||
					    (i + 1 == positions.size() && j == 0);
			if (!corner) {
				alignment(grid, positions[i], positions[j]);
			}
		}
	}
	formatBits(grid, 0);
	versionBits(grid, version);

	size_t index = 0;
	for (int right = grid.size - 1; right >= 1; right -= 2) {
		if (right == 6) {
			right = 5;
		}
		for (int vertical = 0; vertical < grid.size; ++vertical) {
			for (int j = 0; j < 2; ++j) {
				const int x = right - j;
				const bool upward = ((right + 1) & 2) == 0;
				const int y = upward ? grid.size - 1 - vertical : vertical;
				if (!grid.reserved[static_cast<size_t>(y)][static_cast<size_t>(x)] && index < all.size() * 8) {
					grid.modules[static_cast<size_t>(y)][static_cast<size_t>(x)] =
						bit(all[index >> 3], 7 - static_cast<int>(index & 7));
					++index;
				}
			}
		}
	}
	/* Mask 0: a checkerboard over the data modules. */
	for (int y = 0; y < grid.size; ++y) {
		for (int x = 0; x < grid.size; ++x) {
			if (!grid.reserved[static_cast<size_t>(y)][static_cast<size_t>(x)] && (x + y) % 2 == 0) {
				grid.modules[static_cast<size_t>(y)][static_cast<size_t>(x)] =
					!grid.modules[static_cast<size_t>(y)][static_cast<size_t>(x)];
			}
		}
	}
	return grid.modules;
}
