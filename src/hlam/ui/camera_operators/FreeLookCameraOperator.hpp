#pragma once

#include "ui/camera_operators/CameraOperator.hpp"
#include "ui/camera_operators/dockpanels/FreeLookSettingsPanel.hpp"

#include "utility/CoordinateSystem.hpp"

/**
*	@brief Camera operator that allows the user to move in the 3D world freely using the mouse and keyboard
*/
class FreeLookCameraOperator final : public SceneCameraOperator
{
public:
	static constexpr float DefaultFOV = 65.f;

	FreeLookCameraOperator(ApplicationSettings* applicationSettings)
		: SceneCameraOperator(applicationSettings)
	{
		_camera.SetFieldOfView(DefaultFOV);
	}

	QString GetName() const override
	{
		return "Free Look";
	}

	QWidget* CreateEditWidget() override
	{
		return new FreeLookSettingsPanel(this);
	}

	void MouseEvent(QMouseEvent& event) override
	{
		switch (event.type())
		{
		case QEvent::MouseButtonPress:
		{
			_oldCoordinates.x = event.x();
			_oldCoordinates.y = event.y();

			_trackedButtons |= event.button();

			event.accept();
			break;
		}

		case QEvent::MouseButtonRelease:
		{
			_trackedButtons &= ~event.button();
			event.accept();
			break;
		}

		case QEvent::MouseMove:
		{
			if (_trackedButtons & event.buttons())
			{
				if (event.buttons() & Qt::MouseButton::LeftButton)
				{
					const auto horizontalAdjust = GetMouseXValue(static_cast<float>(event.x() - _oldCoordinates.x));
					const auto verticalAdjust = GetMouseXValue(static_cast<float>(event.y() - _oldCoordinates.y));

					_oldCoordinates.x = event.x();
					_oldCoordinates.y = event.y();

					if ((event.modifiers() & Qt::KeyboardModifier::ShiftModifier)
						|| (event.buttons() & Qt::MouseButton::ExtraButton1))
					{
						//Drag the camera across the view plane
						glm::vec3 origin = _camera.GetOrigin();

						origin += _camera.GetRightVector() * horizontalAdjust;
						origin += _camera.GetUpVector() * verticalAdjust;

						SetOrigin(origin);
					}
					else
					{
						float pitch = _camera.GetPitch();
						float yaw = _camera.GetYaw();

						yaw -= horizontalAdjust;
						pitch -= verticalAdjust;

						SetAngles(pitch, yaw);
					}
				}
				else if (event.buttons() & Qt::MouseButton::RightButton)
				{
					const auto adjust = GetMouseYValue(static_cast<float>(event.y() - _oldCoordinates.y));

					SetOrigin(_camera.GetOrigin() - (_camera.GetForwardVector() * adjust));

					_oldCoordinates.x = event.x();
					_oldCoordinates.y = event.y();
				}
			}

			event.accept();
			break;
		}

		default: break;
		}
	}

	void WheelEvent(QWheelEvent& event) override
	{
		if (const QPoint degrees = event.angleDelta() / 8; !degrees.isNull())
		{
			SetOrigin(_camera.GetOrigin() + (_camera.GetForwardVector() * ((degrees.y() / 15.f) * _applicationSettings->GetMouseWheelSpeed())));
		}

		event.accept();
	}

	void KeyEvent(QKeyEvent& event) override
	{
		const bool pressed = event.type() == QEvent::KeyPress;

		switch (event.key())
		{
		case Qt::Key_W: _moveForward = pressed; break;
		case Qt::Key_S: _moveBackward = pressed; break;
		case Qt::Key_A: _moveLeft = pressed; break;
		case Qt::Key_D: _moveRight = pressed; break;
		case Qt::Key_E:
		case Qt::Key_Space: _moveUp = pressed; break;
		case Qt::Key_Q:
		case Qt::Key_Control: _moveDown = pressed; break;
		case Qt::Key_Shift: _fastMove = pressed; break;
		default: event.ignore(); return;
		}

		event.accept();
	}

	/**
	*\t@brief Moves the camera along its axes while movement keys are held.
	*\t@param frameTime Seconds since the previous update.
	*/
	void Update(float frameTime) override
	{
		glm::vec3 movement{0.f};

		if (_moveForward) { movement += _camera.GetForwardVector(); }
		if (_moveBackward) { movement -= _camera.GetForwardVector(); }
		// The camera's basis is X forward, Y left, Z up, so its "right" vector points left.
		if (_moveRight) { movement -= _camera.GetRightVector(); }
		if (_moveLeft) { movement += _camera.GetRightVector(); }
		if (_moveUp) { movement += _camera.GetUpVector(); }
		if (_moveDown) { movement -= _camera.GetUpVector(); }

		if (glm::length(movement) == 0.f)
		{
			return;
		}

		const float speed = _movementSpeed * (_fastMove ? FastMoveScale : 1.f);

		SetOrigin(_camera.GetOrigin() + (glm::normalize(movement) * (speed * frameTime)));
	}

	void CenterView(const glm::vec3&, const glm::vec3& cameraOrigin, float pitch, float yaw) override
	{
		// Free look has no concept of distance that can be meaningfully converted to an orthographic distance.
		_camera.SetProperties(cameraOrigin, pitch, yaw, 0);
		emit CameraPropertiesChanged();
	}

	bool SaveView(StateSnapshot* snapshot) override
	{
		snapshot->SetValue("Origin/X", _camera.GetOrigin().x);
		snapshot->SetValue("Origin/Y", _camera.GetOrigin().y);
		snapshot->SetValue("Origin/Z", _camera.GetOrigin().z);

		snapshot->SetValue("Pitch", _camera.GetPitch());
		snapshot->SetValue("Yaw", _camera.GetYaw());

		return true;
	}

	void RestoreView(const StateSnapshot* snapshot) override
	{
		_camera.SetOrigin(_savedOrigin);
		_camera.SetAngles(_savedPitch, _savedYaw);

		_camera.SetOrigin(glm::vec3{
			snapshot->Value("Origin/X", 0.f).toFloat(),
			snapshot->Value("Origin/Y", 0.f).toFloat(),
			snapshot->Value("Origin/Z", 0.f).toFloat()
			});

		_camera.SetPitch(snapshot->Value("Pitch", 0.f).toFloat());
		_camera.SetYaw(snapshot->Value("Yaw", 0.f).toFloat());

		emit CameraPropertiesChanged();
	}

	void SetOrigin(const glm::vec3& origin)
	{
		_camera.SetOrigin(origin);
		emit CameraPropertiesChanged();
	}

	void SetAngles(float pitch, float yaw)
	{
		_camera.SetAngles(pitch, yaw);
		emit CameraPropertiesChanged();
	}

private:
	/** @brief Movement speed in units per second; maps use roughly one unit per inch. */
	float _movementSpeed{320.f};

	/** @brief Multiplier applied while Shift is held. */
	static constexpr float FastMoveScale = 3.f;

	bool _moveForward{false};
	bool _moveBackward{false};
	bool _moveLeft{false};
	bool _moveRight{false};
	bool _moveUp{false};
	bool _moveDown{false};
	bool _fastMove{false};

	glm::vec3 _savedOrigin{0};
	float _savedPitch{0};
	float _savedYaw{0};
};
