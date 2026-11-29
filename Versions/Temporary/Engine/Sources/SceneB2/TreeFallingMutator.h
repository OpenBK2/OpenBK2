#pragma once

#include "AnimMutators.h"
#include "Main/GameTimer.h"
#include "vendor/granny/include/granny.h"

class CTreeFallingMutator : public ITreeFallingMutator
{
	OBJECT_BASIC_METHODS( CTreeFallingMutator );

	//
	struct SLeafMutatorData
	{
		int nBoneIndex;
		float fMaxRotAngle;
		float fNormalRotAngle;
	};

	//
	int nRootBoneIdx = 0;
	float fEndAngle;
	CPtr<IGameTimer> pTimer;
	NTimer::STime nStartTime;
	CVec3 vRotAxis;
	CVec3 vEffectRotAxis;
	std::list<SLeafMutatorData> leafBones;
	bool bFinished;
	int nEffectID;
	CVec3 vTreePos;
	float fEffectHeight;
	float fCycles;
	float fAnimLength;

	float GetCoeffForTime( int nTime );
	void TransformRootBone( NAnimation::SBoneTransform *pTransform, const CQuat &qRot );
	void TransformLeafBone( NAnimation::SBoneTransform *pTransform, const CQuat &qRot );

public:
	CTreeFallingMutator()
		: bFinished( false )
	{
	}

	void Setup( NAnimation::ISkeletonAnimator *pAnimator,
	            const CVec2 &vDir,
	            float _fEndAngle,
	            const CQuat &qRot,
	            const std::vector<std::string> &leafNames,
	            int _nEffectID,
	            const CVec3 &vPos,
	            float _fEffectHeight,
	            float fFallCycles,
	            int nFallDuration,
	            NTimer::STime timeStart ) override;

	void RebindProceduralTwigs( int nTwigCount, float fNewEffectHeight );

	bool NeedUpdate() override
	{
		return !bFinished;
	}

	void MutateSkeletonPose( NAnimation::SSkeletonPose *pPose ) override;

	int operator&( IBinSaver &saver ) override;
};
