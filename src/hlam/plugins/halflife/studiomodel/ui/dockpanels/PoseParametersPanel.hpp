#pragma once

#include <vector>

#include <QWidget>

#include "ui/DockableWidget.hpp"

class QDoubleSpinBox;
class QLabel;
class QScrollArea;
class QSlider;
class QVBoxLayout;

class StateSnapshot;

namespace studiomodel
{
class StudioModelAsset;
class StudioModelAssetProvider;

/**
*	@brief Runtime controls for Xash3D/PrimeXT pose parameters and IK.
*/
class PoseParametersPanel final : public DockableWidget
{
	Q_OBJECT

public:
	explicit PoseParametersPanel(StudioModelAssetProvider* provider);
	~PoseParametersPanel();

private:
	struct ParameterControls
	{
		int Index = 0;
		QLabel* NameLabel = nullptr;
		QWidget* Row = nullptr;
		QSlider* Slider = nullptr;
		QDoubleSpinBox* Spinner = nullptr;
	};

	void RebuildControls();
	void RefreshValues();

private slots:
	void OnAssetChanged(StudioModelAsset* asset);
	void OnLoadSnapshot(StateSnapshot* snapshot);

private:
	StudioModelAssetProvider* const _provider;
	StudioModelAsset* _asset = nullptr;

	QVBoxLayout* _mainLayout = nullptr;
	QScrollArea* _scrollArea = nullptr;
	QWidget* _content = nullptr;
	QVBoxLayout* _contentLayout = nullptr;

	std::vector<ParameterControls> _controls;
	bool _updating = false;
};
}
