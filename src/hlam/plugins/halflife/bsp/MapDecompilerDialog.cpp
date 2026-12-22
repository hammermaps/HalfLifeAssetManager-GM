#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QVBoxLayout>

#include "application/AssetManager.hpp"

#include "plugins/halflife/bsp/MapDecompilerDialog.hpp"
#include "plugins/halflife/bsp/MapDecompilerJob.hpp"
#include "plugins/halflife/bsp/MapDecompilerProgram.hpp"
#include "plugins/halflife/bsp/MapDecompilerSettings.hpp"

MapDecompilerDialog::MapDecompilerDialog(AssetManager* application, MapDecompilerSettings* settings, QWidget* parent)
	: QDialog{parent, Qt::WindowContextHelpButtonHint | Qt::WindowCloseButtonHint}
	, _application{application}
	, _settings{settings}
	, _job{new MapDecompilerJob{application, this}}
{
	setWindowTitle(QStringLiteral("Decompile Map"));
	resize(720, 620);

	_mapFileEdit = new QLineEdit{this};
	_browseMapFileButton = new QPushButton{QStringLiteral("Browse..."), this};
	_destinationEdit = new QLineEdit{this};
	_browseDestinationButton = new QPushButton{QStringLiteral("Browse..."), this};

	_strategyCombo = new QComboBox{this};
	_strategyCombo->addItem(QStringLiteral("Tree (walk the BSP tree)"),
		static_cast<int>(MapDecompilerStrategy::Tree));
	_strategyCombo->addItem(QStringLiteral("Face to brush (one brush per face)"),
		static_cast<int>(MapDecompilerStrategy::FaceToBrush));

	_applyNullCheck = new QCheckBox{QStringLiteral("Apply NULL to generated faces"), this};
	_originBrushesCheck = new QCheckBox{QStringLiteral("Always generate origin brushes"), this};
	_mergeBrushesCheck = new QCheckBox{QStringLiteral("Merge brushes"), this};
	_includeLiquidsCheck = new QCheckBox{QStringLiteral("Include liquids"), this};
	_generateWadCheck = new QCheckBox{QStringLiteral("Write _generated.wad for embedded textures"), this};

	_brushOptimizationCombo = new QComboBox{this};
	_brushOptimizationCombo->addItem(QStringLiteral("Best texture match"),
		static_cast<int>(MapDecompilerBrushOptimization::BestTextureMatch));
	_brushOptimizationCombo->addItem(QStringLiteral("Fewest brushes"),
		static_cast<int>(MapDecompilerBrushOptimization::FewestBrushes));

	_wildcardsEdit = new QLineEdit{this};
	_wildcardsEdit->setPlaceholderText(QStringLiteral("trigger_*, func_*"));

	_programLabel = new QLabel{this};
	_programLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

	auto mapFileRow = new QHBoxLayout;
	mapFileRow->addWidget(_mapFileEdit, 1);
	mapFileRow->addWidget(_browseMapFileButton);

	auto destinationRow = new QHBoxLayout;
	destinationRow->addWidget(_destinationEdit, 1);
	destinationRow->addWidget(_browseDestinationButton);

	auto inputForm = new QFormLayout;
	inputForm->addRow(QStringLiteral("Map file"), mapFileRow);
	inputForm->addRow(QStringLiteral("Output directory"), destinationRow);
	inputForm->addRow(QStringLiteral("Strategy"), _strategyCombo);

	auto optionsBox = new QGroupBox{QStringLiteral("Face to brush options"), this};
	auto optionsLayout = new QVBoxLayout{optionsBox};
	optionsLayout->addWidget(_applyNullCheck);
	optionsLayout->addWidget(_originBrushesCheck);
	optionsLayout->addWidget(_mergeBrushesCheck);
	optionsLayout->addWidget(_includeLiquidsCheck);

	auto optimizationForm = new QFormLayout;
	optimizationForm->addRow(QStringLiteral("Brush optimization"), _brushOptimizationCombo);
	optimizationForm->addRow(QStringLiteral("Trigger wildcards"), _wildcardsEdit);
	optimizationForm->addRow(QString{}, _generateWadCheck);

	auto mainLayout = new QVBoxLayout{this};
	mainLayout->addLayout(inputForm);
	mainLayout->addWidget(optionsBox);
	mainLayout->addLayout(optimizationForm);

	QFormLayout* programForm = new QFormLayout;
	programForm->addRow(QStringLiteral("Program"), _programLabel);
	mainLayout->addLayout(programForm);

	_logView = new QPlainTextEdit{this};
	_logView->setReadOnly(true);
	_logView->setLineWrapMode(QPlainTextEdit::NoWrap);
	_logView->setMinimumHeight(180);

	QFont monospaceFont{QStringLiteral("monospace")};
	monospaceFont.setStyleHint(QFont::TypeWriter);
	_logView->setFont(monospaceFont);

	mainLayout->addWidget(_logView, 1);

	_decompileButton = new QPushButton{QStringLiteral("Decompile"), this};
	_decompileButton->setDefault(true);
	_cancelButton = new QPushButton{QStringLiteral("Cancel Decompilation"), this};
	_closeButton = new QPushButton{QStringLiteral("Close"), this};

	auto buttonRow = new QHBoxLayout;
	buttonRow->addStretch(1);
	buttonRow->addWidget(_decompileButton);
	buttonRow->addWidget(_cancelButton);
	buttonRow->addWidget(_closeButton);

	mainLayout->addLayout(buttonRow);

	connect(_browseMapFileButton, &QPushButton::clicked, this, &MapDecompilerDialog::OnBrowseMapFile);
	connect(_browseDestinationButton, &QPushButton::clicked, this, &MapDecompilerDialog::OnBrowseDestination);
	connect(_decompileButton, &QPushButton::clicked, this, &MapDecompilerDialog::OnDecompile);
	connect(_cancelButton, &QPushButton::clicked, this, &MapDecompilerDialog::OnCancel);
	connect(_closeButton, &QPushButton::clicked, this, &QDialog::close);

	connect(_strategyCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
		this, &MapDecompilerDialog::OnStrategyChanged);

	connect(_job, &MapDecompilerJob::LineReceived, this, &MapDecompilerDialog::OnJobLineReceived);
	connect(_job, &MapDecompilerJob::Finished, this, &MapDecompilerDialog::OnJobFinished);

	SetOptions(_settings->GetOptions());

	UpdateProgramLabel();
	SetRunning(false);
}

MapDecompilerDialog::~MapDecompilerDialog() = default;

void MapDecompilerDialog::SetMapFile(const QString& fileName)
{
	_mapFileEdit->setText(QDir::toNativeSeparators(fileName));

	if (_destinationEdit->text().isEmpty())
	{
		_destinationEdit->setText(QFileInfo{fileName}.absolutePath());
	}
}

void MapDecompilerDialog::OnBrowseMapFile()
{
	const auto fileName = QFileDialog::getOpenFileName(this, QStringLiteral("Select Map File"),
		QFileInfo{_mapFileEdit->text()}.absolutePath(),
		QStringLiteral("Half-Life maps (*.bsp);;All Files (*.*)"));

	if (!fileName.isEmpty())
	{
		SetMapFile(fileName);
	}
}

void MapDecompilerDialog::OnBrowseDestination()
{
	const auto directory = QFileDialog::getExistingDirectory(this, QStringLiteral("Select Output Directory"),
		_destinationEdit->text());

	if (!directory.isEmpty())
	{
		_destinationEdit->setText(QDir::toNativeSeparators(directory));
	}
}

void MapDecompilerDialog::OnStrategyChanged()
{
	UpdateTreeOnlyOptionsEnabled();

	// Clear stale output from a previous strategy.
	if (!_job->IsRunning())
	{
		_logView->clear();
	}
}

void MapDecompilerDialog::UpdateTreeOnlyOptionsEnabled()
{
	const bool isTree = static_cast<MapDecompilerStrategy>(_strategyCombo->currentData().toInt())
		== MapDecompilerStrategy::Tree;
	const bool enabled = isTree && !_running;

	_applyNullCheck->setEnabled(enabled);
	_originBrushesCheck->setEnabled(enabled);
	_mergeBrushesCheck->setEnabled(enabled);
	_includeLiquidsCheck->setEnabled(enabled);
	_brushOptimizationCombo->setEnabled(enabled);
	_wildcardsEdit->setEnabled(enabled);
}

void MapDecompilerDialog::OnDecompile()
{
	const auto mapFile = _mapFileEdit->text().trimmed();

	if (mapFile.isEmpty() || !QFileInfo::exists(mapFile))
	{
		AppendLog(QStringLiteral("Select an existing .bsp file first."));
		return;
	}

	MapDecompilerOptions options = GetOptions();

	options.DestinationDirectory = _destinationEdit->text().trimmed();

	_settings->SetOptions(options);

	const auto program = FindMapDecompilerProgram(_settings->GetProgramPath());

	UpdateProgramLabel();

	if (!program.IsValid())
	{
		AppendLog(QStringLiteral("The map decompiler was not found. Set its path in Tools > Options > Map Decompiler."));
		return;
	}

	_logView->clear();

	SetRunning(true);

	if (!_job->Start(program, options, mapFile))
	{
		AppendLog(_job->GetLastError());
		SetRunning(false);
	}
}

void MapDecompilerDialog::OnCancel()
{
	_job->Cancel();
}

void MapDecompilerDialog::OnJobLineReceived(const QString& line)
{
	AppendLog(line);
}

void MapDecompilerDialog::OnJobFinished(bool success, const QString& mapFileName, const QString& wadFileName,
	const QString& errorMessage)
{
	SetRunning(false);

	if (success)
	{
		AppendLog(QString{});
		AppendLog(QString{"Done: %1"}.arg(QDir::toNativeSeparators(mapFileName)));

		if (!wadFileName.isEmpty())
		{
			AppendLog(QString{"Textures: %1"}.arg(QDir::toNativeSeparators(wadFileName)));
		}
	}
	else
	{
		AppendLog(QString{});
		AppendLog(QString{"Failed: %1"}.arg(errorMessage));
	}
}

MapDecompilerOptions MapDecompilerDialog::GetOptions() const
{
	MapDecompilerOptions options;

	options.Strategy = static_cast<MapDecompilerStrategy>(_strategyCombo->currentData().toInt());
	options.ApplyNullToGeneratedFaces = _applyNullCheck->isChecked();
	options.AlwaysGenerateOriginBrushes = _originBrushesCheck->isChecked();
	options.MergeBrushes = _mergeBrushesCheck->isChecked();
	options.IncludeLiquids = _includeLiquidsCheck->isChecked();
	options.BrushOptimization = static_cast<MapDecompilerBrushOptimization>(
		_brushOptimizationCombo->currentData().toInt());
	options.TriggerEntityWildcards = SplitMapDecompilerWildcards(_wildcardsEdit->text());
	options.GenerateWadFile = _generateWadCheck->isChecked();
	options.DestinationDirectory = _destinationEdit->text().trimmed();

	return options;
}

void MapDecompilerDialog::SetOptions(const MapDecompilerOptions& options)
{
	int strategyIndex = _strategyCombo->findData(static_cast<int>(options.Strategy));

	if (strategyIndex < 0)
	{
		strategyIndex = 0;
	}

	_strategyCombo->setCurrentIndex(strategyIndex);

	_applyNullCheck->setChecked(options.ApplyNullToGeneratedFaces);
	_originBrushesCheck->setChecked(options.AlwaysGenerateOriginBrushes);
	_mergeBrushesCheck->setChecked(options.MergeBrushes);
	_includeLiquidsCheck->setChecked(options.IncludeLiquids);

	int optimizationIndex = _brushOptimizationCombo->findData(static_cast<int>(options.BrushOptimization));

	if (optimizationIndex < 0)
	{
		optimizationIndex = 0;
	}

	_brushOptimizationCombo->setCurrentIndex(optimizationIndex);

	_wildcardsEdit->setText(JoinMapDecompilerWildcards(options.TriggerEntityWildcards));
	_generateWadCheck->setChecked(options.GenerateWadFile);
	_destinationEdit->setText(QDir::toNativeSeparators(options.DestinationDirectory));

	UpdateTreeOnlyOptionsEnabled();
}

void MapDecompilerDialog::AppendLog(const QString& line)
{
	_logView->appendPlainText(line);

	const auto scrollBar = _logView->verticalScrollBar();

	scrollBar->setValue(scrollBar->maximum());
}

void MapDecompilerDialog::UpdateProgramLabel()
{
	const auto program = FindMapDecompilerProgram(_settings->GetProgramPath());

	if (program.IsValid())
	{
		_programLabel->setText(QDir::toNativeSeparators(program.GetDisplayName()));
	}
	else
	{
		_programLabel->setText(QStringLiteral("not found - set the path in Tools > Options > Map Decompiler"));
	}
}

void MapDecompilerDialog::SetRunning(bool running)
{
	_running = running;

	_decompileButton->setEnabled(!running);
	_cancelButton->setEnabled(running);

	_mapFileEdit->setEnabled(!running);
	_browseMapFileButton->setEnabled(!running);
	_destinationEdit->setEnabled(!running);
	_browseDestinationButton->setEnabled(!running);
	_strategyCombo->setEnabled(!running);
	_generateWadCheck->setEnabled(!running);

	UpdateTreeOnlyOptionsEnabled();
}
