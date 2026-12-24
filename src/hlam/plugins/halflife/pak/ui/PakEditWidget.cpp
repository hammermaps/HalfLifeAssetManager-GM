#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QCollator>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHash>
#include <QHBoxLayout>
#include <QImage>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMimeData>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include "application/AssetIO.hpp"
#include "application/AssetManager.hpp"
#include "formats/pak/PakIO.hpp"
#include "plugins/halflife/pak/PakAsset.hpp"
#include "plugins/halflife/pak/PakAssetProvider.hpp"
#include "plugins/halflife/pak/ui/PakEditWidget.hpp"
#include "settings/GameConfigurationsSettings.hpp"

namespace pak
{
namespace
{
constexpr int EntryIndexRole = Qt::UserRole;
constexpr int FolderPathRole = Qt::UserRole + 1;

QString FormatBytes(std::uint64_t size)
{
	if (size < 1024)
	{
		return QString{"%1 B"}.arg(static_cast<qulonglong>(size));
	}

	if (size < 1024 * 1024)
	{
		return QString{"%1 KiB"}.arg(static_cast<double>(size) / 1024.0, 0, 'f', 1);
	}

	return QString{"%1 MiB"}.arg(static_cast<double>(size) / (1024.0 * 1024.0), 0, 'f', 2);
}

QString HexDump(const std::vector<std::byte>& data, std::size_t limit = 4096)
{
	const std::size_t count = std::min(data.size(), limit);
	QString result;

	for (std::size_t offset = 0; offset < count; offset += 16)
	{
		QString line = QString{"%1  "}.arg(static_cast<qulonglong>(offset), 8, 16, QChar{'0'});
		QString ascii;

		for (std::size_t i = 0; i < 16; ++i)
		{
			if (offset + i < count)
			{
				const auto byte = static_cast<unsigned char>(data[offset + i]);
				line += QString{"%1 "}.arg(byte, 2, 16, QChar{'0'});
				ascii += (byte >= 32 && byte < 127) ? QChar{byte} : QChar{'.'};
			}
			else
			{
				line += "   ";
				ascii += ' ';
			}
		}

		result += line + " " + ascii + "\n";
	}

	if (data.size() > count)
	{
		result += QString{"... %1 more byte(s)\n"}.arg(static_cast<qulonglong>(data.size() - count));
	}

	return result;
}

bool SameArchivePath(const std::string& lhs, const std::string& rhs)
{
	return QString::fromStdString(NormalizePakPathForDisplay(lhs)).compare(
		QString::fromStdString(NormalizePakPathForDisplay(rhs)), Qt::CaseInsensitive) == 0;
}

int FindArchivePathIndex(const PakArchive& archive, const std::string& path, int skipIndex = -1)
{
	for (std::size_t i = 0; i < archive.Entries.size(); ++i)
	{
		if (static_cast<int>(i) == skipIndex)
		{
			continue;
		}

		if (SameArchivePath(archive.Entries[i].Path, path))
		{
			return static_cast<int>(i);
		}
	}

	return -1;
}

QString LabelForEntry(const PakArchive& archive, std::size_t index)
{
	const auto& entry = archive.Entries[index];
	const QString display = QString::fromStdString(NormalizePakPathForDisplay(entry.Path));
	const QString stored = QString::fromStdString(entry.Path);
	return display == stored ? display : QString{"%1 (stored: %2)"}.arg(display, stored);
}
}

PakEditWidget::PakEditWidget(AssetManager* application, PakAssetProvider* provider)
	: _application(application)
	, _provider(provider)
{
	setAcceptDrops(true);

	auto* rootLayout = new QVBoxLayout{this};

	auto* filterRow = new QHBoxLayout;
	filterRow->addWidget(new QLabel{"Filter:", this});
	_filterEdit = new QLineEdit{this};
	_filterEdit->setPlaceholderText("Name or directory...");
	filterRow->addWidget(_filterEdit, 1);

	filterRow->addWidget(new QLabel{"Type:", this});
	_typeFilterCombo = new QComboBox{this};
	_typeFilterCombo->addItem("All types", -1);
	for (int i = 0; i <= static_cast<int>(AssetType::Binary); ++i)
	{
		AssetType type;
		if (AssetTypeFromUInt(static_cast<std::uint32_t>(i), type))
		{
			_typeFilterCombo->addItem(QString::fromLatin1(ToString(type)), i);
		}
	}
	filterRow->addWidget(_typeFilterCombo);

	filterRow->addWidget(new QLabel{"Min size:", this});
	_minSizeSpin = new QSpinBox{this};
	_minSizeSpin->setRange(0, 1024 * 1024 * 1024);
	_minSizeSpin->setSuffix(" B");
	_minSizeSpin->setSpecialValueText("Any");
	filterRow->addWidget(_minSizeSpin);

	filterRow->addWidget(new QLabel{"Sort:", this});
	_sortCombo = new QComboBox{this};
	_sortCombo->addItem("Archive order", 0);
	_sortCombo->addItem("Name", 1);
	_sortCombo->addItem("Size", 2);
	_sortCombo->addItem("Type", 3);
	_sortCombo->addItem("Offset", 4);
	filterRow->addWidget(_sortCombo);
	rootLayout->addLayout(filterRow);

	auto* actionRow = new QHBoxLayout;
	_importFilesButton = new QPushButton{"Import Files...", this};
	_importFolderButton = new QPushButton{"Import Folder...", this};
	_extractSelectedButton = new QPushButton{"Extract Selected...", this};
	_extractAllButton = new QPushButton{"Extract All...", this};
	_replaceButton = new QPushButton{"Replace...", this};
	_renameButton = new QPushButton{"Rename...", this};
	_moveButton = new QPushButton{"Move...", this};
	_deleteButton = new QPushButton{"Delete", this};
	_openButton = new QPushButton{"Open in HLAM", this};
	_mountButton = new QPushButton{"Mount in Game Search Path", this};
	_mountButton->setToolTip("Mount the saved archive as a read-only virtual search path for open assets.\nLoose files and archives inside game directories keep engine priority.");
	actionRow->addWidget(_importFilesButton);
	actionRow->addWidget(_importFolderButton);
	actionRow->addWidget(_extractSelectedButton);
	actionRow->addWidget(_extractAllButton);
	actionRow->addWidget(_replaceButton);
	actionRow->addWidget(_renameButton);
	actionRow->addWidget(_moveButton);
	actionRow->addWidget(_deleteButton);
	actionRow->addWidget(_openButton);
	actionRow->addWidget(_mountButton);
	rootLayout->addLayout(actionRow);

	auto* infoRow = new QHBoxLayout;
	_archiveInfoLabel = new QLabel{this};
	_archiveInfoLabel->setWordWrap(true);
	infoRow->addWidget(_archiveInfoLabel, 1);
	_mountStatusLabel = new QLabel{this};
	_mountStatusLabel->setWordWrap(true);
	infoRow->addWidget(_mountStatusLabel);
	_compressCheck = new QCheckBox{"Compress entries on save (PXPK)", this};
	_compressCheck->setToolTip("PXPK stores each entry compressed only when the compressed data is smaller than the original.");
	infoRow->addWidget(_compressCheck);
	_compressMethodCombo = new QComboBox{this};
	_compressMethodCombo->addItem("zlib (smaller)", static_cast<int>(Compression::Zlib));
	_compressMethodCombo->addItem("LZ4 (loads faster)", static_cast<int>(Compression::Lz4));
	_compressMethodCombo->setToolTip("Compression method for all entries. LZ4 needs a PrimeXT engine that supports it.");
	infoRow->addWidget(_compressMethodCombo);
	_manageMountsButton = new QPushButton{"Mounted Packages...", this};
	_manageMountsButton->setToolTip("Show, add, remove and reorder explicitly mounted PAK/PXPK search paths.");
	infoRow->addWidget(_manageMountsButton);
	rootLayout->addLayout(infoRow);

	auto* splitter = new QSplitter{Qt::Horizontal, this};
	_tree = new QTreeWidget{splitter};
	_tree->setHeaderLabels({"Name", "Size", "Offset", "Type", "Compression", "Status"});
	_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
	_tree->setRootIsDecorated(true);
	_tree->setAlternatingRowColors(true);
	splitter->addWidget(_tree);

	auto* rightWidget = new QWidget{splitter};
	auto* rightLayout = new QVBoxLayout{rightWidget};
	rightLayout->setContentsMargins(0, 0, 0, 0);
	_detailsLabel = new QLabel{rightWidget};
	_detailsLabel->setWordWrap(true);
	_detailsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	rightLayout->addWidget(_detailsLabel);

	_previewImageLabel = new QLabel{rightWidget};
	_previewImageLabel->setMinimumHeight(180);
	_previewImageLabel->setAlignment(Qt::AlignCenter);
	_previewImageLabel->setStyleSheet("background: #202020; border: 1px solid #555;");
	rightLayout->addWidget(_previewImageLabel);

	_previewTextEdit = new QPlainTextEdit{rightWidget};
	_previewTextEdit->setReadOnly(true);
	_previewTextEdit->setLineWrapMode(QPlainTextEdit::NoWrap);
	rightLayout->addWidget(_previewTextEdit, 1);
	splitter->addWidget(rightWidget);
	splitter->setStretchFactor(0, 3);
	splitter->setStretchFactor(1, 2);
	rootLayout->addWidget(splitter, 1);

	connect(_filterEdit, &QLineEdit::textChanged, this, &PakEditWidget::OnFilterChanged);
	connect(_typeFilterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PakEditWidget::OnFilterChanged);
	connect(_minSizeSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &PakEditWidget::OnFilterChanged);
	connect(_sortCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PakEditWidget::OnFilterChanged);
	connect(_tree, &QTreeWidget::itemSelectionChanged, this, &PakEditWidget::OnSelectionChanged);
	connect(_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem*, int) { OpenSelected(); });
	connect(_compressCheck, &QCheckBox::toggled, this, &PakEditWidget::OnCompressionChanged);
	connect(_compressMethodCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PakEditWidget::OnCompressionChanged);

	connect(_importFilesButton, &QPushButton::clicked, this, &PakEditWidget::ImportFiles);
	connect(_importFolderButton, &QPushButton::clicked, this, &PakEditWidget::ImportFolder);
	connect(_extractSelectedButton, &QPushButton::clicked, this, &PakEditWidget::ExtractSelected);
	connect(_extractAllButton, &QPushButton::clicked, this, &PakEditWidget::ExtractAll);
	connect(_replaceButton, &QPushButton::clicked, this, &PakEditWidget::ReplaceSelected);
	connect(_renameButton, &QPushButton::clicked, this, &PakEditWidget::RenameSelected);
	connect(_moveButton, &QPushButton::clicked, this, &PakEditWidget::MoveSelected);
	connect(_deleteButton, &QPushButton::clicked, this, &PakEditWidget::DeleteSelected);
	connect(_openButton, &QPushButton::clicked, this, &PakEditWidget::OpenSelected);
	connect(_mountButton, &QPushButton::clicked, this, &PakEditWidget::ToggleMountCurrentArchive);
	connect(_manageMountsButton, &QPushButton::clicked, this, &PakEditWidget::ManageMountedArchives);

	if (auto* configurations = _application->GetGameConfigurations(); configurations)
	{
		connect(configurations, &GameConfigurationsSettings::MountedArchivesChanged,
			this, &PakEditWidget::UpdateMountUi);
	}

	SetAsset(nullptr);
}

PakEditWidget::~PakEditWidget() = default;

void PakEditWidget::SetAsset(PakAsset* asset)
{
	if (_archiveConnection)
	{
		disconnect(_archiveConnection);
		_archiveConnection = {};
	}

	_asset = asset;

	if (_asset)
	{
		_archiveConnection = connect(_asset, &PakAsset::ArchiveChanged, this, &PakEditWidget::OnArchiveChanged);
	}

	OnArchiveChanged();
}

void PakEditWidget::OnArchiveChanged()
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		QSignalBlocker blocker{_tree};
		_tree->clear();
		_archiveInfoLabel->setText("Open or create a Quake/GoldSrc PAK or PrimeXT PXPK archive to browse entries.");
		_detailsLabel->clear();
		_previewImageLabel->clear();
		_previewTextEdit->clear();
		_compressCheck->setEnabled(false);
		_compressMethodCombo->setEnabled(false);
		UpdateActions();
		return;
	}

	const auto& archive = _asset->GetArchive();
	_archiveInfoLabel->setText(QString{"%1 archive — %2 entries — %3"}
		.arg(QString::fromLatin1(ToString(archive.Format)))
		.arg(archive.Entries.size())
		.arg(archive.Format == PakFormat::PrimeXtPak
			? QStringLiteral("supports stored, zlib and LZ4 entries, shader/normal-map/texture/binary assets")
			: QStringLiteral("stored raw entries, 55-byte path limit")));

	_updatingUi = true;
	_compressCheck->setChecked(_asset->GetSaveOptions().CompressEntries);
	_compressCheck->setEnabled(archive.Format == PakFormat::PrimeXtPak);
	_compressMethodCombo->setCurrentIndex(
		_compressMethodCombo->findData(static_cast<int>(_asset->GetSaveOptions().Method)));
	_compressMethodCombo->setEnabled(_compressCheck->isEnabled() && _compressCheck->isChecked());
	_updatingUi = false;

	RebuildTree();
	OnSelectionChanged();
}

void PakEditWidget::OnFilterChanged()
{
	if (_asset && _asset != _provider->GetDummyAsset())
	{
		RebuildTree();
		OnSelectionChanged();
	}
}

void PakEditWidget::OnCompressionChanged()
{
	if (_updatingUi || !_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	PakSaveOptions options = _asset->GetSaveOptions();
	options.CompressEntries = _compressCheck->isChecked();
	options.Method = static_cast<Compression>(_compressMethodCombo->currentData().toInt());
	_asset->SetSaveOptions(options);
	_compressMethodCombo->setEnabled(options.CompressEntries);
}

std::vector<std::size_t> PakEditWidget::GetSelectedEntryIndices(bool includeFolderChildren) const
{
	std::vector<std::size_t> result;

	if (!_asset || !_tree)
	{
		return result;
	}

	std::function<void(QTreeWidgetItem*)> collect = [&](QTreeWidgetItem* item)
	{
		const int index = item->data(0, EntryIndexRole).toInt();
		if (index >= 0)
		{
			if (static_cast<std::size_t>(index) < _asset->GetArchive().Entries.size())
			{
				result.push_back(static_cast<std::size_t>(index));
			}
			return;
		}

		if (!includeFolderChildren)
		{
			return;
		}

		for (int i = 0; i < item->childCount(); ++i)
		{
			collect(item->child(i));
		}
	};

	for (auto* item : _tree->selectedItems())
	{
		collect(item);
	}

	std::sort(result.begin(), result.end());
	result.erase(std::unique(result.begin(), result.end()), result.end());
	return result;
}

std::size_t PakEditWidget::GetPrimaryEntryIndex() const
{
	if (!_asset || !_tree)
	{
		return static_cast<std::size_t>(-1);
	}

	auto* current = _tree->currentItem();
	if (!current && !_tree->selectedItems().isEmpty())
	{
		current = _tree->selectedItems().first();
	}

	if (!current)
	{
		return static_cast<std::size_t>(-1);
	}

	int index = current->data(0, EntryIndexRole).toInt();
	if (index < 0)
	{
		for (int i = 0; i < current->childCount(); ++i)
		{
			const int childIndex = current->child(i)->data(0, EntryIndexRole).toInt();
			if (childIndex >= 0)
			{
				index = childIndex;
				break;
			}
		}
	}

	if (index < 0 || static_cast<std::size_t>(index) >= _asset->GetArchive().Entries.size())
	{
		return static_cast<std::size_t>(-1);
	}

	return static_cast<std::size_t>(index);
}

void PakEditWidget::RebuildTree()
{
	const auto selected = GetSelectedEntryIndices(false);
	QSignalBlocker blocker{_tree};
	_tree->clear();

	if (!_asset)
	{
		return;
	}

	const auto& archive = _asset->GetArchive();
	const QString filter = _filterEdit->text();
	const int typeFilter = _typeFilterCombo->currentData().toInt();
	const std::uint64_t minSize = static_cast<std::uint64_t>(std::max(0, _minSizeSpin->value()));
	const int sortMode = _sortCombo->currentData().toInt();

	std::vector<std::size_t> indices;
	indices.reserve(archive.Entries.size());

	for (std::size_t i = 0; i < archive.Entries.size(); ++i)
	{
		const auto& entry = archive.Entries[i];
		if (!filter.isEmpty()
			&& !QString::fromStdString(NormalizePakPathForDisplay(entry.Path)).contains(filter, Qt::CaseInsensitive))
		{
			continue;
		}
		if (typeFilter >= 0 && static_cast<int>(entry.Type) != typeFilter)
		{
			continue;
		}
		if (static_cast<std::uint64_t>(entry.Data.size()) < minSize)
		{
			continue;
		}
		indices.push_back(i);
	}

	auto compare = [&](std::size_t lhs, std::size_t rhs)
	{
		const auto& a = archive.Entries[lhs];
		const auto& b = archive.Entries[rhs];
		switch (sortMode)
		{
		case 1: return QString::fromStdString(a.Path).compare(QString::fromStdString(b.Path), Qt::CaseInsensitive) < 0;
		case 2: return a.Data.size() < b.Data.size();
		case 3: return static_cast<int>(a.Type) < static_cast<int>(b.Type);
		case 4: return a.OriginalOffset < b.OriginalOffset;
		default: return lhs < rhs;
		}
	};
	std::stable_sort(indices.begin(), indices.end(), compare);

	const bool natural = sortMode == 0;
	if (natural)
	{
		std::stable_sort(indices.begin(), indices.end(), [](std::size_t lhs, std::size_t rhs) { return lhs < rhs; });
	}

	QHash<QString, QTreeWidgetItem*> folders;

	auto ensureFolder = [&](const QString& folderPath) -> QTreeWidgetItem*
	{
		QTreeWidgetItem* parent = nullptr;
		QString prefix;

		const auto parts = folderPath.split('/', Qt::SkipEmptyParts);
		for (const auto& part : parts)
		{
			if (!prefix.isEmpty())
			{
				prefix += '/';
			}
			prefix += part;

			auto* existing = folders.value(prefix, nullptr);
			if (!existing)
			{
				if (parent)
				{
					existing = new QTreeWidgetItem{parent};
				}
				else
				{
					existing = new QTreeWidgetItem{_tree};
				}
				existing->setText(0, part);
				existing->setData(0, EntryIndexRole, -1);
				existing->setData(0, FolderPathRole, prefix);
				folders.insert(prefix, existing);
			}
			parent = existing;
		}

		return parent;
	};

	for (const std::size_t index : indices)
	{
		const auto& entry = archive.Entries[index];
		const QString display = QString::fromStdString(NormalizePakPathForDisplay(entry.Path));
		const QString folder = QFileInfo{display}.path();
		QTreeWidgetItem* parent = nullptr;

		if (!folder.isEmpty() && folder != ".")
		{
			parent = ensureFolder(folder);
		}

		QTreeWidgetItem* item = parent ? new QTreeWidgetItem{parent} : new QTreeWidgetItem{_tree};
		item->setData(0, EntryIndexRole, static_cast<int>(index));
		item->setText(0, QFileInfo{display}.fileName());
		item->setToolTip(0, LabelForEntry(archive, index));
		item->setText(1, FormatBytes(entry.Data.size()));
		item->setText(2, QString::number(static_cast<qulonglong>(entry.OriginalOffset)));
		item->setText(3, QString::fromLatin1(ToString(entry.Type)));
		item->setText(4, QString::fromLatin1(archive.Format == PakFormat::PrimeXtPak
			? ToString(entry.OriginalCompression)
			: ToString(Compression::Stored)));

		QStringList status;
		const std::size_t duplicates = CountDuplicateEntries(archive, index);
		if (duplicates > 0)
		{
			status.append(QString{"duplicate x%1"}.arg(static_cast<qulonglong>(duplicates + 1)));
		}
		std::string pathReason;
		if (!IsSafeRelativePakPath(entry.Path, &pathReason))
		{
			status.append("UNSAFE");
			item->setToolTip(0, item->toolTip(0) + "\nUnsafe extraction path: " + QString::fromStdString(pathReason));
		}
		item->setText(5, status.join(", "));
	}

	_tree->expandToDepth(1);

	for (const std::size_t index : selected)
	{
		// Restore selection by walking all items.
		std::function<QTreeWidgetItem*(QTreeWidgetItem*)> find = [&](QTreeWidgetItem* item) -> QTreeWidgetItem*
		{
			if (item->data(0, EntryIndexRole).toInt() == static_cast<int>(index))
			{
				return item;
			}
			for (int i = 0; i < item->childCount(); ++i)
			{
				if (auto* found = find(item->child(i)))
				{
					return found;
				}
			}
			return nullptr;
		};

		for (int i = 0; i < _tree->topLevelItemCount(); ++i)
		{
			if (auto* found = find(_tree->topLevelItem(i)))
			{
				found->setSelected(true);
				break;
			}
		}
	}
}

void PakEditWidget::OnSelectionChanged()
{
	RefreshDetails();
	RefreshPreview();
	UpdateActions();
}

void PakEditWidget::RefreshDetails()
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		_detailsLabel->clear();
		return;
	}

	const auto indices = GetSelectedEntryIndices(false);
	if (indices.empty())
	{
		_detailsLabel->setText("No entry selected");
		return;
	}

	if (indices.size() > 1)
	{
		std::uint64_t total = 0;
		for (const auto index : indices)
		{
			total += _asset->GetArchive().Entries[index].Data.size();
		}
		_detailsLabel->setText(QString{"%1 entries selected — %2 uncompressed bytes"}
			.arg(indices.size()).arg(FormatBytes(total)));
		return;
	}

	const auto& entry = _asset->GetArchive().Entries[indices.front()];
	const QString display = QString::fromStdString(NormalizePakPathForDisplay(entry.Path));
	const QString stored = QString::fromStdString(entry.Path);
	QString details = QString{"Archive path: %1\n"}.arg(display);
	if (display != stored)
	{
		details += QString{"Stored path bytes: %1\n"}.arg(stored);
	}
	details += QString{"Type: %1\nSize: %2 (%3 bytes)\nStored size: %4 bytes\nCompression: %5\nOffset: %6\nCRC32: %7\n"}
		.arg(QString::fromLatin1(ToString(entry.Type)))
		.arg(FormatBytes(entry.Data.size()))
		.arg(static_cast<qulonglong>(entry.Data.size()))
		.arg(static_cast<qulonglong>(entry.OriginalStoredSize))
		.arg(QString::fromLatin1(ToString(entry.OriginalCompression)))
		.arg(static_cast<qulonglong>(entry.OriginalOffset))
		.arg(entry.Crc32, 8, 16, QChar{'0'});
	const std::size_t duplicates = CountDuplicateEntries(_asset->GetArchive(), indices.front());
	if (duplicates > 0)
	{
		details += QString{"Duplicate path count: %1\n"}.arg(static_cast<qulonglong>(duplicates + 1));
	}
	std::string reason;
	if (!IsSafeRelativePakPath(entry.Path, &reason))
	{
		details += QString{"Extraction: UNSAFE (%1)\n"}.arg(QString::fromStdString(reason));
	}
	else
	{
		details += "Extraction: safe relative path\n";
	}
	_detailsLabel->setText(details);
}

void PakEditWidget::RefreshPreview()
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		_previewImageLabel->clear();
		_previewTextEdit->clear();
		return;
	}

	const auto index = GetPrimaryEntryIndex();
	if (index == static_cast<std::size_t>(-1))
	{
		_previewImageLabel->clear();
		_previewTextEdit->clear();
		return;
	}

	const auto& entry = _asset->GetArchive().Entries[index];
	_previewImageLabel->clear();

	if (IsImagePath(entry.Path) && entry.Data.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max()))
	{
		QImage image = QImage::fromData(
			reinterpret_cast<const uchar*>(entry.Data.data()), static_cast<int>(entry.Data.size()));
		if (!image.isNull())
		{
			QImage scaled = image;
			if (scaled.width() > 360 || scaled.height() > 300)
			{
				scaled = scaled.scaled(360, 300, Qt::KeepAspectRatio, Qt::SmoothTransformation);
			}
			_previewImageLabel->setPixmap(QPixmap::fromImage(scaled));
			_previewTextEdit->setPlainText(QString{"Image preview: %1x%2, %3"} .arg(image.width()).arg(image.height()).arg(FormatBytes(entry.Data.size())));
			return;
		}
	}

	if (IsTextPreviewPath(entry.Path))
	{
		const std::size_t limit = std::min<std::size_t>(entry.Data.size(), 32768);
		QString text = QString::fromUtf8(reinterpret_cast<const char*>(entry.Data.data()), static_cast<int>(limit));
		if (entry.Data.size() > limit)
		{
			text += QString{"\n... %1 more byte(s) not shown"}.arg(static_cast<qulonglong>(entry.Data.size() - limit));
		}
		_previewTextEdit->setPlainText(text);
		return;
	}

	QString header = QString{"%1 — %2 — %3 bytes"}
		.arg(QString::fromStdString(NormalizePakPathForDisplay(entry.Path)))
		.arg(QString::fromLatin1(ToString(entry.Type)))
		.arg(static_cast<qulonglong>(entry.Data.size()));
	if (entry.Type == AssetType::StudioModel || entry.Type == AssetType::Sprite
		|| QString::fromStdString(entry.Path).endsWith(".wad", Qt::CaseInsensitive))
	{
		header += "\nUse \"Open in HLAM\" to load this asset with the matching HLAM provider.";
	}
	_previewTextEdit->setPlainText(header + "\n\n" + HexDump(entry.Data));
}

void PakEditWidget::UpdateActions()
{
	const bool editable = _asset && _asset != _provider->GetDummyAsset();
	const auto indices = editable ? GetSelectedEntryIndices(false) : std::vector<std::size_t>{};
	const bool hasSelection = !indices.empty();
	const bool hasSingle = indices.size() == 1;

	_importFilesButton->setEnabled(editable);
	_importFolderButton->setEnabled(editable);
	_extractSelectedButton->setEnabled(editable && hasSelection);
	_extractAllButton->setEnabled(editable && !_asset->GetArchive().Entries.empty());
	_replaceButton->setEnabled(hasSingle);
	_renameButton->setEnabled(hasSingle);
	_moveButton->setEnabled(hasSingle);
	_deleteButton->setEnabled(hasSelection);
	_openButton->setEnabled(hasSingle);
	_compressCheck->setEnabled(editable && _asset->GetArchive().Format == PakFormat::PrimeXtPak);
	_compressMethodCombo->setEnabled(_compressCheck->isEnabled() && _compressCheck->isChecked());
	UpdateMountUi();
}

void PakEditWidget::UpdateMountUi()
{
	const bool editable = _asset && _asset != _provider->GetDummyAsset();
	auto* configurations = _application->GetGameConfigurations();
	const bool mounted = editable && configurations
		&& configurations->IsArchiveMounted(_asset->GetFileName().toStdString());

	if (_mountButton)
	{
		_mountButton->setEnabled(editable);
		_mountButton->setText(mounted ? "Unmount from Game Search Path" : "Mount in Game Search Path");
	}

	if (_mountStatusLabel)
	{
		if (mounted)
		{
			_mountStatusLabel->setText("Mounted read-only from the saved archive on disk; save edits to refresh open assets.");
		}
		else
		{
			_mountStatusLabel->clear();
		}
	}

	if (_manageMountsButton)
	{
		_manageMountsButton->setEnabled(configurations != nullptr);
	}
}

void PakEditWidget::ToggleMountCurrentArchive()
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	auto* configurations = _application->GetGameConfigurations();
	if (!configurations)
	{
		return;
	}

	const std::string archivePath = _asset->GetFileName().toStdString();
	if (configurations->IsArchiveMounted(archivePath))
	{
		configurations->UnmountArchive(archivePath);
	}
	else if (!configurations->MountArchive(archivePath))
	{
		QMessageBox::warning(this, "PAK",
			QString{"Unable to mount \"%1\" as a game search path."}.arg(_asset->GetFileName()));
	}

	UpdateMountUi();
}

void PakEditWidget::ManageMountedArchives()
{
	auto* configurations = _application->GetGameConfigurations();
	if (!configurations)
	{
		return;
	}

	QDialog dialog{this};
	dialog.setWindowTitle("Mounted Packages");
	dialog.resize(640, 360);
	auto* layout = new QVBoxLayout{&dialog};

	auto* note = new QLabel{
		"Explicitly mounted PAK/PXPK archives are read-only search paths for open assets.\n"
		"Priority: loose files first, then archives inside game directories (pxpak before pak, higher names first), "
		"then packages in this list (top = highest).",
		&dialog};
	note->setWordWrap(true);
	layout->addWidget(note);

	auto* list = new QListWidget{&dialog};
	list->setSelectionMode(QAbstractItemView::SingleSelection);
	layout->addWidget(list, 1);

	auto* buttonRow = new QHBoxLayout;
	auto* upButton = new QPushButton{"Move Up", &dialog};
	auto* downButton = new QPushButton{"Move Down", &dialog};
	auto* addButton = new QPushButton{"Add Package...", &dialog};
	auto* removeButton = new QPushButton{"Remove", &dialog};
	auto* closeButton = new QPushButton{"Close", &dialog};
	buttonRow->addWidget(upButton);
	buttonRow->addWidget(downButton);
	buttonRow->addWidget(addButton);
	buttonRow->addWidget(removeButton);
	buttonRow->addStretch(1);
	buttonRow->addWidget(closeButton);
	layout->addLayout(buttonRow);

	auto refreshList = [&]()
	{
		const QString previouslySelected = list->currentItem()
			? list->currentItem()->text()
			: QString{};

		list->clear();
		for (const auto& archivePath : configurations->GetMountedArchives())
		{
			const QString text = QString::fromStdString(archivePath);
			list->addItem(text);
		}

		if (!previouslySelected.isEmpty())
		{
			const auto matches = list->findItems(previouslySelected, Qt::MatchExactly);
			if (!matches.empty())
			{
				list->setCurrentItem(matches.front());
			}
		}

		const bool hasSelection = list->currentItem() != nullptr;
		upButton->setEnabled(hasSelection);
		downButton->setEnabled(hasSelection);
		removeButton->setEnabled(hasSelection);
	};

	auto selectedPath = [&]() -> QString
	{
		return list->currentItem() ? list->currentItem()->text() : QString{};
	};

	QObject::connect(upButton, &QPushButton::clicked, &dialog, [&]()
	{
		const QString path = selectedPath();
		if (!path.isEmpty())
		{
			configurations->MoveMountedArchive(path.toStdString(), -1);
			refreshList();
		}
	});
	QObject::connect(downButton, &QPushButton::clicked, &dialog, [&]()
	{
		const QString path = selectedPath();
		if (!path.isEmpty())
		{
			configurations->MoveMountedArchive(path.toStdString(), 1);
			refreshList();
		}
	});
	QObject::connect(removeButton, &QPushButton::clicked, &dialog, [&]()
	{
		const QString path = selectedPath();
		if (!path.isEmpty())
		{
			configurations->UnmountArchive(path.toStdString());
			refreshList();
		}
	});
	QObject::connect(addButton, &QPushButton::clicked, &dialog, [&]()
	{
		const QStringList files = QFileDialog::getOpenFileNames(&dialog, "Mount Packages", QString{},
			"Packages (*.pak *.pxpak);;All Files (*)");
		bool failed = false;
		for (const QString& file : files)
		{
			if (!configurations->MountArchive(file.toStdString()))
			{
				failed = true;
			}
		}
		if (failed)
		{
			QMessageBox::warning(&dialog, "Mounted Packages", "One or more selected packages could not be mounted.");
		}
		refreshList();
	});
	QObject::connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
	QObject::connect(list, &QListWidget::currentRowChanged, &dialog, [&](int)
	{
		const bool hasSelection = list->currentItem() != nullptr;
		upButton->setEnabled(hasSelection);
		downButton->setEnabled(hasSelection);
		removeButton->setEnabled(hasSelection);
	});

	refreshList();
	dialog.exec();
}

void PakEditWidget::ModifyArchive(const QString& text, const std::function<void(PakArchive&)>& mutator)
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	PakArchive copy = _asset->GetArchive();
	mutator(copy);

	try
	{
		// Validate paths/sizes early with a serialization dry run; keeps the
		// undo stack free of changes that cannot be saved.
		SerializePakArchive(copy, _asset->GetSaveOptions());
	}
	catch (const AssetException& e)
	{
		QMessageBox::warning(this, "PAK", e.what());
		return;
	}

	_asset->ApplyArchiveChange(text, std::move(copy));
}

QString PakEditWidget::MakeUniqueArchivePath(const PakArchive& archive, const QString& desired) const
{
	auto exists = [&](const QString& path)
	{
		return FindArchivePathIndex(archive, path.toStdString(), -1) >= 0;
	};

	if (!exists(desired))
	{
		return desired;
	}

	const int slash = desired.lastIndexOf('/');
	const int dot = desired.lastIndexOf('.');
	const QString base = (dot > slash) ? desired.left(dot) : desired;
	const QString extension = (dot > slash) ? desired.mid(dot) : QString{};

	for (int counter = 1; counter < 100000; ++counter)
	{
		const QString candidate = QString{"%1_%2%3"}.arg(base).arg(counter).arg(extension);
		if (!exists(candidate))
		{
			return candidate;
		}
	}

	return desired;
}

bool PakEditWidget::ImportOneFile(
	PakArchive& archive, const QString& filePath, const QString& archivePath, bool& cancelled)
{
	cancelled = false;

	QFile file{filePath};
	if (!file.open(QIODevice::ReadOnly))
	{
		QMessageBox::critical(this, "Import PAK", QString{"Unable to read %1: %2"}.arg(filePath, file.errorString()));
		return false;
	}

	const QByteArray bytes = file.readAll();
	std::vector<std::byte> data(static_cast<std::size_t>(bytes.size()));
	if (!bytes.isEmpty())
	{
		std::memcpy(data.data(), bytes.constData(), data.size());
	}

	QString targetPath = archivePath;
	const int existing = FindArchivePathIndex(archive, targetPath.toStdString());

	if (existing >= 0)
	{
		QMessageBox box{this};
		box.setIcon(QMessageBox::Question);
		box.setWindowTitle("Import Conflict");
		box.setText(QString{"An entry named \"%1\" already exists.\nReplace it, keep both or skip this file?"}.arg(targetPath));
		auto* replaceButton = box.addButton("Replace", QMessageBox::AcceptRole);
		auto* renameButton = box.addButton("Keep Both", QMessageBox::ActionRole);
		auto* skipButton = box.addButton("Skip", QMessageBox::RejectRole);
		auto* cancelButton = box.addButton("Cancel", QMessageBox::DestructiveRole);
		box.exec();

		if (box.clickedButton() == replaceButton)
		{
			auto& entry = archive.Entries[static_cast<std::size_t>(existing)];
			entry.Data = std::move(data);
			entry.Crc32 = ComputeCrc32(entry.Data);
			entry.OriginalCompression = Compression::Stored;
			entry.OriginalStoredSize = entry.Data.size();
			entry.OriginalUncompressedSize = entry.Data.size();
			entry.Type = ClassifyPakAsset(entry.Path);
			return true;
		}
		if (box.clickedButton() == renameButton)
		{
			targetPath = MakeUniqueArchivePath(archive, targetPath);
		}
		else if (box.clickedButton() == skipButton)
		{
			return true;
		}
		else if (box.clickedButton() == cancelButton)
		{
			cancelled = true;
			return false;
		}
	}

	PakEntry entry;
	entry.Path = targetPath.toStdString();
	entry.Data = std::move(data);
	entry.Crc32 = ComputeCrc32(entry.Data);
	entry.OriginalOffset = 0;
	entry.OriginalStoredSize = entry.Data.size();
	entry.OriginalUncompressedSize = entry.Data.size();
	entry.OriginalCompression = Compression::Stored;
	entry.Type = ClassifyPakAsset(entry.Path);
	archive.Entries.push_back(std::move(entry));
	return true;
}

void PakEditWidget::ImportPaths(const QStringList& paths, const QString& root, const QString& baseDirectory)
{
	if (!_asset || _asset == _provider->GetDummyAsset() || paths.isEmpty())
	{
		return;
	}

	QString normalizedRoot = QString::fromStdString(NormalizePakPathForStorage(root.toStdString()));
	while (normalizedRoot.startsWith('/'))
	{
		normalizedRoot.remove(0, 1);
	}
	while (normalizedRoot.endsWith('/'))
	{
		normalizedRoot.chop(1);
	}

	if (!normalizedRoot.isEmpty())
	{
		std::string reason;
		if (!IsSafeRelativePakPath(normalizedRoot.toStdString(), &reason))
		{
			QMessageBox::warning(this, "Import PAK", QString{"Invalid archive root: %1"}.arg(QString::fromStdString(reason)));
			return;
		}
	}

	PakArchive archive = _asset->GetArchive();
	QApplication::setOverrideCursor(Qt::WaitCursor);
	bool changed = false;

	for (const auto& filePath : paths)
	{
		const QString relative = baseDirectory.isEmpty()
			? QFileInfo{filePath}.fileName()
			: QDir{baseDirectory}.relativeFilePath(filePath);
		QString archivePath = QString::fromStdString(NormalizePakPathForStorage(relative.toStdString()));
		if (!normalizedRoot.isEmpty())
		{
			archivePath = normalizedRoot + "/" + archivePath;
		}

		std::string reason;
		if (!IsSafeRelativePakPath(archivePath.toStdString(), &reason))
		{
			QApplication::restoreOverrideCursor();
			QMessageBox::warning(this, "Import PAK",
				QString{"Skipping \"%1\": invalid archive path (%2)"}.arg(archivePath, QString::fromStdString(reason)));
			QApplication::setOverrideCursor(Qt::WaitCursor);
			continue;
		}

		if (archive.Format == PakFormat::QuakePak && archivePath.toStdString().size() > StandardMaxPathLength)
		{
			QApplication::restoreOverrideCursor();
			QMessageBox::warning(this, "Import PAK",
				QString{"Standard PAK paths are limited to %1 bytes: \"%2\""}.arg(StandardMaxPathLength).arg(archivePath));
			return;
		}

		bool cancelled = false;
		if (!ImportOneFile(archive, filePath, archivePath, cancelled))
		{
			QApplication::restoreOverrideCursor();
			return;
		}
		changed = true;
		if (cancelled)
		{
			break;
		}
	}

	QApplication::restoreOverrideCursor();
	if (changed)
	{
		ModifyArchive("Import entries", [&](PakArchive& target) { target = std::move(archive); });
	}
}

void PakEditWidget::ImportPathsInteractive(const QStringList& paths, const QString& baseDirectory, const QString& suggestedRoot)
{
	bool ok = false;
	const QString root = QInputDialog::getText(
		this, "Import Into Archive", "Archive root folder (optional):",
		QLineEdit::Normal, suggestedRoot, &ok);
	if (!ok)
	{
		return;
	}

	ImportPaths(paths, root, baseDirectory);
}

QStringList PakEditWidget::CollectFolderFiles(const QString& folder) const
{
	QStringList files;
	QDirIterator iterator{folder, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories};
	while (iterator.hasNext())
	{
		files.append(iterator.next());
	}

	QCollator collator;
	collator.setNumericMode(true);
	collator.setCaseSensitivity(Qt::CaseInsensitive);
	std::sort(files.begin(), files.end(), [&](const QString& lhs, const QString& rhs)
	{
		return collator.compare(lhs, rhs) < 0;
	});
	return files;
}

void PakEditWidget::ImportFiles()
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	const QStringList files = QFileDialog::getOpenFileNames(
		this, "Import Files into Package", {}, "All Files (*.*)");
	if (files.isEmpty())
	{
		return;
	}

	ImportPathsInteractive(files, {}, {});
}

void PakEditWidget::ImportFolder()
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	const QString folder = QFileDialog::getExistingDirectory(this, "Import Folder into Package");
	if (folder.isEmpty())
	{
		return;
	}

	const QStringList files = CollectFolderFiles(folder);
	if (files.isEmpty())
	{
		QMessageBox::information(this, "Import Folder", "The selected folder contains no files.");
		return;
	}

	ImportPathsInteractive(files, folder, QFileInfo{folder}.fileName());
}

bool PakEditWidget::ExtractOneEntry(const PakEntry& entry, const QString& destination, bool& cancelAll)
{
	std::string relative;
	std::string reason;
	if (!SafePakPathToFilesystemPath(entry.Path, relative, &reason))
	{
		QMessageBox::warning(this, "Extract Package",
			QString{"Skipping unsafe path \"%1\": %2"}.arg(QString::fromStdString(entry.Path), QString::fromStdString(reason)));
		return true;
	}

	const QString destinationClean = QDir::cleanPath(QDir{destination}.absolutePath());
	QString target = QDir{destinationClean}.absoluteFilePath(QString::fromStdString(relative));

	if (QFileInfo::exists(target))
	{
		QMessageBox box{this};
		box.setIcon(QMessageBox::Question);
		box.setWindowTitle("Extraction Conflict");
		box.setText(QString{"\"%1\" already exists in the target folder."}.arg(QString::fromStdString(relative)));
		auto* overwriteButton = box.addButton("Overwrite", QMessageBox::AcceptRole);
		auto* renameButton = box.addButton("Keep Both", QMessageBox::ActionRole);
		auto* skipButton = box.addButton("Skip", QMessageBox::RejectRole);
		auto* cancelButton = box.addButton("Cancel All", QMessageBox::DestructiveRole);
		box.exec();

		if (box.clickedButton() == overwriteButton)
		{
			// keep target
		}
		else if (box.clickedButton() == renameButton)
		{
			const QFileInfo info{target};
			const QString base = info.path() + "/" + info.completeBaseName();
			const QString suffix = info.suffix().isEmpty() ? QString{} : "." + info.suffix();
			for (int counter = 1; counter < 100000; ++counter)
			{
				const QString candidate = QString{"%1_%2%3"}.arg(base).arg(counter).arg(suffix);
				if (!QFileInfo::exists(candidate))
				{
					target = candidate;
					break;
				}
			}
		}
		else if (box.clickedButton() == skipButton)
		{
			return true;
		}
		else if (box.clickedButton() == cancelButton)
		{
			cancelAll = true;
			return false;
		}
		else
		{
			return false;
		}
	}

	const QFileInfo targetInfo{target};
	const QString parentPath = targetInfo.absolutePath();
	if (!QDir{}.mkpath(parentPath))
	{
		QMessageBox::critical(this, "Extract Package", QString{"Unable to create directory %1"}.arg(parentPath));
		return false;
	}

	QFile file{target};
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		QMessageBox::critical(this, "Extract Package", QString{"Unable to write %1: %2"}.arg(target, file.errorString()));
		return false;
	}

	if (!entry.Data.empty() && file.write(reinterpret_cast<const char*>(entry.Data.data()), static_cast<qint64>(entry.Data.size())) != static_cast<qint64>(entry.Data.size()))
	{
		QMessageBox::critical(this, "Extract Package", QString{"Unable to finish writing %1: %2"}.arg(target, file.errorString()));
		file.remove();
		return false;
	}

	return true;
}

bool PakEditWidget::ExtractIndices(const std::vector<std::size_t>& indices)
{
	if (!_asset || indices.empty())
	{
		return false;
	}

	const QString destination = QFileDialog::getExistingDirectory(this, "Extract Package Entries");
	if (destination.isEmpty())
	{
		return false;
	}

	const auto& archive = _asset->GetArchive();
	QApplication::setOverrideCursor(Qt::WaitCursor);
	bool cancelAll = false;
	bool allOk = true;

	for (const auto index : indices)
	{
		if (index >= archive.Entries.size())
		{
			continue;
		}
		if (!ExtractOneEntry(archive.Entries[index], destination, cancelAll))
		{
			allOk = false;
		}
		if (cancelAll)
		{
			break;
		}
	}

	QApplication::restoreOverrideCursor();
	if (allOk && !cancelAll)
	{
		QMessageBox::information(this, "Extract Package", QString{"Extracted %1 entr(y/ies) to %2"}.arg(indices.size()).arg(destination));
	}
	return allOk;
}

void PakEditWidget::ExtractSelected()
{
	const auto indices = GetSelectedEntryIndices(true);
	if (indices.empty())
	{
		QMessageBox::information(this, "Extract Package", "Select one or more entries or a folder first.");
		return;
	}
	ExtractIndices(indices);
}

void PakEditWidget::ExtractAll()
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	std::vector<std::size_t> indices;
	for (std::size_t i = 0; i < _asset->GetArchive().Entries.size(); ++i)
	{
		indices.push_back(i);
	}
	if (indices.empty())
	{
		QMessageBox::information(this, "Extract Package", "The archive is empty.");
		return;
	}
	ExtractIndices(indices);
}

void PakEditWidget::ReplaceSelected()
{
	if (!_asset)
	{
		return;
	}

	const auto index = GetPrimaryEntryIndex();
	if (index == static_cast<std::size_t>(-1))
	{
		return;
	}

	const QString fileName = QFileDialog::getOpenFileName(this, "Replace Package Entry", {}, "All Files (*.*)");
	if (fileName.isEmpty())
	{
		return;
	}

	QFile file{fileName};
	if (!file.open(QIODevice::ReadOnly))
	{
		QMessageBox::critical(this, "Replace Entry", QString{"Unable to read %1: %2"}.arg(fileName, file.errorString()));
		return;
	}

	const QByteArray bytes = file.readAll();
	std::vector<std::byte> data(static_cast<std::size_t>(bytes.size()));
	if (!bytes.isEmpty())
	{
		std::memcpy(data.data(), bytes.constData(), data.size());
	}

	ModifyArchive("Replace entry", [&](PakArchive& archive)
	{
		if (index < archive.Entries.size())
		{
			auto& entry = archive.Entries[index];
			entry.Data = std::move(data);
			entry.Crc32 = ComputeCrc32(entry.Data);
			entry.OriginalUncompressedSize = entry.Data.size();
			entry.OriginalCompression = Compression::Stored;
			entry.OriginalStoredSize = entry.Data.size();
			entry.Type = ClassifyPakAsset(entry.Path);
		}
	});
}

void PakEditWidget::RenameSelected()
{
	if (!_asset)
	{
		return;
	}

	const auto index = GetPrimaryEntryIndex();
	if (index == static_cast<std::size_t>(-1))
	{
		return;
	}

	const auto& archive = _asset->GetArchive();
	const QString current = QString::fromStdString(NormalizePakPathForDisplay(archive.Entries[index].Path));

	bool ok = false;
	const QString entered = QInputDialog::getText(this, "Rename Package Entry", "Archive path:",
		QLineEdit::Normal, current, &ok);
	if (!ok || entered.trimmed().isEmpty())
	{
		return;
	}

	const QString normalized = QString::fromStdString(NormalizePakPathForStorage(entered.trimmed().toStdString()));
	std::string reason;
	if (!IsSafeRelativePakPath(normalized.toStdString(), &reason))
	{
		QMessageBox::warning(this, "Rename Entry", QString{"Invalid archive path: %1"}.arg(QString::fromStdString(reason)));
		return;
	}

	if (archive.Format == PakFormat::QuakePak && normalized.toStdString().size() > StandardMaxPathLength)
	{
		QMessageBox::warning(this, "Rename Entry", QString{"Standard PAK paths are limited to %1 bytes."}.arg(StandardMaxPathLength));
		return;
	}

	if (FindArchivePathIndex(archive, normalized.toStdString(), static_cast<int>(index)) >= 0)
	{
		QMessageBox::warning(this, "Rename Entry", "An entry with that path already exists.");
		return;
	}

	ModifyArchive("Rename entry", [&](PakArchive& target)
	{
		if (index < target.Entries.size())
		{
			target.Entries[index].Path = normalized.toStdString();
			target.Entries[index].Type = ClassifyPakAsset(target.Entries[index].Path);
		}
	});
}

void PakEditWidget::MoveSelected()
{
	if (!_asset)
	{
		return;
	}

	const auto index = GetPrimaryEntryIndex();
	if (index == static_cast<std::size_t>(-1))
	{
		return;
	}

	const auto& archive = _asset->GetArchive();
	const QString current = QString::fromStdString(NormalizePakPathForDisplay(archive.Entries[index].Path));

	bool ok = false;
	const QString entered = QInputDialog::getText(this, "Move Package Entry", "New archive path:",
		QLineEdit::Normal, current, &ok);
	if (!ok || entered.trimmed().isEmpty())
	{
		return;
	}

	const QString normalized = QString::fromStdString(NormalizePakPathForStorage(entered.trimmed().toStdString()));
	std::string reason;
	if (!IsSafeRelativePakPath(normalized.toStdString(), &reason))
	{
		QMessageBox::warning(this, "Move Entry", QString{"Invalid archive path: %1"}.arg(QString::fromStdString(reason)));
		return;
	}

	if (archive.Format == PakFormat::QuakePak && normalized.toStdString().size() > StandardMaxPathLength)
	{
		QMessageBox::warning(this, "Move Entry", QString{"Standard PAK paths are limited to %1 bytes."}.arg(StandardMaxPathLength));
		return;
	}

	if (FindArchivePathIndex(archive, normalized.toStdString(), static_cast<int>(index)) >= 0)
	{
		QMessageBox::warning(this, "Move Entry", "An entry with that path already exists.");
		return;
	}

	ModifyArchive("Move entry", [&](PakArchive& target)
	{
		if (index < target.Entries.size())
		{
			target.Entries[index].Path = normalized.toStdString();
			target.Entries[index].Type = ClassifyPakAsset(target.Entries[index].Path);
		}
	});
}

void PakEditWidget::DeleteSelected()
{
	if (!_asset)
	{
		return;
	}

	const auto indices = GetSelectedEntryIndices(true);
	if (indices.empty())
	{
		return;
	}

	ModifyArchive("Delete entries", [&](PakArchive& archive)
	{
		for (auto it = indices.rbegin(); it != indices.rend(); ++it)
		{
			if (*it < archive.Entries.size())
			{
				archive.Entries.erase(archive.Entries.begin() + static_cast<std::ptrdiff_t>(*it));
			}
		}
	});
}

void PakEditWidget::OpenSelected()
{
	if (!_asset)
	{
		return;
	}

	const auto index = GetPrimaryEntryIndex();
	if (index == static_cast<std::size_t>(-1))
	{
		return;
	}

	const auto& entry = _asset->GetArchive().Entries[index];
	std::string relative;
	std::string reason;
	if (!SafePakPathToFilesystemPath(entry.Path, relative, &reason))
	{
		relative = "entry.bin";
	}

	QString baseName = QFileInfo{_asset->GetFileName()}.completeBaseName();
	if (baseName.isEmpty())
	{
		baseName = "package";
	}
	const QString directory = QDir::tempPath() + "/hlam_pak_open/" + baseName + "_" + QString::number(index);
	if (!QDir{}.mkpath(directory))
	{
		QMessageBox::critical(this, "Open Entry", "Unable to create temporary extraction directory.");
		return;
	}

	QString fileName = QFileInfo{QString::fromStdString(relative)}.fileName();
	if (fileName.isEmpty())
	{
		fileName = "entry.bin";
	}
	const QString target = QDir{directory}.filePath(fileName);

	QFile file{target};
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		QMessageBox::critical(this, "Open Entry", QString{"Unable to write %1: %2"}.arg(target, file.errorString()));
		return;
	}
	if (!entry.Data.empty() && file.write(reinterpret_cast<const char*>(entry.Data.data()), static_cast<qint64>(entry.Data.size())) != static_cast<qint64>(entry.Data.size()))
	{
		QMessageBox::critical(this, "Open Entry", QString{"Unable to write %1: %2"}.arg(target, file.errorString()));
		return;
	}
	file.close();

	_application->LoadFile(target);
}

void PakEditWidget::dragEnterEvent(QDragEnterEvent* event)
{
	if (event->mimeData()->hasUrls())
	{
		event->acceptProposedAction();
	}
}

void PakEditWidget::dropEvent(QDropEvent* event)
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	QStringList files;
	QString folderBase;
	QStringList folders;

	for (const auto& url : event->mimeData()->urls())
	{
		if (!url.isLocalFile())
		{
			continue;
		}

		const QFileInfo info{url.toLocalFile()};
		if (info.isDir())
		{
			folders.append(info.absoluteFilePath());
		}
		else
		{
			files.append(info.absoluteFilePath());
		}
	}

	if (!folders.isEmpty())
	{
		for (const auto& folder : folders)
		{
			ImportPaths(CollectFolderFiles(folder), QFileInfo{folder}.fileName(), folder);
		}
	}

	if (!files.isEmpty())
	{
		ImportPaths(files, {}, {});
	}
}

void PakEditWidget::keyPressEvent(QKeyEvent* event)
{
	if (event->key() == Qt::Key_Delete)
	{
		DeleteSelected();
		return;
	}

	QWidget::keyPressEvent(event);
}
}
