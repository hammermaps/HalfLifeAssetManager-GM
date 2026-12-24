#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "application/AssetManager.hpp"
#include "ui/MainWindow.hpp"

#include "plugins/halflife/studiomodel/ModelToolDialog.hpp"
#include "plugins/halflife/studiomodel/ModelToolJob.hpp"
#include "plugins/halflife/studiomodel/ModelToolSettings.hpp"

ModelToolDialog::ModelToolDialog(AssetManager* application, ModelToolSettings* settings, ModelTool tool,
	const QString& inputFileName, QWidget* parent)
	: QDialog{parent}
	, _application{application}
	, _settings{settings}
{
	setWindowTitle(QStringLiteral("Model Tools"));
	resize(720, 520);

	_modeCombo = new QComboBox{this};
	_modeCombo->addItem(QStringLiteral("Decompile model (.mdl to SMD, QC and bitmaps)"),
		static_cast<int>(ModelTool::Decompile));
	_modeCombo->addItem(QStringLiteral("Compile model (.qc to .mdl)"),
		static_cast<int>(ModelTool::Compile));
	_modeCombo->setCurrentIndex(_modeCombo->findData(static_cast<int>(tool)));

	_inputEdit = new QLineEdit{this};
	_inputBrowseButton = new QPushButton{QStringLiteral("Browse..."), this};

	auto inputRow = new QHBoxLayout;
	inputRow->addWidget(_inputEdit, 1);
	inputRow->addWidget(_inputBrowseButton);

	_outputEdit = new QLineEdit{_settings->GetOutputDirectory(), this};
	_outputEdit->setPlaceholderText(QStringLiteral("next to the model"));
	_outputBrowseButton = new QPushButton{QStringLiteral("Browse..."), this};

	auto outputRow = new QHBoxLayout;
	outputRow->addWidget(_outputEdit, 1);
	outputRow->addWidget(_outputBrowseButton);

	auto form = new QFormLayout;
	form->addRow(QStringLiteral("Action"), _modeCombo);
	form->addRow(QStringLiteral("Input file"), inputRow);
	form->addRow(QStringLiteral("Output directory"), outputRow);

	_logView = new QPlainTextEdit{this};
	_logView->setReadOnly(true);
	_logView->setLineWrapMode(QPlainTextEdit::NoWrap);
	_logView->setPlaceholderText(QStringLiteral("Tool output"));

	_statusLabel = new QLabel{this};
	_statusLabel->setWordWrap(true);

	_runButton = new QPushButton{QStringLiteral("Run"), this};
	_runButton->setDefault(true);
	_cancelButton = new QPushButton{QStringLiteral("Cancel"), this};
	_cancelButton->setEnabled(false);
	_closeButton = new QPushButton{QStringLiteral("Close"), this};

	auto buttonRow = new QHBoxLayout;
	buttonRow->addWidget(_statusLabel, 1);
	buttonRow->addWidget(_runButton);
	buttonRow->addWidget(_cancelButton);
	buttonRow->addWidget(_closeButton);

	auto layout = new QVBoxLayout{this};
	layout->addLayout(form);
	layout->addWidget(_logView, 1);
	layout->addLayout(buttonRow);

	connect(_modeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ModelToolDialog::OnModeChanged);
	connect(_inputBrowseButton, &QPushButton::clicked, this, &ModelToolDialog::OnBrowseInput);
	connect(_outputBrowseButton, &QPushButton::clicked, this, &ModelToolDialog::OnBrowseOutput);
	connect(_runButton, &QPushButton::clicked, this, &ModelToolDialog::OnRun);
	connect(_cancelButton, &QPushButton::clicked, this, &ModelToolDialog::OnCancel);
	connect(_closeButton, &QPushButton::clicked, this, &QDialog::reject);

	if (!inputFileName.isEmpty())
	{
		_inputEdit->setText(QDir::toNativeSeparators(inputFileName));
	}

	if (_outputEdit->text().isEmpty() && !inputFileName.isEmpty())
	{
		_outputEdit->setText(QDir::toNativeSeparators(QFileInfo{inputFileName}.absolutePath()));
	}

	UpdateInputFilter();
	OnModeChanged();
}

ModelToolDialog::~ModelToolDialog()
{
	if (_job)
	{
		_job->Cancel();
	}
}

void ModelToolDialog::accept()
{
	// Enter in a line edit should start the run, not close the dialog mid-run.
	if (_job && _job->IsRunning())
	{
		return;
	}

	QDialog::accept();
}

void ModelToolDialog::OnBrowseInput()
{
	const bool decompile = _modeCombo->currentData().toInt() == static_cast<int>(ModelTool::Decompile);

	const auto fileName = QFileDialog::getOpenFileName(this,
		decompile ? QStringLiteral("Select a model") : QStringLiteral("Select a QC file"),
		_inputEdit->text(),
		decompile ? QStringLiteral("Studio models (*.mdl);;All files (*)")
			: QStringLiteral("QC scripts (*.qc);;All files (*)"));

	if (!fileName.isEmpty())
	{
		_inputEdit->setText(QDir::toNativeSeparators(fileName));

		if (decompile && _outputEdit->text().isEmpty())
		{
			_outputEdit->setText(QDir::toNativeSeparators(QFileInfo{fileName}.absolutePath()));
		}
	}
}

void ModelToolDialog::OnBrowseOutput()
{
	const auto directory = QFileDialog::getExistingDirectory(this, QStringLiteral("Select the output directory"),
		_outputEdit->text(), QFileDialog::ShowDirsOnly);

	if (!directory.isEmpty())
	{
		_outputEdit->setText(QDir::toNativeSeparators(directory));
	}
}

void ModelToolDialog::OnModeChanged()
{
	const bool decompile = _modeCombo->currentData().toInt() == static_cast<int>(ModelTool::Decompile);

	_outputEdit->setEnabled(decompile);
	_outputBrowseButton->setEnabled(decompile);

	UpdateInputFilter();
}

void ModelToolDialog::UpdateInputFilter()
{
	const bool decompile = _modeCombo->currentData().toInt() == static_cast<int>(ModelTool::Decompile);

	_inputEdit->setPlaceholderText(decompile ? QStringLiteral("model.mdl") : QStringLiteral("model.qc"));
}

void ModelToolDialog::OnRun()
{
	if (_job && _job->IsRunning())
	{
		return;
	}

	const auto tool = static_cast<ModelTool>(_modeCombo->currentData().toInt());
	const auto inputFileName = QDir::fromNativeSeparators(_inputEdit->text().trimmed());

	if (inputFileName.isEmpty())
	{
		_statusLabel->setText(QStringLiteral("Select an input file first."));
		return;
	}

	const auto& overridePath = tool == ModelTool::Decompile
		? _settings->GetDecompilerPath()
		: _settings->GetCompilerPath();

	const auto program = FindModelToolProgram(tool, overridePath);

	if (!program.IsValid())
	{
		_statusLabel->setText(QStringLiteral("The tool was not found. Set its path in Tools > Options > Model Tools."));
		return;
	}

	const auto outputDirectory = tool == ModelTool::Decompile
		? QDir::fromNativeSeparators(_outputEdit->text().trimmed())
		: QString{};

	_job = new ModelToolJob{this};

	connect(_job, &ModelToolJob::LineReceived, this, &ModelToolDialog::OnLineReceived);
	connect(_job, &ModelToolJob::Finished, this, &ModelToolDialog::OnFinished);

	_logView->clear();
	_statusLabel->clear();

	if (!_job->Start(program, tool, inputFileName, outputDirectory))
	{
		_statusLabel->setText(_job->GetLastError());
		_job->deleteLater();
		_job = nullptr;
		return;
	}

	// Only decompiling has an output directory; compiling must not clear the saved one.
	if (tool == ModelTool::Decompile)
	{
		_settings->SetOutputDirectory(outputDirectory);
		_settings->SaveSettings();
	}

	_statusLabel->setText(QStringLiteral("Running %1...").arg(QFileInfo{program.Executable}.fileName()));
	_runButton->setEnabled(false);
	_cancelButton->setEnabled(true);
}

void ModelToolDialog::OnCancel()
{
	if (_job)
	{
		_job->Cancel();
	}
}

void ModelToolDialog::OnLineReceived(const QString& line)
{
	_logView->appendPlainText(line);
}

void ModelToolDialog::OnFinished(bool success, const QString& errorMessage)
{
	_runButton->setEnabled(true);
	_cancelButton->setEnabled(false);

	if (success)
	{
		_statusLabel->setText(QStringLiteral("Finished."));
	}
	else
	{
		_statusLabel->setText(errorMessage);
		_logView->appendPlainText(QStringLiteral("*** %1").arg(errorMessage));
	}

	if (_job)
	{
		_job->deleteLater();
		_job = nullptr;
	}
}
