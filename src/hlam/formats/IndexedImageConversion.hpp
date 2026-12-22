#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include <QImage>

#include "graphics/Palette.hpp"

namespace indexedimage
{
enum class QuantizationMode
{
	Fast = 0,
	Quality
};

struct Options
{
	QuantizationMode Quantization = QuantizationMode::Quality;
	bool Dither = false;
	bool Masked = false;
	int AlphaThreshold = 128;
};

struct Result
{
	graphics::RGBPalette Palette;
	std::vector<std::uint8_t> Pixels;
	int UsedColors = 0;
};

using ProgressCallback = std::function<bool(std::size_t completed, std::size_t total)>;

struct MultiResult
{
	graphics::RGBPalette Palette;
	std::vector<std::vector<std::uint8_t>> Images;
	int UsedColors = 0;
	bool Cancelled = false;
};

/**
*	@brief Quantizes one image into an indexed palette.
*/
Result ConvertImage(const QImage& image, const Options& options);

/**
*	@brief Quantizes multiple images using one shared palette (for SPR frame documents).
*
*	The optional progress callback receives completed units out of total units and
*	returns false to cancel. On cancellation Cancelled is set and partial data may
*	be present in Images.
*/
MultiResult ConvertImages(
	const std::vector<QImage>& images, const Options& options, const ProgressCallback& progress = {});
}
