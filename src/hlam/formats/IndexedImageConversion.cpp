#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

#include "formats/IndexedImageConversion.hpp"

namespace indexedimage
{
namespace
{
constexpr int FastRedLevels = 6;
constexpr int FastGreenLevels = 7;
constexpr int FastBlueLevels = 6;

struct ColorSample
{
	std::uint8_t R = 0;
	std::uint8_t G = 0;
	std::uint8_t B = 0;
	int Count = 0;
};

struct ColorBox
{
	std::vector<ColorSample> Samples;
	int MinR = 255;
	int MinG = 255;
	int MinB = 255;
	int MaxR = 0;
	int MaxG = 0;
	int MaxB = 0;
	int TotalCount = 0;
};

std::uint32_t ColorKey(std::uint8_t r, std::uint8_t g, std::uint8_t b)
{
	return (static_cast<std::uint32_t>(r) << 16)
		| (static_cast<std::uint32_t>(g) << 8)
		| static_cast<std::uint32_t>(b);
}

void ComputeBoxBounds(ColorBox& box)
{
	box.MinR = box.MinG = box.MinB = 255;
	box.MaxR = box.MaxG = box.MaxB = 0;
	box.TotalCount = 0;

	for (const auto& sample : box.Samples)
	{
		box.MinR = std::min(box.MinR, static_cast<int>(sample.R));
		box.MinG = std::min(box.MinG, static_cast<int>(sample.G));
		box.MinB = std::min(box.MinB, static_cast<int>(sample.B));
		box.MaxR = std::max(box.MaxR, static_cast<int>(sample.R));
		box.MaxG = std::max(box.MaxG, static_cast<int>(sample.G));
		box.MaxB = std::max(box.MaxB, static_cast<int>(sample.B));
		box.TotalCount += sample.Count;
	}
}

void BuildFastPalette(graphics::RGBPalette& palette, bool masked)
{
	palette = {};

	for (int r = 0; r < FastRedLevels; ++r)
	{
		for (int g = 0; g < FastGreenLevels; ++g)
		{
			for (int b = 0; b < FastBlueLevels; ++b)
			{
				const int index = (r * FastGreenLevels + g) * FastBlueLevels + b;
				palette[index] = graphics::RGB24{
					static_cast<std::uint8_t>(std::lround(r * 255.0 / (FastRedLevels - 1))),
					static_cast<std::uint8_t>(std::lround(g * 255.0 / (FastGreenLevels - 1))),
					static_cast<std::uint8_t>(std::lround(b * 255.0 / (FastBlueLevels - 1)))};
			}
		}
	}

	if (masked)
	{
		palette[graphics::RGBPalette::AlphaIndex] = graphics::RGB24{0, 255, 0};
	}
}

std::uint8_t FastPaletteIndex(std::uint8_t r, std::uint8_t g, std::uint8_t b)
{
	const int ri = (static_cast<int>(r) * (FastRedLevels - 1) + 127) / 255;
	const int gi = (static_cast<int>(g) * (FastGreenLevels - 1) + 127) / 255;
	const int bi = (static_cast<int>(b) * (FastBlueLevels - 1) + 127) / 255;
	return static_cast<std::uint8_t>((ri * FastGreenLevels + gi) * FastBlueLevels + bi);
}

std::uint8_t FindNearestPaletteIndex(
	const graphics::RGBPalette& palette, int paletteCount, int r, int g, int b, int firstIndex = 0)
{
	int bestIndex = firstIndex;
	int bestDistance = std::numeric_limits<int>::max();

	for (int i = firstIndex; i < paletteCount; ++i)
	{
		const auto& color = palette[i];
		const int dr = r - color.R;
		const int dg = g - color.G;
		const int db = b - color.B;
		const int distance = dr * dr + dg * dg + db * db;

		if (distance < bestDistance)
		{
			bestDistance = distance;
			bestIndex = i;

			if (distance == 0)
			{
				break;
			}
		}
	}

	return static_cast<std::uint8_t>(bestIndex);
}

std::vector<std::uint8_t> BuildNearestLut(
	const graphics::RGBPalette& palette, int paletteCount, int firstIndex)
{
	std::vector<std::uint8_t> lut(32 * 32 * 32);

	for (int r = 0; r < 32; ++r)
	{
		for (int g = 0; g < 32; ++g)
		{
			for (int b = 0; b < 32; ++b)
			{
				const int sampleR = (r * 255 + 15) / 31;
				const int sampleG = (g * 255 + 15) / 31;
				const int sampleB = (b * 255 + 15) / 31;
				lut[(r << 10) | (g << 5) | b] =
					FindNearestPaletteIndex(palette, paletteCount, sampleR, sampleG, sampleB, firstIndex);
			}
		}
	}

	return lut;
}

void BuildMedianCutPalette(
	const std::unordered_map<std::uint32_t, int>& histogram,
	graphics::RGBPalette& palette,
	std::unordered_map<std::uint32_t, std::uint8_t>& colorToIndex,
	int& usedColorCount,
	bool masked)
{
	palette = {};
	colorToIndex.clear();
	usedColorCount = 0;

	const int maxColors = masked ? 255 : 256;

	std::vector<ColorSample> samples;
	samples.reserve(histogram.size());

	for (const auto& [key, count] : histogram)
	{
		ColorSample sample;
		sample.R = static_cast<std::uint8_t>((key >> 16) & 0xFF);
		sample.G = static_cast<std::uint8_t>((key >> 8) & 0xFF);
		sample.B = static_cast<std::uint8_t>(key & 0xFF);
		sample.Count = count;
		samples.push_back(sample);
	}

	if (samples.empty())
	{
		if (masked)
		{
			palette[graphics::RGBPalette::AlphaIndex] = graphics::RGB24{0, 255, 0};
		}

		return;
	}

	std::vector<ColorBox> boxes;
	ColorBox initial;
	initial.Samples = std::move(samples);
	ComputeBoxBounds(initial);
	boxes.push_back(std::move(initial));

	while (static_cast<int>(boxes.size()) < maxColors)
	{
		int bestBoxIndex = -1;
		int bestRange = 0;

		for (int i = 0; i < static_cast<int>(boxes.size()); ++i)
		{
			const auto& box = boxes[i];

			if (box.Samples.size() < 2)
			{
				continue;
			}

			const int range = std::max({box.MaxR - box.MinR, box.MaxG - box.MinG, box.MaxB - box.MinB});

			if (range > bestRange)
			{
				bestRange = range;
				bestBoxIndex = i;
			}
		}

		if (bestBoxIndex == -1 || bestRange == 0)
		{
			break;
		}

		ColorBox& box = boxes[bestBoxIndex];

		const int rangeR = box.MaxR - box.MinR;
		const int rangeG = box.MaxG - box.MinG;
		const int rangeB = box.MaxB - box.MinB;

		const int channel = rangeR >= rangeG && rangeR >= rangeB ? 0 : (rangeG >= rangeB ? 1 : 2);

		std::sort(box.Samples.begin(), box.Samples.end(), [channel](const ColorSample& lhs, const ColorSample& rhs)
			{
				if (channel == 0)
				{
					return lhs.R < rhs.R;
				}

				if (channel == 1)
				{
					return lhs.G < rhs.G;
				}

				return lhs.B < rhs.B;
			});

		const int half = std::max(1, box.TotalCount / 2);
		int accumulated = 0;
		std::size_t splitIndex = 1;

		for (std::size_t i = 0; i + 1 < box.Samples.size(); ++i)
		{
			accumulated += box.Samples[i].Count;
			splitIndex = i + 1;

			if (accumulated >= half)
			{
				break;
			}
		}

		if (splitIndex == 0)
		{
			splitIndex = 1;
		}

		if (splitIndex >= box.Samples.size())
		{
			splitIndex = box.Samples.size() - 1;
		}

		ColorBox left;
		ColorBox right;

		left.Samples.assign(box.Samples.begin(), box.Samples.begin() + splitIndex);
		right.Samples.assign(box.Samples.begin() + splitIndex, box.Samples.end());

		ComputeBoxBounds(left);
		ComputeBoxBounds(right);

		box = std::move(left);
		boxes.push_back(std::move(right));
	}

	for (int index = 0; index < static_cast<int>(boxes.size()); ++index)
	{
		const auto& box = boxes[index];
		double sumR = 0;
		double sumG = 0;
		double sumB = 0;
		int total = 0;

		for (const auto& sample : box.Samples)
		{
			sumR += static_cast<double>(sample.R) * sample.Count;
			sumG += static_cast<double>(sample.G) * sample.Count;
			sumB += static_cast<double>(sample.B) * sample.Count;
			total += sample.Count;
		}

		const double divisor = total > 0 ? total : 1;

		palette[index] = graphics::RGB24{
			static_cast<std::uint8_t>(std::clamp(std::lround(sumR / divisor), 0L, 255L)),
			static_cast<std::uint8_t>(std::clamp(std::lround(sumG / divisor), 0L, 255L)),
			static_cast<std::uint8_t>(std::clamp(std::lround(sumB / divisor), 0L, 255L))};

		for (const auto& sample : box.Samples)
		{
			colorToIndex[ColorKey(sample.R, sample.G, sample.B)] = static_cast<std::uint8_t>(index);
		}
	}

	usedColorCount = static_cast<int>(boxes.size());

	if (masked)
	{
		palette[graphics::RGBPalette::AlphaIndex] = graphics::RGB24{0, 255, 0};
	}
}

MultiResult ConvertImagesCore(
	const std::vector<QImage>& images, const Options& options, const ProgressCallback& progress)
{
	MultiResult result;

	const bool masked = options.Masked;
	const int alphaThreshold = std::clamp(options.AlphaThreshold, 0, 255);
	const std::size_t totalSteps = images.empty() ? 1 : images.size() * 2;
	std::size_t completedSteps = 0;

	std::vector<QImage> workImages;
	workImages.reserve(images.size());

	std::unordered_map<std::uint32_t, int> histogram;

	for (std::size_t imageIndex = 0; imageIndex < images.size(); ++imageIndex)
	{
		const auto& image = images[imageIndex];
		QImage work = image.convertToFormat(QImage::Format_RGBA8888);
		workImages.push_back(work);

		++completedSteps;
		if (progress && !progress(completedSteps, totalSteps))
		{
			result.Cancelled = true;
			return result;
		}

		if (work.isNull())
		{
			continue;
		}

		for (int y = 0; y < work.height(); ++y)
		{
			const uchar* line = work.constScanLine(y);

			for (int x = 0; x < work.width(); ++x)
			{
				const std::uint8_t r = line[x * 4 + 0];
				const std::uint8_t g = line[x * 4 + 1];
				const std::uint8_t b = line[x * 4 + 2];
				const std::uint8_t a = line[x * 4 + 3];

				if (masked && a < alphaThreshold)
				{
					continue;
				}

				++histogram[ColorKey(r, g, b)];
			}
		}
	}

	completedSteps = images.size();

	std::unordered_map<std::uint32_t, std::uint8_t> colorToIndex;
	std::vector<std::uint8_t> nearestLut;
	int paletteCount = 0;

	const bool needsDither = options.Quantization == QuantizationMode::Quality && options.Dither;

	if (options.Quantization == QuantizationMode::Fast)
	{
		BuildFastPalette(result.Palette, masked);
		paletteCount = FastRedLevels * FastGreenLevels * FastBlueLevels;
		result.UsedColors = paletteCount;
	}
	else
	{
		BuildMedianCutPalette(histogram, result.Palette, colorToIndex, result.UsedColors, masked);
		paletteCount = result.UsedColors;

		if (needsDither && paletteCount > 0)
		{
			nearestLut = BuildNearestLut(result.Palette, paletteCount, 0);
		}
	}

	if (masked)
	{
		result.Palette[graphics::RGBPalette::AlphaIndex] = graphics::RGB24{0, 255, 0};
	}

	auto getIndexForColor = [&](int r, int g, int b) -> std::uint8_t
	{
		r = std::clamp(r, 0, 255);
		g = std::clamp(g, 0, 255);
		b = std::clamp(b, 0, 255);

		if (options.Quantization == QuantizationMode::Fast)
		{
			return FastPaletteIndex(static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b));
		}

		if (needsDither && !nearestLut.empty())
		{
			return nearestLut[((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3)];
		}

		const auto key = ColorKey(static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b));
		const auto it = colorToIndex.find(key);

		if (it != colorToIndex.end())
		{
			return it->second;
		}

		if (paletteCount == 0)
		{
			return 0;
		}

		return FindNearestPaletteIndex(result.Palette, paletteCount, r, g, b, 0);
	};

	result.Images.resize(images.size());

	for (std::size_t imageIndex = 0; imageIndex < images.size(); ++imageIndex)
	{
		const QImage& workImage = workImages[imageIndex];
		auto& destination = result.Images[imageIndex];

		if (workImage.isNull())
		{
			continue;
		}

		destination.resize(static_cast<std::size_t>(workImage.width()) * workImage.height());

		if (!needsDither)
		{
			for (int y = 0; y < workImage.height(); ++y)
			{
				const uchar* line = workImage.constScanLine(y);

				for (int x = 0; x < workImage.width(); ++x)
				{
					const std::uint8_t r = line[x * 4 + 0];
					const std::uint8_t g = line[x * 4 + 1];
					const std::uint8_t b = line[x * 4 + 2];
					const std::uint8_t a = line[x * 4 + 3];

					std::uint8_t index;

					if (masked && a < alphaThreshold)
					{
						index = static_cast<std::uint8_t>(graphics::RGBPalette::AlphaIndex);
					}
					else
					{
						index = getIndexForColor(r, g, b);
					}

					destination[static_cast<std::size_t>(y) * workImage.width() + x] = index;
				}
			}
		}
		else
		{
			using ErrorRow = std::vector<std::array<float, 3>>;
			ErrorRow current(static_cast<std::size_t>(workImage.width()) + 2, {0.0f, 0.0f, 0.0f});
			ErrorRow next(static_cast<std::size_t>(workImage.width()) + 2, {0.0f, 0.0f, 0.0f});

			for (int y = 0; y < workImage.height(); ++y)
			{
				const uchar* line = workImage.constScanLine(y);

				for (int x = 0; x < workImage.width(); ++x)
				{
					const std::uint8_t r = line[x * 4 + 0];
					const std::uint8_t g = line[x * 4 + 1];
					const std::uint8_t b = line[x * 4 + 2];
					const std::uint8_t a = line[x * 4 + 3];
					const std::size_t offset = static_cast<std::size_t>(y) * workImage.width() + x;

					if (masked && a < alphaThreshold)
					{
						destination[offset] = static_cast<std::uint8_t>(graphics::RGBPalette::AlphaIndex);
						continue;
					}

					const float adjustedR = static_cast<float>(r) + current[x + 1][0];
					const float adjustedG = static_cast<float>(g) + current[x + 1][1];
					const float adjustedB = static_cast<float>(b) + current[x + 1][2];

					const std::uint8_t index = getIndexForColor(
						static_cast<int>(std::lround(adjustedR)),
						static_cast<int>(std::lround(adjustedG)),
						static_cast<int>(std::lround(adjustedB)));

					destination[offset] = index;

					const auto& paletteColor = result.Palette[index];
					const float errorR = adjustedR - paletteColor.R;
					const float errorG = adjustedG - paletteColor.G;
					const float errorB = adjustedB - paletteColor.B;

					current[x + 2][0] += errorR * 7.0f / 16.0f;
					current[x + 2][1] += errorG * 7.0f / 16.0f;
					current[x + 2][2] += errorB * 7.0f / 16.0f;

					next[x][0] += errorR * 3.0f / 16.0f;
					next[x][1] += errorG * 3.0f / 16.0f;
					next[x][2] += errorB * 3.0f / 16.0f;

					next[x + 1][0] += errorR * 5.0f / 16.0f;
					next[x + 1][1] += errorG * 5.0f / 16.0f;
					next[x + 1][2] += errorB * 5.0f / 16.0f;

					next[x + 2][0] += errorR * 1.0f / 16.0f;
					next[x + 2][1] += errorG * 1.0f / 16.0f;
					next[x + 2][2] += errorB * 1.0f / 16.0f;
				}

				std::swap(current, next);
				std::fill(next.begin(), next.end(), std::array<float, 3>{0.0f, 0.0f, 0.0f});
			}
		}

		++completedSteps;
		if (progress && !progress(completedSteps, totalSteps))
		{
			result.Cancelled = true;
			return result;
		}
	}

	return result;
}
}

Result ConvertImage(const QImage& image, const Options& options)
{
	MultiResult multi = ConvertImagesCore({image}, options, {});
	Result result;
	result.Palette = multi.Palette;
	result.UsedColors = multi.UsedColors;
	result.Pixels = multi.Images.empty() ? std::vector<std::uint8_t>{} : std::move(multi.Images[0]);
	return result;
}

MultiResult ConvertImages(
	const std::vector<QImage>& images, const Options& options, const ProgressCallback& progress)
{
	return ConvertImagesCore(images, options, progress);
}
}
