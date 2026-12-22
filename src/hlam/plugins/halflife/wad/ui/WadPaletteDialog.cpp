#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include "plugins/halflife/wad/ui/WadPaletteDialog.hpp"

namespace wad
{
WadPaletteDialog::WadPaletteDialog(
	const graphics::RGBPalette& palette, const QString& textureName, bool masked, QWidget* parent)
	: QDialog(parent)
	, _palette(palette)
	, _masked(masked)
{
	setWindowTitle(QString{"Edit Palette - %1"}.arg(textureName));

	auto mainLayout = new QVBoxLayout(this);

	auto grid = new QGridLayout();
	grid->setSpacing(1);

	for (int i = 0; i < 256; ++i)
	{
		auto button = new QPushButton(this);
		button->setFixedSize(22, 22);
		button->setToolTip(QString{"Palette index %1"}.arg(i));
		button->setFlat(true);
		_buttons[i] = button;

		connect(button, &QPushButton::clicked, this, [this, i]() { OnIndexSelected(i); });

		grid->addWidget(button, i / 16, i % 16);
		UpdateButtonColor(i);
	}

	mainLayout->addLayout(grid);

	_noteLabel = new QLabel(this);
	_noteLabel->setWordWrap(true);

	if (masked)
	{
		_noteLabel->setText("This is a '{' texture: the engine always renders palette index 255 as transparent.");
	}

	mainLayout->addWidget(_noteLabel);

	_indexLabel = new QLabel(this);
	mainLayout->addWidget(_indexLabel);

	auto form = new QFormLayout();
	_redSpin = new QSpinBox(this);
	_redSpin->setRange(0, 255);
	_greenSpin = new QSpinBox(this);
	_greenSpin->setRange(0, 255);
	_blueSpin = new QSpinBox(this);
	_blueSpin->setRange(0, 255);
	form->addRow("Red:", _redSpin);
	form->addRow("Green:", _greenSpin);
	form->addRow("Blue:", _blueSpin);
	mainLayout->addLayout(form);

	auto buttonBox = new QDialogButtonBox(
		QDialogButtonBox::StandardButton::Ok | QDialogButtonBox::StandardButton::Cancel, this);
	mainLayout->addWidget(buttonBox);
	connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

	auto onChannelChanged = [this](int)
	{
		if (_updating)
		{
			return;
		}

		auto& color = _palette[_selectedIndex];
		color.R = static_cast<std::uint8_t>(_redSpin->value());
		color.G = static_cast<std::uint8_t>(_greenSpin->value());
		color.B = static_cast<std::uint8_t>(_blueSpin->value());
		UpdateSelectedButtonStyle();
	};

	connect(_redSpin, qOverload<int>(&QSpinBox::valueChanged), this, onChannelChanged);
	connect(_greenSpin, qOverload<int>(&QSpinBox::valueChanged), this, onChannelChanged);
	connect(_blueSpin, qOverload<int>(&QSpinBox::valueChanged), this, onChannelChanged);

	OnIndexSelected(0);
}

void WadPaletteDialog::OnIndexSelected(int index)
{
	if (index < 0 || index >= 256)
	{
		return;
	}

	_selectedIndex = index;
	UpdateSelectedValues();
	UpdateSelectedButtonStyle();
}

void WadPaletteDialog::UpdateSelectedValues()
{
	_updating = true;

	const auto& color = _palette[_selectedIndex];
	_redSpin->setValue(color.R);
	_greenSpin->setValue(color.G);
	_blueSpin->setValue(color.B);
	_indexLabel->setText(QString{"Index %1%2"}
		.arg(_selectedIndex)
		.arg(_masked && _selectedIndex == graphics::RGBPalette::AlphaIndex ? " (transparent)" : ""));

	_updating = false;
}

void WadPaletteDialog::UpdateButtonColor(int index)
{
	const auto& color = _palette[index];
	auto button = _buttons[index];

	button->setStyleSheet(QString{"QPushButton { background-color: rgb(%1, %2, %3); border: 1px solid #333; }"}
		.arg(color.R).arg(color.G).arg(color.B));
}

void WadPaletteDialog::UpdateSelectedButtonStyle()
{
	for (int i = 0; i < 256; ++i)
	{
		const auto& color = _palette[i];
		auto button = _buttons[i];
		const int borderWidth = i == _selectedIndex ? 3 : 1;
		const char* borderColor = i == _selectedIndex ? "#ffd000" : "#333";

		button->setStyleSheet(QString{
			"QPushButton { background-color: rgb(%1, %2, %3); border: %4px solid %5; }"}
			.arg(color.R).arg(color.G).arg(color.B).arg(borderWidth).arg(borderColor));
	}
}
}
