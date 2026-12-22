#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "graphics/Palette.hpp"

namespace spr
{
inline constexpr std::size_t IdentSize = 4;
inline constexpr std::int32_t VersionHalfLife = 2;
inline constexpr std::size_t HeaderSize = 40;
inline constexpr std::size_t FrameHeaderSize = 16;
inline constexpr int MaxPaletteColors = 256;
inline constexpr int AngledFrameCount = 8;

enum class Orientation : std::int32_t
{
	ParallelUpright = 0,
	FacingUpright = 1,
	Parallel = 2,
	Oriented = 3,
	ParallelOriented = 4
};

enum class TextureFormat : std::int32_t
{
	Normal = 0,
	Additive = 1,
	IndexAlpha = 2,
	AlphaTest = 3
};

enum class SyncType : std::int32_t
{
	Sync = 0,
	Random = 1
};

enum class FrameType : std::int32_t
{
	Single = 0,
	Group = 1,
	Angled = 2
};

struct SpriteFrame
{
	std::int32_t OriginX = 0;
	std::int32_t OriginY = 0;
	std::int32_t Width = 0;
	std::int32_t Height = 0;
	std::vector<std::uint8_t> Pixels;

	std::size_t GetPixelCount() const
	{
		if (Width <= 0 || Height <= 0)
		{
			return 0;
		}

		return static_cast<std::size_t>(Width) * static_cast<std::size_t>(Height);
	}

	bool HasValidPixelLayout() const
	{
		return Pixels.size() == GetPixelCount();
	}
};

struct SpriteFrameEntry
{
	FrameType Type = FrameType::Single;
	SpriteFrame SingleFrame;
	std::vector<SpriteFrame> Frames;
	std::vector<float> Intervals;

	bool IsGroup() const
	{
		return Type == FrameType::Group || Type == FrameType::Angled;
	}

	std::size_t GetFrameCount() const
	{
		return IsGroup() ? Frames.size() : 1;
	}

	SpriteFrame* GetFrame(std::size_t index)
	{
		if (IsGroup())
		{
			return index < Frames.size() ? &Frames[index] : nullptr;
		}

		return index == 0 ? &SingleFrame : nullptr;
	}

	const SpriteFrame* GetFrame(std::size_t index) const
	{
		if (IsGroup())
		{
			return index < Frames.size() ? &Frames[index] : nullptr;
		}

		return index == 0 ? &SingleFrame : nullptr;
	}

	std::vector<SpriteFrame*> GetAllFrames()
	{
		std::vector<SpriteFrame*> result;

		if (IsGroup())
		{
			result.reserve(Frames.size());

			for (auto& frame : Frames)
			{
				result.push_back(&frame);
			}
		}
		else
		{
			result.push_back(&SingleFrame);
		}

		return result;
	}

	std::vector<const SpriteFrame*> GetAllFrames() const
	{
		std::vector<const SpriteFrame*> result;

		if (IsGroup())
		{
			result.reserve(Frames.size());

			for (const auto& frame : Frames)
			{
				result.push_back(&frame);
			}
		}
		else
		{
			result.push_back(&SingleFrame);
		}

		return result;
	}

	float GetFrameDuration(std::size_t index) const
	{
		if (!IsGroup() || index >= Intervals.size())
		{
			return 0.1f;
		}

		const float start = index == 0 ? 0.0f : Intervals[index - 1];
		const float duration = Intervals[index] - start;
		return duration > 0.0f ? duration : 0.1f;
	}

	void RebuildCumulativeIntervals(const std::vector<float>& durations)
	{
		Intervals.resize(durations.size());
		float accumulated = 0.0f;

		for (std::size_t i = 0; i < durations.size(); ++i)
		{
			accumulated += durations[i] > 0.0f ? durations[i] : 0.01f;
			Intervals[i] = accumulated;
		}
	}

	std::vector<float> GetDurations() const
	{
		std::vector<float> durations;

		if (!IsGroup())
		{
			return durations;
		}

		durations.reserve(Intervals.size());

		for (std::size_t i = 0; i < Intervals.size(); ++i)
		{
			durations.push_back(GetFrameDuration(i));
		}

		return durations;
	}
};

struct SpritePalette
{
	int ColorCount = MaxPaletteColors;
	graphics::RGBPalette Colors;

	bool IsValid() const
	{
		return ColorCount > 0 && ColorCount <= MaxPaletteColors;
	}
};

struct SpriteDocument
{
	Orientation Type = Orientation::Parallel;
	TextureFormat Format = TextureFormat::Normal;
	float BoundingRadius = 0.0f;
	std::int32_t MaxWidth = 0;
	std::int32_t MaxHeight = 0;
	float BeamLength = 0.0f;
	SyncType Sync = SyncType::Sync;
	SpritePalette Palette;
	std::vector<SpriteFrameEntry> Entries;
	std::vector<std::byte> TrailingData;

	std::size_t GetTotalFrameCount() const
	{
		std::size_t count = 0;

		for (const auto& entry : Entries)
		{
			count += entry.GetFrameCount();
		}

		return count;
	}

	bool HasFrames() const
	{
		return GetTotalFrameCount() > 0;
	}

	/**
	*	@brief Validates the in-memory document before saving.
	*/
	bool Validate(std::string* error = nullptr) const;

	/**
	*	@brief Computes maximum frame dimensions and circular bounding radius from frames.
	*/
	void RecalculateBoundsAndRadius();

	/**
	*	@brief Updates MaxWidth/MaxHeight to the largest frame without changing the radius.
	*/
	void RecalculateMaxDimensions();
};

const char* ToString(Orientation value);
const char* ToString(TextureFormat value);
const char* ToString(SyncType value);
const char* ToString(FrameType value);

bool OrientationFromInt(std::int32_t value, Orientation& result);
bool TextureFormatFromInt(std::int32_t value, TextureFormat& result);
bool SyncTypeFromInt(std::int32_t value, SyncType& result);
bool FrameTypeFromInt(std::int32_t value, FrameType& result);
}
