#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>

#include <QAbstractButton>
#include <QApplication>
#include <QColor>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QImageReader>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QProgressDialog>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStringList>
#include <QUrl>
#include <QVBoxLayout>

#include "application/AssetManager.hpp"

#include "formats/wad/WadIO.hpp"
#include "formats/wad/WadTextureConversion.hpp"

#include "plugins/halflife/wad/WadAsset.hpp"
#include "plugins/halflife/wad/WadAssetProvider.hpp"
#include "plugins/halflife/wad/ui/WadEditWidget.hpp"
#include "plugins/halflife/wad/ui/WadImportDialog.hpp"
#include "plugins/halflife/wad/ui/WadPaletteDialog.hpp"

namespace wad
{
namespace
{
QString GetTypeLabel(std::uint8_t type)
{
	switch (type)
	{
	case TypeLabel: return "Label";
	case TypePalette: return "Palette (0x40)";
	case TypeDdsTexture: return "DDS Texture (0x41)";
	case TypeGfxPicture: return "Gfx Picture (0x42)";
	case TypeMipTexture: return "Mip Texture (0x43)";
	case TypeScript: return "Script (0x44)";
	case TypeColorMap: return "Color Map (0x45)";
	case TypeQuakeFont: return "Quake Font (0x46)";
	default: return QString{"Unknown (0x%1)"}.arg(type, 2, 16, QChar{'0'});
	}
}

QString GetImageFileFilter()
{
	QStringList extensions;

	for (const QByteArray& format : QImageReader::supportedImageFormats())
	{
		const QString extension = QString::fromLatin1(format).toLower();

		if (!extensions.contains(extension))
		{
			extensions.append(extension);
		}
	}

	QStringList patterns;

	for (const QString& extension : extensions)
	{
		patterns.append(QString{"*.%1"}.arg(extension));
	}

	return QString{"Image Files (%1);;All Files (*.*)"}.arg(patterns.join(' '));
}

bool IsReadableImage(const QString& fileName)
{
	QImageReader reader{fileName};
	return reader.canRead();
}

QStringList CollectImagePaths(const QStringList& paths)
{
	QStringList result;

	for (const QString& path : paths)
	{
		const QFileInfo info{path};

		if (info.isDir())
		{
			QDirIterator iterator{info.absoluteFilePath(), QDir::Files, QDirIterator::Subdirectories};

			while (iterator.hasNext())
			{
				const QString fileName = iterator.next();

				if (IsReadableImage(fileName))
				{
					result.append(fileName);
				}
			}
		}
		else if (info.isFile() && IsReadableImage(info.absoluteFilePath()))
		{
			result.append(info.absoluteFilePath());
		}
	}

	return result;
}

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

QIcon CreateLumpIcon(const WadLump& lump, bool duplicate)
{
	const int size = 64;
	QImage image{size, size, QImage::Format_ARGB32};
	image.fill(QColor{45, 45, 45});

	QPainter painter{&image};

	if (lump.Texture)
	{
		QImage textureImage = ConvertWadTextureToQImage(*lump.Texture, 0);

		if (!textureImage.isNull())
		{
			textureImage = textureImage.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
			QImage background{size, size, QImage::Format_ARGB32};
			background.fill(Qt::transparent);

			QPainter bgPainter{&background};

			for (int y = 0; y < size; y += 8)
			{
				for (int x = 0; x < size; x += 8)
				{
					const bool light = ((x / 8) + (y / 8)) % 2 == 0;
					bgPainter.fillRect(x, y, 8, 8, light ? QColor{190, 190, 190} : QColor{120, 120, 120});
				}
			}

			bgPainter.drawImage((size - textureImage.width()) / 2, (size - textureImage.height()) / 2, textureImage);
			image = background;
			painter.end();
			return QIcon{QPixmap::fromImage(image)};
		}
	}

	painter.end();

	if (lump.Error.empty() && !lump.Texture)
	{
		painter.begin(&image);
		painter.setPen(QColor{200, 200, 200});
		painter.drawText(image.rect(), Qt::AlignCenter, "?");
		painter.end();
	}
	else if (!lump.Error.empty())
	{
		painter.begin(&image);
		painter.setPen(QColor{255, 100, 100});
		painter.drawText(image.rect(), Qt::AlignCenter, "!");
		painter.end();
	}

	if (duplicate)
	{
		painter.begin(&image);
		painter.setPen(QPen{QColor{255, 200, 0}, 3});
		painter.drawRect(2, 2, size - 5, size - 5);
		painter.end();
	}

	return QIcon{QPixmap::fromImage(image)};
}

bool PalettesEqual(const graphics::RGBPalette& lhs, const graphics::RGBPalette& rhs)
{
	return std::memcmp(lhs.AsByteArray(), rhs.AsByteArray(), lhs.GetSizeInBytes()) == 0;
}

QString MakeSafeFileName(const std::string& name)
{
	QString result;

	for (const QChar ch : QString::fromStdString(name))
	{
		if (ch.isLetterOrNumber() || ch == '_' || ch == '-' || ch == '.' || ch == '{' || ch == '}' || ch == '+')
		{
			result.append(ch);
		}
		else
		{
			result.append('_');
		}
	}

	while (!result.isEmpty() && result.front() == '_')
	{
		result.remove(0, 1);
	}

	while (!result.isEmpty() && result.back() == '_')
	{
		result.chop(1);
	}

	if (result.isEmpty())
	{
		result = "texture";
	}

	return result;
}

QString GetUniqueOutputPath(const QString& directory, const QString& baseName)
{
	QString fileName = QString{"%1/%2.png"}.arg(directory, baseName);

	if (!QFileInfo::exists(fileName))
	{
		return fileName;
	}

	for (int i = 1; i < 100000; ++i)
	{
		fileName = QString{"%1/%2_%3.png"}.arg(directory, baseName).arg(i);

		if (!QFileInfo::exists(fileName))
		{
			return fileName;
		}
	}

	return fileName;
}

int FindLumpIndexByName(const WadArchive& archive, const std::string& name, int ignoreIndex = -1)
{
	for (int i = 0; i < static_cast<int>(archive.Lumps.size()); ++i)
	{
		if (i != ignoreIndex && WadLumpNamesEqual(archive.Lumps[i].Name, name))
		{
			return i;
		}
	}

	return -1;
}

bool ConfirmNameConflict(QWidget* parent, const std::string& name)
{
	return QMessageBox::question(parent, "Name Conflict",
		QString{"A lump named \"%1\" already exists in this WAD. Continue anyway?"}.arg(QString::fromStdString(name)),
		QMessageBox::StandardButton::Yes | QMessageBox::StandardButton::No,
		QMessageBox::StandardButton::No) == QMessageBox::StandardButton::Yes;
}

QImage CreatePalettePreview(const graphics::RGBPalette& palette, bool masked)
{
	const int cellSize = 8;
	const int size = 16 * cellSize;
	QImage image{size, size, QImage::Format_ARGB32};
	image.fill(Qt::transparent);

	QPainter painter{&image};

	for (int i = 0; i < 256; ++i)
	{
		const auto& color = palette[i];
		const int x = (i % 16) * cellSize;
		const int y = (i / 16) * cellSize;

		if (masked && i == graphics::RGBPalette::AlphaIndex)
		{
			for (int cy = 0; cy < cellSize; cy += 4)
			{
				for (int cx = 0; cx < cellSize; cx += 4)
				{
					const bool light = ((cx / 4) + (cy / 4)) % 2 == 0;
					painter.fillRect(x + cx, y + cy, 4, 4, light ? QColor{190, 190, 190} : QColor{120, 120, 120});
				}
			}
		}
		else
		{
			painter.fillRect(x, y, cellSize, cellSize, QColor{color.R, color.G, color.B});
		}
	}

	painter.setPen(QColor{0, 0, 0, 80});

	for (int i = 0; i <= 16; ++i)
	{
		painter.drawLine(i * cellSize, 0, i * cellSize, size);
		painter.drawLine(0, i * cellSize, size, i * cellSize);
	}

	return image;
}
}

struct ImportJob
{
	QString SourcePath;
	std::string Name;
	WadTexture Texture;
	WadImportConflictMode ConflictMode = WadImportConflictMode::Ask;
};

WadEditWidget::WadEditWidget(AssetManager* application, WadAssetProvider* provider)
	: _application(application)
	, _provider(provider)
{
	setAcceptDrops(true);

	auto mainLayout = new QHBoxLayout(this);

	auto leftLayout = new QVBoxLayout();

	auto importLayout = new QHBoxLayout();
	_importButton = new QPushButton("Import Images...", this);
	_importFolderButton = new QPushButton("Import Folder...", this);
	_importButton->setShortcut(QKeySequence{Qt::CTRL + static_cast<int>(Qt::Key::Key_I)});
	_importButton->setToolTip("Import one or more image files as WAD3 textures");
	_importFolderButton->setToolTip("Import all supported images from a folder");
	importLayout->addWidget(_importButton);
	importLayout->addWidget(_importFolderButton);
	leftLayout->addLayout(importLayout);

	auto exportLayout = new QHBoxLayout();
	_exportSelectedButton = new QPushButton("Export Selected...", this);
	_exportAllButton = new QPushButton("Export All...", this);
	exportLayout->addWidget(_exportSelectedButton);
	exportLayout->addWidget(_exportAllButton);
	leftLayout->addLayout(exportLayout);

	auto editLayout = new QHBoxLayout();
	_renameButton = new QPushButton("Rename...", this);
	_replaceButton = new QPushButton("Replace...", this);
	_duplicateButton = new QPushButton("Duplicate...", this);
	_deleteButton = new QPushButton("Delete", this);
	editLayout->addWidget(_renameButton);
	editLayout->addWidget(_replaceButton);
	editLayout->addWidget(_duplicateButton);
	editLayout->addWidget(_deleteButton);
	leftLayout->addLayout(editLayout);

	auto filterLayout = new QHBoxLayout();
	_filterEdit = new QLineEdit(this);
	_filterEdit->setPlaceholderText("Filter by name, type or dimension...");
	_filterEdit->setClearButtonEnabled(true);
	_sortCombo = new QComboBox(this);
	_sortCombo->addItem("Name (A-Z)");
	_sortCombo->addItem("Name (Z-A)");
	_sortCombo->addItem("Width (small-large)");
	_sortCombo->addItem("Height (small-large)");
	_sortCombo->addItem("Type");
	_sortCombo->addItem("Status");
	filterLayout->addWidget(_filterEdit, 1);
	filterLayout->addWidget(_sortCombo);
	leftLayout->addLayout(filterLayout);

	_list = new QListWidget(this);
	_list->setViewMode(QListView::IconMode);
	_list->setIconSize(QSize(64, 64));
	_list->setGridSize(QSize(144, 140));
	_list->setResizeMode(QListView::Adjust);
	_list->setUniformItemSizes(true);
	_list->setMovement(QListView::Static);
	_list->setWordWrap(true);
	_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
	_list->setContextMenuPolicy(Qt::ActionsContextMenu);
	_list->setSpacing(4);
	leftLayout->addWidget(_list, 1);

	_warningsLabel = new QLabel(this);
	_warningsLabel->setWordWrap(true);
	_warningsLabel->setStyleSheet("color: #c07000;");
	_warningsLabel->setVisible(false);
	leftLayout->addWidget(_warningsLabel);

	mainLayout->addLayout(leftLayout, 2);

	auto rightLayout = new QVBoxLayout();
	_infoLabel = new QLabel(this);
	_infoLabel->setWordWrap(true);
	_infoLabel->setTextInteractionFlags(Qt::TextInteractionFlag::TextSelectableByMouse);
	rightLayout->addWidget(_infoLabel);

	auto mipLayout = new QHBoxLayout();
	mipLayout->addWidget(new QLabel("Mip level:", this));
	_mipCombo = new QComboBox(this);
	_mipCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	mipLayout->addWidget(_mipCombo, 1);
	rightLayout->addLayout(mipLayout);

	_previewLabel = new QLabel(this);
	_previewLabel->setAlignment(Qt::AlignCenter);
	_previewLabel->setMinimumSize(256, 256);
	_previewLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	_previewLabel->setFrameShape(QFrame::StyledPanel);
	rightLayout->addWidget(_previewLabel, 1);

	auto paletteLayout = new QHBoxLayout();
	paletteLayout->addWidget(new QLabel("Palette:", this));
	_palettePreviewLabel = new QLabel(this);
	_palettePreviewLabel->setFixedSize(128, 128);
	_palettePreviewLabel->setFrameShape(QFrame::StyledPanel);
	paletteLayout->addWidget(_palettePreviewLabel);
	paletteLayout->addStretch();

	auto paletteButtons = new QVBoxLayout();
	_paletteButton = new QPushButton("Edit Palette...", this);
	_mipButton = new QPushButton("Regenerate Mipmaps", this);
	paletteButtons->addWidget(_paletteButton);
	paletteButtons->addWidget(_mipButton);
	paletteButtons->addStretch();
	paletteLayout->addLayout(paletteButtons);
	rightLayout->addLayout(paletteLayout);

	mainLayout->addLayout(rightLayout, 3);

	connect(_importButton, &QPushButton::clicked, this, &WadEditWidget::ImportImages);
	connect(_importFolderButton, &QPushButton::clicked, this, &WadEditWidget::ImportFolder);
	connect(_exportSelectedButton, &QPushButton::clicked, this, &WadEditWidget::ExportSelectedTextures);
	connect(_exportAllButton, &QPushButton::clicked, this, &WadEditWidget::ExportAllTextures);
	connect(_renameButton, &QPushButton::clicked, this, &WadEditWidget::OnRename);
	connect(_replaceButton, &QPushButton::clicked, this, &WadEditWidget::OnReplace);
	connect(_duplicateButton, &QPushButton::clicked, this, &WadEditWidget::OnDuplicate);
	connect(_deleteButton, &QPushButton::clicked, this, &WadEditWidget::OnDelete);
	connect(_paletteButton, &QPushButton::clicked, this, &WadEditWidget::OnEditPalette);
	connect(_mipButton, &QPushButton::clicked, this, &WadEditWidget::OnRegenerateMipmaps);
	connect(_filterEdit, &QLineEdit::textChanged, this, &WadEditWidget::OnFilterChanged);
	connect(_sortCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &WadEditWidget::OnSortChanged);
	connect(_list, &QListWidget::itemSelectionChanged, this, &WadEditWidget::OnSelectionChanged);
	connect(_mipCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &WadEditWidget::OnMipLevelChanged);

	SetAsset(nullptr);
}

WadEditWidget::~WadEditWidget() = default;

void WadEditWidget::SetAsset(WadAsset* asset)
{
	if (_archiveConnection)
	{
		disconnect(_archiveConnection);
	}

	_asset = asset;

	if (_asset)
	{
		_archiveConnection = connect(_asset, &WadAsset::ArchiveChanged, this, &WadEditWidget::OnArchiveChanged);
	}

	_lastPreviewLumpIndex = -1;
	_lastPreviewMipLevel = 0;
	OnArchiveChanged();
}

void WadEditWidget::ImportImages()
{
	if (!_asset || _asset->GetFileName().isEmpty())
	{
		return;
	}

	const QStringList fileNames = QFileDialog::getOpenFileNames(
		this, "Import Image(s)", QFileInfo{_asset->GetFileName()}.absolutePath(), GetImageFileFilter());

	if (!fileNames.isEmpty())
	{
		ImportFiles(fileNames);
	}
}

void WadEditWidget::ImportFolder()
{
	if (!_asset || _asset->GetFileName().isEmpty())
	{
		return;
	}

	const QString directory = QFileDialog::getExistingDirectory(
		this, "Import Image Folder", QFileInfo{_asset->GetFileName()}.absolutePath());

	if (directory.isEmpty())
	{
		return;
	}

	ImportFiles(QStringList{directory});
}

void WadEditWidget::ImportFiles(const QStringList& inputPaths)
{
	if (!_asset || _asset->GetFileName().isEmpty())
	{
		return;
	}

	const QStringList files = CollectImagePaths(inputPaths);

	if (files.isEmpty())
	{
		QMessageBox::information(this, "Import Images", "No readable image files were found.");
		return;
	}

	std::vector<ImportJob> jobs;
	QStringList importErrors;

	auto makeJob = [&](const QString& fileName, const WadTextureImportResult& result, WadImportConflictMode conflict)
	{
		if (!result.Texture || !result.Error.empty())
		{
			importErrors.append(QString{"%1: %2"}.arg(QFileInfo{fileName}.fileName()).arg(QString::fromStdString(result.Error)));
			return;
		}

		ImportJob job;
		job.SourcePath = fileName;
		job.Name = result.Texture->Name;
		job.Texture = *result.Texture;
		job.ConflictMode = conflict;
		jobs.push_back(std::move(job));
	};

	if (files.size() == 1 || !files.first().isEmpty())
	{
		const QString& firstFile = files.first();
		QImage firstImage{firstFile};

		if (firstImage.isNull())
		{
			QMessageBox::warning(this, "Import Images",
				QString{"Could not load image \"%1\"."}.arg(QFileInfo{firstFile}.fileName()));
			return;
		}

		const bool batch = files.size() > 1;
		WadImportDialog dialog{firstImage, firstFile, false, {}, batch, this};

		if (dialog.exec() != QDialog::Accepted)
		{
			return;
		}

		makeJob(firstFile, dialog.GetResult(), dialog.GetConflictMode());

		const bool applyToAll = batch && dialog.ShouldApplyToAll();
		const WadTextureImportOptions sharedOptions = dialog.GetOptions();
		const WadImportConflictMode sharedConflict = dialog.GetConflictMode();

		for (int i = 1; i < files.size(); ++i)
		{
			const QString& fileName = files[i];
			QImage image{fileName};

			if (image.isNull())
			{
				importErrors.append(QString{"%1: image could not be loaded"}.arg(QFileInfo{fileName}.fileName()));
				continue;
			}

			if (applyToAll)
			{
				const bool fileMasked = sharedOptions.Masked
					|| QFileInfo{fileName}.completeBaseName().startsWith('{');
				const std::string name = MakeWadTextureNameFromSource(
					QFileInfo{fileName}.completeBaseName().toStdString(), fileMasked);
				WadTextureImportOptions fileOptions = sharedOptions;
				fileOptions.Masked = fileMasked;
				const auto result = ConvertImageToWadTexture(image, name, fileOptions);
				makeJob(fileName, result, sharedConflict);
			}
			else
			{
				WadImportDialog fileDialog{image, fileName, false, {}, false, this};

				if (fileDialog.exec() != QDialog::Accepted)
				{
					break;
				}

				makeJob(fileName, fileDialog.GetResult(), fileDialog.GetConflictMode());
			}
		}
	}

	if (jobs.empty())
	{
		if (!importErrors.isEmpty())
		{
			QMessageBox::warning(this, "Import Images", importErrors.join('\n'));
		}

		return;
	}

	WadArchive workingArchive = _asset->GetArchive();
	bool changed = false;
	bool cancelled = false;

	const bool useProgress = jobs.size() > 1;
	QProgressDialog progress{"Importing textures...", "Cancel", 0, static_cast<int>(jobs.size()), this};
	progress.setWindowModality(Qt::WindowModality::WindowModal);
	progress.setMinimumDuration(0);
	progress.setAutoClose(false);

	if (useProgress)
	{
		progress.show();
	}

	for (std::size_t jobIndex = 0; jobIndex < jobs.size(); ++jobIndex)
	{
		if (useProgress)
		{
			if (progress.wasCanceled())
			{
				cancelled = true;
				break;
			}

			progress.setValue(static_cast<int>(jobIndex));
			progress.setLabelText(QString{"Importing \"%1\"..."}.arg(QFileInfo{jobs[jobIndex].SourcePath}.fileName()));
			QApplication::processEvents();
		}

		const ImportJob& job = jobs[jobIndex];

		std::string finalName = job.Name;
		int existingIndex = FindLumpIndexByName(workingArchive, finalName);
		WadImportConflictMode mode = job.ConflictMode;
		bool replaceExisting = false;
		bool skip = false;

		if (existingIndex >= 0)
		{
			if (mode == WadImportConflictMode::Ask)
			{
				if (useProgress)
				{
					progress.hide();
				}

				QMessageBox box{
					QMessageBox::Icon::Question,
					"Texture Name Conflict",
					QString{"A lump named \"%1\" already exists in this WAD."}.arg(QString::fromStdString(finalName)),
					QMessageBox::StandardButton::NoButton,
					this};

				auto* replaceButton = box.addButton("Replace", QMessageBox::ButtonRole::AcceptRole);
				auto* renameButton = box.addButton("Auto-Rename", QMessageBox::ButtonRole::ActionRole);
				auto* skipButton = box.addButton("Skip", QMessageBox::ButtonRole::ActionRole);
				auto* cancelButton = box.addButton("Cancel Import", QMessageBox::ButtonRole::RejectRole);

				box.exec();
				const auto* clicked = box.clickedButton();

				if (useProgress)
				{
					progress.show();
				}

				if (clicked == cancelButton)
				{
					cancelled = true;
					break;
				}
				else if (clicked == replaceButton)
				{
					mode = WadImportConflictMode::Replace;
				}
				else if (clicked == renameButton)
				{
					mode = WadImportConflictMode::AutoRename;
				}
				else if (clicked == skipButton || clicked == nullptr)
				{
					mode = WadImportConflictMode::Skip;
				}
			}

			switch (mode)
			{
			case WadImportConflictMode::AutoRename:
				finalName = MakeUniqueWadTextureName(workingArchive, job.Name);
				existingIndex = -1;
				break;

			case WadImportConflictMode::Replace:
				replaceExisting = true;
				break;

			case WadImportConflictMode::Skip:
				skip = true;
				break;

			case WadImportConflictMode::Ask:
				break;
			}
		}

		if (skip)
		{
			if (useProgress)
			{
				progress.setValue(static_cast<int>(jobIndex) + 1);
			}

			continue;
		}

		WadTexture texture = job.Texture;
		texture.Name = finalName;

		WadLump newLump;
		newLump.Name = finalName;
		newLump.Type = TypeMipTexture;
		newLump.Attribs = 0;
		newLump.Texture = std::move(texture);

		if (replaceExisting && existingIndex >= 0)
		{
			workingArchive.Lumps[existingIndex] = std::move(newLump);
		}
		else
		{
			workingArchive.Lumps.push_back(std::move(newLump));
		}

		changed = true;

		if (useProgress)
		{
			progress.setValue(static_cast<int>(jobIndex) + 1);
		}
	}

	progress.close();

	if (changed)
	{
		_asset->ApplyArchiveChange(cancelled ? "Import WAD textures (partial)" : "Import WAD textures",
			std::move(workingArchive));
	}

	if (!importErrors.isEmpty())
	{
		QMessageBox::warning(this, "Import Images", importErrors.join('\n'));
	}
}

void WadEditWidget::ExportSelectedTextures()
{
	const auto selected = GetSelectedLumpIndices();
	std::vector<int> editable;

	for (const int index : selected)
	{
		if (index >= 0 && index < static_cast<int>(_asset->GetArchive().Lumps.size())
			&& _asset->GetArchive().Lumps[index].IsEditableTexture())
		{
			editable.push_back(index);
		}
	}

	if (editable.empty())
	{
		QMessageBox::information(this, "Export Textures", "Select at least one editable texture to export.");
		return;
	}

	ExportLumps(editable);
}

void WadEditWidget::ExportAllTextures()
{
	if (!_asset)
	{
		return;
	}

	std::vector<int> editable;

	for (int i = 0; i < static_cast<int>(_asset->GetArchive().Lumps.size()); ++i)
	{
		if (_asset->GetArchive().Lumps[i].IsEditableTexture())
		{
			editable.push_back(i);
		}
	}

	if (editable.empty())
	{
		QMessageBox::information(this, "Export Textures", "This WAD contains no editable textures to export.");
		return;
	}

	ExportLumps(editable);
}

void WadEditWidget::ExportLumps(const std::vector<int>& indices)
{
	if (!_asset || indices.empty())
	{
		return;
	}

	QStringList errors;

	if (indices.size() == 1)
	{
		const auto& lump = _asset->GetArchive().Lumps[indices.front()];
		const QString baseName = MakeSafeFileName(lump.Name);
		const QString startPath = QString{"%1/%2.png"}
			.arg(QFileInfo{_asset->GetFileName()}.absolutePath(), baseName);
		QString fileName = QFileDialog::getSaveFileName(
			this, "Export Texture", startPath, "PNG Images (*.png);;All Files (*.*)");

		if (fileName.isEmpty())
		{
			return;
		}

		if (QFileInfo{fileName}.suffix().isEmpty())
		{
			fileName += ".png";
		}

		const QImage image = ConvertWadTextureToQImage(*lump.Texture, 0);

		if (image.isNull() || !image.save(fileName, "PNG"))
		{
			errors.append(QString{"Failed to export \"%1\""}.arg(fileName));
		}
	}
	else
	{
		const QString directory = QFileDialog::getExistingDirectory(
			this, "Export Textures To Folder", QFileInfo{_asset->GetFileName()}.absolutePath());

		if (directory.isEmpty())
		{
			return;
		}

		for (const int index : indices)
		{
			if (index < 0 || index >= static_cast<int>(_asset->GetArchive().Lumps.size()))
			{
				continue;
			}

			const auto& lump = _asset->GetArchive().Lumps[index];

			if (!lump.IsEditableTexture())
			{
				continue;
			}

			const QString fileName = GetUniqueOutputPath(directory, MakeSafeFileName(lump.Name));
			const QImage image = ConvertWadTextureToQImage(*lump.Texture, 0);

			if (image.isNull() || !image.save(fileName, "PNG"))
			{
				errors.append(QString{"Failed to export \"%1\""}.arg(fileName));
			}
		}
	}

	if (!errors.isEmpty())
	{
		QMessageBox::warning(this, "Export Textures", errors.join('\n'));
	}
}

void WadEditWidget::dragEnterEvent(QDragEnterEvent* event)
{
	if (event->mimeData()->hasUrls())
	{
		event->acceptProposedAction();
	}
	else
	{
		event->ignore();
	}
}

void WadEditWidget::dropEvent(QDropEvent* event)
{
	if (!_asset || _asset->GetFileName().isEmpty())
	{
		return;
	}

	QStringList paths;

	for (const QUrl& url : event->mimeData()->urls())
	{
		if (url.isLocalFile())
		{
			paths.append(url.toLocalFile());
		}
	}

	if (!paths.isEmpty())
	{
		ImportFiles(paths);
		event->acceptProposedAction();
	}
}

void WadEditWidget::keyPressEvent(QKeyEvent* event)
{
	if (event->key() == Qt::Key_Delete && _deleteButton->isEnabled())
	{
		OnDelete();
		event->accept();
		return;
	}

	if (event->key() == Qt::Key_F2 && _renameButton->isEnabled())
	{
		OnRename();
		event->accept();
		return;
	}

	QWidget::keyPressEvent(event);
}

void WadEditWidget::OnArchiveChanged()
{
	RefreshWarnings();
	RebuildList();
	RefreshDetails();
	UpdateActions();
}

void WadEditWidget::OnSelectionChanged()
{
	RefreshDetails();
	UpdateActions();
}

void WadEditWidget::OnMipLevelChanged(int index)
{
	_lastPreviewMipLevel = std::max(index, 0);
	UpdatePreviewPixmap(_lastPreviewMipLevel);
}

void WadEditWidget::OnFilterChanged()
{
	RebuildList();
}

void WadEditWidget::OnSortChanged()
{
	RebuildList();
}

void WadEditWidget::RebuildList()
{
	if (!_list)
	{
		return;
	}

	std::string selectedName;
	std::vector<int> selectedIndices;

	if (auto* currentItem = _list->currentItem(); currentItem)
	{
		const int index = currentItem->data(Qt::UserRole).toInt();

		if (_asset && index >= 0 && index < static_cast<int>(_asset->GetArchive().Lumps.size()))
		{
			selectedName = _asset->GetArchive().Lumps[index].Name;
		}
	}

	{
		const QSignalBlocker blocker{_list};
		_list->clear();

		if (!_asset)
		{
			return;
		}

		const auto& archive = _asset->GetArchive();
		const auto duplicates = FindDuplicateLumpIndices(archive);
		std::unordered_set<int> duplicateSet{duplicates.begin(), duplicates.end()};

		std::vector<int> indices(archive.Lumps.size());
		for (int i = 0; i < static_cast<int>(archive.Lumps.size()); ++i)
		{
			indices[i] = i;
		}

		const int sortMode = _sortCombo ? _sortCombo->currentIndex() : 0;

		std::stable_sort(indices.begin(), indices.end(), [&](int lhsIndex, int rhsIndex)
			{
				const auto& lhs = archive.Lumps[lhsIndex];
				const auto& rhs = archive.Lumps[rhsIndex];
				const QString lhsName = QString::fromStdString(lhs.Name);
				const QString rhsName = QString::fromStdString(rhs.Name);

				switch (sortMode)
				{
				case 1:
					return lhsName.compare(rhsName, Qt::CaseInsensitive) > 0;

				case 2:
					return (lhs.Texture ? lhs.Texture->Width : 0) < (rhs.Texture ? rhs.Texture->Width : 0);

				case 3:
					return (lhs.Texture ? lhs.Texture->Height : 0) < (rhs.Texture ? rhs.Texture->Height : 0);

				case 4:
					return lhs.Type < rhs.Type;

				case 5:
					return lhs.Error < rhs.Error;

				default:
					break;
				}

				const int compare = lhsName.compare(rhsName, Qt::CaseInsensitive);
				return compare != 0 ? compare < 0 : lhsIndex < rhsIndex;
			});

		const QString filter = _filterEdit ? _filterEdit->text().trimmed() : QString{};

		for (const int index : indices)
		{
			const auto& lump = archive.Lumps[index];
			const bool duplicate = duplicateSet.contains(index);

			QString subtitle;

			if (lump.Texture)
			{
				subtitle = QString{"%1x%2"}.arg(lump.Texture->Width).arg(lump.Texture->Height);
			}
			else if (!lump.Error.empty())
			{
				subtitle = "ERROR";
			}
			else
			{
				subtitle = GetTypeLabel(lump.Type);
			}

			if (duplicate)
			{
				subtitle += " [duplicate]";
			}

			const QString name = QString::fromStdString(lump.Name);

			QString searchText = name + " " + subtitle + " " + QString::fromStdString(lump.Error);

			if (!filter.isEmpty() && !searchText.contains(filter, Qt::CaseInsensitive))
			{
				continue;
			}

			auto* item = new QListWidgetItem(CreateLumpIcon(lump, duplicate), name + "\n" + subtitle, _list);
			item->setData(Qt::UserRole, index);
			item->setSizeHint(QSize(138, 136));
			item->setToolTip(QString{"%1\n%2\n%3"}
				.arg(name, GetTypeLabel(lump.Type),
					lump.Error.empty() ? subtitle : QString::fromStdString(lump.Error)));

			if (!lump.Error.empty())
			{
				item->setForeground(QColor{200, 40, 40});
			}
			else if (!lump.Texture)
			{
				item->setForeground(QColor{120, 120, 120});
			}

			if (!selectedName.empty() && WadLumpNamesEqual(lump.Name, selectedName))
			{
				_list->setCurrentItem(item);
			}
		}

		if (!_list->currentItem() && _list->count() > 0)
		{
			_list->setCurrentRow(0);
		}
	}

	UpdateActions();
	RefreshDetails();
}

void WadEditWidget::RefreshDetails()
{
	if (!_asset)
	{
		_infoLabel->setText("No WAD loaded.");
		_previewLabel->setPixmap({});
		_previewLabel->setText("Open or create a WAD3 archive to inspect its textures.");
		_palettePreviewLabel->setVisible(false);
		_mipCombo->clear();
		_mipCombo->setEnabled(false);
		return;
	}

	const int index = GetCurrentLumpIndex();

	if (index < 0 || index >= static_cast<int>(_asset->GetArchive().Lumps.size()))
	{
		_infoLabel->setText("Select a texture or lump to view details.");
		_previewLabel->setPixmap({});
		_previewLabel->setText("No texture selected.");
		_palettePreviewLabel->setVisible(false);
		_mipCombo->clear();
		_mipCombo->setEnabled(false);
		_lastPreviewLumpIndex = -1;
		return;
	}

	const auto& lump = _asset->GetArchive().Lumps[index];
	const auto duplicates = FindDuplicateLumpIndices(_asset->GetArchive());
	const bool duplicate = std::find(duplicates.begin(), duplicates.end(), static_cast<std::size_t>(index)) != duplicates.end();

	QString info = QString{"Name: %1\nType: %2\nAttributes: 0x%3"}
		.arg(QString::fromStdString(lump.Name), GetTypeLabel(lump.Type))
		.arg(lump.Attribs, 2, 16, QChar{'0'});

	if (duplicate)
	{
		info += "\nDuplicate name: yes";
	}

	if (!lump.Error.empty())
	{
		info += QString{"\nError: %1"}.arg(QString::fromStdString(lump.Error));
	}

	if (!lump.Texture)
	{
		info += "\nThis lump is not an editable miptex texture; it is preserved unchanged when saving.";
		_infoLabel->setText(info);
		_previewLabel->setPixmap({});
		_previewLabel->setText(lump.Error.empty() ? "No preview available for this lump type." : "Lump data could not be decoded.");
		_palettePreviewLabel->setVisible(false);
		_mipCombo->clear();
		_mipCombo->setEnabled(false);
		_lastPreviewLumpIndex = index;
		return;
	}

	const auto& texture = *lump.Texture;
	info += QString{"\nDimensions: %1x%2\nMasked: %3\nMipmaps:"}
		.arg(texture.Width).arg(texture.Height)
		.arg(texture.IsMasked() ? "yes" : "no");

	for (int level = 0; level < MipLevelCount; ++level)
	{
		const auto [width, height] = texture.GetMipDimensions(level);
		info += QString{"\n  %1: %2x%3 (%4 bytes)"}
			.arg(level).arg(width).arg(height).arg(texture.Mipmaps[level].size());
	}

	_infoLabel->setText(info);

	QSignalBlocker blocker{_mipCombo};
	_mipCombo->clear();

	for (int level = 0; level < MipLevelCount; ++level)
	{
		const auto [width, height] = texture.GetMipDimensions(level);
		_mipCombo->addItem(QString{"Mip %1 (%2x%3)"}.arg(level).arg(width).arg(height));
	}

	if (_lastPreviewLumpIndex != index)
	{
		_lastPreviewMipLevel = 0;
		_lastPreviewLumpIndex = index;
	}

	_lastPreviewMipLevel = std::clamp(_lastPreviewMipLevel, 0, MipLevelCount - 1);
	_mipCombo->setCurrentIndex(_lastPreviewMipLevel);
	_mipCombo->setEnabled(_list && _list->selectedItems().size() <= 1);

	_palettePreviewLabel->setVisible(true);
	_palettePreviewLabel->setPixmap(QPixmap::fromImage(CreatePalettePreview(texture.Palette, texture.IsMasked())));
	_palettePreviewLabel->setToolTip("256-color palette; index 255 is transparent for '{' textures");

	UpdatePreviewPixmap(_lastPreviewMipLevel);
}

void WadEditWidget::UpdatePreviewPixmap(int mipLevel)
{
	const int index = GetCurrentLumpIndex();

	if (!_asset || index < 0 || index >= static_cast<int>(_asset->GetArchive().Lumps.size()))
	{
		return;
	}

	const auto& lump = _asset->GetArchive().Lumps[index];

	if (!lump.Texture)
	{
		return;
	}

	const auto& texture = *lump.Texture;
	const auto [width, height] = texture.GetMipDimensions(mipLevel);

	if (width <= 0 || height <= 0 || mipLevel < 0 || mipLevel >= MipLevelCount)
	{
		_previewLabel->setPixmap({});
		return;
	}

	QImage image = ConvertWadTextureToQImage(texture, mipLevel);

	if (image.isNull())
	{
		_previewLabel->setPixmap({});
		return;
	}

	image = ComposeOnCheckerboard(image);
	image = image.scaled(512, 512, Qt::KeepAspectRatio, Qt::FastTransformation);

	_previewLabel->setText({});
	_previewLabel->setPixmap(QPixmap::fromImage(image));
}

void WadEditWidget::RefreshWarnings()
{
	if (!_warningsLabel)
	{
		return;
	}

	QStringList lines;

	if (_asset)
	{
		for (const auto& warning : _asset->GetArchive().Warnings)
		{
			lines.append(QString::fromStdString(warning));
		}
	}

	if (lines.isEmpty())
	{
		_warningsLabel->clear();
		_warningsLabel->setVisible(false);
		return;
	}

	QString text = lines.join('\n');

	if (text.size() > 1500)
	{
		text = text.left(1500) + "...";
	}

	_warningsLabel->setText(text);
	_warningsLabel->setVisible(true);
}

void WadEditWidget::UpdateActions()
{
	const bool hasAsset = _asset && !_asset->GetFileName().isEmpty();
	const auto selected = GetSelectedLumpIndices();
	const bool hasSelection = !selected.empty();
	const int currentIndex = GetCurrentLumpIndex();

	bool currentEditable = false;
	bool anyEditableSelected = false;
	bool anyEditableInArchive = false;

	if (hasAsset)
	{
		const auto& lumps = _asset->GetArchive().Lumps;

		if (currentIndex >= 0 && currentIndex < static_cast<int>(lumps.size()))
		{
			currentEditable = lumps[currentIndex].IsEditableTexture();
		}

		for (const int index : selected)
		{
			if (index >= 0 && index < static_cast<int>(lumps.size()) && lumps[index].IsEditableTexture())
			{
				anyEditableSelected = true;
				break;
			}
		}

		for (const auto& lump : lumps)
		{
			if (lump.IsEditableTexture())
			{
				anyEditableInArchive = true;
				break;
			}
		}
	}

	_importButton->setEnabled(hasAsset);
	_importFolderButton->setEnabled(hasAsset);
	_exportSelectedButton->setEnabled(hasAsset && anyEditableSelected);
	_exportAllButton->setEnabled(hasAsset && anyEditableInArchive);
	_renameButton->setEnabled(hasAsset && hasSelection && currentEditable);
	_replaceButton->setEnabled(hasAsset && hasSelection && selected.size() == 1 && currentEditable);
	_duplicateButton->setEnabled(hasAsset && hasSelection && selected.size() == 1 && currentEditable);
	_deleteButton->setEnabled(hasAsset && hasSelection);
	_paletteButton->setEnabled(hasAsset && hasSelection && selected.size() == 1 && currentEditable);
	_mipButton->setEnabled(hasAsset && hasSelection && selected.size() == 1 && currentEditable);
	_mipCombo->setEnabled(hasAsset && hasSelection && selected.size() == 1 && currentEditable);
}

int WadEditWidget::GetCurrentLumpIndex() const
{
	if (!_list || !_list->currentItem())
	{
		return -1;
	}

	return _list->currentItem()->data(Qt::UserRole).toInt();
}

std::vector<int> WadEditWidget::GetSelectedLumpIndices() const
{
	std::vector<int> indices;

	if (!_list)
	{
		return indices;
	}

	for (auto* item : _list->selectedItems())
	{
		indices.push_back(item->data(Qt::UserRole).toInt());
	}

	std::sort(indices.begin(), indices.end());
	return indices;
}

void WadEditWidget::SelectLumpByName(const std::string& name)
{
	if (!_list)
	{
		return;
	}

	for (int i = 0; i < _list->count(); ++i)
	{
		auto* item = _list->item(i);
		const int index = item->data(Qt::UserRole).toInt();

		if (_asset && index >= 0 && index < static_cast<int>(_asset->GetArchive().Lumps.size())
			&& WadLumpNamesEqual(_asset->GetArchive().Lumps[index].Name, name))
		{
			_list->setCurrentItem(item);
			_list->scrollToItem(item);
			return;
		}
	}
}

void WadEditWidget::OnRename()
{
	const int index = GetCurrentLumpIndex();

	if (!_asset || index < 0 || index >= static_cast<int>(_asset->GetArchive().Lumps.size()))
	{
		return;
	}

	const auto& lump = _asset->GetArchive().Lumps[index];

	if (!lump.IsEditableTexture())
	{
		return;
	}

	bool ok = false;
	const QString initial = QString::fromStdString(lump.Name);
	const QString text = QInputDialog::getText(
		this, "Rename Texture", "Texture name:", QLineEdit::Normal, initial, &ok);

	if (!ok)
	{
		return;
	}

	const std::string newName = text.trimmed().toStdString();

	if (newName == lump.Name)
	{
		return;
	}

	std::string reason;

	if (!IsWadLumpNameValid(newName, &reason))
	{
		QMessageBox::warning(this, "Rename Texture", QString::fromStdString(reason));
		return;
	}

	const int conflictIndex = FindLumpIndexByName(_asset->GetArchive(), newName, index);

	if (conflictIndex >= 0 && !ConfirmNameConflict(this, newName))
	{
		return;
	}

	WadArchive working = _asset->GetArchive();
	working.Lumps[index].Name = newName;

	if (working.Lumps[index].Texture)
	{
		working.Lumps[index].Texture->Name = newName;
	}

	_asset->ApplyArchiveChange("Rename WAD texture", std::move(working));
	SelectLumpByName(newName);
}

void WadEditWidget::OnDuplicate()
{
	const int index = GetCurrentLumpIndex();

	if (!_asset || index < 0 || index >= static_cast<int>(_asset->GetArchive().Lumps.size()))
	{
		return;
	}

	const auto& lump = _asset->GetArchive().Lumps[index];

	if (!lump.IsEditableTexture())
	{
		return;
	}

	WadArchive working = _asset->GetArchive();
	const std::string defaultName = MakeUniqueWadTextureName(working, lump.Name);

	bool ok = false;
	const QString text = QInputDialog::getText(
		this, "Duplicate Texture", "New texture name:", QLineEdit::Normal, QString::fromStdString(defaultName), &ok);

	if (!ok)
	{
		return;
	}

	const std::string newName = text.trimmed().toStdString();

	if (newName.empty())
	{
		return;
	}

	std::string reason;

	if (!IsWadLumpNameValid(newName, &reason))
	{
		QMessageBox::warning(this, "Duplicate Texture", QString::fromStdString(reason));
		return;
	}

	if (FindLumpIndexByName(working, newName) >= 0 && !ConfirmNameConflict(this, newName))
	{
		return;
	}

	WadLump copy = lump;
	copy.Name = newName;

	if (copy.Texture)
	{
		copy.Texture->Name = newName;
	}

	working.Lumps.push_back(std::move(copy));

	_asset->ApplyArchiveChange("Duplicate WAD texture", std::move(working));
	SelectLumpByName(newName);
}

void WadEditWidget::OnDelete()
{
	if (!_asset)
	{
		return;
	}

	const auto selected = GetSelectedLumpIndices();

	if (selected.empty())
	{
		return;
	}

	const auto result = QMessageBox::question(this, "Delete WAD Lump(s)",
		QString{"Delete %1 selected lump(s)? This can be undone."}.arg(static_cast<int>(selected.size())),
		QMessageBox::StandardButton::Yes | QMessageBox::StandardButton::No,
		QMessageBox::StandardButton::No);

	if (result != QMessageBox::StandardButton::Yes)
	{
		return;
	}

	WadArchive working = _asset->GetArchive();

	auto descending = selected;
	std::sort(descending.rbegin(), descending.rend());

	for (const int index : descending)
	{
		if (index >= 0 && index < static_cast<int>(working.Lumps.size()))
		{
			working.Lumps.erase(working.Lumps.begin() + index);
		}
	}

	_asset->ApplyArchiveChange("Delete WAD lump(s)", std::move(working));
}

void WadEditWidget::OnReplace()
{
	const int index = GetCurrentLumpIndex();

	if (!_asset || index < 0 || index >= static_cast<int>(_asset->GetArchive().Lumps.size()))
	{
		return;
	}

	const auto& lump = _asset->GetArchive().Lumps[index];

	if (!lump.IsEditableTexture())
	{
		return;
	}

	const QString fileName = QFileDialog::getOpenFileName(
		this, "Replace Texture", QFileInfo{_asset->GetFileName()}.absolutePath(), GetImageFileFilter());

	if (fileName.isEmpty())
	{
		return;
	}

	QImage image{fileName};

	if (image.isNull())
	{
		QMessageBox::warning(this, "Replace Texture", "Could not load the selected image.");
		return;
	}

	WadImportDialog dialog{image, fileName, true, QString::fromStdString(lump.Name), false, this};

	if (dialog.exec() != QDialog::Accepted)
	{
		return;
	}

	const auto& result = dialog.GetResult();

	if (!result.Texture)
	{
		return;
	}

	WadArchive working = _asset->GetArchive();
	WadTexture texture = *result.Texture;
	texture.Name = lump.Name;

	WadLump replacement;
	replacement.Name = lump.Name;
	replacement.Type = TypeMipTexture;
	replacement.Attribs = lump.Attribs;
	replacement.Texture = std::move(texture);
	working.Lumps[index] = std::move(replacement);

	_asset->ApplyArchiveChange("Replace WAD texture", std::move(working));
}

void WadEditWidget::OnEditPalette()
{
	const int index = GetCurrentLumpIndex();

	if (!_asset || index < 0 || index >= static_cast<int>(_asset->GetArchive().Lumps.size()))
	{
		return;
	}

	const auto& lump = _asset->GetArchive().Lumps[index];

	if (!lump.IsEditableTexture())
	{
		return;
	}

	WadPaletteDialog dialog{lump.Texture->Palette, QString::fromStdString(lump.Name), lump.Texture->IsMasked(), this};

	if (dialog.exec() != QDialog::Accepted)
	{
		return;
	}

	const auto newPalette = dialog.GetPalette();

	if (PalettesEqual(lump.Texture->Palette, newPalette))
	{
		return;
	}

	WadArchive working = _asset->GetArchive();
	working.Lumps[index].Texture->Palette = newPalette;

	_asset->ApplyArchiveChange("Edit WAD texture palette", std::move(working));
}

void WadEditWidget::OnRegenerateMipmaps()
{
	const int index = GetCurrentLumpIndex();

	if (!_asset || index < 0 || index >= static_cast<int>(_asset->GetArchive().Lumps.size()))
	{
		return;
	}

	const auto& lump = _asset->GetArchive().Lumps[index];

	if (!lump.IsEditableTexture())
	{
		return;
	}

	WadArchive working = _asset->GetArchive();

	if (!working.Lumps[index].Texture->RegenerateMipmaps())
	{
		QMessageBox::warning(this, "Regenerate Mipmaps", "The texture dimensions cannot produce all four mip levels.");
		return;
	}

	_asset->ApplyArchiveChange("Regenerate WAD texture mipmaps", std::move(working));
}
}
