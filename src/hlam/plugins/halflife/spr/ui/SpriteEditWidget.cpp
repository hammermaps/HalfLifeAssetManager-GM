#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <utility>

#include <fmt/format.h>
#include <QApplication>
#include <QCheckBox>
#include <QCollator>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QProgressDialog>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include "application/AssetManager.hpp"
#include "application/AssetIO.hpp"
#include "formats/spr/SpriteConversion.hpp"
#include "formats/spr/SpriteIO.hpp"
#include "plugins/halflife/spr/SpriteAsset.hpp"
#include "plugins/halflife/spr/SpriteAssetProvider.hpp"
#include "plugins/halflife/spr/ui/SpriteEditWidget.hpp"
#include "plugins/halflife/spr/ui/SpriteImportDialog.hpp"

namespace spr
{
namespace
{
constexpr int EntryIndexRole = Qt::UserRole;
constexpr int FrameIndexRole = Qt::UserRole + 1;

QString FormatSeconds(float seconds)
{
	return QString::number(seconds, 'f', 3);
}

QString BuildFrameLabel(const SpriteFrame& frame)
{
	return QString{"%1x%2, origin (%3,%4)"}
		.arg(frame.Width).arg(frame.Height).arg(frame.OriginX).arg(frame.OriginY);
}

void NaturalSortFiles(QStringList& files)
{
	QCollator collator;
	collator.setNumericMode(true);
	collator.setCaseSensitivity(Qt::CaseInsensitive);
	std::sort(files.begin(), files.end(), [&](const QString& lhs, const QString& rhs)
	{
		return collator.compare(QFileInfo{lhs}.fileName(), QFileInfo{rhs}.fileName()) < 0;
	});
}

std::vector<QImage> LoadImages(const QStringList& files)
{
	std::vector<QImage> images;
	images.reserve(static_cast<std::size_t>(files.size()));

	for (const auto& fileName : files)
	{
		QImage image{fileName};
		if (!image.isNull())
		{
			images.push_back(std::move(image));
		}
	}

	return images;
}
}

SpriteEditWidget::SpriteEditWidget(AssetManager* application, SpriteAssetProvider* provider)
	: _application(application)
	, _provider(provider)
{
	setAcceptDrops(true);

	auto* rootLayout = new QHBoxLayout{this};

	auto* leftWidget = new QWidget{this};
	auto* leftLayout = new QVBoxLayout{leftWidget};
	leftLayout->setContentsMargins(0, 0, 0, 0);

	auto* importRow = new QHBoxLayout;
	_importButton = new QPushButton{"Import Images...", leftWidget};
	_importFolderButton = new QPushButton{"Import Folder...", leftWidget};
	_replaceButton = new QPushButton{"Replace Frame...", leftWidget};
	_duplicateButton = new QPushButton{"Duplicate", leftWidget};
	_deleteButton = new QPushButton{"Delete", leftWidget};
	importRow->addWidget(_importButton);
	importRow->addWidget(_importFolderButton);
	importRow->addWidget(_replaceButton);
	importRow->addWidget(_duplicateButton);
	importRow->addWidget(_deleteButton);
	leftLayout->addLayout(importRow);

	auto* editRow = new QHBoxLayout;
	_moveUpButton = new QPushButton{"Move Up", leftWidget};
	_moveDownButton = new QPushButton{"Move Down", leftWidget};
	_makeGroupButton = new QPushButton{"Make Group", leftWidget};
	_splitGroupButton = new QPushButton{"Split Group", leftWidget};
	_exportSelectedButton = new QPushButton{"Export Selected...", leftWidget};
	_exportAllButton = new QPushButton{"Export All...", leftWidget};
	editRow->addWidget(_moveUpButton);
	editRow->addWidget(_moveDownButton);
	editRow->addWidget(_makeGroupButton);
	editRow->addWidget(_splitGroupButton);
	editRow->addWidget(_exportSelectedButton);
	editRow->addWidget(_exportAllButton);
	leftLayout->addLayout(editRow);

	_tree = new QTreeWidget{leftWidget};
	_tree->setHeaderLabels({"Frames", "Details"});
	_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
	_tree->setRootIsDecorated(true);
	_tree->setAlternatingRowColors(true);
	_tree->setMinimumHeight(160);
	leftLayout->addWidget(_tree, 1);

	_infoLabel = new QLabel{leftWidget};
	_infoLabel->setWordWrap(true);
	leftLayout->addWidget(_infoLabel);

	auto* playbackRow = new QHBoxLayout;
	_playButton = new QPushButton{"Play", leftWidget};
	_frameSlider = new QSlider{Qt::Horizontal, leftWidget};
	_frameSlider->setMinimum(0);
	_frameSlider->setMaximum(0);
	_frameLabel = new QLabel{"0 / 0", leftWidget};
	_speedSpin = new QDoubleSpinBox{leftWidget};
	_speedSpin->setRange(0.1, 10.0);
	_speedSpin->setSingleStep(0.25);
	_speedSpin->setValue(1.0);
	_speedSpin->setPrefix("Speed ");
	_speedSpin->setSuffix("x");
	_approximateBlendCheck = new QCheckBox{"Approximate additive blend", leftWidget};
	playbackRow->addWidget(_playButton);
	playbackRow->addWidget(_frameSlider, 1);
	playbackRow->addWidget(_frameLabel);
	playbackRow->addWidget(_speedSpin);
	playbackRow->addWidget(_approximateBlendCheck);
	leftLayout->addLayout(playbackRow);

	_previewLabel = new QLabel{leftWidget};
	_previewLabel->setMinimumSize(300, 300);
	_previewLabel->setAlignment(Qt::AlignCenter);
	_previewLabel->setStyleSheet("background: #202020; border: 1px solid #555;");
	leftLayout->addWidget(_previewLabel, 2);

	_previewInfoLabel = new QLabel{leftWidget};
	_previewInfoLabel->setWordWrap(true);
	leftLayout->addWidget(_previewInfoLabel);

	auto* rightWidget = new QWidget{this};
	auto* rightLayout = new QVBoxLayout{rightWidget};
	rightLayout->setContentsMargins(0, 0, 0, 0);

	auto* metadataGroup = new QGroupBox{"Sprite Header", rightWidget};
	auto* metadataForm = new QFormLayout{metadataGroup};
	_typeCombo = new QComboBox{metadataGroup};
	for (int i = 0; i <= static_cast<int>(Orientation::ParallelOriented); ++i)
	{
		Orientation orientation;
		if (OrientationFromInt(i, orientation))
		{
			_typeCombo->addItem(QString::fromLatin1(ToString(orientation)), i);
		}
	}
	_formatCombo = new QComboBox{metadataGroup};
	for (int i = 0; i <= static_cast<int>(TextureFormat::AlphaTest); ++i)
	{
		TextureFormat format;
		if (TextureFormatFromInt(i, format))
		{
			_formatCombo->addItem(QString::fromLatin1(ToString(format)), i);
		}
	}
	_syncCombo = new QComboBox{metadataGroup};
	for (int i = 0; i <= static_cast<int>(SyncType::Random); ++i)
	{
		SyncType sync;
		if (SyncTypeFromInt(i, sync))
		{
			_syncCombo->addItem(QString::fromLatin1(ToString(sync)), i);
		}
	}
	_radiusSpin = new QDoubleSpinBox{metadataGroup};
	_radiusSpin->setRange(0.0, 1000000.0);
	_radiusSpin->setDecimals(3);
	_maxWidthSpin = new QSpinBox{metadataGroup};
	_maxWidthSpin->setRange(1, 8192);
	_maxHeightSpin = new QSpinBox{metadataGroup};
	_maxHeightSpin->setRange(1, 8192);
	_beamSpin = new QDoubleSpinBox{metadataGroup};
	_beamSpin->setRange(0.0, 1000000.0);
	_beamSpin->setDecimals(6);
	_beamSpin->setToolTip("Standard Half-Life v2 beam length field.");
	_recomputeButton = new QPushButton{"Recompute bounds && radius", metadataGroup};

	metadataForm->addRow("Sprite type:", _typeCombo);
	metadataForm->addRow("Texture format:", _formatCombo);
	metadataForm->addRow("Sync type:", _syncCombo);
	metadataForm->addRow("Bounding radius:", _radiusSpin);
	metadataForm->addRow("Max width:", _maxWidthSpin);
	metadataForm->addRow("Max height:", _maxHeightSpin);
	metadataForm->addRow("Beam length:", _beamSpin);
	metadataForm->addRow(_recomputeButton);
	rightLayout->addWidget(metadataGroup);

	auto* frameGroup = new QGroupBox{"Frame", rightWidget};
	auto* frameForm = new QFormLayout{frameGroup};
	_originXSpin = new QSpinBox{frameGroup};
	_originXSpin->setRange(-32768, 32768);
	_originYSpin = new QSpinBox{frameGroup};
	_originYSpin->setRange(-32768, 32768);
	_durationSpin = new QDoubleSpinBox{frameGroup};
	_durationSpin->setRange(0.001, 3600.0);
	_durationSpin->setDecimals(3);
	_durationSpin->setSuffix(" s");
	_centerButton = new QPushButton{"Center origin", frameGroup};
	_centerHButton = new QPushButton{"Center horizontally", frameGroup};
	_centerVButton = new QPushButton{"Center vertically", frameGroup};
	_applyOriginAllButton = new QPushButton{"Apply origin to all frames", frameGroup};
	frameForm->addRow("Origin X:", _originXSpin);
	frameForm->addRow("Origin Y:", _originYSpin);
	frameForm->addRow("Frame duration:", _durationSpin);
	frameForm->addRow(_centerButton);
	frameForm->addRow(_centerHButton);
	frameForm->addRow(_centerVButton);
	frameForm->addRow(_applyOriginAllButton);
	rightLayout->addWidget(frameGroup);

	auto* paletteGroup = new QGroupBox{"Palette (inspect)", rightWidget};
	auto* paletteLayout = new QVBoxLayout{paletteGroup};
	_palettePreviewLabel = new QLabel{paletteGroup};
	_palettePreviewLabel->setAlignment(Qt::AlignCenter);
	_palettePreviewLabel->setMinimumSize(192, 192);
	paletteLayout->addWidget(_palettePreviewLabel);
	rightLayout->addWidget(paletteGroup);

	rightLayout->addStretch(1);

	auto* rightScroll = new QScrollArea{this};
	rightScroll->setWidgetResizable(true);
	rightScroll->setWidget(rightWidget);
	rightScroll->setMinimumWidth(300);

	rootLayout->addWidget(leftWidget, 1);
	rootLayout->addWidget(rightScroll);

	_playTimer = new QTimer{this};
	_playTimer->setInterval(30);

	connect(_tree, &QTreeWidget::itemSelectionChanged, this, &SpriteEditWidget::OnTreeSelectionChanged);
	connect(_playTimer, &QTimer::timeout, this, &SpriteEditWidget::OnPlayTimer);
	connect(_playButton, &QPushButton::clicked, this, &SpriteEditWidget::OnPlayClicked);
	connect(_frameSlider, &QSlider::valueChanged, this, &SpriteEditWidget::OnFrameSliderChanged);
	connect(_approximateBlendCheck, &QCheckBox::toggled, this, &SpriteEditWidget::RefreshPreview);

	connect(_typeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SpriteEditWidget::OnMetadataComboChanged);
	connect(_formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SpriteEditWidget::OnMetadataComboChanged);
	connect(_syncCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SpriteEditWidget::OnMetadataComboChanged);
	connect(_radiusSpin, &QDoubleSpinBox::editingFinished, this, &SpriteEditWidget::OnMetadataSpinChanged);
	connect(_maxWidthSpin, &QSpinBox::editingFinished, this, &SpriteEditWidget::OnMetadataSpinChanged);
	connect(_maxHeightSpin, &QSpinBox::editingFinished, this, &SpriteEditWidget::OnMetadataSpinChanged);
	connect(_beamSpin, &QDoubleSpinBox::editingFinished, this, &SpriteEditWidget::OnMetadataSpinChanged);
	connect(_recomputeButton, &QPushButton::clicked, this, &SpriteEditWidget::OnRecomputeBounds);

	connect(_originXSpin, &QSpinBox::editingFinished, this, &SpriteEditWidget::OnOriginEdited);
	connect(_originYSpin, &QSpinBox::editingFinished, this, &SpriteEditWidget::OnOriginEdited);
	connect(_durationSpin, &QDoubleSpinBox::editingFinished, this, &SpriteEditWidget::OnDurationEdited);

	connect(_importButton, &QPushButton::clicked, this, &SpriteEditWidget::ImportImages);
	connect(_importFolderButton, &QPushButton::clicked, this, &SpriteEditWidget::ImportFolder);
	connect(_replaceButton, &QPushButton::clicked, this, &SpriteEditWidget::OnReplaceFrame);
	connect(_duplicateButton, &QPushButton::clicked, this, &SpriteEditWidget::OnDuplicateFrame);
	connect(_deleteButton, &QPushButton::clicked, this, &SpriteEditWidget::OnDeleteFrames);
	connect(_moveUpButton, &QPushButton::clicked, this, &SpriteEditWidget::OnMoveUp);
	connect(_moveDownButton, &QPushButton::clicked, this, &SpriteEditWidget::OnMoveDown);
	connect(_makeGroupButton, &QPushButton::clicked, this, &SpriteEditWidget::OnMakeGroup);
	connect(_splitGroupButton, &QPushButton::clicked, this, &SpriteEditWidget::OnSplitGroup);
	connect(_centerButton, &QPushButton::clicked, this, &SpriteEditWidget::OnCenterOrigins);
	connect(_centerHButton, &QPushButton::clicked, this, &SpriteEditWidget::OnCenterHorizontally);
	connect(_centerVButton, &QPushButton::clicked, this, &SpriteEditWidget::OnCenterVertically);
	connect(_applyOriginAllButton, &QPushButton::clicked, this, &SpriteEditWidget::OnApplyOriginToAll);
	connect(_exportSelectedButton, &QPushButton::clicked, this, &SpriteEditWidget::ExportSelectedFrames);
	connect(_exportAllButton, &QPushButton::clicked, this, &SpriteEditWidget::ExportAllFrames);

	SetAsset(nullptr);
}

SpriteEditWidget::~SpriteEditWidget()
{
	StopPlayback();
}

void SpriteEditWidget::SetAsset(SpriteAsset* asset)
{
	if (_documentConnection)
	{
		disconnect(_documentConnection);
		_documentConnection = {};
	}

	StopPlayback();
	_asset = asset;

	if (_asset)
	{
		_documentConnection = connect(_asset, &SpriteAsset::DocumentChanged, this, &SpriteEditWidget::OnDocumentChanged);
	}

	_previewRef = {};
	OnDocumentChanged();
}

bool SpriteEditWidget::IsValidRef(const FrameRef& ref) const
{
	if (!_asset)
	{
		return false;
	}

	const auto& doc = _asset->GetDocument();
	return ref.Entry < doc.Entries.size() && ref.Frame < doc.Entries[ref.Entry].GetFrameCount();
}

SpriteFrame* SpriteEditWidget::ResolveFrame(SpriteDocument& document, const FrameRef& ref) const
{
	if (ref.Entry >= document.Entries.size())
	{
		return nullptr;
	}

	return document.Entries[ref.Entry].GetFrame(ref.Frame);
}

const SpriteFrame* SpriteEditWidget::ResolveFrame(const SpriteDocument& document, const FrameRef& ref) const
{
	if (ref.Entry >= document.Entries.size())
	{
		return nullptr;
	}

	return document.Entries[ref.Entry].GetFrame(ref.Frame);
}

std::vector<SpriteEditWidget::FrameRef> SpriteEditWidget::FlattenFrames() const
{
	std::vector<FrameRef> result;

	if (!_asset)
	{
		return result;
	}

	const auto& doc = _asset->GetDocument();
	for (std::size_t entryIndex = 0; entryIndex < doc.Entries.size(); ++entryIndex)
	{
		for (std::size_t frameIndex = 0; frameIndex < doc.Entries[entryIndex].GetFrameCount(); ++frameIndex)
		{
			result.push_back({entryIndex, frameIndex});
		}
	}

	return result;
}

std::vector<std::pair<int, int>> SpriteEditWidget::GetSelectedKeys() const
{
	std::vector<std::pair<int, int>> keys;

	for (const auto* item : _tree->selectedItems())
	{
		keys.emplace_back(item->data(0, EntryIndexRole).toInt(), item->data(0, FrameIndexRole).toInt());
	}

	return keys;
}

void SpriteEditWidget::RestoreSelectedKeys(const std::vector<std::pair<int, int>>& keys)
{
	if (keys.empty())
	{
		return;
	}

	for (int topIndex = 0; topIndex < _tree->topLevelItemCount(); ++topIndex)
	{
		auto* topItem = _tree->topLevelItem(topIndex);
		for (auto key : keys)
		{
			if (topItem->data(0, EntryIndexRole).toInt() == key.first)
			{
				if (topItem->data(0, FrameIndexRole).toInt() == key.second)
				{
					topItem->setSelected(true);
				}
				else
				{
					for (int childIndex = 0; childIndex < topItem->childCount(); ++childIndex)
					{
						auto* child = topItem->child(childIndex);
						if (child->data(0, EntryIndexRole).toInt() == key.first
							&& child->data(0, FrameIndexRole).toInt() == key.second)
						{
							child->setSelected(true);
						}
					}
				}
			}
		}
	}
}

void SpriteEditWidget::SelectFrame(const FrameRef& ref)
{
	if (!IsValidRef(ref))
	{
		return;
	}

	QSignalBlocker blocker{_tree};
	_tree->clearSelection();

	for (int topIndex = 0; topIndex < _tree->topLevelItemCount(); ++topIndex)
	{
		auto* topItem = _tree->topLevelItem(topIndex);
		if (topItem->data(0, EntryIndexRole).toInt() != static_cast<int>(ref.Entry))
		{
			continue;
		}

		if (topItem->data(0, FrameIndexRole).toInt() == static_cast<int>(ref.Frame))
		{
			topItem->setSelected(true);
			_tree->setCurrentItem(topItem);
		}
		else
		{
			for (int childIndex = 0; childIndex < topItem->childCount(); ++childIndex)
			{
				auto* child = topItem->child(childIndex);
				if (child->data(0, FrameIndexRole).toInt() == static_cast<int>(ref.Frame))
				{
					child->setSelected(true);
					_tree->setCurrentItem(child);
				}
			}
		}
	}

	OnTreeSelectionChanged();
}

void SpriteEditWidget::RebuildTree()
{
	const auto selectedKeys = GetSelectedKeys();
	QSignalBlocker blocker{_tree};
	_tree->clear();

	if (!_asset)
	{
		return;
	}

	const auto& doc = _asset->GetDocument();

	for (std::size_t entryIndex = 0; entryIndex < doc.Entries.size(); ++entryIndex)
	{
		const auto& entry = doc.Entries[entryIndex];
		auto* topItem = new QTreeWidgetItem{_tree};
		topItem->setData(0, EntryIndexRole, static_cast<int>(entryIndex));
		topItem->setData(0, FrameIndexRole, -1);

		if (entry.IsGroup())
		{
			topItem->setText(0, QString{"%1 %2 — %3 frames"}
				.arg(QString::fromLatin1(ToString(entry.Type))).arg(entryIndex).arg(entry.Frames.size()));
			topItem->setText(1, entry.Type == FrameType::Angled ? "8 directions" : QString::fromLatin1(ToString(entry.Type)));

			for (std::size_t frameIndex = 0; frameIndex < entry.Frames.size(); ++frameIndex)
			{
				const auto& frame = entry.Frames[frameIndex];
				auto* child = new QTreeWidgetItem{topItem};
				child->setData(0, EntryIndexRole, static_cast<int>(entryIndex));
				child->setData(0, FrameIndexRole, static_cast<int>(frameIndex));
				child->setText(0, QString{"Frame %1: %2"}.arg(frameIndex).arg(BuildFrameLabel(frame)));
				child->setText(1, QString{"duration %1 s"}.arg(FormatSeconds(entry.GetFrameDuration(frameIndex))));
			}

			topItem->setExpanded(true);
		}
		else
		{
			topItem->setText(0, QString{"Frame %1: %2"}.arg(entryIndex).arg(BuildFrameLabel(entry.SingleFrame)));
			topItem->setText(1, "Single frame");
		}
	}

	if (!selectedKeys.empty())
	{
		RestoreSelectedKeys(selectedKeys);
	}

	if (_tree->selectedItems().isEmpty() && _tree->topLevelItemCount() > 0)
	{
		auto* first = _tree->topLevelItem(0);
		if (auto* single = first->child(0))
		{
			single->setSelected(true);
			_tree->setCurrentItem(single);
		}
		else
		{
			first->setSelected(true);
			_tree->setCurrentItem(first);
		}
	}
}

SpriteEditWidget::FrameRef SpriteEditWidget::GetPrimarySelectedFrame() const
{
	if (!_asset)
	{
		return {};
	}

	const auto* current = _tree->currentItem();
	const auto* item = current ? current : (_tree->selectedItems().isEmpty() ? nullptr : _tree->selectedItems().first());

	if (!item || item->data(0, EntryIndexRole).toInt() < 0)
	{
		return {};
	}

	const std::size_t entryIndex = static_cast<std::size_t>(item->data(0, EntryIndexRole).toInt());
	const auto& doc = _asset->GetDocument();
	if (entryIndex >= doc.Entries.size())
	{
		return {};
	}

	const int frameIndex = item->data(0, FrameIndexRole).toInt();
	if (frameIndex >= 0)
	{
		return {entryIndex, static_cast<std::size_t>(frameIndex)};
	}

	if (doc.Entries[entryIndex].IsGroup())
	{
		return {entryIndex, 0};
	}

	return {entryIndex, 0};
}

std::vector<SpriteEditWidget::FrameRef> SpriteEditWidget::GetSelectedFrames(bool groupHeaderExpands) const
{
	std::vector<FrameRef> result;

	if (!_asset)
	{
		return result;
	}

	const auto& doc = _asset->GetDocument();

	for (const auto* item : _tree->selectedItems())
	{
		const int entryIndex = item->data(0, EntryIndexRole).toInt();
		const int frameIndex = item->data(0, FrameIndexRole).toInt();

		if (entryIndex < 0 || static_cast<std::size_t>(entryIndex) >= doc.Entries.size())
		{
			continue;
		}

		const auto& entry = doc.Entries[static_cast<std::size_t>(entryIndex)];
		if (frameIndex >= 0)
		{
			result.push_back({static_cast<std::size_t>(entryIndex), static_cast<std::size_t>(frameIndex)});
		}
		else if (entry.IsGroup())
		{
			if (groupHeaderExpands)
			{
				for (std::size_t i = 0; i < entry.Frames.size(); ++i)
				{
					result.push_back({static_cast<std::size_t>(entryIndex), i});
				}
			}
		}
		else
		{
			result.push_back({static_cast<std::size_t>(entryIndex), 0});
		}
	}

	return result;
}

void SpriteEditWidget::ModifyDocument(const QString& text, const std::function<void(SpriteDocument&)>& mutator)
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	SpriteDocument copy = _asset->GetDocument();
	mutator(copy);

	std::string error;
	if (!copy.Validate(&error))
	{
		QMessageBox::warning(this, "Sprite", QString::fromStdString(error));
		RefreshMetadata();
		RefreshFrameProperties();
		return;
	}

	_asset->ApplyDocumentChange(text, std::move(copy));
}

void SpriteEditWidget::OnDocumentChanged()
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		{
			QSignalBlocker blocker{_tree};
			_tree->clear();
		}
		_infoLabel->setText("Open or create a Half-Life sprite (.spr) to edit frames, metadata and playback.");
		_previewLabel->clear();
		_previewInfoLabel->clear();
		_palettePreviewLabel->clear();
		_playback.clear();
		UpdateActions();
		return;
	}

	const auto& doc = _asset->GetDocument();
	RebuildTree();

	if (_tree->selectedItems().isEmpty())
	{
		_previewRef = {};
	}
	else
	{
		const auto refs = GetSelectedFrames(true);
		if (!refs.empty())
		{
			_previewRef = refs.front();
		}
	}

	if (!IsValidRef(_previewRef))
	{
		const auto flat = FlattenFrames();
		if (!flat.empty())
		{
			_previewRef = flat.front();
		}
	}

	RefreshMetadata();
	RefreshPalette();
	RebuildPlayback();
	OnTreeSelectionChanged();
}

void SpriteEditWidget::RefreshMetadata()
{
	if (!_asset)
	{
		return;
	}

	_updatingUi = true;
	const auto& doc = _asset->GetDocument();
	const QSignalBlocker typeBlocker{_typeCombo};
	const QSignalBlocker formatBlocker{_formatCombo};
	const QSignalBlocker syncBlocker{_syncCombo};

	_typeCombo->setCurrentIndex(_typeCombo->findData(static_cast<int>(doc.Type)));
	_formatCombo->setCurrentIndex(_formatCombo->findData(static_cast<int>(doc.Format)));
	_syncCombo->setCurrentIndex(_syncCombo->findData(static_cast<int>(doc.Sync)));
	_radiusSpin->setValue(doc.BoundingRadius);
	_maxWidthSpin->setValue(std::max(1, doc.MaxWidth));
	_maxHeightSpin->setValue(std::max(1, doc.MaxHeight));
	_beamSpin->setValue(doc.BeamLength);
	_updatingUi = false;

	_infoLabel->setText(QString{"%1 frames in %2 entries — %3, %4, %5, %6 colors"}
		.arg(doc.GetTotalFrameCount()).arg(doc.Entries.size())
		.arg(QString::fromLatin1(ToString(doc.Type)))
		.arg(QString::fromLatin1(ToString(doc.Format)))
		.arg(QString::fromLatin1(ToString(doc.Sync)))
		.arg(doc.Palette.ColorCount));
}

void SpriteEditWidget::RefreshFrameProperties()
{
	if (!_asset)
	{
		return;
	}

	_updatingUi = true;
	const auto ref = GetPrimarySelectedFrame();
	const auto* frame = IsValidRef(ref) ? ResolveFrame(_asset->GetDocument(), ref) : nullptr;
	const auto& doc = _asset->GetDocument();
	const bool hasFrame = frame != nullptr;

	_originXSpin->setEnabled(hasFrame);
	_originYSpin->setEnabled(hasFrame);
	_centerButton->setEnabled(hasFrame);
	_centerHButton->setEnabled(hasFrame);
	_centerVButton->setEnabled(hasFrame);
	_applyOriginAllButton->setEnabled(hasFrame && doc.HasFrames());
	_durationSpin->setEnabled(hasFrame && ref.Entry < doc.Entries.size() && doc.Entries[ref.Entry].IsGroup());
	_moveUpButton->setEnabled(hasFrame);
	_moveDownButton->setEnabled(hasFrame);

	if (frame)
	{
		_originXSpin->setValue(frame->OriginX);
		_originYSpin->setValue(frame->OriginY);

		if (ref.Entry < doc.Entries.size() && doc.Entries[ref.Entry].IsGroup())
		{
			_durationSpin->setValue(doc.Entries[ref.Entry].GetFrameDuration(ref.Frame));
		}
		else
		{
			_durationSpin->setValue(0.1);
		}
	}

	_updatingUi = false;
}

void SpriteEditWidget::RefreshPalette()
{
	if (!_asset)
	{
		_palettePreviewLabel->clear();
		return;
	}

	const auto& doc = _asset->GetDocument();
	const int cellSize = 10;
	const int columns = 16;
	const int rows = (doc.Palette.ColorCount + columns - 1) / columns;
	QImage image{columns * cellSize, std::max(rows, 1) * cellSize, QImage::Format_RGB32};
	image.fill(qRgb(24, 24, 24));

	QPainter painter{&image};
	for (int i = 0; i < doc.Palette.ColorCount; ++i)
	{
		const auto& color = doc.Palette.Colors[i];
		const int x = (i % columns) * cellSize;
		const int y = (i / columns) * cellSize;
		painter.fillRect(x, y, cellSize - 1, cellSize - 1, QColor(color.R, color.G, color.B));
	}
	painter.end();

	_palettePreviewLabel->setPixmap(QPixmap::fromImage(image));
	_palettePreviewLabel->setToolTip(QString{"%1 palette colors"}.arg(doc.Palette.ColorCount));
}

void SpriteEditWidget::RefreshPreview()
{
	if (!_asset || !IsValidRef(_previewRef))
	{
		_previewLabel->clear();
		_previewInfoLabel->clear();
		return;
	}

	const auto& doc = _asset->GetDocument();
	const auto* frame = ResolveFrame(doc, _previewRef);
	if (!frame)
	{
		_previewLabel->clear();
		return;
	}

	QImage decoded = DecodeSpriteFrameToQImage(doc, *frame);
	if (decoded.isNull())
	{
		_previewLabel->clear();
		return;
	}

	const int maxPreview = 300;
	int scale = 1;
	if (decoded.width() > 0 && decoded.height() > 0)
	{
		while ((decoded.width() * (scale + 1) <= maxPreview) && (decoded.height() * (scale + 1) <= maxPreview) && scale < 8)
		{
			++scale;
		}
	}

	QImage display = decoded.scaled(decoded.width() * scale, decoded.height() * scale, Qt::IgnoreAspectRatio, Qt::FastTransformation);
	if (_approximateBlendCheck->isChecked() && doc.Format == TextureFormat::Additive)
	{
		QImage black{display.size(), QImage::Format_ARGB32};
		black.fill(Qt::black);
		QPainter painter{&black};
		painter.setCompositionMode(QPainter::CompositionMode_Plus);
		painter.drawImage(0, 0, display);
		painter.end();
		display = std::move(black);
	}

	const int margin = 12;
	QImage canvas{display.width() + margin * 2, display.height() + margin * 2, QImage::Format_ARGB32};
	canvas.fill(QColor(32, 32, 32));

	QPainter painter{&canvas};
	// Checkerboard behind transparent sprites.
	for (int y = 0; y < display.height(); y += 8)
	{
		for (int x = 0; x < display.width(); x += 8)
		{
			painter.fillRect(margin + x, margin + y, 8, 8,
				((x / 8 + y / 8) % 2 == 0) ? QColor(48, 48, 48) : QColor(72, 72, 72));
		}
	}

	painter.drawImage(margin, margin, display);

	// Origin (-OriginX, OriginY) in image coordinates.
	const int originX = margin + (-frame->OriginX) * scale;
	const int originY = margin + frame->OriginY * scale;
	if (originX >= margin && originX <= margin + display.width()
		&& originY >= margin && originY <= margin + display.height())
	{
		painter.setPen(QPen(QColor(255, 64, 64), 1));
		painter.drawLine(originX - 8, originY, originX + 8, originY);
		painter.drawLine(originX, originY - 8, originX, originY + 8);
	}
	painter.end();

	_previewLabel->setPixmap(QPixmap::fromImage(canvas));
	_previewInfoLabel->setText(QString{"Entry %1, frame %2 — %3 — %4"}
		.arg(_previewRef.Entry).arg(_previewRef.Frame).arg(BuildFrameLabel(*frame))
		.arg(QString::fromLatin1(ToString(doc.Format))));
}

void SpriteEditWidget::UpdateActions()
{
	const bool editable = _asset && _asset != _provider->GetDummyAsset();
	const bool hasFrame = editable && IsValidRef(GetPrimarySelectedFrame());
	const auto frameRefs = editable ? GetSelectedFrames(false) : std::vector<FrameRef>{};

	_importButton->setEnabled(editable);
	_importFolderButton->setEnabled(editable);
	_replaceButton->setEnabled(frameRefs.size() == 1);
	_duplicateButton->setEnabled(hasFrame);
	_deleteButton->setEnabled(editable && !_tree->selectedItems().isEmpty());
	_moveUpButton->setEnabled(hasFrame);
	_moveDownButton->setEnabled(hasFrame);
	_makeGroupButton->setEnabled(editable);
	_splitGroupButton->setEnabled(hasFrame);
	_exportSelectedButton->setEnabled(editable && hasFrame);
	_exportAllButton->setEnabled(editable);
	_playButton->setEnabled(editable && _asset->GetDocument().HasFrames());
	_frameSlider->setEnabled(editable && _asset->GetDocument().HasFrames());
	_typeCombo->setEnabled(editable);
	_formatCombo->setEnabled(editable);
	_syncCombo->setEnabled(editable);
	_radiusSpin->setEnabled(editable);
	_maxWidthSpin->setEnabled(editable);
	_maxHeightSpin->setEnabled(editable);
	_beamSpin->setEnabled(editable);
	_recomputeButton->setEnabled(editable);
}

void SpriteEditWidget::OnTreeSelectionChanged()
{
	if (_updatingUi || !_asset)
	{
		return;
	}

	const auto ref = GetPrimarySelectedFrame();
	if (IsValidRef(ref))
	{
		StopPlayback();
		_previewRef = ref;
		const auto flat = FlattenFrames();
		for (std::size_t i = 0; i < flat.size(); ++i)
		{
			if (flat[i] == ref)
			{
				_updatingUi = true;
				_frameSlider->setValue(static_cast<int>(i));
				_updatingUi = false;
				break;
			}
		}
	}

	RefreshFrameProperties();
	RefreshPreview();
	UpdateFrameSlider();
	UpdateActions();
}

void SpriteEditWidget::RebuildPlayback()
{
	_playback.clear();

	if (!_asset)
	{
		return;
	}

	const auto& doc = _asset->GetDocument();
	for (std::size_t entryIndex = 0; entryIndex < doc.Entries.size(); ++entryIndex)
	{
		const auto& entry = doc.Entries[entryIndex];

		if (entry.IsGroup())
		{
			for (std::size_t frameIndex = 0; frameIndex < entry.Frames.size(); ++frameIndex)
			{
				_playback.push_back({{entryIndex, frameIndex}, entry.GetFrameDuration(frameIndex)});
			}
		}
		else
		{
			_playback.push_back({{entryIndex, 0}, 0.1f});
		}
	}

	if (_playIndex >= _playback.size())
	{
		_playIndex = 0;
	}
}

void SpriteEditWidget::UpdateFrameSlider()
{
	if (!_asset)
	{
		return;
	}

	const auto flat = FlattenFrames();
	_updatingUi = true;
	_frameSlider->setMaximum(static_cast<int>(flat.empty() ? 0 : flat.size() - 1));
	if (!flat.empty() && IsValidRef(_previewRef))
	{
		for (std::size_t i = 0; i < flat.size(); ++i)
		{
			if (flat[i] == _previewRef)
			{
				_frameSlider->setValue(static_cast<int>(i));
				break;
			}
		}
		_frameLabel->setText(QString{"%1 / %2"}.arg(_frameSlider->value() + 1).arg(flat.size()));
	}
	else
	{
		_frameLabel->setText("0 / 0");
	}
	_updatingUi = false;
}

void SpriteEditWidget::StopPlayback()
{
	_playing = false;
	if (_playTimer)
	{
		_playTimer->stop();
	}
	if (_playButton)
	{
		_playButton->setText("Play");
	}
}

void SpriteEditWidget::OnPlayClicked()
{
	if (_playing)
	{
		StopPlayback();
		return;
	}

	RebuildPlayback();
	if (_playback.empty())
	{
		return;
	}

	_playing = true;
	_playButton->setText("Pause");
	_playElapsed = 0.0f;

	const auto flat = FlattenFrames();
	_playIndex = 0;
	for (std::size_t i = 0; i < flat.size(); ++i)
	{
		if (flat[i] == _previewRef)
		{
			_playIndex = i;
			break;
		}
	}

	_playTimer->start();
}

void SpriteEditWidget::OnPlayTimer()
{
	if (!_playing || _playback.empty())
	{
		return;
	}

	const float delta = 0.03f * static_cast<float>(_speedSpin->value());
	_playElapsed += delta;

	while (_playElapsed >= _playback[_playIndex].Duration && _playback[_playIndex].Duration > 0.0f)
	{
		_playElapsed -= _playback[_playIndex].Duration;
		_playIndex = (_playIndex + 1) % _playback.size();
	}

	_previewRef = _playback[_playIndex].Ref;
	RefreshPreview();
	UpdateFrameSlider();
}

void SpriteEditWidget::OnFrameSliderChanged(int value)
{
	if (_updatingUi || !_asset)
	{
		return;
	}

	const auto flat = FlattenFrames();
	if (value < 0 || static_cast<std::size_t>(value) >= flat.size())
	{
		return;
	}

	StopPlayback();
	_previewRef = flat[static_cast<std::size_t>(value)];
	RefreshPreview();
	SelectFrame(_previewRef);
}

void SpriteEditWidget::OnMetadataComboChanged()
{
	if (_updatingUi || !_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	ModifyDocument("Change sprite header", [&](SpriteDocument& doc)
	{
		doc.Type = static_cast<Orientation>(_typeCombo->currentData().toInt());
		doc.Format = static_cast<TextureFormat>(_formatCombo->currentData().toInt());
		doc.Sync = static_cast<SyncType>(_syncCombo->currentData().toInt());
	});
}

void SpriteEditWidget::OnMetadataSpinChanged()
{
	if (_updatingUi || !_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	ModifyDocument("Change sprite header values", [&](SpriteDocument& doc)
	{
		doc.BoundingRadius = static_cast<float>(_radiusSpin->value());
		doc.MaxWidth = _maxWidthSpin->value();
		doc.MaxHeight = _maxHeightSpin->value();
		doc.BeamLength = static_cast<float>(_beamSpin->value());
	});
}

void SpriteEditWidget::OnOriginEdited()
{
	if (_updatingUi)
	{
		return;
	}

	const auto refs = GetSelectedFrames(true);
	if (refs.empty())
	{
		return;
	}

	const int originX = _originXSpin->value();
	const int originY = _originYSpin->value();
	ModifyDocument("Change frame origin", [&](SpriteDocument& doc)
	{
		for (const auto& ref : refs)
		{
			if (auto* frame = ResolveFrame(doc, ref))
			{
				frame->OriginX = originX;
				frame->OriginY = originY;
			}
		}
	});
}

void SpriteEditWidget::OnDurationEdited()
{
	if (_updatingUi)
	{
		return;
	}

	const auto ref = GetPrimarySelectedFrame();
	if (!IsValidRef(ref) || ref.Entry >= _asset->GetDocument().Entries.size())
	{
		return;
	}

	const auto& entry = _asset->GetDocument().Entries[ref.Entry];
	if (!entry.IsGroup() || ref.Frame >= entry.Frames.size())
	{
		return;
	}

	const float newDuration = static_cast<float>(_durationSpin->value());
	std::vector<float> durations = entry.GetDurations();
	durations[ref.Frame] = newDuration;

	ModifyDocument("Change frame interval", [&, durations](SpriteDocument& doc)
	{
		if (ref.Entry < doc.Entries.size())
		{
			auto& target = doc.Entries[ref.Entry];
			if (target.IsGroup())
			{
				target.RebuildCumulativeIntervals(durations);
			}
		}
	});
}

void SpriteEditWidget::OnCenterOrigins()
{
	const auto refs = GetSelectedFrames(true);
	if (refs.empty())
	{
		return;
	}

	ModifyDocument("Center frame origins", [&](SpriteDocument& doc)
	{
		for (const auto& ref : refs)
		{
			if (auto* frame = ResolveFrame(doc, ref))
			{
				frame->OriginX = -(frame->Width / 2);
				frame->OriginY = frame->Height / 2;
			}
		}
	});
}

void SpriteEditWidget::OnCenterHorizontally()
{
	const auto refs = GetSelectedFrames(true);
	if (refs.empty())
	{
		return;
	}

	ModifyDocument("Center frame origins horizontally", [&](SpriteDocument& doc)
	{
		for (const auto& ref : refs)
		{
			if (auto* frame = ResolveFrame(doc, ref))
			{
				frame->OriginX = -(frame->Width / 2);
			}
		}
	});
}

void SpriteEditWidget::OnCenterVertically()
{
	const auto refs = GetSelectedFrames(true);
	if (refs.empty())
	{
		return;
	}

	ModifyDocument("Center frame origins vertically", [&](SpriteDocument& doc)
	{
		for (const auto& ref : refs)
		{
			if (auto* frame = ResolveFrame(doc, ref))
			{
				frame->OriginY = frame->Height / 2;
			}
		}
	});
}

void SpriteEditWidget::OnApplyOriginToAll()
{
	const auto ref = GetPrimarySelectedFrame();
	if (!_asset || !IsValidRef(ref))
	{
		return;
	}

	const auto* primary = ResolveFrame(_asset->GetDocument(), ref);
	if (!primary)
	{
		return;
	}

	const int originX = primary->OriginX;
	const int originY = primary->OriginY;

	ModifyDocument("Apply frame origin to all frames", [&](SpriteDocument& doc)
	{
		for (auto& entry : doc.Entries)
		{
			for (auto* frame : entry.GetAllFrames())
			{
				frame->OriginX = originX;
				frame->OriginY = originY;
			}
		}
	});
}

void SpriteEditWidget::OnRecomputeBounds()
{
	ModifyDocument("Recompute sprite bounds", [](SpriteDocument& doc)
	{
		doc.RecalculateBoundsAndRadius();
	});
}

void SpriteEditWidget::OnDuplicateFrame()
{
	if (!_asset || !IsValidRef(GetPrimarySelectedFrame()))
	{
		return;
	}

	const auto ref = GetPrimarySelectedFrame();

	ModifyDocument("Duplicate frame", [&](SpriteDocument& doc)
	{
		if (ref.Entry >= doc.Entries.size())
		{
			return;
		}

		auto& entry = doc.Entries[ref.Entry];
		if (!entry.IsGroup())
		{
			SpriteFrame copy = entry.SingleFrame;
			SpriteFrameEntry newEntry;
			newEntry.Type = FrameType::Single;
			newEntry.SingleFrame = std::move(copy);
			doc.Entries.insert(doc.Entries.begin() + static_cast<std::ptrdiff_t>(ref.Entry + 1), std::move(newEntry));
		}
		else if (ref.Frame < entry.Frames.size())
		{
			std::vector<float> durations = entry.GetDurations();
			SpriteFrame copy = entry.Frames[ref.Frame];
			const float sourceDuration = ref.Frame < durations.size() ? durations[ref.Frame] : 0.1f;
			entry.Frames.insert(entry.Frames.begin() + static_cast<std::ptrdiff_t>(ref.Frame + 1), std::move(copy));
			durations.insert(durations.begin() + static_cast<std::ptrdiff_t>(ref.Frame + 1), sourceDuration);
			entry.RebuildCumulativeIntervals(durations);
		}

		doc.RecalculateMaxDimensions();
		if (doc.BoundingRadius < 0.0f)
		{
			doc.RecalculateBoundsAndRadius();
		}
	});
}

void SpriteEditWidget::OnDeleteFrames()
{
	if (!_asset || !_asset->GetDocument().HasFrames())
	{
		return;
	}

	const auto& docBefore = _asset->GetDocument();
	std::vector<bool> deleteEntries(docBefore.Entries.size(), false);
	std::vector<std::vector<std::size_t>> deleteFrames(docBefore.Entries.size());

	for (const auto* item : _tree->selectedItems())
	{
		const int entryIndex = item->data(0, EntryIndexRole).toInt();
		const int frameIndex = item->data(0, FrameIndexRole).toInt();
		if (entryIndex < 0 || static_cast<std::size_t>(entryIndex) >= docBefore.Entries.size())
		{
			continue;
		}

		const auto& entry = docBefore.Entries[static_cast<std::size_t>(entryIndex)];
		if (frameIndex < 0)
		{
			if (!entry.IsGroup())
			{
				deleteEntries[static_cast<std::size_t>(entryIndex)] = true;
			}
			else
			{
				deleteEntries[static_cast<std::size_t>(entryIndex)] = true;
			}
		}
		else if (entry.IsGroup())
		{
			deleteFrames[static_cast<std::size_t>(entryIndex)].push_back(static_cast<std::size_t>(frameIndex));
		}
		else
		{
			deleteEntries[static_cast<std::size_t>(entryIndex)] = true;
		}
	}

	ModifyDocument("Delete frame(s)", [&](SpriteDocument& doc)
	{
		for (std::size_t entryIndex = doc.Entries.size(); entryIndex-- > 0;)
		{
			if (entryIndex >= deleteEntries.size())
			{
				continue;
			}

			if (deleteEntries[entryIndex])
			{
				doc.Entries.erase(doc.Entries.begin() + static_cast<std::ptrdiff_t>(entryIndex));
				continue;
			}

			auto& entry = doc.Entries[entryIndex];
			if (!entry.IsGroup() || deleteFrames[entryIndex].empty())
			{
				continue;
			}

			auto framesToDelete = deleteFrames[entryIndex];
			std::sort(framesToDelete.begin(), framesToDelete.end());
			framesToDelete.erase(std::unique(framesToDelete.begin(), framesToDelete.end()), framesToDelete.end());

			std::vector<float> durations = entry.GetDurations();
			for (auto it = framesToDelete.rbegin(); it != framesToDelete.rend(); ++it)
			{
				if (*it < entry.Frames.size())
				{
					entry.Frames.erase(entry.Frames.begin() + static_cast<std::ptrdiff_t>(*it));
				}
				if (*it < durations.size())
				{
					durations.erase(durations.begin() + static_cast<std::ptrdiff_t>(*it));
				}
			}

			if (entry.Frames.empty())
			{
				doc.Entries.erase(doc.Entries.begin() + static_cast<std::ptrdiff_t>(entryIndex));
			}
			else
			{
				entry.RebuildCumulativeIntervals(durations);
			}
		}

		if (doc.Entries.empty())
		{
			return;
		}

		doc.RecalculateBoundsAndRadius();
	});

	if (_asset->GetDocument().Entries.empty())
	{
		RefreshMetadata();
	}
}

void SpriteEditWidget::OnMoveUp()
{
	const auto ref = GetPrimarySelectedFrame();
	if (!_asset || !IsValidRef(ref))
	{
		return;
	}

	ModifyDocument("Move frame up", [&](SpriteDocument& doc)
	{
		if (ref.Entry >= doc.Entries.size())
		{
			return;
		}

		auto& entry = doc.Entries[ref.Entry];
		if (entry.IsGroup() && ref.Frame > 0 && ref.Frame < entry.Frames.size())
		{
			auto durations = entry.GetDurations();
			std::swap(entry.Frames[ref.Frame], entry.Frames[ref.Frame - 1]);
			std::swap(durations[ref.Frame], durations[ref.Frame - 1]);
			entry.RebuildCumulativeIntervals(durations);
		}
		else if (ref.Entry > 0)
		{
			std::swap(doc.Entries[ref.Entry], doc.Entries[ref.Entry - 1]);
		}
	});
}

void SpriteEditWidget::OnMoveDown()
{
	const auto ref = GetPrimarySelectedFrame();
	if (!_asset || !IsValidRef(ref))
	{
		return;
	}

	ModifyDocument("Move frame down", [&](SpriteDocument& doc)
	{
		if (ref.Entry >= doc.Entries.size())
		{
			return;
		}

		auto& entry = doc.Entries[ref.Entry];
		if (entry.IsGroup() && ref.Frame + 1 < entry.Frames.size())
		{
			auto durations = entry.GetDurations();
			std::swap(entry.Frames[ref.Frame], entry.Frames[ref.Frame + 1]);
			std::swap(durations[ref.Frame], durations[ref.Frame + 1]);
			entry.RebuildCumulativeIntervals(durations);
		}
		else if (ref.Entry + 1 < doc.Entries.size())
		{
			std::swap(doc.Entries[ref.Entry], doc.Entries[ref.Entry + 1]);
		}
	});
}

void SpriteEditWidget::OnMakeGroup()
{
	if (!_asset)
	{
		return;
	}

	const auto& doc = _asset->GetDocument();
	std::vector<std::size_t> singleEntries;

	for (const auto* item : _tree->selectedItems())
	{
		const int entryIndex = item->data(0, EntryIndexRole).toInt();
		const int frameIndex = item->data(0, FrameIndexRole).toInt();
		if (entryIndex < 0 || static_cast<std::size_t>(entryIndex) >= doc.Entries.size())
		{
			continue;
		}

		const auto& entry = doc.Entries[static_cast<std::size_t>(entryIndex)];
		if (!entry.IsGroup() && frameIndex < 0)
		{
			singleEntries.push_back(static_cast<std::size_t>(entryIndex));
		}
	}

	std::sort(singleEntries.begin(), singleEntries.end());
	singleEntries.erase(std::unique(singleEntries.begin(), singleEntries.end()), singleEntries.end());

	if (singleEntries.size() < 2)
	{
		QMessageBox::information(this, "Make Group", "Select at least two single-frame entries to combine into a frame group.");
		return;
	}

	bool ok = false;
	const double interval = QInputDialog::getDouble(this, "Make Frame Group", "Duration per frame (seconds):",
		0.1, 0.001, 3600.0, 3, &ok);
	if (!ok)
	{
		return;
	}

	ModifyDocument("Make frame group", [&](SpriteDocument& target)
	{
		SpriteFrameEntry group;
		group.Type = FrameType::Group;

		for (const std::size_t index : singleEntries)
		{
			if (index < target.Entries.size())
			{
				group.Frames.push_back(std::move(target.Entries[index].SingleFrame));
			}
		}

		std::vector<float> durations(group.Frames.size(), static_cast<float>(interval));
		group.RebuildCumulativeIntervals(durations);

		const std::size_t insertAt = singleEntries.front();
		for (auto it = singleEntries.rbegin(); it != singleEntries.rend(); ++it)
		{
			if (*it < target.Entries.size())
			{
				target.Entries.erase(target.Entries.begin() + static_cast<std::ptrdiff_t>(*it));
			}
		}
		target.Entries.insert(target.Entries.begin() + static_cast<std::ptrdiff_t>(insertAt), std::move(group));
		target.RecalculateMaxDimensions();
	});
}

void SpriteEditWidget::OnSplitGroup()
{
	const auto ref = GetPrimarySelectedFrame();
	if (!_asset || !IsValidRef(ref))
	{
		return;
	}

	const auto& docBefore = _asset->GetDocument();
	if (ref.Entry >= docBefore.Entries.size() || !docBefore.Entries[ref.Entry].IsGroup())
	{
		QMessageBox::information(this, "Split Group", "Select a frame group to split into single-frame entries.");
		return;
	}

	ModifyDocument("Split frame group", [&](SpriteDocument& doc)
	{
		if (ref.Entry >= doc.Entries.size())
		{
			return;
		}

		auto& entry = doc.Entries[ref.Entry];
		std::vector<SpriteFrameEntry> replacements;
		replacements.reserve(entry.Frames.size());

		for (auto& frame : entry.Frames)
		{
			SpriteFrameEntry single;
			single.Type = FrameType::Single;
			single.SingleFrame = std::move(frame);
			replacements.push_back(std::move(single));
		}

		doc.Entries.erase(doc.Entries.begin() + static_cast<std::ptrdiff_t>(ref.Entry));
		doc.Entries.insert(doc.Entries.begin() + static_cast<std::ptrdiff_t>(ref.Entry),
			replacements.begin(), replacements.end());
		doc.RecalculateMaxDimensions();
	});
}

void SpriteEditWidget::ImportImages()
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	const QStringList files = QFileDialog::getOpenFileNames(
		this, "Import Sprite Frames", {},
		"Images (*.png *.bmp *.tga *.jpg *.jpeg);;All Files (*.*)");

	if (!files.isEmpty())
	{
		ImportFiles(files, nullptr);
	}
}

void SpriteEditWidget::ImportFolder()
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	const QString folder = QFileDialog::getExistingDirectory(this, "Import Frames from Folder");
	if (folder.isEmpty())
	{
		return;
	}

	const auto metadata = LoadSpriteExportMetadata(std::filesystem::u8path(folder.toStdString()));
	QStringList files;

	if (metadata.Present)
	{
		const auto answer = QMessageBox::question(this, "Import Folder",
			"Found sprite.meta in the folder. Replace all frames using the exported order, origins, groups and intervals?");
		if (answer == QMessageBox::Yes)
		{
			for (const auto& entry : metadata.Entries)
			{
				for (const auto& frame : entry.Frames)
				{
					files.append(QDir{folder}.filePath(QString::fromStdString(frame.FileName)));
				}
			}

			ImportFiles(files, &metadata);
			return;
		}
	}

	for (const auto& info : QDir{folder}.entryInfoList({"*.png", "*.bmp", "*.tga", "*.jpg", "*.jpeg"}, QDir::Files, QDir::Name))
	{
		files.append(info.absoluteFilePath());
	}
	NaturalSortFiles(files);

	if (files.isEmpty())
	{
		QMessageBox::information(this, "Import Folder", "No supported images were found in the selected folder.");
		return;
	}

	ImportFiles(files, nullptr);
}

SpriteNewDocumentResult SpriteEditWidget::CreateSpriteFromImages(
	const std::vector<QImage>& images, const SpriteImportMetadata* metadata,
	const QStringList& fileNames)
{
	SpriteNewDocumentResult result;

	if (images.empty())
	{
		result.Error = "No images were selected";
		return result;
	}

	SpriteImportDialog dialog{nullptr, images, metadata, this, fileNames};
	if (dialog.exec() != QDialog::Accepted)
	{
		return result;
	}

	QProgressDialog progress{"Converting sprite frames...", "Cancel", 0, 100, this};
	progress.setWindowModality(Qt::WindowModal);
	progress.setMinimumDuration(0);
	progress.setValue(0);
	QApplication::setOverrideCursor(Qt::WaitCursor);

	const auto selectedImages = dialog.GetImages();
	const auto progressCallback = [&](std::size_t completed, std::size_t total) -> bool
	{
		progress.setMaximum(static_cast<int>(total));
		progress.setValue(static_cast<int>(completed));
		QApplication::processEvents();
		return !progress.wasCanceled();
	};
	result = ConvertImagesToNewSprite(selectedImages, dialog.GetOptions(), progressCallback);

	if (result.Error == "Cancelled")
	{
		result.Document = {};
		result.Error.clear();
	}
	else if (result.Error.empty() && metadata && metadata->Present)
	{
		std::string metaError;
		if (!ApplySpriteImportMetadata(result.Document, *metadata, &metaError))
		{
			result.Error = metaError;
			result.Document = {};
		}
	}

	QApplication::restoreOverrideCursor();
	progress.close();
	return result;
}

void SpriteEditWidget::ImportFiles(const QStringList& files, const SpriteImportMetadata* metadata)
{
	if (!_asset || _asset == _provider->GetDummyAsset() || files.isEmpty())
	{
		return;
	}

	QStringList orderedFiles = files;
	if (!metadata || !metadata->Present)
	{
		NaturalSortFiles(orderedFiles);
	}

	const auto images = LoadImages(orderedFiles);
	if (images.empty())
	{
		QMessageBox::warning(this, "Import Sprite", "None of the selected images could be loaded.");
		return;
	}

	if (metadata && metadata->Present)
	{
		SpriteImportDialog dialog{nullptr, images, metadata, this, orderedFiles};
		if (dialog.exec() != QDialog::Accepted)
		{
			return;
		}

		QProgressDialog progress{"Importing sprite frames...", "Cancel", 0, 100, this};
		progress.setWindowModality(Qt::WindowModal);
		progress.setMinimumDuration(0);
		progress.setValue(0);
		QApplication::setOverrideCursor(Qt::WaitCursor);
		const auto progressCallback = [&](std::size_t completed, std::size_t total) -> bool
		{
			progress.setMaximum(static_cast<int>(total));
			progress.setValue(static_cast<int>(completed));
			QApplication::processEvents();
			return !progress.wasCanceled();
		};
		auto newDocument = ConvertImagesToNewSprite(dialog.GetImages(), dialog.GetOptions(), progressCallback);
		QApplication::restoreOverrideCursor();
		progress.close();

		if (newDocument.Error == "Cancelled")
		{
			return;
		}

		if (!newDocument.Error.empty())
		{
			QMessageBox::critical(this, "Import Sprite", QString::fromStdString(newDocument.Error));
			return;
		}

		std::string metaError;
		if (!ApplySpriteImportMetadata(newDocument.Document, *metadata, &metaError))
		{
			QMessageBox::critical(this, "Import Sprite", QString::fromStdString(metaError));
			return;
		}

		_asset->ApplyDocumentChange("Import frames with metadata", std::move(newDocument.Document));
		return;
	}

	SpriteImportDialog dialog{&_asset->GetDocument(), images, nullptr, this, orderedFiles};
	if (dialog.exec() != QDialog::Accepted)
	{
		return;
	}

	QProgressDialog progress{"Converting sprite frames...", "Cancel", 0, 100, this};
	progress.setWindowModality(Qt::WindowModal);
	progress.setMinimumDuration(0);
	progress.setValue(0);
	const SpriteImportOptions options = dialog.GetOptions();
	QApplication::setOverrideCursor(Qt::WaitCursor);
	std::string error;
	const auto progressCallback = [&](std::size_t completed, std::size_t total) -> bool
	{
		progress.setMaximum(static_cast<int>(total));
		progress.setValue(static_cast<int>(completed));
		QApplication::processEvents();
		return !progress.wasCanceled();
	};
	auto frames = ConvertImagesUsingDocumentPalette(dialog.GetImages(), _asset->GetDocument(), options, &error, progressCallback);

	if (frames.empty())
	{
		QApplication::restoreOverrideCursor();
		progress.close();
		if (error == "Cancelled")
		{
			return;
		}
		QMessageBox::critical(this, "Import Sprite", QString::fromStdString(error.empty() ? "No frames were produced" : error));
		return;
	}
	progress.close();

	SpriteDocument newDocument = _asset->GetDocument();
	if (options.OneGroup)
	{
		SpriteFrameEntry entry;
		entry.Type = FrameType::Group;
		entry.Frames = std::move(frames);
		std::vector<float> durations(entry.Frames.size(), options.GroupInterval);
		entry.RebuildCumulativeIntervals(durations);
		newDocument.Entries.push_back(std::move(entry));
	}
	else
	{
		for (auto& frame : frames)
		{
			SpriteFrameEntry entry;
			entry.Type = FrameType::Single;
			entry.SingleFrame = std::move(frame);
			newDocument.Entries.push_back(std::move(entry));
		}
	}

	newDocument.RecalculateMaxDimensions();
	newDocument.RecalculateBoundsAndRadius();
	QApplication::restoreOverrideCursor();

	std::string validationError;
	if (!newDocument.Validate(&validationError))
	{
		QMessageBox::critical(this, "Import Sprite", QString::fromStdString(validationError));
		return;
	}

	_asset->ApplyDocumentChange("Import frames", std::move(newDocument));
}

void SpriteEditWidget::OnReplaceFrame()
{
	if (!_asset)
	{
		return;
	}

	const auto refs = GetSelectedFrames(false);
	if (refs.size() != 1)
	{
		QMessageBox::information(this, "Replace Frame", "Select exactly one frame to replace.");
		return;
	}

	const QString fileName = QFileDialog::getOpenFileName(
		this, "Replace Frame Image", {},
		"Images (*.png *.bmp *.tga *.jpg *.jpeg);;All Files (*.*)");

	if (!fileName.isEmpty())
	{
		ReplaceFrameWithImage(fileName);
	}
}

void SpriteEditWidget::ReplaceFrameWithImage(const QString& fileName)
{
	if (!_asset)
	{
		return;
	}

	const auto refs = GetSelectedFrames(false);
	if (refs.size() != 1)
	{
		return;
	}

	const FrameRef ref = refs.front();
	QImage image{fileName};
	if (image.isNull())
	{
		QMessageBox::warning(this, "Replace Frame", "The selected image could not be loaded.");
		return;
	}

	SpriteImportDialog dialog{&_asset->GetDocument(), {image}, nullptr, this, {fileName}};
	dialog.setWindowTitle("Replace Frame");
	if (dialog.exec() != QDialog::Accepted)
	{
		return;
	}

	SpriteImportOptions options = dialog.GetOptions();
	options.CenteredOrigins = false;
	std::string error;
	QApplication::setOverrideCursor(Qt::WaitCursor);
	auto frames = ConvertImagesUsingDocumentPalette({image}, _asset->GetDocument(), options, &error);
	QApplication::restoreOverrideCursor();

	if (frames.size() != 1)
	{
		QMessageBox::critical(this, "Replace Frame", QString::fromStdString(error.empty() ? "Failed to convert the image" : error));
		return;
	}

	const auto oldFrame = *ResolveFrame(_asset->GetDocument(), ref);

	ModifyDocument("Replace frame", [&](SpriteDocument& doc)
	{
		if (auto* frame = ResolveFrame(doc, ref))
		{
			*frame = frames.front();
			frame->OriginX = oldFrame.OriginX;
			frame->OriginY = oldFrame.OriginY;
		}
		doc.RecalculateMaxDimensions();
		if (doc.BoundingRadius < 0.0f)
		{
			doc.RecalculateBoundsAndRadius();
		}
	});
}

void SpriteEditWidget::ExportSelectedFrames()
{
	const auto refs = GetSelectedFrames(false);
	if (refs.empty())
	{
		QMessageBox::information(this, "Export Frames", "Select one or more frames to export.");
		return;
	}

	ExportFrameRefs(refs);
}

void SpriteEditWidget::ExportFrameRefs(const std::vector<FrameRef>& refs)
{
	if (!_asset)
	{
		return;
	}

	if (refs.size() == 1)
	{
		QString fileName = QFileDialog::getSaveFileName(
			this, "Export Frame", {}, "PNG Images (*.png);;All Files (*.*)");
		if (fileName.isEmpty())
		{
			return;
		}

		if (QFileInfo{fileName}.suffix().isEmpty())
		{
			fileName += ".png";
		}

		const auto* frame = ResolveFrame(_asset->GetDocument(), refs.front());
		const QImage image = frame ? DecodeSpriteFrameToQImage(_asset->GetDocument(), *frame) : QImage{};
		if (image.isNull() || !image.save(fileName, "PNG"))
		{
			QMessageBox::critical(this, "Export Frame", "Unable to write the frame image.");
		}
		return;
	}

	const QString directory = QFileDialog::getExistingDirectory(this, "Export Selected Frames");
	if (directory.isEmpty())
	{
		return;
	}

	const QDir outputDir{directory};
	for (std::size_t i = 0; i < refs.size(); ++i)
	{
		const auto* frame = ResolveFrame(_asset->GetDocument(), refs[i]);
		const QImage image = frame ? DecodeSpriteFrameToQImage(_asset->GetDocument(), *frame) : QImage{};
		const QString fileName = outputDir.filePath(QString{"frame_%1.png"}.arg(static_cast<int>(i), 4, 10, QChar{'0'}));
		if (image.isNull() || !image.save(fileName, "PNG"))
		{
			QMessageBox::critical(this, "Export Frames", QString{"Unable to write %1"}.arg(fileName));
			return;
		}
	}
}

void SpriteEditWidget::ExportAllFrames()
{
	if (!_asset || !_asset->GetDocument().HasFrames())
	{
		return;
	}

	const QString directory = QFileDialog::getExistingDirectory(this, "Export All Frames");
	if (directory.isEmpty())
	{
		return;
	}

	QApplication::setOverrideCursor(Qt::WaitCursor);
	std::string error;
	const bool ok = ExportSpriteFramesToDirectory(
		_asset->GetDocument(), std::filesystem::u8path(directory.toStdString()), &error);
	QApplication::restoreOverrideCursor();

	if (!ok)
	{
		QMessageBox::critical(this, "Export All Frames", QString::fromStdString(error));
		return;
	}

	QMessageBox::information(this, "Export All Frames",
		QString{"Exported all frames and sprite.meta metadata to:\n%1"}.arg(directory));
}

void SpriteEditWidget::dragEnterEvent(QDragEnterEvent* event)
{
	if (event->mimeData()->hasUrls())
	{
		event->acceptProposedAction();
	}
}

void SpriteEditWidget::dropEvent(QDropEvent* event)
{
	if (!_asset || _asset == _provider->GetDummyAsset())
	{
		return;
	}

	QStringList files;
	for (const auto& url : event->mimeData()->urls())
	{
		if (!url.isLocalFile())
		{
			continue;
		}

		const QFileInfo info{url.toLocalFile()};
		if (info.isDir())
		{
			for (const auto& imageInfo : QDir{info.absoluteFilePath()}.entryInfoList(
				{"*.png", "*.bmp", "*.tga", "*.jpg", "*.jpeg"}, QDir::Files, QDir::Name))
			{
				files.append(imageInfo.absoluteFilePath());
			}
		}
		else
		{
			files.append(info.absoluteFilePath());
		}
	}

	if (!files.isEmpty())
	{
		NaturalSortFiles(files);
		ImportFiles(files, nullptr);
	}
}

void SpriteEditWidget::keyPressEvent(QKeyEvent* event)
{
	if (event->key() == Qt::Key_Delete)
	{
		OnDeleteFrames();
		return;
	}

	QWidget::keyPressEvent(event);
}
}
