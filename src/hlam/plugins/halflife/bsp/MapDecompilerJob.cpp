#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "application/AssetIO.hpp"
#include "application/AssetManager.hpp"
#include "formats/bsp/BspFile.hpp"
#include "qt/QtLogging.hpp"
#include "utility/IOUtils.hpp"

#include "plugins/halflife/bsp/MapDecompilerJob.hpp"

MapDecompilerJob::MapDecompilerJob(AssetManager* application, QObject* parent)
	: QObject{parent}
	, _application{application}
	, _process{new QProcess(this)}
{
	_process->setProcessChannelMode(QProcess::MergedChannels);

	connect(_process, &QProcess::readyReadStandardOutput, this, &MapDecompilerJob::OnReadyReadStandardOutput);
	connect(_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
		this, &MapDecompilerJob::OnProcessFinished);
	connect(_process, &QProcess::errorOccurred, this, &MapDecompilerJob::OnProcessError);
}

MapDecompilerJob::~MapDecompilerJob()
{
	if (IsRunning())
	{
		_process->kill();
		_process->waitForFinished(3000);
	}
}

bool MapDecompilerJob::Start(const MapDecompilerProgram& program, const MapDecompilerOptions& options,
	const QString& bspFileName)
{
	_lastError.clear();

	if (IsRunning())
	{
		_lastError = "A decompilation is already running";
		return false;
	}

	if (!program.IsValid())
	{
		_lastError = "The map decompiler program could not be found. Check Tools > Options > Map Decompiler.";
		return false;
	}

	const QFileInfo bspInfo{bspFileName};

	if (!bspInfo.exists() || !bspInfo.isFile())
	{
		_lastError = QString{"Map file \"%1\" does not exist"}.arg(QDir::toNativeSeparators(bspFileName));
		return false;
	}

	_program = program;
	_options = options;
	_bspFileName = bspInfo.absoluteFilePath();
	_cancelled = false;
	_buffer.clear();

	_destinationDirectory = _options.DestinationDirectory;

	if (_destinationDirectory.isEmpty())
	{
		_destinationDirectory = bspInfo.absolutePath();
	}

	QDir destination{_destinationDirectory};

	if (!destination.exists() && !QDir{}.mkpath(_destinationDirectory))
	{
		_lastError = QString{"Could not create output directory \"%1\""}.arg(QDir::toNativeSeparators(
			_destinationDirectory));
		return false;
	}

	_options.DestinationDirectory = destination.absolutePath();

	const QString readableFileName = GetReadableBspFileName();

	if (readableFileName.isEmpty())
	{
		return false;
	}

	QStringList arguments = BuildMapDecompilerArguments(_options, readableFileName);

	if (_program.RequiresRuntime)
	{
		arguments.prepend(_program.ProgramPath);
	}

	_application->GetLogger()->info("Decompiling \"{}\" with {} {}",
		QDir::toNativeSeparators(_bspFileName), _program.Executable, arguments.join(QLatin1Char(' ')));

	// Run in the output directory so a tool that ignores --destination still writes next to the map.
	_process->setWorkingDirectory(destination.absolutePath());
	_process->start(_program.Executable, arguments);

	_started = _process->waitForStarted(5000);

	if (!_started)
	{
		_lastError = QString{"Could not start \"%1\": %2"}.arg(_program.Executable, _process->errorString());
		_application->GetLogger()->error("{}", _lastError);
		return false;
	}

	return true;
}

QString MapDecompilerJob::GetReadableBspFileName()
{
	_unpackDirectory.reset();

	std::unique_ptr<FILE, decltype(&::fclose)> file{
		utf8_exclusive_read_fopen(_bspFileName.toStdString().c_str(), true), &::fclose};

	try
	{
		std::vector<std::byte> data;

		if (!file || !bsp::UnpackBspFile(file.get(), data))
		{
			return _bspFileName;
		}

		_unpackDirectory = std::make_unique<QTemporaryDir>();

		// The tool names its output after the input file
		QFile output{_unpackDirectory->filePath(QFileInfo{_bspFileName}.fileName())};

		if (output.open(QIODevice::WriteOnly)
			&& output.write(reinterpret_cast<const char*>(data.data()), static_cast<qint64>(data.size()))
				== static_cast<qint64>(data.size()))
		{
			return output.fileName();
		}

		_lastError = "Could not write the unpacked map to a temporary folder";
	}
	catch (const AssetException& e)
	{
		_lastError = QString::fromUtf8(e.what());
	}

	return {};
}

void MapDecompilerJob::Cancel()
{
	if (!IsRunning())
	{
		return;
	}

	_cancelled = true;

	_application->GetLogger()->warn("Cancelling decompilation of \"{}\"", QDir::toNativeSeparators(_bspFileName));

	// The tool has no signal handler, so terminate would be ignored on Linux too.
	_process->kill();
}

bool MapDecompilerJob::IsRunning() const
{
	return _started && _process->state() != QProcess::ProcessState::NotRunning;
}

void MapDecompilerJob::OnReadyReadStandardOutput()
{
	_buffer += QString::fromUtf8(_process->readAllStandardOutput());

	EmitBufferedLines(false);
}

void MapDecompilerJob::EmitBufferedLines(bool flush)
{
	const auto lines = _buffer.split(QLatin1Char('\n'));

	if (!flush)
	{
		// Keep the unfinished tail in the buffer until the newline arrives.
		_buffer = lines.back();
	}
	else
	{
		_buffer.clear();
	}

	const auto lineCount = flush ? lines.size() : lines.size() - 1;

	for (int i = 0; i < lineCount; ++i)
	{
		const auto line = lines[i].trimmed();

		if (!line.isEmpty())
		{
			emit LineReceived(line);
		}
	}
}

void MapDecompilerJob::OnProcessError(QProcess::ProcessError error)
{
	if (error == QProcess::ProcessError::FailedToStart)
	{
		_lastError = QString{"Could not start \"%1\": %2"}.arg(_program.Executable, _process->errorString());
	}
}

void MapDecompilerJob::OnProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
	EmitBufferedLines(true);

	_started = false;
	_unpackDirectory.reset();

	const QFileInfo bspInfo{_bspFileName};

	const auto baseName = QDir{_destinationDirectory}.filePath(bspInfo.completeBaseName());

	const QString mapFileName = baseName + QStringLiteral(".map");

	const QString wadFileName = baseName + QStringLiteral("_generated.wad");

	const bool success = !_cancelled
		&& exitStatus == QProcess::ExitStatus::NormalExit
		&& exitCode == 0
		&& QFileInfo::exists(mapFileName);

	QString errorMessage;

	if (!success)
	{
		if (_cancelled)
		{
			errorMessage = QStringLiteral("Cancelled");
		}
		else if (!_lastError.isEmpty())
		{
			errorMessage = _lastError;
		}
		else
		{
			errorMessage = QString{"The map decompiler exited with code %1"}.arg(exitCode);
		}

		// Do not leave a half written result behind if the tool failed late.
		if (!QFileInfo::exists(mapFileName))
		{
			QFile::remove(wadFileName);
		}

		_application->GetLogger()->error("Decompiling \"{}\" failed: {}",
			QDir::toNativeSeparators(_bspFileName), errorMessage);
	}
	else
	{
		_application->GetLogger()->info("Decompiled \"{}\" to \"{}\"",
			QDir::toNativeSeparators(_bspFileName), QDir::toNativeSeparators(mapFileName));
	}

	emit Finished(success, success ? mapFileName : QString{},
		success && QFileInfo::exists(wadFileName) ? wadFileName : QString{}, errorMessage);
}
