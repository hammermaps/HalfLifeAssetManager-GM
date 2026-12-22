#include <algorithm>
#include <cmath>
#include <string>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "plugins/halflife/spr/ui/SpriteImportDialog.hpp"

namespace spr
{
namespace
{
std::size_t EstimateSpriteSize(const std::vector<QImage>& images, const SpriteImportOptions& options)
{
	if (images.empty())
	{
		return 0;
	}

	int maxWidth = 0;
	int maxHeight = 0;
	const int maxDimension = std::clamp(options.MaxDimension, 1, 8192);

	for (const auto& image : images)
	{
		int width = image.width();
		int height = image.height();
		if (options.ResizeToMaxDimension && (width > maxDimension || height > maxDimension))
		{
			const double scale = std::min(static_cast<double>(maxDimension) / width, static_cast<double>(maxDimension) / height);
			width = std::max(1, static_cast<int>(std::lround(width * scale)));
			height = std::max(1, static_cast<int>(std::lround(height * scale)));
		}
		maxWidth = std::max(maxWidth, width);
		maxHeight = std::max(maxHeight, height);
	}

	std::size_t size = HeaderSize + 2 + MaxPaletteColors * 3;
	const std::size_t frameCount = images.size();
	std::size_t frameBytes = 0;

	for (const auto& image : images)
	{
		int width = image.width();
		int height = image.height();
		if (options.ResizeToMaxDimension && (width > maxDimension || height > maxDimension))
		{
			const double scale = std::min(static_cast<double>(maxDimension) / width, static_cast<double>(maxDimension) / height);
			width = std::max(1, static_cast<int>(std::lround(width * scale)));
			height = std::max(1, static_cast<int>(std::lround(height * scale)));
		}
		if (options.FitToCommonCanvas)
		{
			width = maxWidth;
			height = maxHeight;
		}
		frameBytes += FrameHeaderSize + static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
	}

	if (options.OneGroup)
	{
		size += 4 + 4 + frameCount * 4 + frameBytes;
	}
	else
	{
		size += 4 * frameCount + frameBytes;
	}

	return size;
}

void DrawOriginMarker(QImage& image, const SpriteFrame& frame, int margin, int scale)
{
	QPainter painter{&image};
	const int originX = margin + (-frame.OriginX) * scale;
	const int originY = margin + frame.OriginY * scale;
	const int contentWidth = frame.Width * scale;
	const int contentHeight = frame.Height * scale;

	if (originX >= margin && originX <= margin + contentWidth
		&& originY >= margin && originY <= margin + contentHeight)
	{
		painter.setPen(QPen(QColor(255, 64, 64), 1));
		painter.drawLine(originX - 7, originY, originX + 7, originY);
		painter.drawLine(originX, originY - 7, originX, originY + 7);
	}
}
}

SpriteImportDialog::SpriteImportDialog(
	const SpriteDocument* existingDocument,
	const std::vector<QImage>& images,
	const SpriteImportMetadata* metadata,
	QWidget* parent,
	const QStringList& fileNames)
	: QDialog(parent)
	, _existingDocument(existingDocument)
	, _metadata(metadata)
	, _orderedImages(images)
	, _fileNames(fileNames)
{
	setWindowTitle(existingDocument ? "Import Sprite Frames" : "New Sprite");
	setMinimumWidth(600);

	if (metadata && metadata->Present)
	{
		_options.Type = metadata->Type;
		_options.Format = metadata->Format;
		_options.Sync = metadata->Sync;
	}

	auto* layout = new QVBoxLayout{this};

	auto* previewRow = new QHBoxLayout;
	_previewLabel = new QLabel{this};
	_previewLabel->setFixedSize(240, 180);
	_previewLabel->setAlignment(Qt::AlignCenter);
	_previewLabel->setStyleSheet("background: #303030; border: 1px solid #555;");
	previewRow->addWidget(_previewLabel);

	auto* previewInfoLayout = new QVBoxLayout;
	_resultInfoLabel = new QLabel{this};
	_resultInfoLabel->setWordWrap(true);
	previewInfoLayout->addWidget(_resultInfoLabel);

	auto* paletteRow = new QHBoxLayout;
	paletteRow->addWidget(new QLabel{"Palette:", this});
	_palettePreviewLabel = new QLabel{this};
	_palettePreviewLabel->setFixedSize(128, 128);
	_palettePreviewLabel->setAlignment(Qt::AlignCenter);
	paletteRow->addWidget(_palettePreviewLabel);
	paletteRow->addStretch(1);
	previewInfoLayout->addLayout(paletteRow);
	previewInfoLayout->addStretch(1);
	previewRow->addLayout(previewInfoLayout, 1);
	layout->addLayout(previewRow);

	_noteLabel = new QLabel{this};
	_noteLabel->setWordWrap(true);
	layout->addWidget(_noteLabel);

	if (_orderedImages.size() > 1)
	{
		auto* orderGroup = new QGroupBox{"Frame Order", this};
		auto* orderLayout = new QHBoxLayout{orderGroup};
		_orderList = new QListWidget{orderGroup};
		_orderList->setMinimumHeight(72);
		_orderList->setMaximumHeight(110);
		orderLayout->addWidget(_orderList, 1);

		auto* orderButtons = new QVBoxLayout;
		_upButton = new QPushButton{"Move Up", orderGroup};
		_downButton = new QPushButton{"Move Down", orderGroup};
		orderButtons->addWidget(_upButton);
		orderButtons->addWidget(_downButton);
		orderButtons->addStretch(1);
		orderLayout->addLayout(orderButtons);
		layout->addWidget(orderGroup);

		connect(_orderList, &QListWidget::currentRowChanged, this, &SpriteImportDialog::UpdateOrderButtons);
		connect(_upButton, &QPushButton::clicked, this, &SpriteImportDialog::OnMoveUp);
		connect(_downButton, &QPushButton::clicked, this, &SpriteImportDialog::OnMoveDown);
	}

	auto* optionsGroup = new QGroupBox{"Import Options", this};
	auto* form = new QFormLayout{optionsGroup};

	_formatCombo = new QComboBox{optionsGroup};
	for (int i = 0; i <= static_cast<int>(TextureFormat::AlphaTest); ++i)
	{
		TextureFormat format;
		if (TextureFormatFromInt(i, format))
		{
			_formatCombo->addItem(QString::fromLatin1(ToString(format)), i);
		}
	}
	form->addRow("Texture format:", _formatCombo);

	_orientationCombo = new QComboBox{optionsGroup};
	for (int i = 0; i <= static_cast<int>(Orientation::ParallelOriented); ++i)
	{
		Orientation orientation;
		if (OrientationFromInt(i, orientation))
		{
			_orientationCombo->addItem(QString::fromLatin1(ToString(orientation)), i);
		}
	}
	form->addRow("Sprite type:", _orientationCombo);

	_syncCombo = new QComboBox{optionsGroup};
	for (int i = 0; i <= static_cast<int>(SyncType::Random); ++i)
	{
		SyncType sync;
		if (SyncTypeFromInt(i, sync))
		{
			_syncCombo->addItem(QString::fromLatin1(ToString(sync)), i);
		}
	}
	form->addRow("Sync type:", _syncCombo);

	_quantizationCombo = new QComboBox{optionsGroup};
	_quantizationCombo->addItem("Quality (median cut)", static_cast<int>(indexedimage::QuantizationMode::Quality));
	_quantizationCombo->addItem("Fast (6x7x6 fixed palette)", static_cast<int>(indexedimage::QuantizationMode::Fast));
	form->addRow("Quantization:", _quantizationCombo);

	_ditherCheck = new QCheckBox{"Floyd-Steinberg dithering", optionsGroup};
	form->addRow(_ditherCheck);

	_alphaThresholdSpin = new QSpinBox{optionsGroup};
	_alphaThresholdSpin->setRange(0, 255);
	_alphaThresholdSpin->setValue(128);
	form->addRow("Alpha threshold:", _alphaThresholdSpin);

	_resizeCheck = new QCheckBox{"Downscale frames exceeding max dimension", optionsGroup};
	_maxDimensionSpin = new QSpinBox{optionsGroup};
	_maxDimensionSpin->setRange(1, 8192);
	_maxDimensionSpin->setValue(512);
	form->addRow(_resizeCheck);
	form->addRow("Max dimension:", _maxDimensionSpin);

	_fitCanvasCheck = new QCheckBox{"Fit frames into a common canvas (centered padding)", optionsGroup};
	form->addRow(_fitCanvasCheck);

	_centeredOriginsCheck = new QCheckBox{"Center frame origins (-width/2, height/2)", optionsGroup};
	_centeredOriginsCheck->setChecked(true);
	form->addRow(_centeredOriginsCheck);

	_oneGroupCheck = new QCheckBox{"Import as one animated frame group", optionsGroup};
	form->addRow(_oneGroupCheck);

	_groupIntervalSpin = new QDoubleSpinBox{optionsGroup};
	_groupIntervalSpin->setRange(0.001, 3600.0);
	_groupIntervalSpin->setDecimals(3);
	_groupIntervalSpin->setSingleStep(0.05);
	_groupIntervalSpin->setValue(0.1);
	_groupIntervalSpin->setSuffix(" s / frame");
	form->addRow("Group interval:", _groupIntervalSpin);

	layout->addWidget(optionsGroup);

	if (_existingDocument)
	{
		const int formatIndex = _formatCombo->findData(static_cast<int>(_existingDocument->Format));
		if (formatIndex >= 0)
		{
			_formatCombo->setCurrentIndex(formatIndex);
		}
		_formatCombo->setEnabled(false);
		_orientationCombo->setEnabled(false);
		_syncCombo->setEnabled(false);
		_quantizationCombo->setEnabled(false);
		_ditherCheck->setEnabled(false);
		_alphaThresholdSpin->setEnabled(false);
		_formatCombo->setToolTip("New frames use the existing sprite's texture format and palette.");
	}

	if (metadata && metadata->Present)
	{
		const int formatIndex = _formatCombo->findData(static_cast<int>(metadata->Format));
		if (formatIndex >= 0)
		{
			_formatCombo->setCurrentIndex(formatIndex);
		}
		const int orientationIndex = _orientationCombo->findData(static_cast<int>(metadata->Type));
		if (orientationIndex >= 0)
		{
			_orientationCombo->setCurrentIndex(orientationIndex);
		}
		const int syncIndex = _syncCombo->findData(static_cast<int>(metadata->Sync));
		if (syncIndex >= 0)
		{
			_syncCombo->setCurrentIndex(syncIndex);
		}
		_oneGroupCheck->setEnabled(false);
		_groupIntervalSpin->setEnabled(false);
		_oneGroupCheck->setToolTip("Exported sprite metadata restores the original frame grouping.");
	}

	auto* buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this};
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);

	connect(_formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SpriteImportDialog::OnOptionChanged);
	connect(_oneGroupCheck, &QCheckBox::toggled, this, &SpriteImportDialog::OnOptionChanged);
	connect(_resizeCheck, &QCheckBox::toggled, this, &SpriteImportDialog::OnOptionChanged);
	connect(_fitCanvasCheck, &QCheckBox::toggled, this, &SpriteImportDialog::OnOptionChanged);
	connect(_centeredOriginsCheck, &QCheckBox::toggled, this, &SpriteImportDialog::OnOptionChanged);

	RebuildOrderList();
	OnOptionChanged();
}

void SpriteImportDialog::RebuildOrderList()
{
	if (!_orderList)
	{
		return;
	}

	const int currentRow = _orderList->currentRow();
	_orderList->clear();

	for (std::size_t i = 0; i < _orderedImages.size(); ++i)
	{
		QString name = i < static_cast<std::size_t>(_fileNames.size()) ? QFileInfo{_fileNames[static_cast<int>(i)]}.fileName() : QString{};
		if (name.isEmpty())
		{
			name = QString{"Image %1"}.arg(i + 1);
		}
		_orderList->addItem(QString{"%1: %2 (%3x%4)"}.arg(i + 1).arg(name).arg(_orderedImages[i].width()).arg(_orderedImages[i].height()));
	}

	if (currentRow >= 0 && currentRow < _orderList->count())
	{
		_orderList->setCurrentRow(currentRow);
	}
	else if (_orderList->count() > 0)
	{
		_orderList->setCurrentRow(0);
	}

	UpdateOrderButtons();
}

void SpriteImportDialog::UpdateOrderButtons()
{
	if (!_orderList || !_upButton || !_downButton)
	{
		return;
	}

	const int row = _orderList->currentRow();
	_upButton->setEnabled(row > 0);
	_downButton->setEnabled(row >= 0 && row + 1 < _orderList->count());
}

void SpriteImportDialog::OnMoveUp()
{
	const int row = _orderList ? _orderList->currentRow() : -1;
	if (row <= 0 || static_cast<std::size_t>(row) >= _orderedImages.size())
	{
		return;
	}

	std::swap(_orderedImages[row], _orderedImages[row - 1]);
	if (row < static_cast<int>(_fileNames.size()) && row - 1 >= 0)
	{
		std::swap(_fileNames[row], _fileNames[row - 1]);
	}
	RebuildOrderList();
	_orderList->setCurrentRow(row - 1);
	RefreshPreview();
}

void SpriteImportDialog::OnMoveDown()
{
	const int row = _orderList ? _orderList->currentRow() : -1;
	if (row < 0 || row + 1 >= static_cast<int>(_orderedImages.size()))
	{
		return;
	}

	std::swap(_orderedImages[row], _orderedImages[row + 1]);
	if (row + 1 < static_cast<int>(_fileNames.size()))
	{
		std::swap(_fileNames[row], _fileNames[row + 1]);
	}
	RebuildOrderList();
	_orderList->setCurrentRow(row + 1);
	RefreshPreview();
}

void SpriteImportDialog::OnOptionChanged()
{
	_options.Format = static_cast<TextureFormat>(_formatCombo->currentData().toInt());
	_options.Type = static_cast<Orientation>(_orientationCombo->currentData().toInt());
	_options.Sync = static_cast<SyncType>(_syncCombo->currentData().toInt());
	_options.Quantization = static_cast<indexedimage::QuantizationMode>(_quantizationCombo->currentData().toInt());
	_options.Dither = _ditherCheck->isChecked();
	_options.AlphaThreshold = _alphaThresholdSpin->value();
	_options.ResizeToMaxDimension = _resizeCheck->isChecked();
	_options.MaxDimension = _maxDimensionSpin->value();
	_options.FitToCommonCanvas = _fitCanvasCheck->isChecked();
	_options.CenteredOrigins = _centeredOriginsCheck->isChecked();
	_options.OneGroup = _oneGroupCheck->isChecked();
	_options.GroupInterval = static_cast<float>(_groupIntervalSpin->value());

	_groupIntervalSpin->setEnabled(_oneGroupCheck->isEnabled() && _oneGroupCheck->isChecked());
	_maxDimensionSpin->setEnabled(_resizeCheck->isChecked());

	UpdateFormatNote();
	RefreshPreview();
}

void SpriteImportDialog::UpdateFormatNote()
{
	QString note;

	if (_existingDocument)
	{
		note = QString{"Frames are mapped to the existing %1 palette so other frames keep their colors. "}
			.arg(QString::fromLatin1(ToString(_existingDocument->Format)));
	}

	switch (_options.Format)
	{
	case TextureFormat::Normal:
		note += "SPR_NORMAL is opaque. Transparent source pixels are composited to black; alpha is discarded.";
		break;
	case TextureFormat::Additive:
		note += "SPR_ADDITIVE has no alpha channel. Transparent source pixels become black (additive zero) and blend additively in game.";
		break;
	case TextureFormat::AlphaTest:
		note += "SPR_ALPHTEST reserves palette index 255 as fully transparent; pixels below the alpha threshold use it.";
		break;
	case TextureFormat::IndexAlpha:
		note += "SPR_INDEXALPHA stores alpha in the pixel index (0..255); palette entry 255 supplies one shared tint color (averaged from opaque pixels).";
		break;
	}

	if (_metadata && _metadata->Present)
	{
		note += " Exported metadata will restore original frame order, origins, grouping and intervals.";
	}

	_noteLabel->setText(note);
}

void SpriteImportDialog::RefreshPreview()
{
	if (_orderedImages.empty())
	{
		_previewLabel->clear();
		_resultInfoLabel->clear();
		_palettePreviewLabel->clear();
		return;
	}

	// Convert only a small copy of the first frame for the preview; the actual
	// import converts all frames with the selected options.
	QImage source = _orderedImages.front();
	if (source.width() > 220 || source.height() > 220)
	{
		source = source.scaled(220, 220, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	}

	SpriteImportOptions previewOptions = _options;
	previewOptions.OneGroup = false;
	previewOptions.ResizeToMaxDimension = false;
	previewOptions.FitToCommonCanvas = false;
	previewOptions.CenteredOrigins = _options.CenteredOrigins;

	SpriteDocument previewDocument;
	std::string previewError;

	if (_existingDocument)
	{
		auto frames = ConvertImagesUsingDocumentPalette({source}, *_existingDocument, previewOptions, &previewError);
		if (!frames.empty())
		{
			previewDocument = *_existingDocument;
			previewDocument.Entries.clear();
			SpriteFrameEntry entry;
			entry.Type = FrameType::Single;
			entry.SingleFrame = frames.front();
			previewDocument.Entries.push_back(std::move(entry));
			previewDocument.MaxWidth = previewDocument.Entries.front().SingleFrame.Width;
			previewDocument.MaxHeight = previewDocument.Entries.front().SingleFrame.Height;
		}
	}
	else
	{
		auto converted = ConvertImagesToNewSprite({source}, previewOptions);
		previewError = converted.Error;
		previewDocument = std::move(converted.Document);
	}

	QImage convertedImage;

	if (previewDocument.HasFrames() && !previewDocument.Entries.empty())
	{
		const auto* frame = previewDocument.Entries.front().GetFrame(0);
		if (frame)
		{
			convertedImage = DecodeSpriteFrameToQImage(previewDocument, *frame);
		}
	}

	if (!convertedImage.isNull())
	{
		const SpriteFrame* frame = previewDocument.Entries.front().GetFrame(0);
		int scale = 1;
		while (frame && frame->Width * (scale + 1) <= 200 && frame->Height * (scale + 1) <= 150 && scale < 8)
		{
			++scale;
		}

		const QImage scaled = convertedImage.scaled(convertedImage.width() * scale, convertedImage.height() * scale,
			Qt::IgnoreAspectRatio, Qt::FastTransformation);
		const int margin = 8;
		QImage canvas{scaled.width() + margin * 2, scaled.height() + margin * 2, QImage::Format_ARGB32};
		canvas.fill(QColor(40, 40, 40));
		QPainter painter{&canvas};
		for (int y = 0; y < scaled.height(); y += 6)
		{
			for (int x = 0; x < scaled.width(); x += 6)
			{
				painter.fillRect(margin + x, margin + y, 6, 6,
					((x / 6 + y / 6) % 2 == 0) ? QColor(52, 52, 52) : QColor(76, 76, 76));
			}
		}
		painter.drawImage(margin, margin, scaled);
		if (frame)
		{
			DrawOriginMarker(canvas, *frame, margin, scale);
		}
		painter.end();

		QPixmap pixmap = QPixmap::fromImage(canvas);
		if (pixmap.width() > 236 || pixmap.height() > 176)
		{
			pixmap = pixmap.scaled(236, 176, Qt::KeepAspectRatio, Qt::SmoothTransformation);
		}
		_previewLabel->setPixmap(pixmap);
	}
	else
	{
		_previewLabel->setText(previewError.empty() ? "Preview unavailable" : QString::fromStdString(previewError));
	}

	// Palette preview from the converted document (or existing document).
	const SpriteDocument& paletteDocument = _existingDocument ? *_existingDocument : previewDocument;
	if (paletteDocument.Palette.IsValid())
	{
		const int cell = 8;
		const int columns = 16;
		const int rows = (paletteDocument.Palette.ColorCount + columns - 1) / columns;
		QImage paletteImage{columns * cell, std::max(rows, 1) * cell, QImage::Format_RGB32};
		paletteImage.fill(qRgb(24, 24, 24));
		QPainter palettePainter{&paletteImage};
		for (int i = 0; i < paletteDocument.Palette.ColorCount; ++i)
		{
			const auto& color = paletteDocument.Palette.Colors[i];
			palettePainter.fillRect((i % columns) * cell, (i / columns) * cell, cell - 1, cell - 1,
				QColor(color.R, color.G, color.B));
		}
		palettePainter.end();
		_palettePreviewLabel->setPixmap(QPixmap::fromImage(paletteImage));
	}
	else
	{
		_palettePreviewLabel->clear();
	}

	const std::size_t estimatedSize = EstimateSpriteSize(_orderedImages, _options);
	const auto layoutDimensions = [&]()
	{
		int maxW = 0;
		int maxH = 0;
		const int maxDimension = std::clamp(_options.MaxDimension, 1, 8192);
		for (const auto& image : _orderedImages)
		{
			int w = image.width();
			int h = image.height();
			if (_options.ResizeToMaxDimension && (w > maxDimension || h > maxDimension))
			{
				const double scale = std::min(static_cast<double>(maxDimension) / w, static_cast<double>(maxDimension) / h);
				w = std::max(1, static_cast<int>(std::lround(w * scale)));
				h = std::max(1, static_cast<int>(std::lround(h * scale)));
			}
			maxW = std::max(maxW, w);
			maxH = std::max(maxH, h);
		}
		return std::pair{maxW, maxH};
	}();
	const int originX = _options.CenteredOrigins ? -(layoutDimensions.first / 2) : 0;
	const int originY = _options.CenteredOrigins ? (layoutDimensions.second / 2) : 0;

	_resultInfoLabel->setText(QString{"Converted preview: %1 frame(s), %2, max %3x%4, origin (%5,%6)\nEstimated SPR size: %7 bytes (palette 256 colors)"}
		.arg(static_cast<qulonglong>(_orderedImages.size()))
		.arg(QString::fromLatin1(ToString(_options.Format)))
		.arg(layoutDimensions.first)
		.arg(layoutDimensions.second)
		.arg(originX)
		.arg(originY)
		.arg(static_cast<qulonglong>(estimatedSize)));
}
}
