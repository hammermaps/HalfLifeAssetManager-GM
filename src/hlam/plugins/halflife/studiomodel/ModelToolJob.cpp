#include <QFileInfo>

#include "plugins/halflife/studiomodel/ModelToolJob.hpp"

ModelToolJob::ModelToolJob(QObject* parent)
	: QObject{parent}
	, _process{new QProcess{this}}
{
	_process->setProcessChannelMode(QProcess::MergedChannels);

	connect(_process, &QProcess::readyReadStandardOutput, this, &ModelToolJob::OnReadyReadStandardOutput);
	connect(_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
		this, &ModelToolJob::OnProcessFinished);
	connect(_process, &QProcess::errorOccurred, this, &ModelToolJob::OnProcessError);
}

ModelToolJob::~ModelToolJob()
{
	// Never leave a tool running that outlives its owner.
	if (_process->state() != QProcess::NotRunning)
	{
		_process->kill();
		_process->waitForFinished(1000);
	}
}

bool ModelToolJob::Start(const ModelToolProgram& program, ModelTool tool, const QString& inputFileName,
	const QString& outputDirectory)
{
	if (_started)
	{
		return false;
	}

	if (!program.IsValid())
	{
		_lastError = QStringLiteral("The model tool executable could not be found.");
		return false;
	}

	const QFileInfo input{inputFileName};

	if (!input.exists() || !input.isFile())
	{
		_lastError = QStringLiteral("The input file does not exist: %1").arg(inputFileName);
		return false;
	}

	const auto workingDirectory = GetModelToolWorkingDirectory(tool, input.absoluteFilePath());

	if (!QFileInfo{workingDirectory}.isDir())
	{
		_lastError = QStringLiteral("The working directory does not exist: %1").arg(workingDirectory);
		return false;
	}

	_tool = tool;
	_inputFileName = input.absoluteFilePath();

	_process->setWorkingDirectory(workingDirectory);
	_process->setProgram(program.Executable);
	_process->setArguments(BuildModelToolArguments(tool, _inputFileName, outputDirectory));

	_started = true;

	_process->start();

	if (!_process->waitForStarted(5000))
	{
		_lastError = QStringLiteral("Could not start \"%1\": %2").arg(program.Executable, _process->errorString());
		_started = false;
		return false;
	}

	return true;
}

void ModelToolJob::Cancel()
{
	if (_process->state() == QProcess::NotRunning)
	{
		return;
	}

	_cancelled = true;

	// Neither tool handles a graceful shutdown, so kill instead of terminate.
	_process->kill();
}

bool ModelToolJob::IsRunning() const
{
	return _process->state() != QProcess::NotRunning;
}

void ModelToolJob::OnReadyReadStandardOutput()
{
	_buffer += QString::fromLocal8Bit(_process->readAllStandardOutput());

	EmitBufferedLines(false);
}

void ModelToolJob::OnProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
	_buffer += QString::fromLocal8Bit(_process->readAllStandardOutput());

	EmitBufferedLines(true);

	if (_cancelled)
	{
		emit Finished(false, QStringLiteral("Cancelled."));
		return;
	}

	if (exitStatus == QProcess::CrashExit)
	{
		emit Finished(false, QStringLiteral("The model tool crashed."));
		return;
	}

	if (exitCode != 0)
	{
		emit Finished(false, QStringLiteral("The model tool exited with code %1.").arg(exitCode));
		return;
	}

	emit Finished(true, {});
}

void ModelToolJob::OnProcessError(QProcess::ProcessError error)
{
	if (error == QProcess::FailedToStart)
	{
		_lastError = _process->errorString();

		if (_started)
		{
			_started = false;
			emit Finished(false, _lastError);
		}
	}
}

void ModelToolJob::EmitBufferedLines(bool flush)
{
	int newlineIndex = _buffer.indexOf(QLatin1Char('\n'));

	while (newlineIndex != -1)
	{
		auto line = _buffer.left(newlineIndex);

		if (line.endsWith(QLatin1Char('\r')))
		{
			line.chop(1);
		}

		emit LineReceived(line);

		_buffer.remove(0, newlineIndex + 1);

		newlineIndex = _buffer.indexOf(QLatin1Char('\n'));
	}

	if (flush && !_buffer.isEmpty())
	{
		emit LineReceived(_buffer);
		_buffer.clear();
	}
}
