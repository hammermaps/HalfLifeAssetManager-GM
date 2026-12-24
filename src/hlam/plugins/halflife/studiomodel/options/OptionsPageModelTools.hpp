#pragma once

#include <memory>

#include <QString>
#include <QWidget>

#include "ui/options/OptionsPage.hpp"

class ModelToolSettings;
class QLineEdit;
class QLabel;
class QPushButton;

extern const QString OptionsPageModelToolsCategory;
extern const QString OptionsPageModelToolsId;

/**
*\t@brief Options page for the model tools: program paths of the decompiler and the compiler.
*/
class OptionsPageModelTools final : public OptionsPage
{
public:
	explicit OptionsPageModelTools(const std::shared_ptr<ModelToolSettings>& modelToolSettings);
	~OptionsPageModelTools();

private:
	const std::shared_ptr<ModelToolSettings> _modelToolSettings;
};

class OptionsPageModelToolsWidget final : public OptionsWidget
{
	Q_OBJECT

public:
	explicit OptionsPageModelToolsWidget(ModelToolSettings* modelToolSettings);
	~OptionsPageModelToolsWidget();

	void ApplyChanges() override;

private slots:
	void OnBrowseDecompiler();

	void OnClearDecompiler();

	void OnBrowseCompiler();

	void OnClearCompiler();

private:
	QWidget* CreateProgramRow(QLineEdit*& edit, QPushButton*& browse, QPushButton*& clear);

	void UpdateDetectedLabel(QLabel* label, ModelToolSettings* settings, bool decompiler);

	ModelToolSettings* const _modelToolSettings;

	QLineEdit* _decompilerEdit{};

	QLineEdit* _compilerEdit{};

	QPushButton* _decompilerBrowse{};

	QPushButton* _compilerBrowse{};

	QPushButton* _decompilerClear{};

	QPushButton* _compilerClear{};

	QLabel* _decompilerDetected{};

	QLabel* _compilerDetected{};
};
