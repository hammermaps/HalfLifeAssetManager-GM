#include <algorithm>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include "plugins/halflife/wad/ui/WadImportDialog.hpp"

namespace wad
{
namespace
{
QImage ComposeOnCheckerboard(const QImage& image)
{
	QImage result{image.size(), QImage::Format_ARGB32};
	result.fill(Qt::transparent);

	QPainter painter{&result};

	const int cellSize = 8;

	for (int y = 0; y < result.height(); y += cellSize)
	{
		for (int x = 0; x < result.width(); x += cellSize)
		{
			const bool light = ((x / cellSize) + (y / cellSize)) % 2 == 0;
			painter.fillRect(x, y, cellSize, cellSize, light ? QColor{190, 190, 190} : QColor{120, 120, 120});
		}
	}

	painter.drawImage(0, 0, image);

	return result;
}

QPixmap CreateScaledPreview(const QImage& image, const QSize& maxSize)
{
	if (image.isNull())
	{
		return {};
	}

	QImage scaled = image.scaled(maxSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	return QPixmap::fromImage(ComposeOnCheckerboard(scaled));
}
}

WadImportDialog::WadImportDialog(
	const QImage& sourceImage,
	const QString& sourceFileName,
	bool replaceMode,
	const QString& fixedName,
	bool allowBatchOptions,
	QWidget* parent)
	: QDialog(parent)
	, _sourceImage(sourceImage)
	, _sourceFileName(sourceFileName)
	, _replaceMode(replaceMode)
{
	setWindowTitle(replaceMode ? "Replace Texture" : "Import Image(s)");

	auto mainLayout = new QVBoxLayout(this);

	auto previewLayout = new QHBoxLayout();

	auto addPreviewColumn = [&](const QString& title, QLabel*& label)
	{
		auto column = new QVBoxLayout();
		auto titleLabel = new QLabel(title, this);
		label = new QLabel(this);
		label->setAlignment(Qt::AlignCenter);
		label->setMinimumSize(256, 256);
		label->setFrameShape(QFrame::StyledPanel);
		column->addWidget(titleLabel);
		column->addWidget(label, 1);
		previewLayout->addLayout(column, 1);
	};

	addPreviewColumn("Source Image", _originalPreview);
	addPreviewColumn("Converted Preview", _convertedPreview);
	mainLayout->addLayout(previewLayout, 1);

	auto form = new QFormLayout();

	_nameEdit = new QLineEdit(this);
	_nameEdit->setMaxLength(static_cast<int>(MaxTextureNameLength));
	_nameEdit->setToolTip("WAD3 texture name (maximum 15 characters)");
	form->addRow("Texture name:", _nameEdit);

	_maskedCheck = new QCheckBox("Transparent '{' texture (palette index 255 is transparent)", this);
	form->addRow("Transparency:", _maskedCheck);

	_resizeCheck = new QCheckBox("Resize to valid WAD3 dimensions (multiple of 16)", this);
	form->addRow("Dimensions:", _resizeCheck);

	_maxDimensionSpin = new QSpinBox(this);
	_maxDimensionSpin->setRange(MinimumTextureDimension, MaximumTextureDimension);
	_maxDimensionSpin->setSingleStep(TextureDimensionAlignment);
	_maxDimensionSpin->setValue(512);
	_maxDimensionSpin->setSuffix(" px");
	_maxDimensionSpin->setEnabled(false);
	form->addRow("Maximum size:", _maxDimensionSpin);

	_quantizationCombo = new QComboBox(this);
	_quantizationCombo->addItem("Fast (fixed 6x7x6 palette)");
	_quantizationCombo->addItem("Quality (median cut palette)");
	_quantizationCombo->setCurrentIndex(1);
	form->addRow("Quantization:", _quantizationCombo);

	_ditherCheck = new QCheckBox("Floyd-Steinberg dithering (quality mode only)", this);
	_ditherCheck->setChecked(false);
	form->addRow("Dithering:", _ditherCheck);

	if (!replaceMode)
	{
		_conflictCombo = new QComboBox(this);
		_conflictCombo->addItem("Ask");
		_conflictCombo->addItem("Auto-rename");
		_conflictCombo->addItem("Replace");
		_conflictCombo->addItem("Skip");
		form->addRow("If the name exists:", _conflictCombo);

		if (allowBatchOptions)
		{
			_applyToAllCheck = new QCheckBox("Apply these conversion settings to all selected images", this);
			_applyToAllCheck->setChecked(true);
			form->addRow("Batch:", _applyToAllCheck);
		}
	}

	mainLayout->addLayout(form);

	_infoLabel = new QLabel(this);
	_infoLabel->setWordWrap(true);
	mainLayout->addWidget(_infoLabel);

	_buttonBox = new QDialogButtonBox(
		QDialogButtonBox::StandardButton::Ok | QDialogButtonBox::StandardButton::Cancel, this);
	mainLayout->addWidget(_buttonBox);

	connect(_buttonBox, &QDialogButtonBox::accepted, this, &WadImportDialog::accept);
	connect(_buttonBox, &QDialogButtonBox::rejected, this, &WadImportDialog::reject);

	if (replaceMode)
	{
		_nameEdit->setText(fixedName);
		_nameEdit->setEnabled(false);
		_maskedCheck->setChecked(!fixedName.isEmpty() && fixedName.front() == '{');
		_maskedCheck->setEnabled(false);
		_quantizationCombo->setCurrentIndex(1);
	}
	else
	{
		const QString baseName = QFileInfo{sourceFileName}.completeBaseName();
		const bool masked = baseName.startsWith('{');

		_nameEdit->setText(QString::fromStdString(MakeWadTextureNameFromSource(baseName.toStdString(), masked)));
		_maskedCheck->setChecked(masked);
	}

	if (_sourceImage.isNull())
	{
		_originalPreview->setText("Image could not be loaded");
	}
	else
	{
		_originalPreview->setPixmap(CreateScaledPreview(_sourceImage, QSize(320, 320)));
	}

	_updating = true;

	if (!replaceMode)
	{
		connect(_maskedCheck, &QCheckBox::toggled, this, [this](bool checked)
			{
				if (_updating)
				{
					return;
				}

				QString name = _nameEdit->text();

				if (checked && !name.startsWith('{'))
				{
					name.prepend('{');
				}
				else if (!checked && name.startsWith('{'))
				{
					name.remove(0, 1);
				}

				if (name.size() > static_cast<int>(MaxTextureNameLength))
				{
					name.truncate(static_cast<int>(MaxTextureNameLength));
				}

				const QSignalBlocker blocker{_nameEdit};
				_nameEdit->setText(name);
				UpdatePreview();
			});
	}

	connect(_nameEdit, &QLineEdit::textChanged, this, &WadImportDialog::UpdatePreview);
	connect(_resizeCheck, &QCheckBox::toggled, this, [this](bool checked)
		{
			_maxDimensionSpin->setEnabled(checked);
			UpdatePreview();
		});
	connect(_maxDimensionSpin, qOverload<int>(&QSpinBox::valueChanged), this, &WadImportDialog::UpdatePreview);
	connect(_quantizationCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index)
		{
			_ditherCheck->setEnabled(index == static_cast<int>(QuantizationMode::Quality));
			UpdatePreview();
		});
	connect(_ditherCheck, &QCheckBox::toggled, this, &WadImportDialog::UpdatePreview);

	_ditherCheck->setEnabled(_quantizationCombo->currentIndex() == static_cast<int>(QuantizationMode::Quality));

	_updating = false;

	UpdatePreview();
}

std::string WadImportDialog::GetTextureName() const
{
	if (_result.Texture)
	{
		return _result.Texture->Name;
	}

	return _nameEdit->text().toStdString();
}

WadTextureImportOptions WadImportDialog::GetOptions() const
{
	WadTextureImportOptions options;
	options.Masked = _maskedCheck->isChecked();
	options.Quantization = _quantizationCombo->currentIndex() == static_cast<int>(QuantizationMode::Fast)
		? QuantizationMode::Fast
		: QuantizationMode::Quality;
	options.Dither = _ditherCheck->isChecked() && options.Quantization == QuantizationMode::Quality;
	options.ResizeToValidDimensions = _resizeCheck->isChecked();
	options.MaxDimension = _maxDimensionSpin->value();
	return options;
}

WadImportConflictMode WadImportDialog::GetConflictMode() const
{
	if (!_conflictCombo)
	{
		return WadImportConflictMode::Ask;
	}

	return static_cast<WadImportConflictMode>(_conflictCombo->currentIndex());
}

bool WadImportDialog::ShouldApplyToAll() const
{
	return _applyToAllCheck && _applyToAllCheck->isChecked();
}

void WadImportDialog::accept()
{
	UpdatePreview();

	if (!_result.Texture || !_result.Error.empty())
	{
		QMessageBox::warning(this, "Invalid Conversion",
			_result.Error.empty() ? QString{"The image could not be converted."} : QString::fromStdString(_result.Error));
		return;
	}

	QDialog::accept();
}

void WadImportDialog::UpdatePreview()
{
	if (_updating)
	{
		return;
	}

	_updating = true;

	WadTextureImportOptions options = GetOptions();

	if (_replaceMode)
	{
		options.Masked = _maskedCheck->isChecked();
	}

	_result = ConvertImageToWadTexture(_sourceImage, _nameEdit->text().toStdString(), options);

	QPushButton* okButton = _buttonBox ? _buttonBox->button(QDialogButtonBox::StandardButton::Ok) : nullptr;

	if (!_result.Texture || !_result.Error.empty())
	{
		_convertedPreview->setText("Conversion failed");
		_infoLabel->setStyleSheet("color: #b00020;");
		_infoLabel->setText(QString::fromStdString(_result.Error));

		if (okButton)
		{
			okButton->setEnabled(false);
		}

		_updating = false;
		return;
	}

	if (okButton)
	{
		okButton->setEnabled(true);
	}

	const auto& texture = *_result.Texture;
	const QImage converted = ConvertWadTextureToQImage(texture, 0);
	_convertedPreview->setPixmap(CreateScaledPreview(converted, QSize(320, 320)));

	QString info = QString{"Output: %1x%2, %3 mip levels"}
		.arg(texture.Width)
		.arg(texture.Height)
		.arg(MipLevelCount);

	if (_result.Resized)
	{
		info += QString{" (resized from %1x%2)"}.arg(_result.SourceWidth).arg(_result.SourceHeight);
	}

	info += QString{"\nName: %1"} .arg(QString::fromStdString(texture.Name));
	info += QString{"\nPalette: %1-bit indexed%2"}
		.arg(8)
		.arg(texture.IsMasked() ? ", transparent index 255" : "");

	if (options.Quantization == QuantizationMode::Fast)
	{
		info += "\nQuantization: fast palette";
	}
	else
	{
		info += options.Dither ? "\nQuantization: median cut with dithering" : "\nQuantization: median cut";
	}

	_infoLabel->setStyleSheet({});
	_infoLabel->setText(info);
	_updating = false;
}
}
