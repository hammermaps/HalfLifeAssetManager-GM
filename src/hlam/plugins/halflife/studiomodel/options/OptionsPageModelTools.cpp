#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "plugins/halflife/studiomodel/ModelToolProgram.hpp"
#include "plugins/halflife/studiomodel/ModelToolSettings.hpp"
#include "plugins/halflife/studiomodel/options/OptionsPageModelTools.hpp"

const QString OptionsPageModelToolsCategory{QStringLiteral("Tools")};
const QString OptionsPageModelToolsId{QStringLiteral("ModelTools")};

OptionsPageModelTools::OptionsPageModelTools(const std::shared_ptr<ModelToolSettings>& modelToolSettings)
	: _modelToolSettings{modelToolSettings}
{
	SetCategory(QString{OptionsPageModelToolsCategory});
	SetCategoryTitle(QStringLiteral("Tools"));
	SetId(QString{OptionsPageModelToolsId});
	SetPageTitle(QStringLiteral("Model Tools"));
	SetWidgetFactory([this](AssetManager*)
		{
			return new OptionsPageModelToolsWidget{_modelToolSettings.get()};
		});
}

OptionsPageModelTools::~OptionsPageModelTools() = default;

OptionsPageModelToolsWidget::OptionsPageModelToolsWidget(ModelToolSettings* modelToolSettings)
	: _modelToolSettings{modelToolSettings}
{
	_decompilerEdit = new QLineEdit{_modelToolSettings->GetDecompilerPath(), this};
	_decompilerEdit->setPlaceholderText(QStringLiteral("automatic (next to the HLAM executable)"));

	auto decompilerRow = CreateProgramRow(_decompilerEdit, _decompilerBrowse, _decompilerClear);

	_decompilerDetected = new QLabel{this};
	_decompilerDetected->setWordWrap(true);

	_compilerEdit = new QLineEdit{_modelToolSettings->GetCompilerPath(), this};
	_compilerEdit->setPlaceholderText(QStringLiteral("automatic (next to the HLAM executable)"));

	auto compilerRow = CreateProgramRow(_compilerEdit, _compilerBrowse, _compilerClear);

	_compilerDetected = new QLabel{this};
	_compilerDetected->setWordWrap(true);

	auto info = new QLabel{QStringLiteral(
		"Decompiling uses the bundled DecompMDL tool (model to SMD, QC and bitmaps), compiling uses "
		"studiomdl (QC to model). Both are started as separate programs; set a path here when they are "
		"installed somewhere else."), this};
	info->setWordWrap(true);

	auto form = new QFormLayout;

	form->addRow(QStringLiteral("Decompiler"), decompilerRow);
	form->addRow(QString(), _decompilerDetected);
	form->addRow(QStringLiteral("Compiler"), compilerRow);
	form->addRow(QString(), _compilerDetected);

	auto layout = new QVBoxLayout{this};
	layout->addWidget(info);
	layout->addLayout(form);
	layout->addStretch(1);

	connect(_decompilerBrowse, &QPushButton::clicked, this, &OptionsPageModelToolsWidget::OnBrowseDecompiler);
	connect(_decompilerClear, &QPushButton::clicked, this, &OptionsPageModelToolsWidget::OnClearDecompiler);
	connect(_compilerBrowse, &QPushButton::clicked, this, &OptionsPageModelToolsWidget::OnBrowseCompiler);
	connect(_compilerClear, &QPushButton::clicked, this, &OptionsPageModelToolsWidget::OnClearCompiler);

	UpdateDetectedLabel(_decompilerDetected, _modelToolSettings, true);
	UpdateDetectedLabel(_compilerDetected, _modelToolSettings, false);
}

OptionsPageModelToolsWidget::~OptionsPageModelToolsWidget() = default;

QWidget* OptionsPageModelToolsWidget::CreateProgramRow(QLineEdit*& edit, QPushButton*& browse, QPushButton*& clear)
{
	browse = new QPushButton{QStringLiteral("Browse..."), this};
	clear = new QPushButton{QStringLiteral("Automatic"), this};

	auto row = new QWidget{this};
	auto layout = new QHBoxLayout{row};
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(edit, 1);
	layout->addWidget(browse);
	layout->addWidget(clear);

	return row;
}

void OptionsPageModelToolsWidget::UpdateDetectedLabel(QLabel* label, ModelToolSettings* settings, bool decompiler)
{
	const auto tool = decompiler ? ModelTool::Decompile : ModelTool::Compile;
	const auto& overridePath = decompiler ? settings->GetDecompilerPath() : settings->GetCompilerPath();

	const auto program = FindModelToolProgram(tool, overridePath);

	label->setText(program.IsValid()
		? QStringLiteral("Using: %1").arg(program.Executable)
		: QStringLiteral("Not found. Build it with HLAM_MDLTOOLS=ON or set the path above."));
}

void OptionsPageModelToolsWidget::OnBrowseDecompiler()
{
	const auto fileName = QFileDialog::getOpenFileName(this, QStringLiteral("Select the model decompiler"),
		_decompilerEdit->text());

	if (!fileName.isEmpty())
	{
		_decompilerEdit->setText(fileName);
		UpdateDetectedLabel(_decompilerDetected, _modelToolSettings, true);
	}
}

void OptionsPageModelToolsWidget::OnClearDecompiler()
{
	_decompilerEdit->clear();
	UpdateDetectedLabel(_decompilerDetected, _modelToolSettings, true);
}

void OptionsPageModelToolsWidget::OnBrowseCompiler()
{
	const auto fileName = QFileDialog::getOpenFileName(this, QStringLiteral("Select the model compiler"),
		_compilerEdit->text());

	if (!fileName.isEmpty())
	{
		_compilerEdit->setText(fileName);
		UpdateDetectedLabel(_compilerDetected, _modelToolSettings, false);
	}
}

void OptionsPageModelToolsWidget::OnClearCompiler()
{
	_compilerEdit->clear();
	UpdateDetectedLabel(_compilerDetected, _modelToolSettings, false);
}

void OptionsPageModelToolsWidget::ApplyChanges()
{
	_modelToolSettings->SetDecompilerPath(_decompilerEdit->text().trimmed());
	_modelToolSettings->SetCompilerPath(_compilerEdit->text().trimmed());

	_modelToolSettings->SaveSettings();
}
