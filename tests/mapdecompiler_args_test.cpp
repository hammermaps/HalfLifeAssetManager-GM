// Standalone map decompiler argument/program resolution regression test.
// Build (from utils/hlam, after configuring the HLAM build):
// g++ -std=c++20 -O0 -g -fPIC -Isrc/hlam \
//   -I../../build/hlam \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5 \
//   -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5/QtCore \
//   tests/mapdecompiler_args_test.cpp \
//   src/hlam/plugins/halflife/bsp/MapDecompilerProgram.cpp \
//   $HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu/libQt5Core.so.5 \
//   -Wl,-rpath,$HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu -o mapdecompiler_args_test \
//   && ./mapdecompiler_args_test

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include "plugins/halflife/bsp/MapDecompilerProgram.hpp"

namespace
{
const std::filesystem::path TestDirectory = std::filesystem::temp_directory_path() / "hlam_mapdecompiler_test";

void WriteTextFile(const std::filesystem::path& path, const char* text = "stub")
{
	std::ofstream out{path, std::ios::binary | std::ios::trunc};
	out << text;
}

void TestStrategyNames()
{
	assert(MapDecompilerStrategyToString(MapDecompilerStrategy::Tree) == QStringLiteral("Tree"));
	assert(MapDecompilerStrategyToString(MapDecompilerStrategy::FaceToBrush) == QStringLiteral("FaceToBrush"));

	// Values are persisted in the settings file, so they have to round trip.
	assert(MapDecompilerStrategyFromString(QStringLiteral("Tree")) == MapDecompilerStrategy::Tree);
	assert(MapDecompilerStrategyFromString(QStringLiteral("FaceToBrush")) == MapDecompilerStrategy::FaceToBrush);
	assert(MapDecompilerStrategyFromString(QStringLiteral("faceToBrush")) == MapDecompilerStrategy::FaceToBrush);
	assert(MapDecompilerStrategyFromString(QStringLiteral("")) == MapDecompilerStrategy::Tree);
	assert(MapDecompilerStrategyFromString(QStringLiteral("garbage")) == MapDecompilerStrategy::Tree);

	assert(MapDecompilerBrushOptimizationToString(MapDecompilerBrushOptimization::FewestBrushes)
		== QStringLiteral("FewestBrushes"));
	assert(MapDecompilerBrushOptimizationFromString(QStringLiteral("fewestbrushes"))
		== MapDecompilerBrushOptimization::FewestBrushes);
	assert(MapDecompilerBrushOptimizationFromString(QStringLiteral("")) ==
		MapDecompilerBrushOptimization::BestTextureMatch);

	std::cout << "Strategy and optimization names: OK\n";
}

void TestTreeArguments()
{
	MapDecompilerOptions options;

	options.Strategy = MapDecompilerStrategy::Tree;
	options.ApplyNullToGeneratedFaces = true;
	options.AlwaysGenerateOriginBrushes = false;
	options.MergeBrushes = true;
	options.IncludeLiquids = false;
	options.BrushOptimization = MapDecompilerBrushOptimization::FewestBrushes;
	options.TriggerEntityWildcards = QStringList{QStringLiteral("trigger_*"), QStringLiteral("func_*")};
	options.GenerateWadFile = false;
	options.DestinationDirectory = QStringLiteral("/tmp/out");

	const auto arguments = BuildMapDecompilerArguments(options, QStringLiteral("/maps/test.bsp"));

	const QStringList expected{
		QStringLiteral("Tree"),
		QStringLiteral("/maps/test.bsp"),
		QStringLiteral("--destination"),
		QStringLiteral("/tmp/out"),
		QStringLiteral("--generate-wad-file"),
		QStringLiteral("false"),
		QStringLiteral("--apply-null"),
		QStringLiteral("true"),
		QStringLiteral("--generate-origin-brushes"),
		QStringLiteral("false"),
		QStringLiteral("--merge-brushes"),
		QStringLiteral("true"),
		QStringLiteral("--include-liquids"),
		QStringLiteral("false"),
		QStringLiteral("--brush-optimization"),
		QStringLiteral("FewestBrushes"),
		QStringLiteral("--trigger-wildcard"),
		QStringLiteral("trigger_*"),
		QStringLiteral("--trigger-wildcard"),
		QStringLiteral("func_*"),
	};

	if (arguments != expected)
	{
		std::cerr << "Tree arguments mismatch:\n  got: " << arguments.join(QLatin1Char('|')).toStdString()
				  << "\n  expected: " << expected.join(QLatin1Char('|')).toStdString() << '\n';
		assert(false);
	}

	// The file has to come directly after the verb; the tool's positional list is variadic.
	assert(arguments.at(0) == QStringLiteral("Tree"));
	assert(arguments.at(1) == QStringLiteral("/maps/test.bsp"));

	std::cout << "Tree argument list: OK\n";
}

void TestFaceToBrushArguments()
{
	MapDecompilerOptions options;

	options.Strategy = MapDecompilerStrategy::FaceToBrush;
	options.ApplyNullToGeneratedFaces = true;
	options.MergeBrushes = true;
	options.TriggerEntityWildcards = QStringList{QStringLiteral("trigger_*")};
	options.GenerateWadFile = true;

	const auto arguments = BuildMapDecompilerArguments(options, QStringLiteral("C:/maps/test.bsp"));

	// The FaceToBrush verb of the tool does not accept the tree-only options.
	assert(!arguments.contains(QStringLiteral("--apply-null")));
	assert(!arguments.contains(QStringLiteral("--merge-brushes")));
	assert(!arguments.contains(QStringLiteral("--trigger-wildcard")));
	assert(!arguments.contains(QStringLiteral("--generate-origin-brushes")));
	assert(!arguments.contains(QStringLiteral("--include-liquids")));
	assert(!arguments.contains(QStringLiteral("--brush-optimization")));
	assert(!arguments.contains(QStringLiteral("--destination")));

	assert(arguments.contains(QStringLiteral("--generate-wad-file")));
	assert(arguments.at(0) == QStringLiteral("FaceToBrush"));

	std::cout << "FaceToBrush argument list: OK\n";
}

void TestWildcardSplitAndJoin()
{
	const auto wildcards = SplitMapDecompilerWildcards(QStringLiteral(" trigger_*, func_*, ,trigger_* ,door_* "));

	assert(wildcards == QStringList({QStringLiteral("trigger_*"), QStringLiteral("func_*"),
		QStringLiteral("door_*")}));

	assert(JoinMapDecompilerWildcards(wildcards) == QStringLiteral("trigger_*, func_*, door_*"));
	assert(SplitMapDecompilerWildcards(QString{}).isEmpty());

	std::cout << "Wildcard parsing: OK\n";
}

void TestProgramResolution()
{
	const auto directory = QDir{QString::fromStdString(TestDirectory.string())};

	// A native executable path is used as-is and needs no runtime.
	{
		const auto exePath = directory.filePath(QStringLiteral("MapDecompilerCmdLine.exe"));

		const auto program = FindMapDecompilerProgram(exePath);

		assert(program.IsValid());
		assert(!program.RequiresRuntime);
		assert(program.Executable == exePath);
		assert(program.ProgramPath == QFileInfo{exePath}.absoluteFilePath());
	}

	// A .dll is launched through the .NET runtime; without dotnet it is unusable.
	{
		const auto dllPath = directory.filePath(QStringLiteral("MapDecompilerCmdLine.dll"));

		const auto program = FindMapDecompilerProgram(dllPath);

		const auto dotnet = QStandardPaths::findExecutable(QStringLiteral("dotnet"));

		if (dotnet.isEmpty())
		{
			assert(!program.IsValid());
		}
		else
		{
			assert(program.IsValid());
			assert(program.RequiresRuntime);
			assert(program.Executable == dotnet);
			assert(program.ProgramPath == QFileInfo{dllPath}.absoluteFilePath());
			assert(program.GetDisplayName().contains(QStringLiteral("MapDecompilerCmdLine.dll")));
		}
	}

	// A bogus override must not be returned as if it had been found.
	{
		const auto bogusPath = directory.filePath(QStringLiteral("does-not-exist.exe"));

		const auto program = FindMapDecompilerProgram(bogusPath);

		assert(!program.IsValid() || program.ProgramPath != bogusPath);
	}

	std::cout << "Program resolution: OK\n";
}
}

int main(int argc, char* argv[])
{
	// FindMapDecompilerProgram uses the application directory, so an instance is required.
	QCoreApplication application{argc, argv};

	std::filesystem::remove_all(TestDirectory);
	std::filesystem::create_directories(TestDirectory);

	WriteTextFile(TestDirectory / "MapDecompilerCmdLine.exe");
	WriteTextFile(TestDirectory / "MapDecompilerCmdLine.dll");

	TestStrategyNames();
	TestTreeArguments();
	TestFaceToBrushArguments();
	TestWildcardSplitAndJoin();
	TestProgramResolution();

	std::filesystem::remove_all(TestDirectory);

	return 0;
}
