#pragma once

#include <QString>
#include <QStringList>

/**
*\t@brief Decompiler algorithm to use. Values match the map decompiler's command line verbs.
*/
enum class MapDecompilerStrategy
{
	Tree = 0,
	FaceToBrush
};

/**
*\t@brief What generated brushes are optimized for. Values match the command line names.
*/
enum class MapDecompilerBrushOptimization
{
	BestTextureMatch = 0,
	FewestBrushes
};

/**
*\t@brief Options passed to the map decompiler for one run.
*\tOnly @ref Strategy and @ref GenerateWadFile apply to every strategy; the remaining
*\toptions are silently ignored by the FaceToBrush strategy by the tool itself, so the
*\tUI disables them for that strategy too.
*/
struct MapDecompilerOptions
{
	MapDecompilerStrategy Strategy{MapDecompilerStrategy::Tree};

	bool ApplyNullToGeneratedFaces{false};

	bool AlwaysGenerateOriginBrushes{false};

	bool MergeBrushes{true};

	bool IncludeLiquids{true};

	MapDecompilerBrushOptimization BrushOptimization{MapDecompilerBrushOptimization::BestTextureMatch};

	/** @brief Class name wildcards (e.g. "trigger_*") that get AAATRIGGER applied. */
	QStringList TriggerEntityWildcards;

	bool GenerateWadFile{true};

	/** @brief Output directory. Empty means "next to the BSP file". */
	QString DestinationDirectory;

	bool operator==(const MapDecompilerOptions& rhs) const
	{
		return Strategy == rhs.Strategy
			&& ApplyNullToGeneratedFaces == rhs.ApplyNullToGeneratedFaces
			&& AlwaysGenerateOriginBrushes == rhs.AlwaysGenerateOriginBrushes
			&& MergeBrushes == rhs.MergeBrushes
			&& IncludeLiquids == rhs.IncludeLiquids
			&& BrushOptimization == rhs.BrushOptimization
			&& TriggerEntityWildcards == rhs.TriggerEntityWildcards
			&& GenerateWadFile == rhs.GenerateWadFile
			&& DestinationDirectory == rhs.DestinationDirectory;
	}

	bool operator!=(const MapDecompilerOptions& rhs) const
	{
		return !(*this == rhs);
	}
};

QString MapDecompilerStrategyToString(MapDecompilerStrategy value);
MapDecompilerStrategy MapDecompilerStrategyFromString(const QString& value);

QString MapDecompilerBrushOptimizationToString(MapDecompilerBrushOptimization value);
MapDecompilerBrushOptimization MapDecompilerBrushOptimizationFromString(const QString& value);
