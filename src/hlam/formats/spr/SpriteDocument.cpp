#include <algorithm>
#include <cmath>
#include <string>

#include <fmt/format.h>

#include "formats/spr/SpriteDocument.hpp"

namespace spr
{
namespace
{
template <typename Enum>
bool EnumFromInt(std::int32_t value, Enum first, Enum last, Enum& result)
{
	if (value < static_cast<std::int32_t>(first) || value > static_cast<std::int32_t>(last))
	{
		return false;
	}

	result = static_cast<Enum>(value);
	return true;
}
}

const char* ToString(Orientation value)
{
	switch (value)
	{
	case Orientation::ParallelUpright: return "Parallel Upright";
	case Orientation::FacingUpright: return "Facing Upright";
	case Orientation::Parallel: return "Parallel";
	case Orientation::Oriented: return "Oriented";
	case Orientation::ParallelOriented: return "Parallel Oriented";
	}

	return "Unknown";
}

const char* ToString(TextureFormat value)
{
	switch (value)
	{
	case TextureFormat::Normal: return "Normal";
	case TextureFormat::Additive: return "Additive";
	case TextureFormat::IndexAlpha: return "Index Alpha";
	case TextureFormat::AlphaTest: return "Alpha Test";
	}

	return "Unknown";
}

const char* ToString(SyncType value)
{
	return value == SyncType::Sync ? "Synchronized" : "Random";
}

const char* ToString(FrameType value)
{
	switch (value)
	{
	case FrameType::Single: return "Single Frame";
	case FrameType::Group: return "Frame Group";
	case FrameType::Angled: return "Angled Group";
	}

	return "Unknown";
}

bool OrientationFromInt(std::int32_t value, Orientation& result)
{
	return EnumFromInt(value, Orientation::ParallelUpright, Orientation::ParallelOriented, result);
}

bool TextureFormatFromInt(std::int32_t value, TextureFormat& result)
{
	return EnumFromInt(value, TextureFormat::Normal, TextureFormat::AlphaTest, result);
}

bool SyncTypeFromInt(std::int32_t value, SyncType& result)
{
	return EnumFromInt(value, SyncType::Sync, SyncType::Random, result);
}

bool FrameTypeFromInt(std::int32_t value, FrameType& result)
{
	return EnumFromInt(value, FrameType::Single, FrameType::Angled, result);
}

void SpriteDocument::RecalculateMaxDimensions()
{
	MaxWidth = 0;
	MaxHeight = 0;

	for (const auto& entry : Entries)
	{
		for (const auto* frame : entry.GetAllFrames())
		{
			MaxWidth = std::max(MaxWidth, frame->Width);
			MaxHeight = std::max(MaxHeight, frame->Height);
		}
	}
}

void SpriteDocument::RecalculateBoundsAndRadius()
{
	RecalculateMaxDimensions();

	const float halfWidth = static_cast<float>(MaxWidth) * 0.5f;
	const float halfHeight = static_cast<float>(MaxHeight) * 0.5f;
	BoundingRadius = std::sqrt(halfWidth * halfWidth + halfHeight * halfHeight);
}

bool SpriteDocument::Validate(std::string* error) const
{
	auto fail = [&](std::string message)
	{
		if (error)
		{
			*error = std::move(message);
		}

		return false;
	};

	if (!Palette.IsValid())
	{
		return fail(fmt::format("Sprite palette has invalid color count {} (expected 1..{})", Palette.ColorCount, MaxPaletteColors));
	}

	if (!std::isfinite(BoundingRadius) || BoundingRadius < 0.0f)
	{
		return fail("Sprite bounding radius must be a finite non-negative value");
	}

	if (!std::isfinite(BeamLength))
	{
		return fail("Sprite beam length must be finite");
	}

	if (MaxWidth <= 0 || MaxHeight <= 0)
	{
		return fail("Sprite maximum frame dimensions must be positive");
	}

	if (Entries.empty())
	{
		return fail("Sprite must contain at least one frame entry");
	}

	for (std::size_t entryIndex = 0; entryIndex < Entries.size(); ++entryIndex)
	{
		const auto& entry = Entries[entryIndex];

		if (entry.Type == FrameType::Angled && entry.Frames.size() != AngledFrameCount)
		{
			return fail(fmt::format("Angled group {} has {} frames (expected {})", entryIndex, entry.Frames.size(), AngledFrameCount));
		}

		const auto frames = entry.GetAllFrames();

		if (frames.empty())
		{
			return fail(fmt::format("Frame entry {} has no frames", entryIndex));
		}

		if (entry.IsGroup() && entry.Intervals.size() != frames.size())
		{
			return fail(fmt::format("Frame group {} has {} intervals for {} frames", entryIndex, entry.Intervals.size(), frames.size()));
		}

		float previousInterval = 0.0f;

		for (std::size_t frameIndex = 0; frameIndex < frames.size(); ++frameIndex)
		{
			const auto* frame = frames[frameIndex];

			if (frame->Width <= 0 || frame->Height <= 0)
			{
				return fail(fmt::format("Frame {} of entry {} has invalid dimensions {}x{}", frameIndex, entryIndex, frame->Width, frame->Height));
			}

			if (frame->Width > MaxWidth || frame->Height > MaxHeight)
			{
				return fail(fmt::format("Frame {} of entry {} is {}x{}, exceeding header bounds {}x{}", frameIndex, entryIndex, frame->Width, frame->Height, MaxWidth, MaxHeight));
			}

			if (!frame->HasValidPixelLayout())
			{
				return fail(fmt::format("Frame {} of entry {} has {} pixel bytes, expected {}", frameIndex, entryIndex, frame->Pixels.size(), frame->GetPixelCount()));
			}

			if (entry.IsGroup())
			{
				const float interval = entry.Intervals[frameIndex];

				if (!std::isfinite(interval) || interval <= 0.0f || interval < previousInterval)
				{
					return fail(fmt::format("Frame group {} has invalid interval {} at frame {}", entryIndex, interval, frameIndex));
				}

				previousInterval = interval;
			}
		}
	}

	return true;
}
}
