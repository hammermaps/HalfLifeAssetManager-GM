#include <algorithm>
#include <cmath>

#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include "formats/studiomodel/EditableStudioModel.hpp"

#include "entity/HLMVStudioModelEntity.hpp"

#include "plugins/halflife/studiomodel/StudioModelAsset.hpp"
#include "plugins/halflife/studiomodel/StudioModelAssetProvider.hpp"
#include "plugins/halflife/studiomodel/ui/dockpanels/PoseParametersPanel.hpp"

namespace studiomodel
{
PoseParametersPanel::PoseParametersPanel(StudioModelAssetProvider* provider)
	: _provider(provider)
{
	_mainLayout = new QVBoxLayout(this);
	_mainLayout->setContentsMargins(4, 4, 4, 4);

	_scrollArea = new QScrollArea(this);
	_scrollArea->setWidgetResizable(true);
	_scrollArea->setFrameShape(QFrame::NoFrame);

	_content = new QWidget(_scrollArea);
	_contentLayout = new QVBoxLayout(_content);
	_contentLayout->setContentsMargins(0, 0, 0, 0);
	_contentLayout->setAlignment(Qt::AlignTop);

	_scrollArea->setWidget(_content);
	_mainLayout->addWidget(_scrollArea, 1);

	connect(_provider, &StudioModelAssetProvider::AssetChanged, this, &PoseParametersPanel::OnAssetChanged);

	OnAssetChanged(_provider->GetDummyAsset());
}

PoseParametersPanel::~PoseParametersPanel() = default;

void PoseParametersPanel::OnAssetChanged(StudioModelAsset* asset)
{
	if (_asset && _asset != asset)
	{
		_asset->disconnect(this);
	}

	_asset = asset;

	if (_asset)
	{
		connect(_asset, &StudioModelAsset::LoadSnapshot, this, &PoseParametersPanel::OnLoadSnapshot);
	}

	RebuildControls();
}

void PoseParametersPanel::OnLoadSnapshot(StateSnapshot*)
{
	RefreshValues();
}

void PoseParametersPanel::RebuildControls()
{
	_controls.clear();

	while (auto item = _contentLayout->takeAt(0))
	{
		delete item->widget();
		delete item;
	}

	auto entity = _asset ? _asset->GetEntity() : nullptr;
	auto model = _asset ? _asset->GetEditableStudioModel() : nullptr;

	const int count = entity && model ? static_cast<int>(model->PoseParameters.size()) : 0;

	if (count == 0)
	{
		auto label = new QLabel("This model has no pose parameters.", _content);
		label->setWordWrap(true);
		_contentLayout->addWidget(label);
		return;
	}

	_controls.reserve(count);

	for (int i = 0; i < count; ++i)
	{
		const auto& pose = model->PoseParameters[i];

		auto nameLabel = new QLabel(QString::fromStdString(pose.Name), _content);

		auto row = new QWidget(_content);
		auto rowLayout = new QHBoxLayout(row);
		rowLayout->setContentsMargins(0, 0, 0, 0);

		auto slider = new QSlider(Qt::Horizontal, row);
		slider->setRange(0, 1000);

		auto spinner = new QDoubleSpinBox(row);
		spinner->setDecimals(3);
		spinner->setRange(pose.Start, pose.End);
		spinner->setSingleStep((pose.End - pose.Start) / 100.0);
		spinner->setKeyboardTracking(false);

		rowLayout->addWidget(slider, 1);
		rowLayout->addWidget(spinner);

		_contentLayout->addWidget(nameLabel);
		_contentLayout->addWidget(row);

		const float range = pose.End - pose.Start;

		ParameterControls controls{i, nameLabel, row, slider, spinner};
		_controls.push_back(controls);

		connect(slider, &QSlider::valueChanged, this, [this, i, range]()
			{
				if (_updating || !_asset)
				{
					return;
				}

				auto entity = _asset->GetEntity();
				auto model = _asset->GetEditableStudioModel();

				if (!entity || !model || i >= static_cast<int>(model->PoseParameters.size()))
				{
					return;
				}

				const auto& pose = model->PoseParameters[i];
				const float normalized = _controls[i].Slider->value() / 1000.0f;
				const float value = pose.Start + normalized * range;

				entity->SetPoseParameter(i, value);

				{
					const QSignalBlocker blocker{_controls[i].Spinner};
					_controls[i].Spinner->setValue(value);
				}
			});

		connect(spinner, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this, i]()
			{
				if (_updating || !_asset)
				{
					return;
				}

				auto entity = _asset->GetEntity();
				auto model = _asset->GetEditableStudioModel();

				if (!entity || !model || i >= static_cast<int>(model->PoseParameters.size()))
				{
					return;
				}

				const auto& pose = model->PoseParameters[i];
				const float value = static_cast<float>(_controls[i].Spinner->value());
				const float range = pose.End - pose.Start;

				entity->SetPoseParameter(i, value);

				if (std::fabs(range) > 1e-6f)
				{
					const float normalized = std::clamp((value - pose.Start) / range, 0.0f, 1.0f);
					const QSignalBlocker blocker{_controls[i].Slider};
					_controls[i].Slider->setValue(static_cast<int>(std::lround(normalized * 1000.0f)));
				}
			});
	}

	RefreshValues();
}

void PoseParametersPanel::RefreshValues()
{
	if (!_asset)
	{
		return;
	}

	auto entity = _asset->GetEntity();
	auto model = _asset->GetEditableStudioModel();

	if (!entity || !model)
	{
		return;
	}

	_updating = true;

	for (auto& controls : _controls)
	{
		if (controls.Index < 0 || controls.Index >= static_cast<int>(model->PoseParameters.size()))
		{
			continue;
		}

		const auto& pose = model->PoseParameters[controls.Index];
		const float value = entity->GetPoseParameterValue(controls.Index);
		const float range = pose.End - pose.Start;

		{
			const QSignalBlocker blocker{controls.Spinner};
			controls.Spinner->setValue(value);
		}

		if (std::fabs(range) > 1e-6f)
		{
			const float normalized = std::clamp((value - pose.Start) / range, 0.0f, 1.0f);
			const QSignalBlocker blocker{controls.Slider};
			controls.Slider->setValue(static_cast<int>(std::lround(normalized * 1000.0f)));
		}
	}

	_updating = false;
}
}
