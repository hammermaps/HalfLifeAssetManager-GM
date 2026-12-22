#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <glm/gtc/quaternion.hpp>

#include "formats/studiomodel/StudioModelFileFormat.hpp"

namespace studiomdl
{
struct StudioAnimation;
struct StudioBone;
struct StudioBoneInfo;
struct StudioSequence;
class EditableStudioModel;

struct BoneTransformInfo
{
	const int SequenceIndex;
	const float Frame;
	glm::vec3 Scale;
	std::array<std::uint8_t, SequenceBlendCount> Blenders;
	std::array<std::uint8_t, ControllerCount> Controllers;
	std::uint8_t Mouth;

	// Xash3D / PrimeXT animation extensions.
	//! Normalized [0, 1] pose parameter values, indexed like model.PoseParameters.
	const float* PoseParameters = nullptr;
	int NumPoseParameters = 0;

	//! Time in seconds, used by real-time sequences, autoplaying sequences and jiggle bones.
	float Time = 0.0f;

	bool EnableIK = true;
};

/**
*	@brief Transforms bones based on input data
*/
class BoneTransformer final
{
private:
	static constexpr std::size_t TransformStatesCount = 4;

	struct TransformState
	{
		std::array<glm::vec3, MAXSTUDIOBONES> Positions;
		std::array<glm::quat, MAXSTUDIOBONES> Quaternions;
	};

	struct JiggleData
	{
		bool Initialized = false;
		int Bone = -1;
		float LastUpdate = 0.0f;

		glm::vec3 BasePos{0};
		glm::vec3 BaseLastPos{0};
		glm::vec3 BaseVel{0};
		glm::vec3 BaseAccel{0};

		glm::vec3 TipPos{0};
		glm::vec3 TipVel{0};
		glm::vec3 TipAccel{0};
		glm::vec3 LastLeft{0};

		glm::vec3 LastBoingPos{0};
		glm::vec3 BoingDir{0.0f, 0.0f, 1.0f};
		glm::vec3 BoingVelDir{0};
		float BoingSpeed = 0.0f;
		float BoingTime = 0.0f;
	};

public:
	BoneTransformer() = default;
	~BoneTransformer() = default;

	/**
	*	@brief Sets up a bone array based on the given model and transform information
	*	@return Reference to the bone array, valid only when used immediately after this call
	*/
	const std::array<glm::mat4x4, MAXSTUDIOBONES>& SetUpBones(
		const EditableStudioModel& studioModel, const BoneTransformInfo& transformInfo);

private:
	static float ComputeCycle(const EditableStudioModel& studioModel,
		const BoneTransformInfo& transformInfo, const StudioSequence& sequence);
	static void ComputeLocalPoseParameter(const EditableStudioModel& studioModel,
		const BoneTransformInfo& transformInfo, const StudioSequence& sequence,
		int localIndex, float& setting, int& index);

	static void CalculateRotations(
		const EditableStudioModel& studioModel, const BoneTransformInfo& transformInfo,
		const StudioSequence& sequence, const StudioAnimation* anims, TransformState& transformState,
		int frame, float s);

	static void CalculateBoneAdjust(
		const EditableStudioModel& studioModel, const BoneTransformInfo& transformInfo,
		std::array<float, MAXSTUDIOCONTROLLERS>& boneAdjust);
	static void CalculateBoneQuaternion(
		const int frame, const float s, const StudioBone& bone, const StudioAnimation& anim,
		const std::array<float, MAXSTUDIOCONTROLLERS>& boneAdjust, bool delta,
		const glm::quat* alignment, glm::quat& q);
	static void CalculateBonePosition(
		const int frame, const float s, const StudioBone& bone, const StudioAnimation& anim,
		const std::array<float, MAXSTUDIOCONTROLLERS>& boneAdjust, bool delta, glm::vec3& pos);

	static void SlerpBones(
		const EditableStudioModel& studioModel, float s, const TransformState& fromState, TransformState& toState,
		const std::vector<float>* boneWeights = nullptr);

	void CalculateSequencePose(
		const EditableStudioModel& studioModel, const BoneTransformInfo& transformInfo,
		const StudioSequence& sequence, TransformState& transformState, float cycle) const;

	void AccumulateSequence(
		const EditableStudioModel& studioModel, const StudioSequence& sequence,
		const TransformState& sourceState, TransformState& destinationState, float weight) const;

	void AccumulateAutoLayers(
		const EditableStudioModel& studioModel, const BoneTransformInfo& transformInfo,
		const StudioSequence& sequence, float cycle, float weight, TransformState& state, int depth) const;

	bool ApplyProceduralBone(const EditableStudioModel& studioModel, int boneIndex,
		const StudioBone& bone, const StudioBoneInfo& boneInfo,
		std::array<glm::mat4x4, MAXSTUDIOBONES>& boneWorld) const;

	bool ApplyJiggleBone(const BoneTransformInfo& transformInfo, int boneIndex,
		const StudioBoneInfo& boneInfo, const glm::mat4x4& goalMatrix, glm::mat4x4& boneMatrix);

private:
	//Used to store temporary calculations before calculating final values stored in _boneTransform
	mutable std::array<TransformState, TransformStatesCount> _transformStates{};

	std::array<glm::mat4x4, MAXSTUDIOBONES> _boneTransform{};
	std::array<glm::mat4x4, MAXSTUDIOBONES> _modelBoneTransform{};
	std::array<JiggleData, MAXSTUDIOBONES> _jiggleData{};

	const EditableStudioModel* _lastModel = nullptr;
};
}
