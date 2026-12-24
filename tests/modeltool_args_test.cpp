/*
Standalone test for the model tool program lookup and argument building.

Build line (Linux, from utils/hlam):

g++ -std=c++20 -O0 -g -fPIC -Isrc/hlam \
  -I../../build/hlam \
  -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5 \
  -isystem $HOME/.local/opt/qt5/usr/include/x86_64-linux-gnu/qt5/QtCore \
  tests/modeltool_args_test.cpp \
  src/hlam/plugins/halflife/studiomodel/ModelToolProgram.cpp \
  $HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu/libQt5Core.so.5 \
  -Wl,-rpath,$HOME/.local/opt/qt5/usr/lib/x86_64-linux-gnu -o modeltool_args_test \
  && ./modeltool_args_test
*/

#include <cassert>
#include <cstdio>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStringList>

#include "plugins/halflife/studiomodel/ModelToolProgram.hpp"

namespace
{
void TestExecutableNames()
{
	assert(GetModelToolExecutableName(ModelTool::Decompile).startsWith(QStringLiteral("mdldec")));
	assert(GetModelToolExecutableName(ModelTool::Compile).startsWith(QStringLiteral("studiomdl")));

#ifdef Q_OS_WIN
	assert(GetModelToolExecutableName(ModelTool::Decompile).endsWith(QStringLiteral(".exe")));
#endif
}

void TestDecompileArguments()
{
	const QStringList expected
	{
		QDir::toNativeSeparators(QStringLiteral("/tmp/models/foo.mdl")),
		QDir::toNativeSeparators(QStringLiteral("/tmp/out")),
	};

	const auto arguments = BuildModelToolArguments(ModelTool::Decompile,
		QStringLiteral("/tmp/models/foo.mdl"), QStringLiteral("/tmp/out"));

	assert(arguments == expected);
}

void TestDecompileWithoutOutputDirectory()
{
	// Empty destination means "next to the model": the tool must not get a second argument.
	const auto arguments = BuildModelToolArguments(ModelTool::Decompile,
		QStringLiteral("/tmp/models/foo.mdl"), {});

	assert(arguments.size() == 1);
	assert(arguments.front() == QDir::toNativeSeparators(QStringLiteral("/tmp/models/foo.mdl")));
}

void TestCompileArguments()
{
	// studiomdl takes only the QC; the output path comes from the QC's $modelname.
	const auto arguments = BuildModelToolArguments(ModelTool::Compile,
		QStringLiteral("/tmp/models/foo.qc"), QStringLiteral("/tmp/out"));

	assert(arguments.size() == 1);
	assert(arguments.front() == QDir::toNativeSeparators(QStringLiteral("/tmp/models/foo.qc")));
}

void TestWorkingDirectory()
{
	assert(GetModelToolWorkingDirectory(ModelTool::Decompile, QStringLiteral("/a/b/model.mdl"))
		== QStringLiteral("/a/b"));
	assert(GetModelToolWorkingDirectory(ModelTool::Compile, QStringLiteral("/a/b/model.qc"))
		== QStringLiteral("/a/b"));
}

void TestProgramLookup()
{
	// Nothing configured and nothing installed: the result is invalid but must not crash.
	const auto missing = FindModelToolProgram(ModelTool::Decompile, QStringLiteral("/does/not/exist"));
	assert(!missing.IsValid());

	// Explicit override wins when the file exists.
	const auto self = FindModelToolProgram(ModelTool::Decompile, QCoreApplication::applicationFilePath());

	assert(self.IsValid());
	assert(self.Executable == QFileInfo{QCoreApplication::applicationFilePath()}.absoluteFilePath());
}
}

int main(int argc, char* argv[])
{
	QCoreApplication application{argc, argv};

	TestExecutableNames();
	TestDecompileArguments();
	TestDecompileWithoutOutputDirectory();
	TestCompileArguments();
	TestWorkingDirectory();
	TestProgramLookup();

	std::puts("modeltool_args_test: all checks passed");
	return 0;
}
