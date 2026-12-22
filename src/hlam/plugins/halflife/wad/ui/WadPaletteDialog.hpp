#pragma once

#include <array>

#include <QDialog>
#include <QString>

#include "graphics/Palette.hpp"

class QLabel;
class QPushButton;
class QSpinBox;

namespace wad
{
class WadPaletteDialog final : public QDialog
{
	Q_OBJECT

public:
	WadPaletteDialog(
		const graphics::RGBPalette& palette, const QString& textureName, bool masked, QWidget* parent = nullptr);

	graphics::RGBPalette GetPalette() const { return _palette; }

private slots:
	void OnIndexSelected(int index);

private:
	void UpdateButtonColor(int index);
	void UpdateSelectedButtonStyle();
	void UpdateSelectedValues();

	graphics::RGBPalette _palette;
	const bool _masked;
	int _selectedIndex = 0;
	bool _updating = false;

	std::array<QPushButton*, 256> _buttons{};
	QSpinBox* _redSpin = nullptr;
	QSpinBox* _greenSpin = nullptr;
	QSpinBox* _blueSpin = nullptr;
	QLabel* _indexLabel = nullptr;
	QLabel* _noteLabel = nullptr;
};
}
